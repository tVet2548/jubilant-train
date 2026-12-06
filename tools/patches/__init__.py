"""HyperVM ROM patcher modules."""

from .manifest import PermissionsManifest
from .init_patcher import patch_init_and_services
from .apex_linker_patcher import patch_apex_and_linker
from .prop_patcher import patch_build_props
from .gapps_magisk_patcher import integrate_gapps_12_1, integrate_magisk_su

__all__ = [
    "PermissionsManifest",
    "patch_init_and_services",
    "patch_apex_and_linker",
    "patch_build_props",
    "integrate_gapps_12_1",
    "integrate_magisk_su",
]
