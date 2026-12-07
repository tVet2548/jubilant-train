"""Container init.rc and service patcher based on Waydroid / TwoYi / Anbox container semantics."""

from __future__ import annotations

import os
import re
from pathlib import Path
from typing import List, Set

# Services that interact directly with physical hardware/block devices or break container boot.
# Core runtime services (zygote, servicemanager, hwservicemanager, vndservicemanager,
# surfaceflinger, netd) are STRICTLY preserved.
CONFLICTING_SERVICES: Set[str] = {
    "ueventd",
    "vold",
    "healthd",
    "android.hardware.health@2.0-service",
    "vendor.health-hal-2-0",
    "ril-daemon",
    "vendor.ril-daemon",
    "rild",
    "lmkd",
    "apexd",
    "apexd-bootstrap",
    "apexd-snapshotde",
    "phh-securize",
    "phh_on_boot",
    "bootstat",
    "flash_recovery",
    "installd_fsck",
    "fsck_all",
    "boringssl_self_test32",
    "boringssl_self_test64",
    "boringssl_self_test_apex32",
    "boringssl_self_test_apex64",
    "hwclock",
    "watchdogd",
    "tombstoned",
}

CORE_PRESERVED_SERVICES: Set[str] = {
    "zygote",
    "zygote_secondary",
    "servicemanager",
    "hwservicemanager",
    "vndservicemanager",
    "surfaceflinger",
    "netd",
}

# Dangerous mount/verity/hardware commands inside init*.rc that hang or abort container init
UNSAFE_RC_COMMANDS = (
    "mount_all",
    "swapon_all",
    "verity_load_state",
    "verity_update_state",
    "setenforce",
    "insmod",
    "modprobe",
    "load_system_props",
    "start ueventd",
    "start vold",
    "start healthd",
    "start ril-daemon",
    "start lmkd",
    "start apexd",
    "exec /system/bin/phh-securize.sh",
    "exec - root root -- /system/bin/phh-securize.sh",
    "wait_for_coldboot_done",
)

INIT_CONTAINER_RC_CONTENT = """# HyperVM Container Init Overrides (Derived from Waydroid / TwoYi container architecture)
# Preserves core Android runtime: zygote, servicemanager, hwservicemanager, vndservicemanager, surfaceflinger, netd

on early-init
    # Ensure binder and virtual graphics/input nodes are accessible inside container namespace
    chmod 0666 /dev/binder
    chmod 0666 /dev/hwbinder
    chmod 0666 /dev/vndbinder
    chmod 0666 /dev/ashmem
    chmod 0666 /dev/null
    chmod 0666 /dev/zero
    chmod 0666 /dev/urandom
    mkdir /dev/graphics 0755 root root
    mkdir /dev/input 0755 root root
    chmod 0666 /dev/input/event0
    mkdir /dev/socket 0775 root system
    mkdir /dev/hypervm 0777 root root

on init
    # Virtual hardware & container properties
    setprop ro.hardware virtual
    setprop ro.hardware.gralloc virtual
    setprop ro.hardware.hwcomposer virtual
    setprop ro.hardware.egl android
    setprop ro.boot.veritymode disabled
    setprop sys.use_memfd true
    setprop persist.hypervm.container 1

    # Disable physical hardware daemons that fail without kernel loop/uevent/dm-verity
    stop ueventd
    stop vold
    stop healthd
    stop ril-daemon
    stop vendor.ril-daemon
    stop lmkd
    stop apexd
    stop watchdogd

    # Setup standard Android storage and runtime directories without vold
    mkdir /mnt/runtime 0700 root root
    mkdir /mnt/runtime/default 0755 root root
    mkdir /mnt/runtime/default/emulated 0755 root root
    mkdir /mnt/runtime/default/emulated/0 0775 media_rw media_rw
    mkdir /storage 0755 root root
    mkdir /storage/emulated 0755 root root
    mkdir /storage/emulated/0 0775 media_rw media_rw
    symlink /storage/emulated/0 /sdcard

on post-fs
    mkdir /data/local 0751 root root
    mkdir /data/local/tmp 0771 shell shell
    mkdir /data/system 0775 system system
    mkdir /data/misc 01771 system misc
    mkdir /data/property 0700 root root
    mkdir /data/app 0771 system system
    mkdir /data/data 0771 system system
    mkdir /data/user 0711 system system
    mkdir /data/user/0 0700 system system
    mkdir /data/user_de 0711 system system
    mkdir /data/user_de/0 0700 system system
    mkdir /data/dalvik-cache 0771 root root
    mkdir /data/dalvik-cache/arm64 0771 root root
    mkdir /data/dalvik-cache/arm 0771 root root
    mkdir /data/apex 0755 root root
    mkdir /cache 0770 system cache

on post-fs-data
    # Signal container ready for zygote / surfaceflinger startup without waiting on vold
    setprop vold.decrypt trigger_restart_framework
    setprop sys.boot_completed 0
    setprop ro.crypto.state unsupported

on boot
    # Keep essential core services explicitly enabled
    start servicemanager
    start hwservicemanager
    start vndservicemanager
    start surfaceflinger
    start netd
    start zygote

# Override conflicting services as disabled so init never restarts or waits for them
service ueventd /system/bin/ueventd
    disabled

service vold /system/bin/vold
    disabled

service healthd /system/bin/healthd
    disabled

service ril-daemon /system/bin/rild
    disabled

service lmkd /system/bin/lmkd
    disabled

service apexd /system/bin/apexd
    disabled

service phh-securize /system/bin/phh-securize.sh
    disabled

# Optional HyperVM Magisk su daemon controlled by host switch (persist.hypervm.root)
service hypervm_sud /system/xbin/hypervm_su_daemon
    class main
    user root
    group root
    seclabel u:r:su:s0
    disabled

on property:persist.hypervm.root=1
    start hypervm_sud

on property:persist.hypervm.root=0
    stop hypervm_sud
"""


