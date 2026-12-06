#pragma once

#include <cstdint>
#include <mutex>
#include <string>

#include "hypervm_shm.h"

namespace hypervm {

class InputBridge {
public:
    InputBridge();
    ~InputBridge();

    bool Initialize(const std::string& guest_input_node, uint32_t width, uint32_t height);
    void Shutdown();

    void SendTouch(TouchAction action, int32_t pointer_id, int32_t x, int32_t y, int32_t pressure);
    void SendKey(int32_t linux_keycode, bool pressed);

private:
    void WriteEvent(uint16_t type, uint16_t code, int32_t value);
    void WriteSyn();

    std::mutex io_mutex_;
    int event_fd_ = -1;
    int uinput_fd_ = -1;
    uint32_t width_ = 720;
    uint32_t height_ = 1440;
    int32_t current_slot_ = -1;
};

} // namespace hypervm
