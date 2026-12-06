#!/usr/bin/env python3
"""HyperVM ROM Builder & Container Patcher.

Supports 3 validated phhusson / Andy Yan LineageOS Treble GSI profiles:
  - los16       : LineageOS 16.0 GSI (Android 9, treble_arm64_bvN.img.xz)
  - los18       : LineageOS 18.1 GSI (Android 11, treble_arm64_bvN.img.xz)
  - los19_gapps : LineageOS 19.1 GSI (Android 12L, treble_arm64_bvN.img.xz) + MindTheGApps 12.1 + Magisk
"""

from __future__ import annotations

import argparse
import gzip
import json
import lzma
import os
import re
import shutil
import subprocess
import sys
import tarfile
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Dict, List, Optional

from patches import (
    PermissionsManifest,
    integrate_gapps_12_1,
    integrate_magisk_su,
    patch_apex_and_linker,
    patch_build_props,
    patch_init_and_services,
)

PROFILES: Dict[str, dict] = {
    "los16": {
        "name": "LineageOS 16.0 GSI (Android 9 Pie)",
        "rss_url": "https://sourceforge.net/projects/andyyan-gsi/rss?path=/lineage-16.x",
        "fallback_url": "https://sourceforge.net/projects/andyyan-gsi/files/lineage-16.x/lineage-16.0-20210414-UNOFFICIAL-treble_arm64_bvN.img.xz/download",
        "filename_regex": r"lineage-16\.0-[0-9]+-UNOFFICIAL-treble_arm64_bvN\.img\.xz",
        "needs_apex": False,
        "needs_gapps": False,
        "needs_magisk": True,
    },
    "los18": {
        "name": "LineageOS 18.1 GSI (Android 11)",
        "rss_url": "https://sourceforge.net/projects/andyyan-gsi/rss?path=/lineage-18.x",
        "fallback_url": "https://sourceforge.net/projects/andyyan-gsi/files/lineage-18.x/lineage-18.1-20230511-UNOFFICIAL-treble_arm64_bvN.img.xz/download",
        "filename_regex": r"lineage-18\.1-[0-9]+-UNOFFICIAL-treble_arm64_bvN\.img\.xz",
        "needs_apex": True,
        "needs_gapps": False,
        "needs_magisk": True,
    },
    "los19_gapps": {
        "name": "LineageOS 19.1 GSI (Android 12L) + MindTheGApps 12.1 + Magisk",
        "rss_url": "https://sourceforge.net/projects/andyyan-gsi/rss?path=/lineage-19.x",
        "fallback_url": "https://sourceforge.net/projects/andyyan-gsi/files/lineage-19.x/lineage-19.1-20231214-UNOFFICIAL-treble_arm64_bvN.img.xz/download",
        "filename_regex": r"lineage-19\.1-[0-9]+-UNOFFICIAL-treble_arm64_bvN\.img\.xz",
        "needs_apex": True,
        "needs_gapps": True,
        "needs_magisk": True,
    },
}


def resolve_gsi_download_url(profile_key: str) -> tuple[str, str]:
    cfg = PROFILES[profile_key]
    pattern = re.compile(cfg["filename_regex"])
    try:
        req = urllib.request.Request(
            cfg["rss_url"],
            headers={"User-Agent": "HyperVM-ROMBuilder/1.0"},
        )
        with urllib.request.urlopen(req, timeout=30) as resp:
            xml_data = resp.read()
        root = ET.fromstring(xml_data)
        for item in root.findall("./channel/item"):
            title = (item.findtext("title") or "").strip()
            link = (item.findtext("link") or "").strip()
            m = pattern.search(title) or pattern.search(link)
            if m and link:
                return link, m.group(0)
    except Exception as exc:
        print(f"[WARN] SourceForge RSS lookup failed ({exc}); using pinned fallback URL.")

    fallback = cfg["fallback_url"]
    m = pattern.search(fallback)
    fname = m.group(0) if m else f"{profile_key}_treble_arm64_bvN.img.xz"
    return fallback, fname


