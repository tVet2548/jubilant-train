#include <cassert>
#include "../../app/src/main/cpp/mapper_virtual.cpp"

// Provide the two guest ABI symbols that the passthrough HAL loads dynamically.
// Six pure methods followed by RefBase's offset-to-top, RTTI and method slots.
static bool firstRefCalled;
static void firstRef(void* self) {
    assert(static_cast<uintptr_t*>(self)[1] == 123);
    firstRefCalled = true;
}

extern "C" {
uintptr_t mapperTable[18] asm("_ZTVN7android8hardware8graphics6mapper4V2_07IMapperE") = {
    8, 0, 0, 0, 0, 0, 0, 0, 0, uintptr_t(-8), 0,
    0, 0, reinterpret_cast<uintptr_t>(&firstRef)
};
void constructRef(void*) asm("_ZN7android7RefBaseC2Ev");
void constructRef(void* self) { static_cast<uintptr_t*>(self)[1] = 123; }
}

int main() {
    auto* mapper = static_cast<uintptr_t*>(HIDL_FETCH_IMapper("default"));
    assert(mapper);
    const auto* primary = reinterpret_cast<const uintptr_t*>(mapper[0]);
    auto* ref = reinterpret_cast<uintptr_t*>(reinterpret_cast<char*>(mapper) + primary[-3]);
    const auto* secondary = reinterpret_cast<const uintptr_t*>(ref[0]);
    assert(secondary[2]);
    reinterpret_cast<void (*)(void*)>(secondary[2])(ref);
    assert(firstRefCalled);

    bool called = false;
    std::function<void(int32_t, const HidlVecWire&)> callback =
        [&](int32_t result, const HidlVecWire& vec) {
            assert(result == 0 && vec.mSize == 7);
            const auto* words = reinterpret_cast<const uint32_t*>(vec.mBuffer);
            assert(words[0] == 720 && words[1] == 1440);
            called = true;
        };
    auto create = reinterpret_cast<decltype(&MapperCreateDescriptor)>(primary[0]);
    create(mapper, {720, 1440, 1, 1, 0}, &callback);
    assert(called);
    std::free(mapper);
}
