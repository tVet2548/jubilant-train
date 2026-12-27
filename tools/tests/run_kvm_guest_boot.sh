#!/usr/bin/env bash
set -euo pipefail

profile=${1:?Expected los16, los18 or los19_gapps}
report=${2:?Expected output directory}
case "$profile" in los16|los18|los19_gapps) ;; *) exit 2 ;; esac
network_expectation=${HYPERVM_TEST_NETWORK:-report}
case "$network_expectation" in report|wifi|offline) ;; *) exit 2 ;; esac
share_internet=true
if [[ "$network_expectation" == offline ]]; then share_internet=false; fi
: "${ANDROID_SERIAL:?Set ANDROID_SERIAL to the disposable KVM-backed ARM64 Android device}"
: "${HYPERVM_TEST_GSI_DIR:?Set HYPERVM_TEST_GSI_DIR to the directory containing los16.img.xz, los18.img.xz and los19_gapps.img.xz}"
image="$HYPERVM_TEST_GSI_DIR/$profile.img.xz"
test -s "$image"
test "$(uname -m)" = aarch64
[[ "$ANDROID_SERIAL" =~ ^(127\.0\.0\.1|0\.0\.0\.0|localhost):[0-9]+$ ]]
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
"${adb[@]}" install -r build-input/app-debug.apk
"${adb[@]}" install -r build-input/app-debug-androidTest.apk

collect() {
    # App data is private; collect diagnostics using the app UID without adb root.
    "${adb[@]}" exec-out run-as com.hypervm tar -C files -cf - guest-boot-report > "$report/guest-boot-report.tar" || true
    python3 - "$report" <<'PYREPORT' || true
import re
import shutil
import sys
import tarfile
from pathlib import Path
root = Path(sys.argv[1])
with tarfile.open(root / "guest-boot-report.tar") as archive:
    for entry in archive:
        parent, _, name = entry.name.rpartition("/")
        if parent != "guest-boot-report" or not entry.isfile() or entry.size > 16 * 1024 * 1024:
            continue
        if not re.fullmatch(r"guest\.log|(?:frame-[0-9]+|boot-animation|after-boot|last-before-exit|last-frame)\.png", name):
            continue
        if root.joinpath(name).exists():
            continue
        with archive.extractfile(entry) as src, root.joinpath(name).open("xb") as dst:
            shutil.copyfileobj(src, dst)
PYREPORT
    rm -f "$report/guest-boot-report.tar"
    "${adb[@]}" exec-out run-as com.hypervm rm -f files/ci-system.img.xz || true
}
trap collect EXIT
"${adb[@]}" shell run-as com.hypervm rm -rf files/guest-boot-report
"${adb[@]}" shell -T 'run-as com.hypervm sh -c "cat > files/ci-system.img.xz"' < "$image"
timeout 8m "${adb[@]}" shell am instrument -w -e shareInternet "$share_internet" \
    com.hypervm.test/com.hypervm.test.GuestBootInstrumentation | tee "$report/instrumentation.log"
grep -q '^HYPERVM_GUEST_BOOT_OK' "$report/instrumentation.log"
trap - EXIT
collect
python3 tools/tests/check_guest_network.py "$network_expectation" "$report/guest.log" |
    tee "$report/guest-network.txt"
