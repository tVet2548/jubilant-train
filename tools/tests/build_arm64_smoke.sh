#!/usr/bin/env bash
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
build=${1:?Usage: build_arm64_smoke.sh BUILD_DIRECTORY [CMAKE_ARGS...]}
shift
mkdir -p "$build"
build=$(cd "$build" && pwd)
native="$repo/app/src/main/cpp"
tests="$repo/tools/tests"
cmake -S "$native" -B "$build" -DHYPERVM_ARM64_LOADER_SMOKE=ON "$@"
cmake --build "$build" --parallel 2

fixture="$build/guest"
mkdir -p "$fixture/system/bin" "$fixture/system/etc" "$fixture/data/hypervm"
printf '%s\n' 'ARM64 loader fixture' > "$fixture/system/etc/hypervm-smoke"
"${CXX:-c++}" -static -std=c++17 -I "$native" "$tests/arm64_guest_smoke.cpp" \
    -o "$fixture/system/bin/hypervm-smoke"
"${CXX:-c++}" -static -std=c++17 -pthread -I "$native" -I "$tests/include" \
    -DEGL_NO_X11 "$native/graphics_bridge.cpp" "$native/egl_virtual.cpp" \
    "$tests/arm64_runner_smoke.cpp" "$tests/arm64_egl_window_smoke.cpp" -ldl -lm -lz -o "$build/hypervm-smoke"
