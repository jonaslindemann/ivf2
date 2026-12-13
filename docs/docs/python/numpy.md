# NumPy

Bulk data goes in and out of ivf2 as NumPy arrays: vertices, triangles, colours, images, values on
grids and points. Arrays are checked once, when they are handed over, and a wrong shape is a
`ValueError` that says which shape was expected.

## Conventions

- **Points and vectors** are arrays `(n, 3)` of floats; a single one may be any sequence
  (`(1, 2, 3)`, a list, an array).
- **Triangles** are `(m, 3)` integer indices into the points, counter-clockwise seen from the
  outside.
- **Colours** are floats from 0 to 1, `(n, 3)` or `(n, 4)` with alpha.
- **Images** are `(height, width, 3)` or `(height, width, 4)` of `uint8`, top row first.
- **Grids** are `(nz, ny, nx)`: the last index is x, as in NumPy, VTK files and image stacks.
  `indexing="ij"` takes `(nx, ny, nz)` instead.
- **Results are copies**, unless a property says it is a view (such as
  `proc.HeightField.heights`): changing them changes nothing in the scene until they are given
  back.
- **Functions** given to ivf2 (fields, densities, colour rules) are called once with an array of
  all points, never once per point, so NumPy does the work.

## Meshes from arrays

`MeshNode.from_arrays()` makes a node from positions and triangles, with optional normals (else
smooth ones are computed), colours and texture coordinates. `update_vertices()` changes the
vertices of a node each frame, keeping their number:

```python
--8<-- "python/examples/mesh1.py"
```

`ivf2.MeshData` holds a mesh without a node: arrays in and out (`positions`, `normals`, `uvs`,
`colors`, `triangles`), `+` to merge, and the operations of `ivf2.proc` (welding, subdivision,
displacement, ...). `MeshNode.from_mesh(data)` shows it, `node.set_mesh(data)` replaces the mesh
of a node.

```python
mesh = ivf2.MeshData(positions, triangles)
print(mesh.vertex_count, mesh.triangle_count, mesh.bounds)
window.add(ivf2.MeshNode.from_mesh(mesh, material=ivf2.Material(diffuse=(0.8, 0.8, 0.8))))
```

Thousands of copies of one shape are cheap with `InstancedMeshNode`, which draws them in one call:
Python code per node and frame is slow for that many nodes, arrays are not.

## Textures and images

```python
pixels = np.zeros((256, 256, 3), np.uint8)
pixels[::32] = 255                                   # lines
texture = ivf2.Texture.from_array(pixels, filter="nearest")
cube = ivf2.Cube(texture=texture)
texture.update(new_pixels)                           # the same size, each frame if needed
```

`window.render()` draws the window to an array `(height, width, 3)`, without showing it; see
[Figures and Notebooks](notebooks.md).

## Data on grids and points

`ivf2.vis` turns arrays into scientific visualisations. Named arrays live on a data set, which
views refer to by name:

```python
from ivf2 import vis

grid = vis.UniformGrid.from_array(temperature, "temperature", spacing=0.1)  # (nz, ny, nx)
grid["distance"] = lambda points: np.linalg.norm(points, axis=1)            # all points (n, 3)

surface = vis.Isosurface(grid, 20.0, scalars="temperature", color_by="distance", colormap="magma")
window.add(surface)
window.add(vis.ColorBar(surface.colormap, title="distance"))

grid["temperature"] = new_temperature   # new values ...
surface.update()                        # ... and the view follows
```

[Visualisation, Physics and Procedural Generation](modules.md) has more.
