"""Interactive 3D graphics and scientific visualisation with OpenGL.

Messages of the library go to the logger "ivf2" of Python's logging module.
"""

import atexit as _atexit
import logging as _logging
import pathlib as _pathlib

from . import _ivf2
from ._ivf2 import *  # noqa: F403

del ui, vis, B  # noqa: F821  _ivf2.ui and _ivf2.vis have no type hints, and B is only for those
from . import ui, vis  # noqa: E402

__all__ = [name for name in dir(_ivf2) if not name.startswith("_") and name != "B"]  # noqa: PLE0605
__all__ += ["show"]

_logger = _logging.getLogger("ivf2")


def show(*nodes: _ivf2.Node, title: str = "ivf2", width: int = 1024, height: int = 768) -> None:
    """Show nodes in a window, with the camera moved to see all of them, until it is closed."""
    window = _ivf2.SceneWindow(width, height, title)
    for node in nodes:
        window.add(node)
    window.zoom_to_extent()
    window.run()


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
