"""APEX unpacker (for Android 11/12L without loop devices) and linkerconfig unlocker."""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import tempfile
import zipfile
from pathlib import Path
from typing import List, Tuple


def _run(cmd: List[str]) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)


def _extract_ext4_image(img_path: Path, out_dir: Path) -> bool:
    """Extracts an ext4 image (apex_payload.img) without requiring loop mount privileges."""
    out_dir.mkdir(parents=True, exist_ok=True)

    # Prefer debugfs -R "rdump / <out_dir>" (does not require root or loop devices)
    if shutil.which("debugfs"):
        proc = _run(["debugfs", "-R", f"rdump / {out_dir}", str(img_path)])
        if proc.returncode == 0 and any(out_dir.iterdir()):
            return True

    # Fallback to 7z (handles ext4 images cleanly on Linux)
    if shutil.which("7z"):
        proc = _run(["7z", "x", "-y", "-snl", f"-o{out_dir}", str(img_path)])
        if proc.returncode == 0 and any(out_dir.iterdir()):
            return True

    return False


def _read_apex_name_version(unpacked_dir: Path, fallback_stem: str) -> Tuple[str, str]:
    """Reads package name and version from apex_manifest.json or apex_manifest.pb."""
    json_manifest = unpacked_dir / "apex_manifest.json"
    if json_manifest.exists():
        try:
            data = json.loads(json_manifest.read_text(encoding="utf-8", errors="ignore"))
            name = data.get("name") or fallback_stem
            version = str(data.get("version") or "1")
            return name, version
        except Exception:
            pass

    pb_manifest = unpacked_dir / "apex_manifest.pb"
    if pb_manifest.exists():
        raw = pb_manifest.read_bytes()
        # Protobuf field 1 (string name) starts with \x0a <len> <ascii>
        m = re.search(rb"(com\.[a-zA-Z0-9_.-]+)", raw)
        if m:
            return m.group(1).decode("ascii", errors="ignore"), "1"

    return fallback_stem, "1"


def unpack_all_apex(rootfs_dir: Path) -> dict:
    """Unpacks all .apex and .capex archives into /apex/<package_name> to eliminate /dev/block/loop* usage."""
    apex_out_root = rootfs_dir / "apex"
    apex_out_root.mkdir(parents=True, exist_ok=True)

    apex_sources = [
        rootfs_dir / "system" / "apex",
        rootfs_dir / "system_ext" / "apex",
        rootfs_dir / "product" / "apex",
        rootfs_dir / "vendor" / "apex",
    ]

    unpacked_count = 0
    apex_info_entries: List[str] = [
        '<?xml version="1.0" encoding="utf-8"?>',
        "<apex-info-list>",
    ]

    with tempfile.TemporaryDirectory(prefix="hypervm_apex_") as tmp:
        tmp_path = Path(tmp)
        for src_dir in apex_sources:
            if not src_dir.exists() or src_dir.is_symlink():
                continue

            # Handle already-flattened directory APEXes
            for item in sorted(src_dir.iterdir()):
                if item.is_dir() and not item.is_symlink():
                    name, version = _read_apex_name_version(item, item.name)
                    target_dir = apex_out_root / name
                    if not target_dir.exists():
                        shutil.copytree(item, target_dir, symlinks=True, dirs_exist_ok=True)
                        unpacked_count += 1
                    apex_info_entries.append(
                        f'  <apex-info moduleName="{name}" modulePath="{target_dir}" '
                        f'preinstalledModulePath="/{item.relative_to(rootfs_dir).as_posix()}" '
                        f'versionCode="{version}" isFactory="true" isActive="true" />'
                    )
                    continue

                if item.suffix not in (".apex", ".capex"):
                    continue

                stage = tmp_path / item.stem
                stage.mkdir(parents=True, exist_ok=True)

                try:
                    with zipfile.ZipFile(item, "r") as zf:
                        zf.extractall(stage)
                except zipfile.BadZipFile:
                    continue

                # If .capex, extract inner original_apex
                orig_apex = stage / "original_apex"
                if orig_apex.exists():
                    inner_stage = tmp_path / f"{item.stem}_inner"
                    inner_stage.mkdir(parents=True, exist_ok=True)
                    with zipfile.ZipFile(orig_apex, "r") as zf2:
                        zf2.extractall(inner_stage)
                    stage = inner_stage

                name, version = _read_apex_name_version(stage, item.stem)
                dest_dir = apex_out_root / name
                dest_dir.mkdir(parents=True, exist_ok=True)

                payload_img = stage / "apex_payload.img"
                if payload_img.exists():
                    _extract_ext4_image(payload_img, dest_dir)

                # Copy manifest files for linkerconfig/PackageManager
                for mf in ("apex_manifest.json", "apex_manifest.pb", "AndroidManifest.xml"):
                    src_mf = stage / mf
                    if src_mf.exists():
                        shutil.copy2(src_mf, dest_dir / mf)

                # Ensure /apex/<name>@<version> alias exists too
                versioned_link = apex_out_root / f"{name}@{version}"
                if not versioned_link.exists():
                    try:
                        os.symlink(name, versioned_link)
                    except OSError:
                        pass

                apex_info_entries.append(
                    f'  <apex-info moduleName="{name}" modulePath="/apex/{name}" '
                    f'preinstalledModulePath="/{item.relative_to(rootfs_dir).as_posix()}" '
                    f'versionCode="{version}" isFactory="true" isActive="true" />'
                )
                unpacked_count += 1

    apex_info_entries.append("</apex-info-list>")
    (apex_out_root / "apex-info-list.xml").write_text(
        "\n".join(apex_info_entries) + "\n", encoding="utf-8"
    )
    os.chmod(apex_out_root / "apex-info-list.xml", 0o644)

    return {"apex_unpacked": unpacked_count}


