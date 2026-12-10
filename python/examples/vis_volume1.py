"""A volume like a CT scan with solid objects in it, after the C++ example vis_volume1."""

import numpy as np

import ivf2
from ivf2 import ui, vis


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def ball(points, center, width):
    return np.exp(-((points - center) ** 2).sum(axis=-1) / width)


def scan(points):
    """0 outside, about 0.3 in the tissue, 0.6 in two organs, 1 in the shell."""
    x, y, z = points.T
    r = np.linalg.norm(points / (0.85, 0.95, 0.8), axis=-1)
    inside = 1 - smoothstep(0.9, 0.93, r)
    shell = smoothstep(0.82, 0.86, r) * inside
    tissue = inside * (0.3 + 0.05 * np.sin(9 * x) * np.sin(7 * y + 1) * np.sin(8 * z))
    organs = np.maximum(ball(points, (-0.3, 0.15, 0), 0.04), ball(points, (0.3, -0.25, 0.1), 0.025))
    return np.maximum.reduce([tissue, inside * 0.62 * organs + (1 - organs) * tissue, shell])


window = ivf2.SceneWindow(1280, 720, "Volume rendering")
window.clear_lights()
window.add_directional_light(
    direction=(-0.4, -1.0, -0.5), diffuse=(0.8, 0.8, 0.8), specular=(0.4, 0.4, 0.4), ambient=(0.3, 0.3, 0.3)
)

grid = vis.UniformGrid((128, 128, 128), bounds=((-1, -1, -1), (1, 1, 1)))
grid["scan"] = scan
grid["marker"] = lambda points: ball(points, (0.05, 0.45, -0.25), 0.012)

# Dark red to white
colors = vis.Colormap(
    [(0.0, (0.15, 0.02, 0.02)), (0.3, (0.75, 0.25, 0.12)), (0.62, (1.0, 0.65, 0.3)), (1.0, (1.0, 0.97, 0.9))]
)


class State:
    tissue = 0.008
    organs = 0.9
    shell = 0.18


def opacity():
    """Bands for the tissue around 0.3, the organs around 0.62 and the shell at 1."""
    s = State
    return [(0, 0), (0.15, 0), (0.3, s.tissue), (0.45, s.tissue), (0.6, s.organs), (0.7, s.organs), (0.85, s.shell), (1, s.shell)]


volume = vis.Volume(grid, scalars="scan", colormap=colors, opacity=opacity(), density=2.5, shading=True)
window.add(volume)

# Solid objects inside and below
window.add(
    vis.Isosurface(
        grid,
        0.5,
        scalars="marker",
        material=ivf2.Material(diffuse=(0.2, 0.75, 1.0), specular=(0.6, 0.6, 0.6), shininess=50),
    )
)
window.add(ivf2.Box((2.4, 0.04, 2.4), position=(0, -0.8, 0), material=ivf2.Material(diffuse=(0.16, 0.17, 0.19))))
window.add(vis.ColorBar(colors, title="value"))

window.camera.position = (1.7, 0.9, 2.1)
window.camera.target = (0, -0.05, 0)


@window.on_ui
def panel():
    with ui.window("Volume"):
        State.tissue = ui.slider("Tissue", State.tissue, 0.0, 0.3, digits=3)
        State.organs = ui.slider("Organs", State.organs, 0.0, 1.0)
        State.shell = ui.slider("Shell", State.shell, 0.0, 1.0)
        volume.opacity = opacity()
        ui.separator()
        volume.density = ui.slider("Density", volume.density, 0.1, 5.0)
        volume.samples = ui.slider("Samples", volume.samples, 32, 1024)
        volume.shading = ui.checkbox("Shading", volume.shading)


window.run()
