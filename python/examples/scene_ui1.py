"""Panels with widgets above a scene, after the C++ example scene_ui1."""

import numpy as np

import ivf2
from ivf2 import ui

window = ivf2.SceneWindow(1280, 800, "Panels")
window.axis_visible = True

rng = np.random.default_rng(1)
makers = [
    lambda: ivf2.Cube(),
    lambda: ivf2.Sphere(rng.uniform(0.2, 1.0)),
    lambda: ivf2.Box(rng.uniform(0.2, 2.0, 3)),
    lambda: ivf2.RoundedBox(rng.uniform(0.2, 2.0, 3)),
    lambda: ivf2.CappedCylinder(*rng.uniform(0.2, 1.0, 2)),
    lambda: ivf2.CappedCone(*rng.uniform(0.2, 1.0, 2)),
    lambda: ivf2.Dodecahedron(rng.uniform(0.2, 1.0)),
]
shapes = ivf2.CompositeNode()
window.add(shapes)


def make_shapes(count):
    shapes.clear()
    for _ in range(count):
        shape = makers[rng.integers(len(makers))]()
        shape.position = rng.uniform(-20, 20, 3)
        shape.material = ivf2.Material(diffuse=rng.uniform(0, 1, 3), ambient=(0.1, 0.1, 0.1))
        shapes.add(shape)


make_shapes(500)


class State:
    count = 500
    speed = 0.0
    show_second = False
    name = "ivf2"
    frame_times = np.zeros(120)


state = State()


@window.on_update
def update(dt):
    shapes.euler_angles = shapes.euler_angles + (0, state.speed * dt, 0)
    state.frame_times = np.append(state.frame_times[1:], 1000 * dt)


@window.on_ui
def panels():
    with ui.window("Scene"):
        ui.text("This is some useful text.")
        state.speed = ui.slider("Speed", state.speed, -90.0, 90.0)
        state.count = ui.slider("Shapes", state.count, 1, 2000)
        if ui.changed():
            make_shapes(state.count)
        window.clear_color = ui.color("Background", window.clear_color)
        if ui.section("Display", open=True):
            window.axis_visible = ui.checkbox("Axis", window.axis_visible)
            ui.same_line()
            window.grid_visible = ui.checkbox("Grid", window.grid_visible)
            window.tone_mapping = ui.combo("Tone mapping", window.tone_mapping, ivf2.ToneMapping)
        if ui.button("Another panel"):
            state.show_second = True
        ui.plot_lines("ms/frame", state.frame_times, minimum=0, height=60)

    if state.show_second:
        with ui.window("Another panel", closable=True) as panel:
            state.name = ui.text_input("Name", state.name)
            ui.text(f"Hello {state.name}!")
            if panel.closed or ui.button("Close me"):
                state.show_second = False


@window.on_key
def key(event):
    if event.key is ivf2.Key.ESCAPE:
        window.close()


window.add_shortcut_help("Esc", "Quit")
window.run()
