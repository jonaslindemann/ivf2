"""Interactive 3D graphics and scientific visualisation with OpenGL.

Messages of the library go to the logger "ivf2" of Python's logging module.
"""

import atexit as _atexit
import logging as _logging
import pathlib as _pathlib

from . import _ivf2
from ._ivf2 import *  # noqa: F403

__all__ = [name for name in dir(_ivf2) if not name.startswith("_")]  # noqa: PLE0605

_logger = _logging.getLogger("ivf2")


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
