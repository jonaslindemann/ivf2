"""Arrows and field lines of a magnetic dipole, after the C++ example vis_vectors1.

Click an arrow to see the field there.
"""

import numpy as np

import ivf2
from ivf2 import ui, vis


def dipole(points):
    """The field of a dipole along y; zero in a small core."""
    r = np.linalg.norm(points, axis=-1, keepdims=True)
    n = points / np.maximum(r, 1e-6)
    m = np.array([0.0, 1.0, 0.0])
    return np.where(r < 0.2, 0.0, (3 * n[..., 1:2] * n - m) / np.maximum(r, 0.2) ** 3)


window = ivf2.SceneWindow(1280, 720, "Glyphs and field lines")
window.clear_lights()
window.add_directional_light(
    direction=(-0.4, -1.0, -0.5), diffuse=(0.8, 0.8, 0.8), specular=(0.4, 0.4, 0.4), ambient=(0.35, 0.35, 0.35)
)

# From about 0.1 at the edge to 100 near the core: a logarithmic scale
colors = vis.Colormap("plasma", scale="log", range=(0.05, 50))

# Arrows on the plane z = 0, where the function gives the exact field
side = np.linspace(-2, 2, 17)
plane = np.stack(np.meshgrid(side, side, [0.0]), axis=-1).reshape(-1, 3)
glyphs = vis.Glyphs(
    positions=plane, vectors=dipole(plane), colormap=colors, scaling="constant", length=0.2, anchor="center"
)
window.add(glyphs)


def seeds(per_ring):
    """Rings around the equator."""
    return np.concatenate([vis.seed_circle((0, 0, 0), (0, 1, 0), radius, per_ring) for radius in (0.45, 0.7, 1.0, 1.4)])


# Lines are traced through the field on a grid
field = vis.VectorField(dipole, bounds=((-2, -2, -2), (2, 2, 2)), resolution=128)
lines = vis.Streamlines(field, seeds(12), colormap=colors, tubes=True, tube_radius=0.014)
window.add(lines)
window.add(vis.ColorBar(colors, title="|B|"))

window.camera.position = (3.6, 2.2, 4.8)
window.camera.target = (0, 0, 0)


class State:
    per_ring = 12
    picked = None


@window.on_click
def click(event):
    hit = event.hit
    State.picked = glyphs.glyph_index(hit.triangle) if hit and hit.node is glyphs else None


@window.on_ui
def panel():
    with ui.window("Vector field"):
        glyphs.visible = ui.checkbox("Arrows", glyphs.visible)
        glyphs.shape = ui.combo("Shape", glyphs.shape, vis.GlyphShape)
        glyphs.length = ui.slider("Length", glyphs.length, 0.05, 0.5)
        ui.separator()
        lines.visible = ui.checkbox("Field lines", lines.visible)
        lines.tubes = ui.checkbox("Tubes", lines.tubes)
        lines.tube_radius = ui.slider("Radius", lines.tube_radius, 0.004, 0.04, digits=3)
        State.per_ring = ui.slider("Per ring", State.per_ring, 2, 32)
        if ui.changed():
            lines.seeds = seeds(State.per_ring)
        ui.separator()
        if State.picked is None:
            ui.text("Click an arrow")
        else:
            x, y, z = glyphs.glyph_positions[State.picked]
            b = glyphs.glyph_vectors[State.picked]
            ui.text(f"At ({x:.2f}, {y:.2f}, {z:.2f})")
            ui.text(f"B = ({b[0]:.3f}, {b[1]:.3f}, {b[2]:.3f}), |B| = {np.linalg.norm(b):.3f}")


window.run()
