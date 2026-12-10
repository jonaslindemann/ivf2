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
