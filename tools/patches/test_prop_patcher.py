import os
import tempfile
import unittest

from prop_patcher import _patch_egl_config, detect_egl_tag


class PropPatcherTest(unittest.TestCase):
    def test_detect_egl_tag_priority(self):
        with tempfile.TemporaryDirectory() as tmp:
            sys_egl_dir = os.path.join(tmp, 'system', 'lib64', 'egl')
            egl_dir = os.path.join(tmp, 'vendor', 'lib64', 'egl')
            os.makedirs(sys_egl_dir, exist_ok=True)
            os.makedirs(egl_dir, exist_ok=True)
            self.assertEqual(detect_egl_tag(tmp), 'hypervm')

            open(os.path.join(sys_egl_dir, 'libGLES_android.so'), 'wb').close()
            self.assertEqual(detect_egl_tag(tmp), 'android')

            open(os.path.join(egl_dir, 'libGLES_swiftshader.so'), 'wb').close()
            self.assertEqual(detect_egl_tag(tmp), 'swiftshader')

            open(os.path.join(egl_dir, 'libEGL_adreno.so'), 'wb').close()
            open(os.path.join(egl_dir, 'libGLESv2_adreno.so'), 'wb').close()
            self.assertEqual(detect_egl_tag(tmp), 'swiftshader')

            open(os.path.join(egl_dir, 'libGLES_hypervm.so'), 'wb').close()
            self.assertEqual(detect_egl_tag(tmp), 'hypervm')

    def test_patch_egl_config_skips_symlinks(self):
        with tempfile.TemporaryDirectory() as tmp:
            outside = os.path.join(tmp, 'outside.cfg')
            with open(outside, 'w', encoding='utf-8') as f:
                f.write('real-host-file\n')

            rootfs = os.path.join(tmp, 'rootfs')
            egl_dir = os.path.join(rootfs, 'system', 'lib64', 'egl')
            os.makedirs(egl_dir, exist_ok=True)
            cfg = os.path.join(egl_dir, 'egl.cfg')
            os.symlink(outside, cfg)

            _patch_egl_config(rootfs, 'hypervm')
            with open(outside, 'r', encoding='utf-8') as f:
                self.assertEqual(f.read(), 'real-host-file\n')


if __name__ == '__main__':
    unittest.main()
