"""Panels with widgets, for on_ui() of a window.

A widget gets the current value and returns the new one, the same if the user did not change it:

    @window.on_ui
    def panel():
        with ui.window("Cube"):
            cube.visible = ui.checkbox("Visible", cube.visible)

What follows ## in a label is not shown: two widgets of a panel need different labels.
"""

from . import _ivf2

globals().update({name: value for name, value in vars(_ivf2.ui).items() if not name.startswith("_") and name != "T"})
