# Visualisation, Physics and Procedural Generation

The modules of ivf2 beyond the scene graph are submodules of the package, with the same classes
as in C++. The guide's chapters on them explain the concepts with C++ code; this page shows how
they look in Python, and the [API reference](api/ivf2.md) lists every class and function.

## ivf2.vis

Scientific visualisation ([chapter](../visualisation/index.md), [API](api/vis.md)): data sets
with named arrays, and views of them that update when the data changes.

```python
import numpy as np
import ivf2
from ivf2 import vis

z, y, x = np.mgrid[-1:1:64j, -1:1:64j, -1:1:64j]
grid = vis.UniformGrid.from_array(np.sqrt(x**2 + y**2 + z**2), "r", spacing=2 / 63, origin=(-1, -1, -1))
grid["wave"] = lambda points: np.sin(6 * points[:, 0]) * np.cos(6 * points[:, 2])

window = ivf2.SceneWindow(1024, 768, "Data")
surface = vis.Isosurface(grid, 0.7, scalars="r", color_by="wave", colormap="viridis")
window.add(surface)
window.add(vis.SlicePlane(grid, scalars="wave", axis="y"))
window.add(vis.Axes3D(grid))
window.add(vis.ColorBar(surface.colormap, title="wave"))
window.run()
```

- **Data:** `UniformGrid` (values on a grid, `(nz, ny, nx)`), `PointSet` (values at points);
  arrays are set and read with `data["name"]`, from arrays or from a function of all points.
- **Views:** `PointCloud`, `Isosurface`, `SlicePlane`, `Glyphs`, `Streamlines`, `Volume`,
  `Axes3D`, `ColorBar`. Keywords set what C++ sets with setters; `update()` after changing the
  data.
- **Colormaps:** by name (`"viridis"`, `"magma"`, `"turbo"`, ...; Matplotlib's if it is
  installed), or `vis.Colormap` with a range.
- **Files:** `read_vtk()` (legacy and XML VTK), `read_csv()`, `.npy` through NumPy.

Examples: `vis_points1.py`, `vis_scalar1.py`, `vis_vectors1.py`, `vis_volume1.py`,
`notebook1.ipynb`.

## ivf2.physics

Rigid body physics on scene nodes ([chapter](../physics/index.md), [API](api/physics.md)):

```python
from ivf2 import physics

world = physics.World()
world.add(ground, type="static")
body = world.add(cube, mass=2.0)   # the shape comes from the node
world.attach(window)               # steps in each frame; the left mouse button drags bodies

@world.on_contact
def hit(contact):
    if contact.phase is physics.Phase.BEGIN and contact.impact_speed > 2:
        print("bang")

door_body = world.add(door, mass=5.0)
hinge = world.add_hinge(door_body, None, anchor=(0, 1, 0), axis=(0, 1, 0))  # None: the world
hinge.limits = (-1.5, 0)
```

- `world.add(node, shape=None, type="dynamic", mass=..., ...)` takes the shape from the node
  unless one is given: `physics.Shape.box()` (half extents, as `ivf2.Box`), `sphere()`,
  `capsule()`, `plane()`, `convex_hull(points)`, `triangle_mesh()`, `compound(parts)`.
- Bodies have properties (`position`, `quaternion`, velocities, `mass`, `friction`, ...) and
  `apply_force()`, `apply_impulse()`.
- Joints: `add_ball_socket()`, `add_hinge()`, `add_slider()`, `add_fixed()`, with limits and
  motors.
- Queries: `world.raycast(*window.camera_ray(x, y))` finds the body under the mouse.
- Events: the decorators `on_contact`, `on_trigger`, `on_joint_break` and `on_step` (forces each
  fixed step). `step()` lets other Python threads run; the functions are called after it.

Without `attach()`, call `world.step(dt)` yourself, for example in `on_update`. Example:
`physics1.py`.

## ivf2.proc

Procedural generation ([chapter](../procedural/index.md), [API](api/proc.md)). Results are
`ivf2.MeshData`, NumPy arrays or `Placements`:

```python
from ivf2 import proc

# Noise on any array of points (..., d)
heights = proc.Noise(7).fbm(points, octaves=5)

# Shapes from distance fields, with Python operators
shape = proc.smooth_union(proc.Sdf.box((1, 0.5, 0.5)), proc.Sdf.sphere(0.7).translated((1, 0, 0)), 0.2)
shape = shape - proc.Sdf.cylinder(0.2, 2)
window.add(ivf2.MeshNode.from_mesh(shape.mesh(resolution=96)))

# Terrain, eroded, with the water's flow as wetness
terrain = proc.HeightField(257, 257, 0.5)
terrain.add_noise(7, height=25, ridges=0.6)
flow = terrain.erode_hydraulic()
window.add(ivf2.MeshNode.from_mesh(terrain.mesh(wetness=flow), material=proc.TerrainMaterial(use_wetness=True)))

# Rocks where it is not too steep and high enough
rocks = ivf2.InstancedMeshNode(ivf2.MeshNode.from_mesh(proc.rock(3)))
proc.scatter(terrain, spacing=2.0, slope_range=(0.1, 0.8), density=lambda p, n: p[:, 1] > 5).add_to(rocks)
window.add(rocks)
```

- **Noise:** Perlin, simplex, value and Worley noise; `fbm()`, `ridged()`, `billow()`,
  `turbulence()`, `warp()`.
- **Distance fields:** `Sdf` primitives, `|` (union), `&` (intersection), `-` (difference),
  `smooth_union()` and its relatives, transformations; `mesh()` by marching cubes or dual
  contouring; `SdfPreview(sdf)` ray marches it on the GPU.
- **Meshes:** `mesh_field()`, `weld()`, `subdivide_loop()`, `subdivide_catmull_clark()`,
  `displace()`, UV projections, `poisson_disk()` and surface sampling; `rock()`, `bush()`,
  `grass_tuft()`, `leaf()`.
- **Terrain:** `HeightField.heights` is a writable view `(depth, width)`; noise, stamps, thermal
  and hydraulic erosion, rivers, `TerrainMaterial`.
- **Placements** of `scatter()`, leaves and tiles: arrays of positions, rotations and scales,
  NumPy indexing (`placements[mask]`), `add_to(instanced_node)` or `bake(mesh)`.
- **Plants:** `LSystem(text)` with `derive()` and `interpret()`, `colonize()`, `Plant.mesh()`.
- **Tiles and voxels:** `WfcTileSet` and `solve_tiles()`, `solve_overlapping()` from a sample,
  `VoxelGrid` with greedy and smooth meshes, `voxelize()`.
- **Growth:** `ReactionDiffusion`, `DifferentialGrowth`, `Dla`.

Functions given to `ivf2.proc` (fields, densities, displacement) receive all points at once.
Long computations let other Python threads run. Shape grammars, terrain LOD and
`ProceduralNode` are C++ only: build meshes in Python and show them with `MeshNode.from_mesh()`.
Example: `proc_scatter1.py`.
