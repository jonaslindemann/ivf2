# ivf2

Interactive 3D graphics and scientific visualisation in Python, with the C++ library
[ivf2](https://github.com/jonaslindemann/ivf2): scenes and windows, NumPy arrays as data, figures
for notebooks, scientific visualisation, rigid body physics and procedural generation.

```bash
pip install --pre ivf2    # --pre while ivf2 is in beta
```

Wheels for Windows (x86-64), Linux (x86-64, glibc 2.28+) and macOS (Apple silicon, 14+), Python
3.10 and later. Windows need OpenGL 3.3; on a Linux server without a display, use
`xvfb-run -a`. The guide is in the
[documentation](https://interactive-visualisation-framework-2.readthedocs.io/en/latest/python/).

```python
import ivf2

window = ivf2.SceneWindow(800, 600, "Hello")
cube = ivf2.Cube(material=ivf2.Material(diffuse=(1.0, 0.5, 0.2)))
window.add(cube)
window.run()
```

`ivf2.show(node)` does the same in one line. Functions react to what happens in the window, and
`event.hit` says what is under the mouse:

```python
@window.on_update
def turn(dt):
    cube.euler_angles = cube.euler_angles + (0, 45 * dt, 0)

@window.on_click
def click(event):
    if event.hit:
        print(event.hit.node.name, event.hit.position)

@window.on_key
def key(event):
    if event.key is ivf2.Key.SPACE:
        cube.visible = not cube.visible
```

Larger programs subclass `SceneWindow` and override the methods of the same names.

Nodes can do something by themselves, and properties change over time:

```python
cube.add_behavior(ivf2.SpinBehavior(speed=60))

class Jump(ivf2.Behavior):
    def on_click(self, node, button):
        window.tween(node, "position", (0, 2, 0), 0.5, easing="bounce_out")

cube.add_behavior(Jump())

@window.every(2.0)
def blink():
    cube.visible = not cube.visible
```

A panel comes from a description, or from widgets that return the new value:

```python
p = window.parameters(speed=(0.0, 5.0, 1.0), wireframe=False, color="#ff8800")
print(p.speed)

from ivf2 import ui

@window.on_ui
def panel():
    with ui.window("Cube"):
        cube.visible = ui.checkbox("Visible", cube.visible)
        cube.position = ui.slider("Position", cube.position, -5, 5)
```

Geometry comes from NumPy arrays, too, and a window can be drawn to one:

```python
mesh = ivf2.MeshNode.from_arrays(positions, triangles, colors=colors)
mesh.update_vertices(new_positions)

image = window.render()  # (height, width, 3), without showing the window
```

Figures and films need no visible window. Sizes are pixels; `samples` smooths edges:

```python
window.save("figure.png", 1600, 1000, samples=8)  # PNG without Pillow, other formats with it
for image in window.frames(60, fps=30):           # a fixed time step of 1/30 s
    ...
window.export_frames("frames", 60, fps=30)        # frames/frame_00000.png, ...
```

An image is limited to what fits on the display. In a Jupyter notebook a window as the last
expression of a cell shows its picture, and `window.show()` opens it beside the notebook: it is drawn
and answers the mouse between cells, without `run()` (`%gui ivf2` does the same in IPython). On a
Linux server without a display, start Jupyter or the script with `xvfb-run -a`; EGL is planned.

`ivf2.vis` shows data. Arrays on a grid have the shape `(nz, ny, nx)`, or `(nx, ny, nz)` with
`indexing="ij"`:

```python
import numpy as np
from ivf2 import vis

grid = vis.UniformGrid.from_array(temperature, "temperature", spacing=0.1)
grid["distance"] = lambda points: np.linalg.norm(points, axis=1)  # all points (n, 3) at once

surface = vis.Isosurface(grid, 20.0, scalars="temperature", color_by="distance", colormap="magma")
window.add(surface)
window.add(vis.SlicePlane(grid, scalars="temperature", axis="y"))
window.add(vis.Axes3D(grid))
window.add(vis.ColorBar(surface.colormap, title="distance"))

grid["temperature"] = new_temperature
surface.update()
```

There are also `PointCloud`, `Volume`, `Glyphs` and `Streamlines`, and `read_vtk()` and `read_csv()`
for files. Colormaps of Matplotlib work if it is installed.

`ivf2.physics` moves nodes with rigid body physics:

```python
from ivf2 import physics

world = physics.World()
world.add(ground, type="static")
body = world.add(cube, mass=2.0)  # the shape comes from the node
world.attach(window)              # steps in each frame; the left mouse button drags bodies

@world.on_contact
def hit(contact):
    if contact.phase is physics.Phase.BEGIN and contact.impact_speed > 2:
        print("bang")

door_body = world.add(door, mass=5.0)
hinge = world.add_hinge(door_body, None, anchor=(0, 1, 0), axis=(0, 1, 0))  # None: the world
hinge.limits = (-1.5, 0)
```

`ivf2.proc` generates geometry: noise on arrays, shapes from distance fields, terrain,
scattering, plants, tilings and growth. Results are `MeshData`, NumPy arrays or placements:

```python
from ivf2 import proc

shape = proc.smooth_union(proc.Sdf.box((1, 0.5, 0.5)), proc.Sdf.sphere(0.7).translated((1, 0, 0)), 0.2)
window.add(ivf2.MeshNode.from_mesh(shape.mesh(resolution=96)))

terrain = proc.HeightField(257, 257, 0.5)
terrain.add_noise(7, height=25, ridges=0.6)
flow = terrain.erode_hydraulic()
window.add(ivf2.MeshNode.from_mesh(terrain.mesh(wetness=flow), material=proc.TerrainMaterial(use_wetness=True)))

rocks = ivf2.InstancedMeshNode(ivf2.MeshNode.from_mesh(proc.rock(3)))
proc.scatter(terrain, spacing=2.0, slope_range=(0.1, 0.8), density=lambda p, n: p[:, 1] > 5).add_to(rocks)

tree = proc.interpret(proc.LSystem(rules).derive(), angle=25)  # turtle graphics
window.add(ivf2.MeshNode.from_mesh(tree.mesh()))
```

Functions given to ivf2.proc (fields, densities, heights) are called once with an array of all
points, so NumPy does the work.

More in [python/examples](https://github.com/jonaslindemann/ivf2/tree/main/python/examples) and in
the [API reference](https://interactive-visualisation-framework-2.readthedocs.io/en/latest/python/api/ivf2/).

ivf2 is MIT licensed; the wheels contain libraries under MIT, BSD, zlib and similar licences,
whose texts are in `ivf2/licenses/` of the installed package
([THIRD_PARTY_NOTICES.md](https://github.com/jonaslindemann/ivf2/blob/main/THIRD_PARTY_NOTICES.md)).
