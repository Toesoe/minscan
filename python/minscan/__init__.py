"""Python bindings for the Minolta DiMAGE ``minscan`` C library.

The package bundles ``libminscan`` in a wheel; a development checkout may load
the sibling ``builddir/libminscan.so`` or a system install instead.

    import minscan

    with minscan.Session() as dev:  # or Session("/dev/sg1")
        dev.configure(minscan.Media.FORMAT_120, minscan.Film.COLOR_NEG, format_code=0x20)
        frame = dev.scan(dpi=3200, autofocus=True, capture_ir=True)
        print(frame.rgb.shape, frame.ir.shape)
"""

from __future__ import annotations

from ._api import (
    Film,
    Frame,
    Media,
    MinscanCancelled,
    MinscanError,
    MinscanNotFound,
    MinscanTransientError,
    MinscanUnavailable,
    Phase,
    Session,
    detect,
    devices,
    load,
    probe,
)

__all__ = [
    "Film",
    "Frame",
    "Media",
    "MinscanCancelled",
    "MinscanError",
    "MinscanNotFound",
    "MinscanTransientError",
    "MinscanUnavailable",
    "Phase",
    "Session",
    "detect",
    "devices",
    "load",
    "probe",
]

__version__ = "0.0.0"

try:
    from importlib.metadata import PackageNotFoundError as _PackageNotFoundError
    from importlib.metadata import version as _package_version

    __version__ = _package_version("minscan")
except _PackageNotFoundError:
    # a plain source checkout is not an installed distribution; keep a harmless fallback
    __version__ = "0.0.0"
