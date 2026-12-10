"""Isosurfaces and slices of a scalar field, after the C++ example vis_scalar1."""

import numpy as np

import ivf2
from ivf2 import ui, vis

BLOBS = [((0, 0.55, 0), 0.38), ((0.75, -0.35, 0.3), 0.3), ((-0.7, -0.3, -0.35), 0.3), ((0, -0.4, 0.8), 0.26)]


def density(points):
    """Four blobs and a ring around the y axis: about 0 to 1."""
    d = sum(np.exp(-((points - center) ** 2).sum(axis=-1) / (2 * width**2)) for center, width in BLOBS)
    x, y, z = np.moveaxis(points, -1, 0)
    return d + 0.75 * np.exp(-((np.hypot(x, z) - 1.3) ** 2 + (y + 0.1) ** 2) / (2 * 0.16**2))


window = ivf2.SceneWindow(1280, 720, "Isosurfaces and slices")
window.clear_lights()
window.add_directional_light(
    direction=(-0.4, -1.0, -0.6), diffuse=(0.8, 0.8, 0.8), specular=(0.4, 0.4, 0.4), ambient=(0.3, 0.3, 0.3)
)

grid = vis.UniformGrid((96, 96, 96), bounds=((-2, -2, -2), (2, 2, 2)))
grid["density"] = density
grid["height"] = lambda points: points[:, 1]

density_colors = vis.Colormap("viridis", range=(0, 1.2))
height_colors = vis.Colormap("plasma", range=(-0.8, 0.9))

slices = {
    axis: vis.SlicePlane(
        grid,
        scalars="density",
        colormap=density_colors,
        axis=axis,
        at=at,
        contours=8,
        contour_color=(0.05, 0.05, 0.05),
    )
    for axis, at in (("x", 0.0), ("y", -0.4), ("z", 0.0))
}
for axis, each in slices.items():
    each.visible = axis == "y"
    window.add(each)

core = vis.Isosurface(
    grid,
    0.7,
    scalars="density",
    color_by="height",
    colormap=height_colors,
    material=ivf2.Material(specular=(0.5, 0.5, 0.5), shininess=40),
)
shell = vis.Isosurface(
    grid,
    0.25,
    scalars="density",
    material=ivf2.Material(diffuse=(0.55, 0.75, 1.0), specular=(0.6, 0.6, 0.6), shininess=60, alpha=0.28),
)
window.add(core)
window.add(shell)
window.add(vis.ColorBar(density_colors, title="density"))
window.add(vis.ColorBar(height_colors, title="height", placement="bottom"))

window.camera.position = (3.4, 2.6, 4.4)
window.camera.target = (0, -0.15, 0)


@window.on_ui
def panel():
    with ui.window("Scalar field"):
        ui.text("Isosurfaces")
        for label, surface in (("Shell", shell), ("Core", core)):
            surface.visible = ui.checkbox(label, surface.visible)
            ui.same_line()
            surface.value = ui.slider(f"##{label}", surface.value, 0.05, 1.2)
        ui.text(f"{shell.triangle_count} + {core.triangle_count} triangles")
        ui.separator()
        ui.text("Slices")
        for i, (axis, each) in enumerate(slices.items()):
            each.visible = ui.checkbox(axis, each.visible)
            ui.same_line()
            each.set_axis(axis, ui.slider(f"##{axis}", float(each.origin[i]), -2.0, 2.0))


window.run()
