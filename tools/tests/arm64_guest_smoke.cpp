#include "hypervm_shm.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <string>
#include <sys/mman.h>
#include <unistd.h>

int main(int argc, char** argv) {
    assert(argc == 2 && std::string(argv[1]) == "check-display");
    std::ifstream fixture("/system/etc/hypervm-smoke");
    std::string marker;
    assert(std::getline(fixture, marker) && marker == "ARM64 loader fixture");

    // Run in a separate guest process and publish through the same mapping as the HALs.
    FILE* file = std::fopen("/data/hypervm/fb0.shm", "r+b");
    assert(file);
    constexpr size_t bytes = hypervm::kFrameHeaderSize + 16;
    auto* mapping = static_cast<uint8_t*>(
        mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fileno(file), 0));
    assert(mapping != MAP_FAILED);
    auto& header = *reinterpret_cast<hypervm::HyperVmFrameHeader*>(mapping);
    // Two rows, with one padding pixel per row.
    const uint8_t rgba[] = {255,0,0,255, 0,255,0,255, 0,0,0,0,
                            0,0,255,255, 255,255,255,255, 0,0,0,0};
    assert(!hypervm::PublishRgbaFrame(header, bytes, rgba, 8, 2, 2, 3, 1));
    assert(hypervm::PublishedFrameSequence(header) == 0);
    assert(hypervm::PublishRgbaFrame(header, bytes, rgba, sizeof(rgba), 2, 2, 3, 2));
    assert(hypervm::PublishedFrameSequence(header) == 1);
    assert(munmap(mapping, bytes) == 0);
    assert(std::fclose(file) == 0);
    std::puts("ARM64_LOADER_FRAME_OK");
}
