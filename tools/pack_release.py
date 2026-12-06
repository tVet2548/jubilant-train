#!/usr/bin/env python3
"""HyperVM Release Packager.

Bundles HyperVM-debug.apk and rootfs_<profile>.img.gz into dist/HyperVM_<profile>_bundle.7z.
Automatically splits into .7z.001 / .7z.002 (-v1900m) if archive exceeds 1900 MB
to stay safely below GitHub Release's 2 GB per-asset hard limit, and writes SHA256SUMS.txt.
"""

from __future__ import annotations

import argparse
import hashlib
import shutil
import subprocess
import sys
from pathlib import Path
from typing import List

MAX_SINGLE_ARCHIVE_BYTES = 1900 * 1024 * 1024  # 1900 MiB safe ceiling below 2 GiB GitHub limit


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(4 * 1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def run_7z(args: List[str]) -> None:
    if not shutil.which("7z"):
        raise RuntimeError("7z binary not found. Please install p7zip-full / 7-Zip.")
    proc = subprocess.run(["7z", *args], check=False)
    if proc.returncode != 0:
        raise RuntimeError(f"7z failed with exit code {proc.returncode}")


def package_release(profile: str, apk_path: Path, rom_path: Path, out_dir: Path) -> List[Path]:
    if not apk_path.exists():
        raise FileNotFoundError(f"APK not found: {apk_path}")
    if not rom_path.exists():
        raise FileNotFoundError(f"Patched ROM not found: {rom_path}")

    out_dir.mkdir(parents=True, exist_ok=True)
    archive_base = out_dir / f"HyperVM_{profile}_bundle.7z"

    # Clean previous artifacts for this profile
    for old in out_dir.glob(f"HyperVM_{profile}_bundle.7z*"):
        old.unlink()

    print(f"[PACK] Creating {archive_base.name} (7z -mx=7)...")
    run_7z([
        "a",
        "-t7z",
        "-mx=7",
        str(archive_base),
        str(apk_path),
        str(rom_path),
    ])

    artifacts: List[Path] = []
    size_bytes = archive_base.stat().st_size
    size_mb = size_bytes / (1024 * 1024)
    print(f"[PACK] Initial archive size: {size_mb:.2f} MB")

    if size_bytes > MAX_SINGLE_ARCHIVE_BYTES:
        print(
            f"[PACK] Archive exceeds 1900 MB ({size_mb:.2f} MB). "
            "Re-packing with -v1900m volume splitting for GitHub Release safety..."
        )
        archive_base.unlink()
        run_7z([
            "a",
            "-t7z",
            "-mx=7",
            "-v1900m",
            str(archive_base),
            str(apk_path),
            str(rom_path),
        ])
        artifacts = sorted(out_dir.glob(f"HyperVM_{profile}_bundle.7z.*"))
    else:
        artifacts = [archive_base]

    # Write SHA256SUMS.txt covering all output bundles + raw inputs
    checksum_file = out_dir / "SHA256SUMS.txt"
    existing: dict[str, str] = {}
    if checksum_file.exists():
        for line in checksum_file.read_text(encoding="utf-8").splitlines():
            parts = line.strip().split(None, 1)
            if len(parts) == 2:
                existing[parts[1]] = parts[0]

    for item in [apk_path, rom_path, *artifacts]:
        existing[item.name] = sha256_file(item)

    checksum_lines = [f"{digest}  {name}" for name, digest in sorted(existing.items())]
    checksum_file.write_text("\n".join(checksum_lines) + "\n", encoding="utf-8")

    print(f"[PACK] Produced artifacts: {[a.name for a in artifacts]}")
    print(f"[PACK] Updated checksums: {checksum_file}")
    return artifacts


def main() -> int:
    parser = argparse.ArgumentParser(description="Package HyperVM APK + ROM into GitHub-safe .7z bundles")
    parser.add_argument("--profile", required=True, choices=["los16", "los18", "los19_gapps"])
    parser.add_argument("--apk", type=Path, default=Path("dist/HyperVM-debug.apk"))
    parser.add_argument("--rom", type=Path, default=None)
    parser.add_argument("--out-dir", type=Path, default=Path("dist"))
    args = parser.parse_args()

    rom_path = args.rom or (args.out_dir / f"rootfs_{args.profile}.img.gz")
    package_release(args.profile, args.apk.resolve(), rom_path.resolve(), args.out_dir.resolve())
    return 0


if __name__ == "__main__":
    sys.exit(main())
