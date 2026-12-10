# ivf2

Interactive 3D graphics and scientific visualisation in Python, with the C++ library
[ivf2](https://github.com/jonaslindemann/ivf2). The bindings are in development; see
[ROADMAP_PYTHON.md](https://github.com/jonaslindemann/ivf2/blob/main/ROADMAP_PYTHON.md).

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

Geometry comes from NumPy arrays, too, and a window can be drawn to one:

```python
mesh = ivf2.MeshNode.from_arrays(positions, triangles, colors=colors)
mesh.update_vertices(new_positions)

image = window.render()  # (height, width, 3), without showing the window
```

More in [python/examples](https://github.com/jonaslindemann/ivf2/tree/main/python/examples).
