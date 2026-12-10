"""Nodes that do something by themselves, after the C++ example behaviors1.

Move the mouse over the green box, and click the shapes.
"""

import math

import ivf2
from ivf2 import ui

window = ivf2.SceneWindow(1024, 768, "Behaviors")
window.axis_visible = True
window.grid_visible = True
window.camera.position = (0, 4, 10)


def material(r, g, b):
    return ivf2.Material(diffuse=(r, g, b), ambient=(0.2 * r, 0.2 * g, 0.2 * b))


# Ready-made behaviors
spin = ivf2.Cube(name="Blue cube", position=(-4, 0, 0), material=material(0.2, 0.6, 1.0))
spin.add_behavior(ivf2.SpinBehavior(axis=(0, 1, 0.3), speed=60))

pulse = ivf2.Cube(name="Orange cube", position=(-1.5, 0, 0), material=material(1.0, 0.6, 0.1))
pulse.add_behavior(ivf2.PulseBehavior(0.6, 1.4, 1.5))

button = ivf2.Box((1.2, 1.2, 1.2), name="Green box", position=(1.5, 0, 0))
button.add_behavior(ivf2.HoverHighlightBehavior(material(0.3, 0.8, 0.3), material(1.0, 0.9, 0.0)))

# A function called in each frame
bounce = ivf2.CappedCylinder(0.5, 1.0, name="Pink cylinder", position=(4, 0, 0), material=material(0.9, 0.2, 0.6))
time = 0.0


@bounce.add_behavior
def move(node, dt):
    global time
    time += dt
    node.position = (4, 1.5 * math.sin(2.5 * time), 0)


class Counter(ivf2.Behavior):
    """A class can keep a state for each node, and gets the mouse, too."""

    message = "Click a shape..."

    def __init__(self):
        super().__init__()
        self.clicks = 0

    def on_click(self, node, button):
        self.clicks += 1
        Counter.message = f"{node.name}: {self.clicks}"
        window.tween(node, "scale", (1.3, 1.3, 1.3), 0.1, on_complete=lambda: window.tween(node, "scale", (1, 1, 1), 0.4))


for node in (spin, pulse, button, bounce):
    node.add_behavior(Counter())
    window.add(node)


@window.on_ui
def panel():
    with ui.window("Behaviors"):
        ui.text("Blue cube: SpinBehavior")
        ui.text("Orange cube: PulseBehavior")
        ui.text("Green box: HoverHighlightBehavior")
        ui.text("Pink cylinder: a function")
        ui.separator()
        ui.text(Counter.message, color=(1, 1, 0))


window.run()
