"""MindTheGApps 12.1.0-arm64 and Magisk su integration for HyperVM guest rootfs."""

from __future__ import annotations

import json
import os
import shutil
import tempfile
import urllib.request
import zipfile
from pathlib import Path
from typing import Optional

MINDTHEGAPPS_API = "https://api.github.com/repos/MindTheGapps/12.1.0-arm64/releases"
MAGISK_API = "https://api.github.com/repos/topjohnwu/Magisk/releases/latest"


def _download_file(url: str, dest: Path) -> Path:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists() and dest.stat().st_size > 1024:
        return dest
    req = urllib.request.Request(
        url,
        headers={"User-Agent": "HyperVM-ROMBuilder/1.0"},
    )
    with urllib.request.urlopen(req, timeout=120) as resp, open(dest, "wb") as f:
        shutil.copyfileobj(resp, f, length=1024 * 1024)
    return dest


def fetch_latest_mindthegapps_url() -> str:
    """Queries GitHub Releases API for MindTheGApps 12.1.0 arm64 zip URL."""
    req = urllib.request.Request(
        MINDTHEGAPPS_API,
        headers={"User-Agent": "HyperVM-ROMBuilder/1.0", "Accept": "application/vnd.github+json"},
    )
    with urllib.request.urlopen(req, timeout=30) as resp:
        releases = json.loads(resp.read().decode("utf-8"))

    for release in releases:
        for asset in release.get("assets", []):
            name = asset.get("name", "")
            if name.startswith("MindTheGapps-12.1.0-arm64") and name.endswith(".zip"):
                return asset["browser_download_url"]

    raise RuntimeError("Could not locate MindTheGApps-12.1.0-arm64 release asset on GitHub.")


def fetch_latest_magisk_url() -> str:
    """Queries GitHub Releases API for latest topjohnwu/Magisk APK/ZIP asset."""
    req = urllib.request.Request(
        MAGISK_API,
        headers={"User-Agent": "HyperVM-ROMBuilder/1.0", "Accept": "application/vnd.github+json"},
    )
    with urllib.request.urlopen(req, timeout=30) as resp:
        release = json.loads(resp.read().decode("utf-8"))

    for asset in release.get("assets", []):
        name = asset.get("name", "")
        if name.endswith(".apk") and "Magisk" in name:
            return asset["browser_download_url"]
    for asset in release.get("assets", []):
        if asset.get("name", "").endswith(".apk"):
            return asset["browser_download_url"]

    raise RuntimeError("Could not locate Magisk release APK on GitHub.")


def _copy_tree_preserving_perms(src: Path, dst: Path) -> int:
    copied = 0
    for root, dirs, files in os.walk(src):
        rel = Path(root).relative_to(src)
        target_dir = dst / rel
        target_dir.mkdir(parents=True, exist_ok=True)
        os.chmod(target_dir, 0o755)
        for fname in files:
            sfile = Path(root) / fname
            dfile = target_dir / fname
            shutil.copy2(sfile, dfile)
            if fname.endswith(".sh") or "/bin/" in str(dfile) or "/xbin/" in str(dfile):
                os.chmod(dfile, 0o755)
            else:
                os.chmod(dfile, 0o644)
            copied += 1
    return copied


def integrate_gapps_12_1(
    rootfs_dir: Path,
    download_dir: Path,
    local_gapps_zip: Optional[Path] = None,
) -> dict:
    """Integrates MindTheGApps 12.1.0-arm64 cleanly into rootfs/system preserving all permission XMLs."""
    if local_gapps_zip and local_gapps_zip.exists():
        gapps_zip = local_gapps_zip
    else:
        url = fetch_latest_mindthegapps_url()
        fname = url.rsplit("/", 1)[-1]
        gapps_zip = _download_file(url, download_dir / fname)

    copied_files = 0
    perm_xmls = 0

    with tempfile.TemporaryDirectory(prefix="hypervm_gapps_") as tmp:
        tmp_path = Path(tmp)
        with zipfile.ZipFile(gapps_zip, "r") as zf:
            zf.extractall(tmp_path)

        sys_src = tmp_path / "system"
        if not sys_src.exists():
            raise RuntimeError(f"Invalid MindTheGApps archive structure in {gapps_zip}")

        sys_dst = rootfs_dir / "system"
        copied_files = _copy_tree_preserving_perms(sys_src, sys_dst)

        # Explicitly verify & copy etc/permissions and etc/default-permissions
        for sub in ("etc/permissions", "etc/default-permissions", "etc/sysconfig"):
            sub_src = sys_src / sub
            if sub_src.exists():
                sub_dst = sys_dst / sub
                sub_dst.mkdir(parents=True, exist_ok=True)
                for xml in sub_src.glob("*.xml"):
                    shutil.copy2(xml, sub_dst / xml.name)
                    os.chmod(sub_dst / xml.name, 0o644)
                    perm_xmls += 1

    return {
        "gapps_archive": gapps_zip.name,
        "gapps_files_copied": copied_files,
        "permission_xmls_preserved": perm_xmls,
    }