def _disable_service_blocks(rc_text: str) -> str:
    """Safely disables conflicting hardware services while leaving core services untouched."""
    lines = rc_text.splitlines()
    out: List[str] = []
    in_conflicting_service = False

    service_header_re = re.compile(r"^\s*service\s+([^\s]+)\s+")

    for line in lines:
        stripped = line.strip()
        m = service_header_re.match(line)
        if m:
            svc_name = m.group(1)
            if svc_name in CORE_PRESERVED_SERVICES:
                in_conflicting_service = False
                out.append(line)
                continue
            in_conflicting_service = (
                svc_name in CONFLICTING_SERVICES
                or "ril-daemon" in svc_name
                or "health@" in svc_name
                or "phh-securize" in svc_name
                or "apexd" in svc_name
            )
            out.append(line)
            if in_conflicting_service:
                out.append("    disabled  # Disabled by HyperVM container patcher")
            continue

        # End of service block on blank line or next top-level keyword
        if in_conflicting_service:
            if stripped == "" or re.match(r"^(on|service|import)\s+", stripped):
                in_conflicting_service = False
            elif stripped == "disabled":
                continue

        # Comment out unsafe hardware/verity triggers
        lowered = stripped.lower()
        if any(lowered.startswith(cmd) for cmd in UNSAFE_RC_COMMANDS):
            out.append(f"# [HyperVM disabled] {line}")
            continue

        # Strip phh-securize calls embedded anywhere
        if "phh-securize" in lowered and not stripped.startswith("#"):
            out.append(f"# [HyperVM disabled] {line}")
            continue

        out.append(line)

    return "\n".join(out) + "\n"


def _patch_fstab_files(rootfs_dir: Path) -> int:
    patched = 0
    for fstab in list(rootfs_dir.rglob("fstab.*")):
        if fstab.is_symlink() or not fstab.is_file():
            continue
        text = fstab.read_text(encoding="utf-8", errors="ignore")
        new_lines: List[str] = []
        for line in text.splitlines():
            s = line.strip()
            if not s or s.startswith("#"):
                new_lines.append(line)
                continue
            # Remove avb, verify, fileencryption flags that fail in container chroot
            cleaned = re.sub(r",?(verify|avb(=[^,\s]+)?|avb_keys=[^,\s]+|wait|check|quota|formattable|latemount)", "", line)
            cleaned = cleaned.replace(",,", ",").replace(", ", " ").rstrip(",")
            new_lines.append(f"# [HyperVM container fstab] {cleaned}")
        fstab.write_text("\n".join(new_lines) + "\n", encoding="utf-8")
        patched += 1
    return patched


