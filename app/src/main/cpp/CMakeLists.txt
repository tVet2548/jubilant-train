cmake_minimum_required(VERSION 3.22.1)
project(hypervm_native LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Main Host JNI + Container VM Engine library
add_library(hypervm_engine SHARED
    vm_engine.cpp
    graphics_bridge.cpp
    input_bridge.cpp
    jni_bridge.cpp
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
)

# Guest Virtual HWComposer HAL (deployed into <rootfs>/vendor/lib64/hw/hwcomposer.virtual.so)
add_library(hwcomposer.virtual SHARED
    hwcomposer.virtual.cpp
)
set_target_properties(hwcomposer.virtual PROPERTIES
    PREFIX ""
    OUTPUT_NAME "hwcomposer.virtual"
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
set_target_properties(gralloc.virtual PROPERTIES
    PREFIX ""
    OUTPUT_NAME "gralloc.virtual"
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

# Guest LD_PRELOAD Shim (properties + userspace binder client + log forwarder)
# Pure C with zero libc++/liblog runtime dependencies so it loads cleanly into any guest ROM.
add_library(hypervm_shims SHARED
    hypervm_shims.c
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

# --- Bundled PRoot + Talloc + Userspace Binder Daemon for Non-Root Container ---
set(HYPERVM_PROOT_JNILIBS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../build/generated/proot_jniLibs/${ANDROID_ABI}")
set(PROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/proot")
set(TALLOC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/talloc")

add_executable(hypervm_binderd
    hypervm_binderd.c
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
    -Wl,--build-id=none,-Ttext=0x20000000,-z,noexecstack,--undefined=pokedata_workaround
)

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

# Copy libproot-loader.so, libproot.so, and libhypervm_binderd.so into Gradle's generated jniLibs directory
add_custom_command(TARGET proot_bin POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${HYPERVM_PROOT_JNILIBS_DIR}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:proot_loader>" "${HYPERVM_PROOT_JNILIBS_DIR}/libproot-loader.so"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:proot_bin>" "${HYPERVM_PROOT_JNILIBS_DIR}/libproot.so"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:hypervm_binderd>" "${HYPERVM_PROOT_JNILIBS_DIR}/libhypervm_binderd.so"
    DEPENDS hypervm_binderd
    COMMENT "Exporting libproot.so, libproot-loader.so, and libhypervm_binderd.so to ${HYPERVM_PROOT_JNILIBS_DIR}"
)
