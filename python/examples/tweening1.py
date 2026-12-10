"""Shapes that fly to new places when clicked, after the C++ example tweening1."""

import numpy as np

import ivf2
from ivf2 import ui

window = ivf2.SceneWindow(1024, 768, "Tweening")
window.axis_visible = True
window.grid_visible = True
window.camera.position = (0, 6, 14)

rng = np.random.default_rng(1)


def somewhere():
    return rng.uniform((-6, 0, -6), (6, 4, 6))


def fly(shape):
    window.tween(shape, "position", somewhere(), 1.2, easing=options.easing)


class FlyOnClick(ivf2.Behavior):
    def on_click(self, node, button):
        fly(node)


colors = [(1, 0.3, 0.3), (0.3, 1, 0.4), (0.3, 0.6, 1), (1, 0.9, 0.2), (0.9, 0.3, 1), (0.3, 1, 0.9)]
shapes = []
for i, color in enumerate(colors):
    shape = (ivf2.Sphere(0.5), ivf2.Box((0.8, 0.8, 0.8)), ivf2.CappedCylinder(0.4, 0.8))[i % 3]
    shape.material = ivf2.Material(diffuse=color)
    shape.position = somewhere()
    shape.add_behavior(FlyOnClick())
    shapes.append(shape)
    window.add(shape)


def shuffle():
    for shape in shapes:
        fly(shape)


options = window.parameters("Tweening", easing=ivf2.Easing.ELASTIC_OUT, auto_shuffle=False, shuffle=shuffle)


@window.every(2.0)
def auto_shuffle():
    if options.auto_shuffle:
        shuffle()


@window.on_ui
def hint():
    with ui.window("Hint", placement="bottom_left", title_bar=False):
        ui.text("Click a shape.")


window.run()
