"""Permissions manifest generator and preserver for HyperVM guest rootfs."""

from __future__ import annotations

import json
import os
import stat
from dataclasses import dataclass, asdict
from pathlib import Path
from typing import Dict, Optional


@dataclass
class ManifestEntry:
    path: str
    entry_type: str  # "file", "dir", "symlink"
    mode: str        # octal string e.g. "0755"
    uid: int
    gid: int
    symlink_target: Optional[str] = None
    selabel: str = "u:object_r:system_file:s0"


def infer_selabel(rel_path: str, entry_type: str) -> str:
    p = "/" + rel_path.lstrip("/")
    if p == "/init":
        return "u:object_r:init_exec:s0"
    if p.startswith("/system/bin/") or p.startswith("/system/xbin/"):
        if "app_process" in p:
            return "u:object_r:zygote_exec:s0"
        if "surfaceflinger" in p:
            return "u:object_r:surfaceflinger_exec:s0"
        if "servicemanager" in p:
            return "u:object_r:servicemanager_exec:s0"
        if "netd" in p:
            return "u:object_r:netd_exec:s0"
        return "u:object_r:system_file:s0"
    if p.startswith("/system/lib") or p.startswith("/apex/"):
        return "u:object_r:system_lib_file:s0"
    if p.startswith("/vendor/"):
        return "u:object_r:vendor_file:s0"
    if p.startswith("/data/"):
        return "u:object_r:system_data_file:s0"
    return "u:object_r:system_file:s0"


def default_mode_for_path(rel_path: str, is_dir: bool) -> int:
    p = "/" + rel_path.lstrip("/")
    if is_dir:
        if p in ("/data", "/cache"):
            return 0o771
        return 0o755
    if p == "/init" or p.startswith("/sbin/"):
        return 0o750
    if (
        p.startswith("/system/bin/")
        or p.startswith("/system/xbin/")
        or p.startswith("/vendor/bin/")
        or p.startswith("/system_ext/bin/")
        or p.endswith(".sh")
    ):
        return 0o755
    if p.endswith(".rc"):
        return 0o644
    return 0o644


class PermissionsManifest:
    """Tracks and enforces exact POSIX modes, UID/GID, symlinks, and SELinux labels."""

    def __init__(self, rootfs_dir: Path) -> None:
        self.rootfs_dir = rootfs_dir.resolve()
        self.entries: Dict[str, ManifestEntry] = {}

    def record(
        self,
        rel_path: str,
        entry_type: str,
        mode: int,
        uid: int = 0,
        gid: int = 0,
        symlink_target: Optional[str] = None,
        selabel: Optional[str] = None,
    ) -> None:
        norm = rel_path.strip("/")
        if not norm:
            norm = "."
        self.entries[norm] = ManifestEntry(
            path=norm,
            entry_type=entry_type,
            mode=f"{mode & 0o7777:04o}",
            uid=uid,
            gid=gid,
            symlink_target=symlink_target,
            selabel=selabel or infer_selabel(norm, entry_type),
        )

    def scan_rootfs(self) -> None:
        """Scans the extracted rootfs tree and preserves/normalizes critical Android modes."""
        self.entries.clear()
        self.record(".", "dir", 0o755, 0, 0)

        for cur_dir, dirnames, filenames in os.walk(self.rootfs_dir, followlinks=False):
            cur_path = Path(cur_dir)
            for name in list(dirnames) + list(filenames):
                full_path = cur_path / name
                rel_path = full_path.relative_to(self.rootfs_dir).as_posix()
                try:
                    st = full_path.lstat()
                except OSError:
                    continue

                if stat.S_ISLNK(st.st_mode):
                    target = os.readlink(full_path)
                    self.record(rel_path, "symlink", 0o777, 0, 0, symlink_target=target)
                elif stat.S_ISDIR(st.st_mode):
                    mode = stat.S_IMODE(st.st_mode)
                    if mode == 0:
                        mode = default_mode_for_path(rel_path, is_dir=True)
                    self.record(rel_path, "dir", mode, 0, 0)
                else:
                    mode = stat.S_IMODE(st.st_mode)
                    expected = default_mode_for_path(rel_path, is_dir=False)
                    # Preserve executable bit on binaries or enforce critical Android executables
                    if expected in (0o755, 0o750):
                        mode = expected
                    elif mode == 0:
                        mode = expected
                    uid = 0
                    gid = 2000 if rel_path.startswith("system/bin/") or rel_path.startswith("system/xbin/") else 0
                    self.record(rel_path, "file", mode, uid, gid)

        self._enforce_critical_entries()

    def _enforce_critical_entries(self) -> None:
        critical_execs = {
            "init": (0o750, 0, 0),
            "system/bin/init": (0o755, 0, 2000),
            "system/bin/app_process64": (0o755, 0, 2000),
            "system/bin/app_process32": (0o755, 0, 2000),
            "system/bin/linker64": (0o755, 0, 2000),
            "system/bin/linker": (0o755, 0, 2000),
            "system/bin/servicemanager": (0o755, 0, 2000),
            "system/bin/hwservicemanager": (0o755, 0, 2000),
            "system/bin/vndservicemanager": (0o755, 0, 2000),
            "system/bin/surfaceflinger": (0o755, 0, 2000),
            "system/bin/netd": (0o755, 0, 2000),
            "system/bin/sh": (0o755, 0, 2000),
            "system/xbin/su": (0o755, 0, 0),
        }
        for rel, (mode, uid, gid) in critical_execs.items():
            full = self.rootfs_dir / rel
            if full.exists() and not full.is_symlink():
                os.chmod(full, mode)
                self.record(rel, "file", mode, uid, gid)

    def apply_to_filesystem(self) -> None:
        """Applies recorded POSIX permissions on host filesystem before packing."""
        for rel, entry in self.entries.items():
            if rel == "." or entry.entry_type == "symlink":
                continue
            full = self.rootfs_dir / rel
            if full.exists() and not full.is_symlink():
                try:
                    os.chmod(full, int(entry.mode, 8))
                except OSError:
                    pass

    def write_manifest(self, output_path: Optional[Path] = None) -> Path:
        """Writes permissions.manifest (text) and permissions.manifest.json inside rootfs."""
        self.apply_to_filesystem()
        manifest_path = output_path or (self.rootfs_dir / "permissions.manifest")
        lines = [
            "# HyperVM RootFS Permissions Manifest",
            "# Format: <type> <mode> <uid> <gid> <selabel> <path> [-> symlink_target]",
        ]
        for rel in sorted(self.entries.keys()):
            e = self.entries[rel]
            if e.entry_type == "symlink":
                lines.append(
                    f"L {e.mode} {e.uid} {e.gid} {e.selabel} /{e.path} -> {e.symlink_target}"
                )
            elif e.entry_type == "dir":
                lines.append(f"D {e.mode} {e.uid} {e.gid} {e.selabel} /{e.path}")
            else:
                lines.append(f"F {e.mode} {e.uid} {e.gid} {e.selabel} /{e.path}")

        manifest_path.write_text("\n".join(lines) + "\n", encoding="utf-8")

        # Also store inside /etc/hypervm_permissions.manifest for guest container runner
        etc_dir = self.rootfs_dir / "system" / "etc"
        if etc_dir.exists():
            (etc_dir / "hypervm_permissions.manifest").write_text(
                "\n".join(lines) + "\n", encoding="utf-8"
            )
            (etc_dir / "hypervm_permissions.json").write_text(
                json.dumps([asdict(self.entries[k]) for k in sorted(self.entries.keys())], indent=2),
                encoding="utf-8",
            )
        return manifest_path
