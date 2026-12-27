import os
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from patches.prop_patcher import detect_egl_tag, patch_build_props  # noqa: E402


class SandboxInvariantsTest(unittest.TestCase):
    def test_detect_egl_prefers_virtual_hypervm_over_adreno(self):
        with tempfile.TemporaryDirectory() as tmp:
            r = Path(tmp)
            (r / "vendor/lib64/egl").mkdir(parents=True)
            (r / "vendor/lib64/egl/libEGL_adreno.so").write_bytes(b"\x7fELF")
            (r / "vendor/lib64/egl/libGLESv2_adreno.so").write_bytes(b"\x7fELF")
            (r / "vendor/lib64/egl/libGLES_hypervm.so").write_bytes(b"\x7fELF")
            self.assertEqual(detect_egl_tag(r), "hypervm")

    def test_patch_build_props_rewrites_vendor_and_system_egl(self):
        with tempfile.TemporaryDirectory() as tmp:
            r = Path(tmp)
            (r / "system").mkdir(parents=True)
            (r / "vendor").mkdir(parents=True)
            (r / "vendor/lib64/egl").mkdir(parents=True)
            (r / "vendor/lib64/egl/libGLES_hypervm.so").write_bytes(b"\x7fELF")
            (r / "system/build.prop").write_text("ro.hardware.egl=adreno\ndebug.sf.hw=1\n", encoding="utf-8")
            (r / "vendor/build.prop").write_text("ro.hardware.egl=adreno\n", encoding="utf-8")

            res = patch_build_props(r, "los16")
            self.assertEqual(res["egl_tag"], "hypervm")
            self.assertIn("ro.hardware.egl=hypervm", (r / "system/build.prop").read_text(encoding="utf-8"))
            self.assertIn("ro.hardware.egl=hypervm", (r / "vendor/build.prop").read_text(encoding="utf-8"))
            self.assertEqual((r / "system/lib64/egl/egl.cfg").read_text(encoding="utf-8"), "0 0 hypervm\n")

    def test_vm_engine_enforces_namespaces_seccomp_and_symlink_jail(self):
        vm_cpp = (ROOT / "app/src/main/cpp/vm_engine.cpp").read_text(encoding="utf-8")
        self.assertIn("unshare --user --map-root-user --mount --pid --ipc --uts --fork", vm_cpp)
        self.assertIn("PR_SET_NO_NEW_PRIVS", vm_cpp)
        self.assertNotIn("ExecuteRootCommand", vm_cpp)
        self.assertNotIn('execlp("su"', vm_cpp)
        policy = (ROOT / "app/src/main/cpp/seccomp_policy.c").read_text(encoding="utf-8")
        self.assertNotIn("prctl(PR_GET_SECCOMP", policy)
        self.assertIn("--seccomp-exec", vm_cpp)
        self.assertIn("HYPERVM_STRICT_SANDBOX=1", vm_cpp)
        self.assertIn("SanitizeUnsafeSymlinksInSubdir", vm_cpp)
        self.assertIn("/system/bin/sh -c 'exec \\\"$@\\\"' _ $NS_WRAPPER \\\"$PROOT\\\"", vm_cpp)

        enter_c = (ROOT / "app/src/main/cpp/third_party/proot/syscall/enter.c").read_text(encoding="utf-8")
        self.assertIn("hypervm_validate_guest_symlink_enter", enter_c)
        self.assertIn("hypervm_strict_sandbox_enabled", enter_c)
        self.assertIn('getenv("PROOT_NO_SECCOMP") == NULL', enter_c)


if __name__ == "__main__":
    unittest.main()
