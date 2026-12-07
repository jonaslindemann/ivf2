# Distance Fields

A signed distance field (SDF) describes a shape by a function: negative inside, positive outside,
and its value is the distance to the surface. Shapes combine with simple operations (the minimum
of two fields is their union), so complex objects are built from a few primitives, blended
smoothly, twisted and repeated, without modelling a mesh. `ivfproc::Sdf` builds such shapes,
evaluates them, meshes them and draws them directly on the GPU.

The examples are `proc_sdf1` (smooth blends, metaballs and a machined part, the mesh next to the
GPU preview) and `proc_sdf2` (a sculpture under a sky).

```cpp
#include <ivfproc/ivfproc.h>
using ivfproc::Sdf;

Sdf body  = Sdf::sphere(0.8f);
Sdf head  = Sdf::box({0.5f, 0.5f, 0.5f}).translated({0.0f, 0.8f, 0.0f});
Sdf ring  = Sdf::torus(1.0f, 0.15f);
Sdf hole  = Sdf::cylinder(0.3f, 2.0f).rotated(glm::angleAxis(glm::half_pi<float>(), glm::vec3(1, 0, 0)));

Sdf shape = smoothSubtract(smoothUnion(smoothUnion(body, head, 0.3f), ring, 0.3f), hole, 0.1f);
```

`Sdf` values are small immutable trees: copying one is cheap, and one value can be used from
several threads (for example captured by a `ProceduralNode` job).

## Primitives

All are centred at the origin; move them with `translated()`.

| Primitive | Shape |
|-----------|-------|
| `Sdf::sphere(r)` | Sphere |
| `Sdf::box(halfExtents)` | Box |
| `Sdf::roundedBox(halfExtents, r)` | Box with rounded edges (same outer size) |
| `Sdf::torus(major, minor)` | Ring in the XZ plane |
| `Sdf::capsule(a, b, r)` | Rounded segment from a to b |
| `Sdf::cylinder(r, halfHeight)` | Capped cylinder along Y |
| `Sdf::cone(r, height)` | Capped cone along Y, tip up |
| `Sdf::plane(n, offset)` | Half space below a plane (intersect with it to cut) |
| `Sdf::metaballs(balls, threshold)` | Blobby field of balls that merge as they come close |

## Combining

| Operation | Result |
|-----------|--------|
| `a \| b`, `a & b`, `a - b` | Union, intersection, subtraction |
| `smoothUnion(a, b, k)`, `smoothIntersect(a, b, k)`, `smoothSubtract(a, b, k)` | The same, blended over a distance of about k |
| `a.translated(v)`, `a.rotated(q)`, `a.scaled(s)` | Moved, rotated, uniformly scaled copies |
| `a.twisted(k)` | Twisted around Y by k radians per unit height |
| `a.bent(k)` | Bent in the XY plane |
| `a.repeated(spacing)` | Repeated infinitely (0 in an axis: not repeated) |
| `a.repeated(spacing, count)` | Repeated count times per axis, centred |
| `a.shell(t)` | Hollow, with walls of thickness t |
| `a.rounded(r)` | Grown by r (rounds the edges) |
| `a.displaced(noise, amplitude, fractal)` | Surface moved by fractal noise ([noise](index.md#noise)) |

The operators follow C++ precedence (`-` before `&` before `|`); write parentheses when mixing
them, `(a - b) | c` (GCC warns otherwise).

Primitives, unions, translations, rotations and uniform scaling keep true distances. The other
operations give fields that still have the right sign but are only estimates of the distance:
fine for meshing; the GPU preview takes smaller steps for them (`setStepScale()`).

`sdf(p)` evaluates the field, `sdf.gradient(p)` and `sdf.normal(p)` give its direction, and
`sdf.bounds()` a box that contains the surface, worked out from the tree (infinitely repeated
shapes are `unbounded()`: intersect them with a box or pass bounds to the mesher).

## Meshing

```cpp
auto smooth = ivfproc::meshSdf(shape, {.resolution = 96});
auto sharp  = ivfproc::meshSdf(shape, {.method = ivfproc::SdfMesher::DualContouring, .resolution = 64});
auto light  = ivfproc::meshSdf(shape, {.method = ivfproc::SdfMesher::DualContouring, .resolution = 64,
                                       .tolerance = 0.005f}); // adaptive: fewer triangles
node->createFromMeshData(sharp);
```

- **Marching cubes** (the default) makes smooth surfaces; normals come from the field's
  gradient. Sharp edges and corners are cut off at the size of a cell.
- **Dual contouring** places one vertex per cell where the surface's planes meet, so edges and
  corners of machined shapes stay sharp; `creaseAngle` decides which edges get split normals.
  Besides the crossings on the cell's edges, each cell takes the surface points nearest its
  corners into account, so corners that poke into a cell without a grid point inside the shape
  stay sharp too.
- **Adaptive dual contouring** (`tolerance` above 0) merges blocks of 2 x 2 x 2 cells, then
  blocks of blocks as in an octree (up to 32 cells across), wherever one vertex fits all their
  planes within the tolerance: flat faces need a few large triangles, curved parts keep the
  resolution they need, edges and corners stay. A tolerance of a few thousandths of the shape's
  size typically removes two thirds of the triangles of a machined part; parts thinner than the
  tolerance may vanish.

`resolution` is the number of cells along the longest side of the bounds. The work grows with its
cube: 64 is quick, 128 detailed, 192 slow. The grid is sampled on all processor cores. Wrap the
meshing in a `ProceduralNode` job so the window stays responsive:

```cpp
mesh->generate([shape, res = m_resolution] { return ivfproc::meshSdf(shape, {.resolution = res}); });
```

`dualContour()` and `meshField()` mesh any field function, not only `Sdf` trees.

## The GPU preview

`SdfPreview` draws a shape by ray marching its field in a fragment shader, generated from the tree
(`Sdf::glsl()`). It needs no mesh: changing the shape recompiles a small shader, so it updates
immediately while a fine mesh is still being built.

```cpp
auto preview = ivfproc::SdfPreview::create();
if (!preview->setSdf(shape))   // compiles the shape's shader; the error is logged
    return -1;
preview->setColor({0.8f, 0.6f, 0.45f});
add(preview);
```

The preview writes depth, so it sits correctly among other geometry, and works with the camera
inside the shape's bounds. It is lit by a simple two-light model of its own (`setLightDirection()`)
and casts no shadows. `proc_sdf2` shows it while a new mesh is built and swaps in the mesh when it
is ready.

`Sdf::glsl(name)` gives the field as a GLSL function for shaders of your own; prepend
`ivfproc::noise_glsl` if `usesNoise()` is true.
