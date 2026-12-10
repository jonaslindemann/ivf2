# ivf2

Interactive 3D graphics and scientific visualisation in Python, with the C++ library
[ivf2](https://github.com/jonaslindemann/ivf2). The bindings are in development; see
[ROADMAP_PYTHON.md](https://github.com/jonaslindemann/ivf2/blob/main/ROADMAP_PYTHON.md).

```python
import ivf2

window = ivf2.SceneWindow(800, 600, "Hello")
window.add(ivf2.Cube(material=ivf2.Material(diffuse=(1.0, 0.5, 0.2))))
window.run()
```

Geometry comes from NumPy arrays, too, and a window can be drawn to one:

```python
mesh = ivf2.MeshNode.from_arrays(positions, triangles, colors=colors)
mesh.update_vertices(new_positions)

image = window.render()  # (height, width, 3), without showing the window
```

More in [python/examples](https://github.com/jonaslindemann/ivf2/tree/main/python/examples).
