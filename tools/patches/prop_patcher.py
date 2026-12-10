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
    "ro.hardware.egl": "android",
    "ro.hardware.vulkan": "none",

    # Software GLES / Adreno 540 SurfaceFlinger crash prevention (avoid missing swiftshader/Vulkan)
    "ro.libagl": "1",
    "debug.egl.hw": "0",
    "debug.renderengine.backend": "gles",
    "debug.hwui.renderer": "skiagl",
    "ro.hwui.use_vulkan": "false",
    "debug.renderengine.vulkan": "false",
    "ro.vulkan.available": "false",
    "ro.cpuvulkan.version": "0",
    "ro.opengles.version": "131072",  # OpenGL ES 2.0 compatible with libGLES_android.so
    "debug.sf.hw": "0",
    "debug.sf.no_hw_vsync": "1",
    "debug.sf.latch_unsignaled": "1",
    "debug.sf.disable_backpressure": "1",
    "ro.surface_flinger.vsync_event_phase_offset_ns": "0",
    "ro.surface_flinger.vsync_sf_event_phase_offset_ns": "0",

    # ABI & Zygote baseline properties
    "ro.product.cpu.abi": "arm64-v8a",
    "ro.product.cpu.abilist": "arm64-v8a,armeabi-v7a,armeabi",
    "ro.product.cpu.abilist64": "arm64-v8a",
    "ro.product.cpu.abilist32": "armeabi-v7a,armeabi",
    "ro.zygote": "zygote64",
    "ro.dalvik.vm.isa.arm64": "arm64",
    "ro.dalvik.vm.isa.arm": "arm",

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
    "dalvik.vm.extra-opts": "-Xnorelocate",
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


def detect_egl_tag(rootfs_dir: Path | str) -> str:
    """Chooses the best available guest EGL tag: hypervm -> swiftshader -> adreno -> android."""
    rootfs_dir = Path(rootfs_dir)
    if (
        (rootfs_dir / "vendor" / "lib64" / "egl" / "libGLES_hypervm.so").exists()
        or (rootfs_dir / "system" / "lib64" / "egl" / "libGLES_hypervm.so").exists()
        or (rootfs_dir / "vendor" / "lib64" / "egl" / "libEGL_hypervm.so").exists()
        or (rootfs_dir / "system" / "lib64" / "egl" / "libEGL_hypervm.so").exists()
    ):
        return "hypervm"
    if (
        (rootfs_dir / "system" / "lib64" / "egl" / "libEGL_swiftshader.so").exists()
        or (rootfs_dir / "vendor" / "lib64" / "egl" / "libEGL_swiftshader.so").exists()
        or (rootfs_dir / "system" / "lib64" / "egl" / "libGLES_swiftshader.so").exists()
        or (rootfs_dir / "vendor" / "lib64" / "egl" / "libGLES_swiftshader.so").exists()
    ):
        return "swiftshader"
    if not (rootfs_dir / "system" / "lib64" / "egl" / "libGLES_android.so").exists():
        return "hypervm"
    return "android"


def patch_build_props(rootfs_dir: Path | str, profile: str) -> dict:
    """Patches system/vendor/product build.prop files for Adreno 540 & container boot."""
    rootfs_dir = Path(rootfs_dir)
    targets = [
        rootfs_dir / "system" / "build.prop",
        rootfs_dir / "vendor" / "build.prop",
        rootfs_dir / "vendor" / "default.prop",
        rootfs_dir / "default.prop",
        rootfs_dir / "prop.default",
        rootfs_dir / "system" / "etc" / "prop.default",
        rootfs_dir / "system_ext" / "etc" / "build.prop",
        rootfs_dir / "product" / "build.prop",
        rootfs_dir / "product" / "etc" / "build.prop",
    ]

    egl_tag = detect_egl_tag(rootfs_dir)
    props = dict(HYPERVM_PROPS)
    props["ro.hardware.egl"] = egl_tag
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
    if not sys_prop.exists() and not sys_prop.is_symlink():
        sys_prop.parent.mkdir(parents=True, exist_ok=True)
        sys_prop.write_text(
            "\n".join(f"{k}={v}" for k, v in props.items()) + "\n", encoding="utf-8"
        )
        os.chmod(sys_prop, 0o644)
        updated += 1

    egl_patched = _patch_egl_config(rootfs_dir, egl_tag)
    return {"prop_files_patched": updated, "egl_cfg_patched": egl_patched, "egl_tag": egl_tag}


def _patch_egl_config(rootfs_dir: Path | str, egl_tag: str) -> int:
    """Writes matching '0 0 <egl_tag>' egl.cfg when vendor Adreno driver is absent."""
    rootfs_dir = Path(rootfs_dir)
    if egl_tag == "adreno":
        return 0

    patched = 0
    for rel in (
        Path("system/lib64/egl/egl.cfg"),
        Path("system/lib/egl/egl.cfg"),
        Path("vendor/lib64/egl/egl.cfg"),
        Path("vendor/lib/egl/egl.cfg"),
    ):
        cfg = rootfs_dir / rel
        if cfg.is_symlink() or cfg.parent.is_symlink():
            continue
        if cfg.parent.exists() or rel.parts[0] == "system":
            cfg.parent.mkdir(parents=True, exist_ok=True)
            if cfg.parent.is_symlink() or cfg.is_symlink():
                continue
            cfg.write_text(f"0 0 {egl_tag}\n", encoding="utf-8")
            os.chmod(cfg, 0o644)
            patched += 1
    return patched
