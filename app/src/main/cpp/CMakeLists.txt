cmake_minimum_required(VERSION 3.22.1)
project(hypervm_native LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(HYPERVM_ARM64_LOADER_SMOKE "Build the bundled PRoot and loader for ARM64 Linux" OFF)
if(HYPERVM_ARM64_LOADER_SMOKE AND
   (ANDROID OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR
    NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$"))
    message(FATAL_ERROR "The loader smoke build requires ARM64 Linux")
endif()

if(NOT HYPERVM_ARM64_LOADER_SMOKE)
# Main Host JNI + Container VM Engine library
add_library(hypervm_engine SHARED
    vm_engine.cpp
    graphics_bridge.cpp
    input_bridge.cpp
    jni_bridge.cpp
    seccomp_policy.c
)

find_library(log-lib log)
find_library(android-lib android)

target_compile_options(hypervm_engine PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -O2
    -fvisibility=hidden
)
target_include_directories(hypervm_engine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(hypervm_engine
    ${log-lib}
    ${android-lib}
    z
)

# Guest Virtual HWComposer HAL (deployed into <rootfs>/vendor/lib64/hw/hwcomposer.virtual.so)
add_library(hwcomposer.virtual SHARED
    hwcomposer.virtual.cpp
)
target_compile_options(hwcomposer.virtual PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -O2
    -fvisibility=hidden
)
target_include_directories(hwcomposer.virtual PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(hwcomposer.virtual ${log-lib})

# Guest Virtual Gralloc HAL (deployed into <rootfs>/vendor/lib64/hw/gralloc.virtual.so)
add_library(gralloc.virtual SHARED
    gralloc.virtual.cpp
)
target_compile_options(gralloc.virtual PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -O2
    -fvisibility=hidden
)
target_include_directories(gralloc.virtual PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gralloc.virtual ${log-lib})

# Guest Virtual EGL 1.4 / GLES 1.1+2.0+3.0 software fallback driver
# (deployed into <rootfs>/vendor/lib64/egl and <rootfs>/system/lib64/egl when needed)
add_library(GLES_hypervm SHARED
    egl_virtual.cpp
)
set_target_properties(GLES_hypervm PROPERTIES
    OUTPUT_NAME "GLES_hypervm"
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)
target_compile_options(GLES_hypervm PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -O2
    -fno-exceptions
    -fno-rtti
    -fvisibility=hidden
)
target_include_directories(GLES_hypervm PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(GLES_hypervm PRIVATE dl m)

# Guest LD_PRELOAD Shim (properties + userspace binder client + log forwarder)
# Pure C with zero libc++/liblog runtime dependencies so it loads cleanly into any guest ROM.
add_library(hypervm_shims SHARED
    hypervm_shims.c
    seccomp_policy.c
)
set_target_properties(hypervm_shims PROPERTIES
    OUTPUT_NAME "hypervm_shims"
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)
target_compile_options(hypervm_shims PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -O2
    -fvisibility=hidden
)
target_include_directories(hypervm_shims PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(hypervm_shims PRIVATE dl)

add_executable(hypervm_binderd
    hypervm_binderd.c
    seccomp_policy.c
)
set_target_properties(hypervm_binderd PROPERTIES
    OUTPUT_NAME "libhypervm_binderd.so"
    SUFFIX ""
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)
target_include_directories(hypervm_binderd PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(hypervm_binderd PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -O2
    -fPIE
)
target_link_options(hypervm_binderd PRIVATE
    -fPIE
    -pie
    -Wl,-z,noexecstack
)

# Guest Binderized Treble HIDL HALs (configstore@1.1, graphics.allocator@2.0, graphics.composer@2.1)
add_executable(hypervm_treble_hal
    hypervm_treble_hal.cpp
)
set_target_properties(hypervm_treble_hal PROPERTIES
    OUTPUT_NAME "libhypervm_treble_hal.so"
    SUFFIX ""
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)
target_include_directories(hypervm_treble_hal PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(hypervm_treble_hal PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -O2
    -fPIE
)
target_link_options(hypervm_treble_hal PRIVATE
    -fPIE
    -pie
    -Wl,-z,noexecstack
)
target_link_libraries(hypervm_treble_hal PRIVATE dl)

# Guest Passthrough Gralloc 2.0 Mapper HAL (vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl.so)
add_library(hypervm_mapper SHARED
    mapper_virtual.cpp
)
set_target_properties(hypervm_mapper PROPERTIES
    OUTPUT_NAME "hypervm_mapper"
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)
target_include_directories(hypervm_mapper PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(hypervm_mapper PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -O2
    -fvisibility=hidden
)
target_link_libraries(hypervm_mapper PRIVATE dl)

endif()

set(PROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/proot")
set(TALLOC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/talloc")

# 1. Freestanding PRoot Loader (libproot-loader.so)
add_executable(proot_loader
    "${PROOT_DIR}/loader/loader.c"
    "${PROOT_DIR}/loader/assembly.S"
)
set_target_properties(proot_loader PROPERTIES
    OUTPUT_NAME "libproot-loader.so"
    SUFFIX ""
)
target_include_directories(proot_loader PRIVATE "${PROOT_DIR}")
target_compile_options(proot_loader PRIVATE
    -fPIC
    -ffreestanding
    -O2
    -D_GNU_SOURCE
    -Wno-inline-asm
)
target_link_options(proot_loader PRIVATE
    -static
    -nostdlib
    -Wl,--build-id=none,-z,noexecstack,--undefined=pokedata_workaround
)
if(ANDROID)
    # LLD fills the gap between its default segment and -Ttext with file data.
    # Set the base of the whole image instead, so the APK extracts a compact loader.
    target_link_options(proot_loader PRIVATE -Wl,--image-base=0x20000000)
else()
    target_link_options(proot_loader PRIVATE -Wl,-Ttext=0x20000000)
endif()

# 2. Generate loader-info.c from proot_loader symbol offsets
set(GENERATED_LOADER_INFO "${CMAKE_CURRENT_BINARY_DIR}/loader-info.c")
add_custom_command(
    OUTPUT "${GENERATED_LOADER_INFO}"
    COMMAND "${CMAKE_COMMAND}"
        "-DLOADER=$<TARGET_FILE:proot_loader>"
        "-DNM=${CMAKE_NM}"
        "-DOUT=${GENERATED_LOADER_INFO}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/gen_loader_info.cmake"
    DEPENDS proot_loader "${CMAKE_CURRENT_SOURCE_DIR}/gen_loader_info.cmake"
    COMMENT "Generating proot loader-info.c"
)

# 3. Samba talloc static library
add_library(hypervm_talloc STATIC
    "${TALLOC_DIR}/talloc.c"
)
target_include_directories(hypervm_talloc PUBLIC "${TALLOC_DIR}")
target_compile_options(hypervm_talloc PRIVATE
    -O2
    -fPIE
    -D_FILE_OFFSET_BITS=64
    -D_GNU_SOURCE
    -DTALLOC_BUILD_VERSION_MAJOR=2
    -DTALLOC_BUILD_VERSION_MINOR=4
    -DTALLOC_BUILD_VERSION_RELEASE=2
    -DHAVE_SYS_AUXV_H
    -DHAVE_CONSTRUCTOR_ATTRIBUTE
    -DHAVE_VA_COPY
    -Wno-deprecated-declarations
)

# 4. PRoot executable packaged as libproot.so
file(GLOB_RECURSE PROOT_C_SOURCES CONFIGURE_DEPENDS "${PROOT_DIR}/*.c")
list(FILTER PROOT_C_SOURCES EXCLUDE REGEX ".*/loader/.*")
list(FILTER PROOT_C_SOURCES EXCLUDE REGEX ".*/\\.check_.*")

add_executable(proot_bin
    ${PROOT_C_SOURCES}
    "${CMAKE_CURRENT_SOURCE_DIR}/seccomp_policy.c"
    "${GENERATED_LOADER_INFO}"
)
set_target_properties(proot_bin PROPERTIES
    OUTPUT_NAME "libproot.so"
    SUFFIX ""
)
target_include_directories(proot_bin PRIVATE "${PROOT_DIR}" "${TALLOC_DIR}")
target_compile_options(proot_bin PRIVATE
    -O2
    -fPIE
    -D_FILE_OFFSET_BITS=64
    -D_GNU_SOURCE
    "-DPROOT_UNBUNDLE_LOADER=\"/system/bin\""
    -Wno-unused-parameter
    -Wno-sign-compare
    -Wno-deprecated-declarations
    -Wno-gnu-variable-sized-type-not-at-end
)
target_link_options(proot_bin PRIVATE
    -fPIE
    -pie
    -Wl,-z,noexecstack
)
target_link_libraries(proot_bin PRIVATE hypervm_talloc)
if(HYPERVM_ARM64_LOADER_SMOKE)
    target_link_options(proot_bin PRIVATE -static-pie)
else()
    add_dependencies(proot_bin hypervm_binderd)
endif()