def _relax_ld_config_text(content: str) -> str:
    """Unlocks isolated linker namespaces and opens /apex & /vendor search paths for container."""
    # Set namespace.default.isolated = false (handles spaces around =)
    updated = re.sub(
        r"(namespace\.default\.isolated\s*=\s*)true",
        r"\1false",
        content,
        flags=re.IGNORECASE,
    )
    # Also relax system/vndk isolation when present
    updated = re.sub(
        r"(namespace\.(system|sphal|vndk|rs|default)\.isolated\s*=\s*)true",
        r"\1false",
        updated,
        flags=re.IGNORECASE,
    )

    if "namespace.default.isolated" not in updated:
        updated = (
            "dir.system = /system/bin\n"
            "dir.system = /system/xbin\n"
            "dir.system = /apex\n\n"
            "[system]\n"
            "additional.namespaces = sphal,vndk,runtime,art\n"
            "namespace.default.isolated = false\n"
            "namespace.default.search.paths = /system/${LIB}:/system_ext/${LIB}:/product/${LIB}:/vendor/${LIB}:/apex/com.android.runtime/${LIB}:/apex/com.android.art/${LIB}:/apex/com.android.i18n/${LIB}:/apex/com.android.conscrypt/${LIB}\n"
            "namespace.default.permitted.paths = /system:/system_ext:/product:/vendor:/apex:/data\n\n"
            + updated
        )
    else:
        # Ensure /apex/com.android.art & com.android.runtime are in default search paths
        extra_paths = (
            ":/apex/com.android.runtime/${LIB}"
            ":/apex/com.android.art/${LIB}"
            ":/apex/com.android.i18n/${LIB}"
            ":/apex/com.android.conscrypt/${LIB}"
            ":/vendor/${LIB}"
        )
        updated = re.sub(
            r"(namespace\.default\.search\.paths\s*=\s*[^\n]+)",
            lambda m: m.group(1) if "/apex/com.android.art" in m.group(1) else m.group(1) + extra_paths,
            updated,
        )

    return updated


def patch_apex_and_linker(rootfs_dir: Path) -> dict:
    """Unpacks APEX modules and opens linkerconfig/ld.config.txt namespaces."""
    apex_res = unpack_all_apex(rootfs_dir)

    linker_dir = rootfs_dir / "linkerconfig"
    linker_dir.mkdir(parents=True, exist_ok=True)

    ld_candidates = [
        linker_dir / "ld.config.txt",
        rootfs_dir / "system" / "etc" / "ld.config.txt",
        rootfs_dir / "system" / "etc" / "ld.config.28.txt",
        rootfs_dir / "system" / "etc" / "ld.config.30.txt",
        rootfs_dir / "system" / "etc" / "ld.config.31.txt",
        rootfs_dir / "system" / "etc" / "ld.config.32.txt",
        rootfs_dir / "system" / "etc" / "ld.config.vndk_lite.txt",
    ]

    # Seed /linkerconfig/ld.config.txt from /system/etc/ld.config*.txt if missing
    main_ld = linker_dir / "ld.config.txt"
    if not main_ld.exists():
        for cand in ld_candidates[1:]:
            if cand.exists() and not cand.is_symlink():
                shutil.copy2(cand, main_ld)
                break
        if not main_ld.exists():
            main_ld.write_text("namespace.default.isolated = false\n", encoding="utf-8")

    ld_patched = 0
    for ld_file in ld_candidates:
        if ld_file.exists() and not ld_file.is_symlink():
            orig = ld_file.read_text(encoding="utf-8", errors="ignore")
            relaxed = _relax_ld_config_text(orig)
            ld_file.write_text(relaxed, encoding="utf-8")
            os.chmod(ld_file, 0o644)
            ld_patched += 1

    # Also patch any other ld.config*.txt inside /system/etc or /linkerconfig
    for extra in (rootfs_dir / "system" / "etc").glob("ld.config*.txt"):
        if extra not in ld_candidates and extra.is_file() and not extra.is_symlink():
            orig = extra.read_text(encoding="utf-8", errors="ignore")
            extra.write_text(_relax_ld_config_text(orig), encoding="utf-8")
            os.chmod(extra, 0o644)
            ld_patched += 1

    return {
        "apex_unpacked": apex_res["apex_unpacked"],
        "ld_configs_patched": ld_patched,
    }
