"""Half a million points on the Lorenz attractor, after the C++ example vis_points1.

Click a point to see its values.
"""

import numpy as np

import ivf2
from ivf2 import ui, vis


def lorenz(steps, runs, dt=0.0025):
    """Points (steps, runs, 3) and speeds of several trajectories at once."""

    def f(p):
        x, y, z = p.T
        return np.stack([10 * (y - x), x * (28 - z) - y, x * y - 8 / 3 * z], axis=-1)

    p = np.random.default_rng(1).normal((1, 1, 20), 1, (runs, 3))
    points, speeds = np.empty((steps, runs, 3)), np.empty((steps, runs))
    for i in range(-2000, steps):  # first onto the attractor
        k1 = f(p)
        k2 = f(p + 0.5 * dt * k1)
        k3 = f(p + 0.5 * dt * k2)
        k4 = f(p + dt * k3)
        p = p + dt / 6 * (k1 + 2 * k2 + 2 * k3 + k4)
        if i >= 0:
            points[i], speeds[i] = p, np.linalg.norm(k1, axis=-1)
    return points, speeds


STEPS, RUNS = 10000, 50
path, speed = lorenz(STEPS, RUNS)
x, y, z = path.reshape(-1, 3).T

points = vis.PointSet(np.column_stack([0.1 * x, 0.1 * (z - 25), 0.1 * y]))  # z is up in the equations
points["speed"] = speed.ravel()
points["time"] = np.repeat(0.0025 * np.arange(STEPS), RUNS)
points["height"] = lambda p: p[:, 1]

window = ivf2.SceneWindow(1280, 720, "Point cloud")
cloud = vis.PointCloud(
    points, scalars="speed", colormap="inferno", sizes="height", size_range=(0.3, 1.0), point_size=0.03, shape="sphere"
)
window.add(cloud)
bar = vis.ColorBar(cloud.colormap, title="speed")
window.add(bar)

marker = ivf2.Sphere(0.08, 16, 8, material=ivf2.Material(diffuse=(0.2, 0.9, 1.0), use_lighting=False))
marker.visible = False
window.add(marker)

window.camera.position = (1.0, 0.6, 8.6)
window.camera.target = (0, -0.1, 0)


class State:
    selected = None
    values: dict[str, float] = {}


@window.on_click
def click(event):
    hit = window.pick(event.x, event.y, skip=marker)
    State.selected = hit.point if hit else None
    marker.visible = State.selected is not None
    if State.selected is not None:
        State.values = {name: points[name][State.selected] for name in points}
        marker.position = points.positions[State.selected]


@window.on_ui
def panel():
    with ui.window("Point cloud"):
        ui.text(f"{cloud.point_count} points")
        name = ui.combo("Colour by", cloud.scalars, points.scalar_names)
        changed = ui.changed()
        colors = ui.combo("Colormap", cloud.colormap.name, vis.Colormap.builtin_names())
        if changed or ui.changed():
            cloud.color_by(name, colors)
            bar.colormap, bar.title = cloud.colormap, name
        cloud.colormap.steps = ui.slider("Steps", cloud.colormap.steps, 0, 12)
        cloud.shape = ui.combo("Shape", cloud.shape, vis.PointShape)
        cloud.point_size = ui.slider("Size", cloud.point_size, 0.005, 0.2, digits=3)
        by_height = ui.checkbox("Size by height", cloud.sizes is not None)
        if ui.changed():
            cloud.size_by("height", (0.3, 1.0)) if by_height else cloud.clear_sizes()
        cloud.opacity = ui.slider("Opacity", cloud.opacity, 0.05, 1.0)
        ui.separator()
        if State.selected is None:
            ui.text("Click a point")
        else:
            ui.text(f"Point {State.selected}")
            for each, value in State.values.items():
                ui.text(f"{each}: {value:.3f}")


window.run()
