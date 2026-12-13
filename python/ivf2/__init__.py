"""Interactive 3D graphics and scientific visualisation with OpenGL.

Messages of the library go to the logger "ivf2" of Python's logging module.
"""

import atexit as _atexit
import importlib.metadata as _metadata
import logging as _logging
import pathlib as _pathlib

import numpy as _np
import numpy.typing  # noqa: F401  for _np.typing

from . import _ivf2
from ._ivf2 import *  # noqa: F403

del ui, vis, physics, proc, B  # noqa: F821  the submodules have their own type hints, and B is only for those
from . import physics, proc, ui, vis  # noqa: E402

__all__ = [name for name in dir(_ivf2) if not name.startswith("_") and name != "B"]  # noqa: PLE0605
__all__ += ["show", "png"]

try:
    __version__ = _metadata.version("ivf2")
    """The version of the package in Python's form: 2.0.0-beta.4 of the library is 2.0.0b4."""
except _metadata.PackageNotFoundError:  # not installed, run from a build directory
    __version__ = "unknown"
__cpp_version__: str = _ivf2.__cpp_version__
"""The version of the C++ library, such as 2.0.0-beta.4."""

_logger = _logging.getLogger("ivf2")


def show(*nodes: _ivf2.Node, title: str = "ivf2", width: int = 1024, height: int = 768) -> None:
    """Show nodes in a window, with the camera moved to see all of them, until it is closed."""
    window = _ivf2.SceneWindow(width, height, title)
    for node in nodes:
        window.add(node)
    window.zoom_to_extent()
    window.run()


def png(image: _np.typing.ArrayLike) -> bytes:
    """An image (height, width, 3) of uint8, as render() returns it, as the bytes of a PNG file."""
    array = _np.ascontiguousarray(image, dtype=_np.uint8)
    if array.ndim != 3 or array.shape[2] != 3:
        raise ValueError(f"An image has the shape (height, width, 3), not {array.shape}")
    return _figures.png(array)


def _log(level, message, context):
    if _logger.isEnabledFor(level):
        _logger.log(level, "%s: %s", context, message) if context else _logger.log(level, "%s", message)


def _shutdown():
    _ivf2._shutdown()
    _ivf2._set_log_function(None)


# Fonts are part of the package, not of the working directory
_ivf2._set_resource_path(str(_pathlib.Path(__file__).parent / "data"))
_ivf2._set_console_output(False)
_ivf2._set_log_function(_log)
_atexit.register(_shutdown)

from . import _figures, _notebook  # noqa: E402

_notebook.register()