def download_file(url: str, dest: Path) -> Path:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists() and dest.stat().st_size > 1024 * 1024:
        print(f"[INFO] Using cached archive: {dest}")
        return dest
    print(f"[INFO] Downloading {url} -> {dest}")
    req = urllib.request.Request(url, headers={"User-Agent": "HyperVM-ROMBuilder/1.0"})
    with urllib.request.urlopen(req, timeout=300) as resp, open(dest, "wb") as out:
        total = int(resp.headers.get("Content-Length") or 0)
        downloaded = 0
        while True:
            chunk = resp.read(1024 * 1024)
            if not chunk:
                break
            out.write(chunk)
            downloaded += len(chunk)
            if total > 0:
                pct = downloaded * 100 // total
                print(f"\r       Progress: {pct}% ({downloaded // (1024 * 1024)} MB / {total // (1024 * 1024)} MB)", end="", flush=True)
        print()
    return dest


def decompress_xz(xz_path: Path, raw_img_path: Path) -> Path:
    if raw_img_path.exists() and raw_img_path.stat().st_size > 1024 * 1024:
        return raw_img_path
    print(f"[INFO] Decompressing {xz_path.name}...")
    if shutil.which("xz"):
        subprocess.run(["xz", "-dkf", str(xz_path)], check=True)
        produced = xz_path.with_suffix("")
        if produced != raw_img_path:
            shutil.move(produced, raw_img_path)
        return raw_img_path

    with lzma.open(xz_path, "rb") as src, open(raw_img_path, "wb") as dst:
        shutil.copyfileobj(src, dst, length=4 * 1024 * 1024)
    return raw_img_path


def is_sparse_image(img_path: Path) -> bool:
    with open(img_path, "rb") as f:
        magic = f.read(4)
    return magic == b"\x3a\xff\x26\xed"


def ensure_raw_ext4(img_path: Path, raw_out: Path) -> Path:
    if is_sparse_image(img_path):
        print(f"[INFO] Converting Android sparse image via simg2img...")
        if not shutil.which("simg2img"):
            raise RuntimeError("simg2img is required to convert sparse GSI images (install android-sdk-libsparse-utils).")
        subprocess.run(["simg2img", str(img_path), str(raw_out)], check=True)
        return raw_out
    return img_path


