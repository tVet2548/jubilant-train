#!/usr/bin/env bash
set -euo pipefail

profile=${1:?Expected los16, los18 or los19_gapps}
report=${2:?Expected output directory}
case "$profile" in los16|los18|los19_gapps) ;; *) exit 2 ;; esac
: "${ANDROID_SERIAL:?Set ANDROID_SERIAL to the disposable KVM-backed ARM64 Android device}"
: "${HYPERVM_TEST_GSI_DIR:?Set HYPERVM_TEST_GSI_DIR to the directory containing los16.img.xz, los18.img.xz and los19_gapps.img.xz}"
image="$HYPERVM_TEST_GSI_DIR/$profile.img.xz"
test -s "$image"
test "$(uname -m)" = aarch64
[[ "$ANDROID_SERIAL" =~ ^(127\.0\.0\.1|localhost):[0-9]+$ ]]
mkdir -p "$report"

# Check actual access without creating, replacing, or changing permissions on the device.
python3 - <<'PY'
import fcntl
import os
with open("/dev/kvm", "rb+") as kvm:
    assert fcntl.ioctl(kvm.fileno(), 0xAE00) == 12, "KVM_GET_API_VERSION failed"
PY

adb=(adb -s "$ANDROID_SERIAL")
test "$("${adb[@]}" shell getprop ro.product.cpu.abi | tr -d '\r')" = arm64-v8a
test "$("${adb[@]}" shell getprop sys.boot_completed | tr -d '\r')" = 1
"${adb[@]}" shell getprop ro.product.device | grep -q '^vsoc_arm64'
exec bash "$(dirname "${BASH_SOURCE[0]}")/run_android_guest_boot.sh" "$image" "$report"
