"""The primitives, as in the C++ example primitives1."""

import ivf2

window = ivf2.SceneWindow(1280, 800, "Primitives")
window.axis_visible = True
window.grid_visible = True

material = ivf2.Material(diffuse=(1.0, 1.0, 1.0), shininess=50)

primitives = [
    ivf2.Sphere(),
    ivf2.Box(),
    ivf2.RoundedBox(),
    ivf2.CappedCylinder(),
    ivf2.Cylinder(),
    ivf2.Cone(),
    ivf2.CappedCone(),
    ivf2.Dodecahedron(),
    ivf2.Capsule(),
    ivf2.CappedTube(),
    ivf2.Tube(),
    ivf2.Disk(),
    ivf2.Plane(2, 2),
]
for i, node in enumerate(primitives):
    node.position = (3 * (i % 3 - 1), 0, 3 * (i // 3 - 1))
    node.material = material
    window.add(node)

window.camera.position = (15, 5, 0)
window.run()
