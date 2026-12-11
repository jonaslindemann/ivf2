"""Windows in IPython and Jupyter: %gui ivf2 draws open windows while the prompt waits.

SceneWindow.show() turns it on by itself when no other event loop is active.
"""

from __future__ import annotations

import sys
import time
import traceback
from typing import Any

from . import _ivf2

_last_error: str | None = None


def draw() -> bool:
    """One frame of the open windows; an exception from them is printed, once."""
    global _last_error
    try:
        open_windows = _ivf2._draw_open_windows()
    except Exception as error:  # nobody else would see it
        text = "".join(traceback.format_exception_only(type(error), error))
        if text != _last_error:
            traceback.print_exc()
            _last_error = text
        return True
    _last_error = None
    return open_windows


def inputhook(context: Any) -> None:
    """IPython in a terminal: draw until a key is pressed."""
    while not context.input_is_ready():
        if not draw():
            time.sleep(0.02)


def kernel_loop(kernel: Any) -> None:
    """Jupyter: called again and again by the kernel between its messages."""
    if not draw():
        time.sleep(0.02)


def register() -> None:
    """Make %gui ivf2 known, if IPython is there."""
    if "IPython" not in sys.modules:
        return
    try:
        from IPython.terminal.pt_inputhooks import register as register_terminal

        register_terminal("ivf2", inputhook)
    except ImportError:
        pass
    if "ipykernel" in sys.modules:
        try:
            from ipykernel.eventloops import register_integration

            register_integration("ivf2")(kernel_loop)
        except ImportError:
            pass


def shown() -> None:
    """A window was shown: draw it between cells unless another event loop is active."""
    ipython = sys.modules.get("IPython")
    shell = ipython.get_ipython() if ipython else None
    if shell is None:
        return
    register()
    kernel = getattr(shell, "kernel", None)
    active = kernel.eventloop if kernel is not None else getattr(shell, "active_eventloop", None)
    if active is None:
        try:
            shell.enable_gui("ivf2")
        except Exception:  # noqa: BLE001  another loop, or an IPython without inputhooks
            pass