def extract_system_as_root(ext4_img: Path, rootfs_dir: Path) -> None:
    """Extracts system-as-root ext4 image preserving symlinks and permissions without root privileges."""
    if rootfs_dir.exists():
        shutil.rmtree(rootfs_dir)
    rootfs_dir.mkdir(parents=True, exist_ok=True)

    extracted = False
    if shutil.which("debugfs"):
        print("[INFO] Extracting system-as-root image via debugfs...")
        proc = subprocess.run(
            ["debugfs", "-R", f"rdump / {rootfs_dir}", str(ext4_img)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        if proc.returncode == 0 and (rootfs_dir / "system").exists():
            extracted = True

    if not extracted and shutil.which("7z"):
        print("[INFO] Extracting system-as-root image via 7z (-snl preserves symlinks)...")
        proc = subprocess.run(
            ["7z", "x", "-y", "-snl", f"-o{rootfs_dir}", str(ext4_img)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        if proc.returncode == 0 and (rootfs_dir / "system").exists():
            extracted = True

    if not extracted:
        raise RuntimeError(
            "Failed to extract system-as-root ext4 image. Ensure 'e2fsprogs' (debugfs) or 'p7zip-full' (7z) is installed."
        )

    # Ensure standard Android mount points exist in container rootfs
    for d in ("dev", "proc", "sys", "data", "cache", "mnt", "storage", "apex", "linkerconfig", "tmp"):
        (rootfs_dir / d).mkdir(parents=True, exist_ok=True)
        os.chmod(rootfs_dir / d, 0o755)


def verify_critical_runtime_files(rootfs_dir: Path) -> None:
    """Fails fast if critical core runtime binaries or shared libraries are missing."""
    required_paths = [
        "system/bin/app_process64",
        "system/bin/servicemanager",
        "system/bin/surfaceflinger",
        "system/bin/netd",
        "system/lib64/libc.so",
        "system/lib64/libbinder.so",
        "system/lib64/libsurfaceflinger.so",
    ]
    # Check init either at /init (system-as-root) or /system/bin/init
    if not ((rootfs_dir / "init").exists() or (rootfs_dir / "system" / "bin" / "init").exists()):
        raise RuntimeError("Critical boot blocker: neither /init nor /system/bin/init found in rootfs.")

    missing = [p for p in required_paths if not (rootfs_dir / p).exists()]
    if missing:
        raise RuntimeError(f"Critical runtime files missing from rootfs (bootloop guard): {missing}")


def pack_rootfs_img_gz(rootfs_dir: Path, out_img_gz: Path) -> Path:
    """Packs patched rootfs into a compressed .img.gz (ext4 if mke2fs available, else tar.gz)."""
    out_img_gz.parent.mkdir(parents=True, exist_ok=True)
    raw_ext4 = out_img_gz.with_suffix("")  # rootfs_<profile>.img

    if shutil.which("mke2fs"):
        # Compute directory size + 256MB headroom for runtime/DEX/cache
        total_bytes = sum(
            f.stat().st_size for f in rootfs_dir.rglob("*") if f.is_file() and not f.is_symlink()
        )
        size_mb = max(512, (total_bytes // (1024 * 1024)) + 256)
        print(f"[INFO] Creating ext4 rootfs image ({size_mb} MB) via mke2fs -d...")
        subprocess.run(
            [
                "mke2fs",
                "-t",
                "ext4",
                "-d",
                str(rootfs_dir),
                "-L",
                "hypervm_rootfs",
                "-m",
                "0",
                str(raw_ext4),
                f"{size_mb}M",
            ],
            check=True,
        )
        print(f"[INFO] Compressing {raw_ext4.name} -> {out_img_gz.name}...")
        with open(raw_ext4, "rb") as src, gzip.open(out_img_gz, "wb", compresslevel=6) as dst:
            shutil.copyfileobj(src, dst, length=4 * 1024 * 1024)
        raw_ext4.unlink(missing_ok=True)
    else:
        print(f"[INFO] mke2fs not found; packing portable rootfs tar stream into {out_img_gz.name}...")
        with tarfile.open(out_img_gz, "w:gz", compresslevel=6) as tf:
            tf.add(rootfs_dir, arcname=".")

    return out_img_gz


def build_profile(
    profile_key: str,
    work_dir: Path,
    out_dir: Path,
    local_image: Optional[Path] = None,
    local_gapps: Optional[Path] = None,
    local_magisk: Optional[Path] = None,
) -> Path:
    cfg = PROFILES[profile_key]
    print(f"\n=== Building HyperVM ROM Profile: {profile_key} ({cfg['name']}) ===")

    dl_dir = work_dir / "downloads"
    profile_work = work_dir / profile_key
    rootfs_dir = profile_work / "rootfs"
    dl_dir.mkdir(parents=True, exist_ok=True)
    profile_work.mkdir(parents=True, exist_ok=True)

    # 1. Obtain and unpack GSI image
    if local_image is not None:
        src_img = local_image.resolve()
        if not src_img.exists():
            raise FileNotFoundError(f"Local GSI image not found: {src_img}")
    else:
        url, fname = resolve_gsi_download_url(profile_key)
        src_img = download_file(url, dl_dir / fname)

    if src_img.suffix == ".xz":
        uncompressed = decompress_xz(src_img, profile_work / "gsi_uncompressed.img")
    else:
        uncompressed = src_img

    ext4_img = ensure_raw_ext4(uncompressed, profile_work / "gsi_raw_ext4.img")
    extract_system_as_root(ext4_img, rootfs_dir)

    # 2. Mandatory container boot patches
    init_stats = patch_init_and_services(rootfs_dir)
    print(f"[PATCH] init/services: {init_stats}")

    if cfg["needs_apex"]:
        apex_stats = patch_apex_and_linker(rootfs_dir)
        print(f"[PATCH] APEX & linkerconfig: {apex_stats}")
    else:
        # Android 9 still benefits from relaxed ld.config if present
        apex_stats = patch_apex_and_linker(rootfs_dir)
        print(f"[PATCH] linkerconfig (API 28): {apex_stats}")

    prop_stats = patch_build_props(rootfs_dir, profile_key)
    print(f"[PATCH] Adreno 540 build.prop: {prop_stats}")

    if cfg["needs_gapps"]:
        gapps_stats = integrate_gapps_12_1(rootfs_dir, dl_dir, local_gapps)
        print(f"[PATCH] MindTheGApps 12.1: {gapps_stats}")

    if cfg["needs_magisk"]:
        magisk_stats = integrate_magisk_su(rootfs_dir, dl_dir, local_magisk)
        print(f"[PATCH] Magisk su bridge: {magisk_stats}")

    # 3. Verify core binaries and preserve POSIX permissions via permissions.manifest
    verify_critical_runtime_files(rootfs_dir)
    manifest = PermissionsManifest(rootfs_dir)
    manifest.scan_rootfs()
    manifest_file = manifest.write_manifest()
    print(f"[INFO] Wrote {manifest_file} ({len(manifest.entries)} entries)")

    # Write profile metadata inside rootfs for HyperVM Android app auto-detection
    meta = {
        "profile": profile_key,
        "name": cfg["name"],
        "has_gapps": cfg["needs_gapps"],
        "has_magisk": cfg["needs_magisk"],
        "target_host": "HTC U11+ (SD835 / Adreno 540 / Android 9 API 28)",
    }
    (rootfs_dir / "system" / "etc" / "hypervm_profile.json").write_text(
        json.dumps(meta, indent=2), encoding="utf-8"
    )

    # 4. Pack output rootfs_<profile>.img.gz
    out_img_gz = out_dir / f"rootfs_{profile_key}.img.gz"
    pack_rootfs_img_gz(rootfs_dir, out_img_gz)
    print(f"[SUCCESS] Built {out_img_gz} ({out_img_gz.stat().st_size // (1024 * 1024)} MB)")
    return out_img_gz


def interactive_select_profile() -> List[str]:
    print("\n=========================================")
    print("   HyperVM ROM Builder — Profile Menu")
    print("=========================================")
    print("  1) los16       — LineageOS 16.0 (Android 9, Fastest & Most Stable)")
    print("  2) los18       — LineageOS 18.1 (Android 11)")
    print("  3) los19_gapps — LineageOS 19.1 (Android 12L) + MindTheGApps + Magisk")
    print("  4) all         — Build all 3 profiles")
    choice = input("Select profile [1-4] (default 1): ").strip() or "1"
    mapping = {
        "1": ["los16"],
        "los16": ["los16"],
        "2": ["los18"],
        "los18": ["los18"],
        "3": ["los19_gapps"],
        "los19_gapps": ["los19_gapps"],
        "4": ["los16", "los18", "los19_gapps"],
        "all": ["los16", "los18", "los19_gapps"],
    }
    if choice not in mapping:
        raise ValueError(f"Invalid selection: {choice}")
    return mapping[choice]


def main() -> int:
    parser = argparse.ArgumentParser(description="HyperVM Automated Treble GSI Container Patcher")
    parser.add_argument(
        "--profile",
        choices=["los16", "los18", "los19_gapps", "all"],
        help="ROM profile to download and patch",
    )
    parser.add_argument("--work-dir", type=Path, default=Path("build_rom_work"))
    parser.add_argument("--out-dir", type=Path, default=Path("dist"))
    parser.add_argument("--local-image", type=Path, default=None, help="Optional local .img.xz or .img")
    parser.add_argument("--local-gapps", type=Path, default=None, help="Optional local MindTheGApps zip")
    parser.add_argument("--local-magisk", type=Path, default=None, help="Optional local Magisk apk")
    args = parser.parse_args()

    selected = (
        ["los16", "los18", "los19_gapps"]
        if args.profile == "all"
        else ([args.profile] if args.profile else interactive_select_profile())
    )

    for prof in selected:
        build_profile(
            profile_key=prof,
            work_dir=args.work_dir.resolve(),
            out_dir=args.out_dir.resolve(),
            local_image=args.local_image,
            local_gapps=args.local_gapps,
            local_magisk=args.local_magisk,
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
