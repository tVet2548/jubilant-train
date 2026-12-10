#include "input_bridge.h"

#include <android/log.h>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#define LOG_TAG "HyperVM-Input"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace hypervm {

InputBridge::InputBridge() = default;

InputBridge::~InputBridge() {
    Shutdown();
}

bool InputBridge::Initialize(const std::string& guest_input_node, uint32_t width, uint32_t height) {
    std::lock_guard<std::mutex> lock(io_mutex_);
    Shutdown();

    width_ = width;
    height_ = height;

    // 1. Try creating a virtual uinput device if kernel permits (/dev/uinput)
    uinput_fd_ = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (uinput_fd_ >= 0) {
        ioctl(uinput_fd_, UI_SET_EVBIT, EV_KEY);
        ioctl(uinput_fd_, UI_SET_EVBIT, EV_ABS);
        ioctl(uinput_fd_, UI_SET_EVBIT, EV_SYN);
        ioctl(uinput_fd_, UI_SET_KEYBIT, BTN_TOUCH);
        ioctl(uinput_fd_, UI_SET_KEYBIT, KEY_BACK);
        ioctl(uinput_fd_, UI_SET_KEYBIT, KEY_HOME);
        ioctl(uinput_fd_, UI_SET_KEYBIT, KEY_MENU);
        ioctl(uinput_fd_, UI_SET_KEYBIT, KEY_POWER);

        ioctl(uinput_fd_, UI_SET_ABSBIT, ABS_MT_SLOT);
        ioctl(uinput_fd_, UI_SET_ABSBIT, ABS_MT_TRACKING_ID);
        ioctl(uinput_fd_, UI_SET_ABSBIT, ABS_MT_POSITION_X);
        ioctl(uinput_fd_, UI_SET_ABSBIT, ABS_MT_POSITION_Y);
        ioctl(uinput_fd_, UI_SET_ABSBIT, ABS_MT_PRESSURE);

        struct uinput_setup usetup {};
        std::snprintf(usetup.name, UINPUT_MAX_NAME_SIZE, "HyperVM Virtual TouchScreen");
        usetup.id.bustype = BUS_VIRTUAL;
        usetup.id.vendor = 0x4856;
        usetup.id.product = 0x0001;
        usetup.id.version = 1;

        if (ioctl(uinput_fd_, UI_DEV_SETUP, &usetup) == 0 &&
            ioctl(uinput_fd_, UI_DEV_CREATE) == 0) {
            LOGI("Created kernel uinput device for HyperVM touch");
        } else {
            close(uinput_fd_);
            uinput_fd_ = -1;
        }
    }

    // 2. Always create guest container /dev/input/event0 node (FIFO/stream) for EventHub
    struct stat node_st {};
    if (lstat(guest_input_node.c_str(), &node_st) == 0 && S_ISLNK(node_st.st_mode)) {
        LOGE("Refusing symlink guest input node at %s", guest_input_node.c_str());
        return false;
    }
    mkfifo(guest_input_node.c_str(), 0666);
    chmod(guest_input_node.c_str(), 0666);
    event_fd_ = open(guest_input_node.c_str(), O_RDWR | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (event_fd_ < 0) {
        event_fd_ = open(guest_input_node.c_str(), O_CREAT | O_WRONLY | O_NONBLOCK | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0666);
    }

    LOGI("InputBridge initialized (%ux%u) at %s (uinput=%d, node=%d)",
         width_, height_, guest_input_node.c_str(), uinput_fd_, event_fd_);
    return (uinput_fd_ >= 0 || event_fd_ >= 0);
}

void InputBridge::Shutdown() {
    if (uinput_fd_ >= 0) {
        ioctl(uinput_fd_, UI_DEV_DESTROY);
        close(uinput_fd_);
        uinput_fd_ = -1;
    }
    if (event_fd_ >= 0) {
        close(event_fd_);
        event_fd_ = -1;
    }
}

void InputBridge::WriteEvent(uint16_t type, uint16_t code, int32_t value) {
    struct input_event ev {};
    gettimeofday(&ev.time, nullptr);
    ev.type = type;
    ev.code = code;
    ev.value = value;

    if (uinput_fd_ >= 0) {
        write(uinput_fd_, &ev, sizeof(ev));
    }
    if (event_fd_ >= 0) {
        write(event_fd_, &ev, sizeof(ev));
    }
}

void InputBridge::WriteSyn() {
    WriteEvent(EV_SYN, SYN_REPORT, 0);
}

void InputBridge::SendTouch(TouchAction action, int32_t pointer_id, int32_t x, int32_t y, int32_t pressure) {
    std::lock_guard<std::mutex> lock(io_mutex_);
    const int32_t clamped_x = (x < 0) ? 0 : (x >= static_cast<int32_t>(width_) ? static_cast<int32_t>(width_) - 1 : x);
    const int32_t clamped_y = (y < 0) ? 0 : (y >= static_cast<int32_t>(height_) ? static_cast<int32_t>(height_) - 1 : y);
    const int32_t slot = pointer_id & 0x0F;

    if (current_slot_ != slot) {
        WriteEvent(EV_ABS, ABS_MT_SLOT, slot);
        current_slot_ = slot;
    }

    switch (action) {
        case TouchAction::Down:
        case TouchAction::PointerDown:
            WriteEvent(EV_ABS, ABS_MT_TRACKING_ID, pointer_id + 1);
            WriteEvent(EV_ABS, ABS_MT_POSITION_X, clamped_x);
            WriteEvent(EV_ABS, ABS_MT_POSITION_Y, clamped_y);
            WriteEvent(EV_ABS, ABS_MT_PRESSURE, pressure > 0 ? pressure : 64);
            if (action == TouchAction::Down) {
                WriteEvent(EV_KEY, BTN_TOUCH, 1);
            }
            WriteSyn();
            break;

        case TouchAction::Move:
            WriteEvent(EV_ABS, ABS_MT_POSITION_X, clamped_x);
            WriteEvent(EV_ABS, ABS_MT_POSITION_Y, clamped_y);
            WriteEvent(EV_ABS, ABS_MT_PRESSURE, pressure > 0 ? pressure : 64);
            WriteSyn();
            break;

        case TouchAction::Up:
        case TouchAction::PointerUp:
        case TouchAction::Cancel:
            WriteEvent(EV_ABS, ABS_MT_TRACKING_ID, -1);
            if (action == TouchAction::Up || action == TouchAction::Cancel) {
                WriteEvent(EV_KEY, BTN_TOUCH, 0);
            }
            WriteSyn();
            break;
    }
}

void InputBridge::SendKey(int32_t linux_keycode, bool pressed) {
    std::lock_guard<std::mutex> lock(io_mutex_);
    WriteEvent(EV_KEY, static_cast<uint16_t>(linux_keycode), pressed ? 1 : 0);
    WriteSyn();
}

} // namespace hypervm
