#!/usr/bin/env bash
set -euo pipefail
: "${ANDROID_HOME:?Set ANDROID_HOME to the Android SDK}"
: "${ANDROID_AVD_HOME:?Set ANDROID_AVD_HOME to a disposable test AVD directory}"
avd=${1:?Expected an ARM64 AVD name}
port=${2:-5580}
[[ "$avd" =~ ^[A-Za-z0-9_]+$ ]]
[[ "$port" =~ ^[0-9]{4}$ ]] && (( port % 2 == 0 && port >= 5554 && port <= 5682 ))
test "$(uname -m)" = x86_64
config="$ANDROID_AVD_HOME/$avd.avd/config.ini"
grep -qx 'abi.type=arm64-v8a' "$config"

emulator="$ANDROID_HOME/emulator"
export ANDROID_I_WANT_MY_TCG=yes
export LD_LIBRARY_PATH="$emulator/lib64:$emulator/lib64/gles_swiftshader${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# The launcher rejects cross-architecture AVDs. Its ARM64 QEMU backend
# supports software execution; virt also provides the PCI bus for its HDA device.
exec "$emulator/qemu/linux-x86_64/qemu-system-aarch64-headless" \
    -avd "$avd" -port "$port" -no-window -no-audio -no-snapshot \
    -accel off -gpu swiftshader_indirect -cores 4 -memory 3072 \
    -partition-size 9216 -no-boot-anim -show-kernel -qemu -machine virt
