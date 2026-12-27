#include <cassert>

#define main hypervm_treble_hal_main
#include "../../app/src/main/cpp/hypervm_treble_hal.cpp"
#undef main

template <typename T>
static T readAt(const std::vector<uint8_t>& bytes, size_t position) {
    assert(position <= bytes.size() && sizeof(T) <= bytes.size() - position);
    T result;
    std::memcpy(&result, bytes.data() + position, sizeof(result));
    return result;
}

static void testOrientation() {
    constexpr char token[] = "android.hardware.configstore@1.1::ISurfaceFlingerConfigs";
    uint8_t request[(sizeof(token) + 3u) & ~3u] {};
    std::memcpy(request, token, sizeof(token));
    HidlParcelReader reader(request, sizeof(request), nullptr, 0);
    HidlParcelWriter reply;
    ConfigStoreService service;
    assert(service.onTransact(13, reader, reply));
    assert(readAt<int32_t>(reply.data, 0) == 0);
    assert(reply.offsets == std::vector<binder_size_t>{4});
    const auto object = readAt<binder_buffer_object>(reply.data, 4);
    assert(object.hdr.type == BINDER_TYPE_PTR && object.length == 2);
    const auto* orientation = reinterpret_cast<const uint8_t*>(object.buffer);
    assert(orientation[0] == 1 && orientation[1] == 0);
}

static void testEmptyCapabilities() {
    constexpr char token[] = "android.hardware.graphics.composer@2.1::IComposer";
    uint8_t request[(sizeof(token) + 3u) & ~3u] {};
    std::memcpy(request, token, sizeof(token));
    HidlParcelReader reader(request, sizeof(request), nullptr, 0);
    HidlParcelWriter reply;
    ComposerService service;
    assert(service.onTransact(1, reader, reply));
    assert(readAt<int32_t>(reply.data, 0) == 0);
    assert((reply.offsets == std::vector<binder_size_t>{4, 44}));
    const auto vector = readAt<binder_buffer_object>(reply.data, 4);
    assert(vector.hdr.type == BINDER_TYPE_PTR && vector.length == 16 && vector.flags == 0);
    uint32_t count;
    std::memcpy(&count, reinterpret_cast<const uint8_t*>(vector.buffer) + 8, 4);
    assert(count == 0);
    const auto elements = readAt<binder_buffer_object>(reply.data, 44);
    assert(elements.hdr.type == BINDER_TYPE_PTR && elements.length == 0);
    assert(elements.flags == BINDER_BUFFER_FLAG_HAS_PARENT && elements.parent == 0 &&
           elements.parent_offset == 0);
}

static void testPieFmq() {
    FmqRing producer;
    assert(producer.allocateNew(16));
    const int fd = dup(producer.fd);
    assert(fd >= 0);

    // Pie's MQ descriptor layout: vector at 0, handle pointer at 16, uint32s at 24 and 28.
    uint32_t descriptor[8] = {0, 0, 3, 0, 0, 0, 4, 1};
    const uint64_t grantors[] = {0, 0, 8, 0, 8, 8, 0, 64, 16};
    const int native_handle[] = {12, 1, 0, fd};
    struct {
        binder_buffer_object descriptor;
        binder_buffer_object grantors;
        uint64_t handle_size;
        binder_buffer_object handle;
        binder_fd_array_object fds;
    } wire {};
    wire.descriptor = {{BINDER_TYPE_PTR}, 0, reinterpret_cast<uintptr_t>(descriptor), 32, 0, 0};
    wire.grantors = {{BINDER_TYPE_PTR}, BINDER_BUFFER_FLAG_HAS_PARENT,
                     reinterpret_cast<uintptr_t>(grantors), 72, 0, 0};
    wire.handle_size = 16;
    wire.handle = {{BINDER_TYPE_PTR}, BINDER_BUFFER_FLAG_HAS_PARENT,
                   reinterpret_cast<uintptr_t>(native_handle), 16, 0, 16};
    wire.fds = {{BINDER_TYPE_FDA}, 0, 1, 2, 12};
    const binder_size_t offsets[] = {0, 40, 88, 128};
    constexpr char token[] = "android.hardware.graphics.composer@2.1::IComposerClient";
    constexpr size_t tokenSize = (sizeof(token) + 3u) & ~3u;
    uint8_t request[tokenSize + sizeof(wire)] {};
    std::memcpy(request, token, sizeof(token));
    std::memcpy(request + tokenSize, &wire, sizeof(wire));
    binder_size_t request_offsets[4];
    for (size_t i = 0; i < 4; ++i) request_offsets[i] = offsets[i] + tokenSize;

    HidlParcelReader reader(request, sizeof(request), request_offsets, sizeof(request_offsets));
    HidlParcelWriter reply;
    ComposerClientService service;
    assert(service.onTransact(21, reader, reply));
    assert(readAt<int32_t>(reply.data, 4) == 0);

    producer.ring[3] = 41;
    producer.ring[0] = 42;
    producer.read_ptr->store(12);
    producer.write_ptr->store(20);
    std::vector<uint32_t> words;
    assert(service.input_fmq.readWords(2, words) && (words == std::vector<uint32_t>{41, 42}));
    assert(producer.read_ptr->load() == 20);
    assert(service.input_fmq.writeWords({43, 44}));
    assert(producer.write_ptr->load() == 28 && producer.ring[1] == 43 && producer.ring[2] == 44);
    assert(!service.input_fmq.writeWords({1, 2, 3}));
    producer.write_ptr->store(29);
    assert(!service.input_fmq.readWords(1, words));

    HidlParcelReader get_queue(request, tokenSize, nullptr, 0);
    HidlParcelWriter output_reply;
    assert(service.onTransact(22, get_queue, output_reply));
    assert(readAt<int32_t>(output_reply.data, 4) == 0);
    assert((output_reply.offsets == std::vector<binder_size_t>{8, 48, 96, 136}));
    assert(readAt<binder_buffer_object>(output_reply.data, 8).length == 32);
    assert(readAt<uint64_t>(output_reply.data, 88) == 16);
    assert(readAt<binder_buffer_object>(output_reply.data, 96).parent_offset == 16);
    assert(readAt<binder_fd_array_object>(output_reply.data, 136).parent == 2);
    producer.reset();
}

int main() {
    testOrientation();
    testEmptyCapabilities();
    testPieFmq();
}
