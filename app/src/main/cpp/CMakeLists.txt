cmake_minimum_required(VERSION 3.22.1)
project(hypervm_native LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(
    -Wall
    -Wextra
    -Wno-unused-parameter
    -O2
    -fvisibility=hidden
)

# Main Host JNI + Container VM Engine library
add_library(hypervm_engine SHARED
    vm_engine.cpp
    graphics_bridge.cpp
    input_bridge.cpp
    jni_bridge.cpp
)

find_library(log-lib log)
find_library(android-lib android)
find_library(egl-lib EGL)
find_library(glesv2-lib GLESv2)

target_include_directories(hypervm_engine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(hypervm_engine
    ${log-lib}
    ${android-lib}
    ${egl-lib}
    ${glesv2-lib}
)

# Guest Virtual HWComposer HAL (deployed into <rootfs>/vendor/lib64/hw/hwcomposer.virtual.so)
add_library(hwcomposer.virtual SHARED
    hwcomposer.virtual.cpp
)
set_target_properties(hwcomposer.virtual PROPERTIES
    PREFIX ""
    OUTPUT_NAME "hwcomposer.virtual"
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
target_include_directories(gralloc.virtual PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gralloc.virtual ${log-lib})
