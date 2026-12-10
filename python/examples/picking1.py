"""Events and picking, after the C++ example picking1.

Move the mouse over the objects to highlight them, click to see what is there, Ctrl+click to put a
marker on the surface. Backspace removes the markers.
"""

import pathlib

import ivf2

assets = pathlib.Path(__file__).parents[2] / "examples" / "assets"

window = ivf2.SceneWindow(1280, 720, "Picking")
window.clear_lights()
window.add_directional_light(
    direction=(-0.4, -1.0, -0.5), diffuse=(0.9, 0.9, 0.85), ambient=(0.35, 0.35, 0.4)
)


def material(r, g, b):
    return ivf2.Material(diffuse=(r, g, b), ambient=(0.4 * r, 0.4 * g, 0.4 * b), specular=(0.4, 0.4, 0.4))


highlight = material(1.0, 0.85, 0.2)
marker_material = material(1.0, 0.15, 0.1)

floor = ivf2.Box((7, 0.05, 4), name="Floor", position=(0, -0.05, 0), material=material(0.5, 0.52, 0.55))
window.add(floor)
for node in (
    ivf2.Box((0.4, 0.4, 0.4), name="Box", position=(-4.5, 0.4, 1.2), material=material(0.3, 0.55, 0.9)),
    ivf2.Cone(0.5, 1.2, name="Cone", position=(-3.2, 0.6, 1.6), material=material(0.4, 0.8, 0.45)),
    ivf2.Capsule(0.3, 0.6, name="Capsule", position=(-1.9, 0.6, 1.4), material=material(0.85, 0.4, 0.3)),
    ivf2.Dodecahedron(0.5, name="Dodecahedron", position=(-4, 0.5, -0.4), material=material(0.75, 0.5, 0.85)),
    # A dense mesh: each has a hierarchy of boxes that keeps rays fast
    ivf2.Sphere(0.9, 256, 128, name="Sphere", position=(-1.6, 0.9, -1.5), material=material(0.85, 0.85, 0.8)),
):
    window.add(node)

# An animated model is hit where it currently is
model = ivf2.GltfModel(assets / "models" / "showcase.glb")
sky = ivf2.EnvironmentMap.sky()
for each in model.materials:
    each.environment = sky
model.animation = 0
model.position = (2.8, 0, -0.2)
model.scale = 0.75
window.add(model)

markers = ivf2.CompositeNode()
window.add(markers)

window.camera.position = (0, 5.5, 8.5)
window.camera.target = (0, 0.4, -0.3)


def add_marker(hit):
    markers.add(ivf2.Sphere(0.06, 12, 6, position=hit.position, material=marker_material))


@window.on_setup
def mark_the_scene():
    """A grid of rays through the window."""
    for row in range(9):
        for column in range(16):
            hit = window.pick((column + 0.5) * window.width / 16, (row + 0.5) * window.height / 9, skip=markers)
            if hit and hit.node is not floor:
                add_marker(hit)


@window.on_update
def animate(dt):
    model.time += dt


hovered = {}


@window.on_enter_node
def enter(node):
    hovered[node] = node.material
    node.material = highlight


@window.on_leave_node
def leave(node):
    node.material = hovered.pop(node)


@window.on_click
def click(event):
    hit = window.pick(event.x, event.y, skip=markers)
    if hit is None:
        return
    x, y, z = hit.position
    print(f"{hit.node.name or 'unnamed node'} at ({x:.2f}, {y:.2f}, {z:.2f}), triangle {hit.triangle}")
    if event.control:
        add_marker(hit)


@window.on_key
def key(event):
    if event.key is ivf2.Key.BACKSPACE:
        markers.clear()


window.run()