def _disable_phh_securize(rootfs_dir: Path) -> None:
    """Replaces phh-securize script with a no-op stub so GSI never attempts dm-verity/securize lock."""
    candidates = [
        rootfs_dir / "system" / "bin" / "phh-securize.sh",
        rootfs_dir / "system" / "bin" / "phh-securize",
        rootfs_dir / "system" / "xbin" / "phh-securize.sh",
    ]
    for path in candidates:
        if path.exists() and not path.is_symlink():
            path.write_text("#!/system/bin/sh\n# Neutralized by HyperVM container patcher\nexit 0\n", encoding="utf-8")
            os.chmod(path, 0o755)


def patch_init_and_services(rootfs_dir: Path) -> dict:
    """Applies container init overrides across rootfs and preserves core Android daemons."""
    rc_patched = 0

    # Write /init.container.rc and /system/etc/init/init_container.rc
    root_container_rc = rootfs_dir / "init.container.rc"
    root_container_rc.write_text(INIT_CONTAINER_RC_CONTENT, encoding="utf-8")
    os.chmod(root_container_rc, 0o644)

    sys_init_dir = rootfs_dir / "system" / "etc" / "init"
    sys_init_dir.mkdir(parents=True, exist_ok=True)
    sys_container_rc = sys_init_dir / "init_container.rc"
    sys_container_rc.write_text(INIT_CONTAINER_RC_CONTENT, encoding="utf-8")
    os.chmod(sys_container_rc, 0o644)

    # Ensure /init.rc imports /init.container.rc
    main_init_rc = rootfs_dir / "init.rc"
    if not main_init_rc.exists() and (rootfs_dir / "system" / "etc" / "init" / "hw" / "init.rc").exists():
        main_init_rc = rootfs_dir / "system" / "etc" / "init" / "hw" / "init.rc"

    if main_init_rc.exists() and not main_init_rc.is_symlink():
        content = main_init_rc.read_text(encoding="utf-8", errors="ignore")
        patched = _disable_service_blocks(content)
        if "import /init.container.rc" not in patched:
            patched = "import /init.container.rc\n" + patched
        main_init_rc.write_text(patched, encoding="utf-8")
        os.chmod(main_init_rc, 0o644)
        rc_patched += 1

    # Patch all other .rc files in /, /system/etc/init, /vendor/etc/init, /system_ext/etc/init
    rc_search_dirs = [
        rootfs_dir,
        rootfs_dir / "system" / "etc" / "init",
        rootfs_dir / "system" / "etc" / "init" / "hw",
        rootfs_dir / "vendor" / "etc" / "init",
        rootfs_dir / "system_ext" / "etc" / "init",
        rootfs_dir / "product" / "etc" / "init",
    ]
    seen: Set[Path] = set()
    for d in rc_search_dirs:
        if not d.exists():
            continue
        for rc_file in d.glob("*.rc"):
            if rc_file in seen or rc_file.is_symlink() or not rc_file.is_file():
                continue
            if rc_file.name in ("init.container.rc", "init_container.rc", "init.rc"):
                continue
            seen.add(rc_file)
            orig = rc_file.read_text(encoding="utf-8", errors="ignore")
            new_text = _disable_service_blocks(orig)
            if new_text != orig:
                rc_file.write_text(new_text, encoding="utf-8")
                os.chmod(rc_file, 0o644)
                rc_patched += 1

    _disable_phh_securize(rootfs_dir)
    fstab_patched = _patch_fstab_files(rootfs_dir)

    return {
        "rc_files_patched": rc_patched,
        "fstab_files_patched": fstab_patched,
        "container_rc": str(sys_container_rc),
    }