def integrate_magisk_su(
    rootfs_dir: Path,
    download_dir: Path,
    local_magisk_apk: Optional[Path] = None,
) -> dict:
    """Extracts Magisk arm64 binaries & installs toggleable su bridge inside guest rootfs."""
    if local_magisk_apk and local_magisk_apk.exists():
        magisk_apk = local_magisk_apk
    else:
        url = fetch_latest_magisk_url()
        fname = url.rsplit("/", 1)[-1]
        magisk_apk = _download_file(url, download_dir / fname)

    xbin_dir = rootfs_dir / "system" / "xbin"
    magisk_dir = xbin_dir / "hypervm_magisk"
    xbin_dir.mkdir(parents=True, exist_ok=True)
    magisk_dir.mkdir(parents=True, exist_ok=True)

    extracted = []
    with zipfile.ZipFile(magisk_apk, "r") as zf:
        for member in zf.namelist():
            if member.startswith("lib/arm64-v8a/") and member.endswith(".so"):
                base = Path(member).name
                # Strip lib...so wrapper to native binary name (e.g., libmagisk64.so -> magisk64)
                bin_name = base[3:-3] if base.startswith("lib") and base.endswith(".so") else base
                out_bin = magisk_dir / bin_name
                with zf.open(member) as src, open(out_bin, "wb") as dst:
                    shutil.copyfileobj(src, dst)
                os.chmod(out_bin, 0o755)
                extracted.append(bin_name)
            elif member == "assets/stub.apk":
                with zf.open(member) as src, open(magisk_dir / "stub.apk", "wb") as dst:
                    shutil.copyfileobj(src, dst)
                os.chmod(magisk_dir / "stub.apk", 0o644)

    # Install /system/xbin/su gated wrapper controlled by persist.hypervm.root property
    su_wrapper = xbin_dir / "su"
    su_wrapper.write_text(
        """#!/system/bin/sh
ROOT_ENABLED="$(/system/bin/getprop persist.hypervm.root)"
if [ "$ROOT_ENABLED" != "1" ]; then
    echo "HyperVM: Root access inside VM is disabled in settings." >&2
    exit 13
fi
if [ -x /system/xbin/hypervm_magisk/magisk64 ]; then
    exec /system/xbin/hypervm_magisk/magisk64 su "$@"
elif [ -x /system/xbin/hypervm_magisk/magisk ]; then
    exec /system/xbin/hypervm_magisk/magisk su "$@"
else
    exec /system/bin/sh "$@"
fi
""",
        encoding="utf-8",
    )
    os.chmod(su_wrapper, 0o755)

    # Daemon script started by init_container.rc when persist.hypervm.root=1
    su_daemon = xbin_dir / "hypervm_su_daemon"
    su_daemon.write_text(
        """#!/system/bin/sh
if [ -x /system/xbin/hypervm_magisk/magisk64 ]; then
    exec /system/xbin/hypervm_magisk/magisk64 --daemon
elif [ -x /system/xbin/hypervm_magisk/magisk ]; then
    exec /system/xbin/hypervm_magisk/magisk --daemon
fi
exit 0
""",
        encoding="utf-8",
    )
    os.chmod(su_daemon, 0o755)

    # Copy Magisk Manager APK to /system/app/HyperVMRootManager/ for guest management
    mgr_dir = rootfs_dir / "system" / "app" / "HyperVMRootManager"
    mgr_dir.mkdir(parents=True, exist_ok=True)
    shutil.copy2(magisk_apk, mgr_dir / "Magisk.apk")
    os.chmod(mgr_dir / "Magisk.apk", 0o644)

    return {
        "magisk_archive": magisk_apk.name,
        "magisk_binaries": extracted,
    }
