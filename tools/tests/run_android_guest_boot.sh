#!/usr/bin/env bash
set -euo pipefail

image=${1:?Expected a guest .img, .img.gz or .img.xz}
report=${2:?Expected output directory}
: "${ANDROID_SERIAL:?Set ANDROID_SERIAL to a disposable ARM64 Android host}"
[[ "$ANDROID_SERIAL" =~ ^(emulator-[0-9]+|127\.0\.0\.1:[0-9]+|localhost:[0-9]+)$ ]]
test -s "$image"
case "$image" in
    *.img.xz) rom_name=ci-system.img.xz ;;
    *.img.gz) rom_name=ci-system.img.gz ;;
    *.img) rom_name=ci-system.img ;;
    *) printf '%s\n' "Unsupported test image extension" >&2; exit 2 ;;
esac
network_expectation=${HYPERVM_TEST_NETWORK:-report}
case "$network_expectation" in report|wifi|offline) ;; *) exit 2 ;; esac
boot_timeout=${HYPERVM_GUEST_BOOT_TIMEOUT:-180}
[[ "$boot_timeout" =~ ^[1-9][0-9]{1,2}$ ]] && (( boot_timeout >= 60 && boot_timeout <= 600 ))
share_internet=true
if [[ "$network_expectation" == offline ]]; then share_internet=false; fi

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
apks=${HYPERVM_TEST_APKS:-build-input}
mkdir -p "$report"
adb=(adb -s "$ANDROID_SERIAL")
test "$("${adb[@]}" shell getprop ro.product.cpu.abi | tr -d '\r')" = arm64-v8a
test "$("${adb[@]}" shell getprop sys.boot_completed | tr -d '\r')" = 1
"${adb[@]}" install -r "$apks/app-debug.apk"
"${adb[@]}" install -r "$apks/app-debug-androidTest.apk"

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
    "${adb[@]}" exec-out run-as com.hypervm rm -f "files/$rom_name" || true
}
trap collect EXIT
"${adb[@]}" shell run-as com.hypervm rm -rf files/guest-boot-report
"${adb[@]}" shell -T "run-as com.hypervm sh -c 'cat > files/$rom_name'" < "$image"
timeout "$((boot_timeout + 900))s" "${adb[@]}" shell am instrument -w \
    -e shareInternet "$share_internet" -e rom "$rom_name" -e bootTimeoutSeconds "$boot_timeout" \
    com.hypervm.test/com.hypervm.test.GuestBootInstrumentation | tee "$report/instrumentation.log"
grep -q '^HYPERVM_GUEST_BOOT_OK' "$report/instrumentation.log"
trap - EXIT
collect
python3 "$repo/tools/tests/check_guest_network.py" "$network_expectation" "$report/guest.log" |
    tee "$report/guest-network.txt"
