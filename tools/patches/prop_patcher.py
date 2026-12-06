"""Adreno 540 / HTC U11+ (Kernel 4.4) build.prop patcher for HyperVM."""

from __future__ import annotations

import os
from pathlib import Path
from typing import Dict, List

# Mandatory graphics & container properties for Snapdragon 835 / Adreno 540 / Host Android 9
HYPERVM_PROPS: Dict[str, str] = {
    # Virtual HAL routing
    "ro.hardware": "virtual",
    "ro.hardware.gralloc": "virtual",
    "ro.hardware.hwcomposer": "virtual",
    "ro.hardware.egl": "swiftshader",
    "ro.hardware.vulkan": "none",

    # Adreno 540 / SurfaceFlinger crash prevention (disable SkiaVK / Vulkan 1.1+)
    "debug.renderengine.backend": "skiagl",
    "debug.hwui.renderer": "opengl",
    "ro.hwui.use_vulkan": "false",
    "debug.renderengine.vulkan": "false",
    "ro.vulkan.available": "false",
    "ro.cpuvulkan.version": "0",
    "ro.opengles.version": "196610",  # OpenGL ES 3.2
    "debug.sf.hw": "1",
    "debug.sf.latch_unsignaled": "1",
    "debug.sf.disable_backpressure": "1",
    "ro.surface_flinger.vsync_event_phase_offset_ns": "0",
    "ro.surface_flinger.vsync_sf_event_phase_offset_ns": "0",

    # Container stability & AVB/verity bypass
    "ro.boot.veritymode": "disabled",
    "ro.boot.verifiedbootstate": "green",
    "ro.crypto.state": "unsupported",
    "ro.adb.secure": "0",
    "persist.sys.usb.config": "adb",
    "ro.setupwizard.mode": "DISABLED",
    "ro.sf.lcd_density": "560",
    "ro.product.hypervm": "1",
    "sys.use_memfd": "true",
    "dalvik.vm.dex2oat64.enabled": "true",
    "ro.dalvik.vm.native.bridge": "0",
}


def _upsert_props(prop_path: Path, overrides: Dict[str, str]) -> bool:
    if not prop_path.exists() or prop_path.is_symlink():
        return False

    lines = prop_path.read_text(encoding="utf-8", errors="ignore").splitlines()
    seen = set()
    out: List[str] = []

    for line in lines:
        stripped = line.strip()
        if not stripped or stripped.startswith("#") or "=" not in line:
            out.append(line)
            continue
        key, _ = line.split("=", 1)
        key = key.strip()
        if key in overrides:
            if key not in seen:
                out.append(f"{key}={overrides[key]}")
                seen.add(key)
        else:
            out.append(line)

    missing = [k for k in overrides if k not in seen]
    if missing:
        out.append("")
        out.append("# --- HyperVM Adreno 540 & Container Overrides ---")
        for k in missing:
            out.append(f"{k}={overrides[k]}")

    prop_path.write_text("\n".join(out) + "\n", encoding="utf-8")
    os.chmod(prop_path, 0o644)
    return True


def patch_build_props(rootfs_dir: Path, profile: str) -> dict:
    """Patches system/vendor/product build.prop files for Adreno 540 & container boot."""
    targets = [
        rootfs_dir / "system" / "build.prop",
        rootfs_dir / "default.prop",
        rootfs_dir / "prop.default",
        rootfs_dir / "system" / "etc" / "prop.default",
        rootfs_dir / "system_ext" / "etc" / "build.prop",
        rootfs_dir / "product" / "etc" / "build.prop",
    ]

    props = dict(HYPERVM_PROPS)
    if profile == "los16":
        props["ro.hypervm.guest_api"] = "28"
    elif profile == "los18":
        props["ro.hypervm.guest_api"] = "30"
    else:
        props["ro.hypervm.guest_api"] = "32"

    updated = 0
    for target in targets:
        if _upsert_props(target, props):
            updated += 1

    # Ensure /system/build.prop exists even if layout placed it elsewhere
    sys_prop = rootfs_dir / "system" / "build.prop"
    if not sys_prop.exists():
        sys_prop.parent.mkdir(parents=True, exist_ok=True)
        sys_prop.write_text(
            "\n".join(f"{k}={v}" for k, v in props.items()) + "\n", encoding="utf-8"
        )
        os.chmod(sys_prop, 0o644)
        updated += 1

    return {"prop_files_patched": updated}
