# Procedural Geometry

The geometry behind ivf2's primitives (`Box`, `Sphere`, `Capsule`, ...) comes from a set of mesh builders in `ivf/geometry_builders.h`. You can call them yourself to make meshes in code: shapes described by a few parameters rather than modelled by hand.

Each builder returns an `ivf::MeshData`: plain arrays of positions, normals, texture coordinates and triangles. It needs no OpenGL context, so you can build, inspect and change the data before anything is drawn. `MeshNode::createFromMeshData()` turns it into a scene node:

```cpp
#include <ivf/geometry_builders.h>
#include <ivf/mesh_node.h>

auto ring = ivf::MeshNode::create();
ring->createFromMeshData(ivf::geometry::torus(0.25, 1.0, 16, 48));
ring->setMaterial(material);
add(ring);
```

## The builders

| Builder | Shape |
|---------|-------|
| `box(halfExtents, segments)` | Box, subdivided per axis |
| `roundedBox(halfExtents, radius, slices, segments)` | Box with rounded edges and corners |
| `sphere(radius, slices, segments, ...)` | UV sphere; optional start and sweep angles make partial spheres |
| `capsule(radius, halfLength, slices, segments, rings, ...)` | Cylinder with hemispherical ends |
| `cylinder(radius, halfHeight, slices, segments, start, sweep, capped, rings)` | Cylinder, open or capped |
| `cone(radius, halfHeight, slices, segments, start, sweep, capped, rings)` | Cone with the apex on top, open or capped |
| `tube(radius, innerRadius, halfHeight, ..., capped, rings)` | Thick-walled cylinder |
| `disk(radius, innerRadius, slices, rings, ...)` | Disk or ring facing +Y |
| `plane(halfWidth, halfDepth, xSegments, zSegments)` | Rectangle facing +Y |
| `dodecahedron(radius, segments, rings)` | Regular dodecahedron with flat faces |
| `torus(minorRadius, majorRadius, slices, segments)` | Ring around the Y axis |
| `icoSphere(radius, subdivisions)` | Evenly tessellated sphere, good for deforming |
| `lathe(profile, slices, start, sweep)` | A profile curve turned around the Y axis |
| `parametric(surface, uSegments, vSegments)` | Any surface given as a function of (u, v) |

All of them follow the same conventions:

- Y is up and the shape is centred on the origin.
- Triangles are wound counter-clockwise seen from outside, and normals point outwards.
- Angles are in radians. `start` is measured from +X towards +Z, and partial sweeps leave the cut sides open.
- Textures appear upright and unmirrored seen from outside. u runs left to right; v = 0 is at the top, which matches ivf2 loading images top row first.

## Lathe: a profile spun around an axis

`lathe()` turns a curve of (distance from the axis, height) points around the Y axis, like a potter's wheel. It suits vases, bottles and anything round. List the points from bottom to top, so the surface faces outwards:

```cpp
// A simple vase
std::vector<glm::dvec2> profile{{0.0, -1.0}, {0.6, -1.0}, {0.8, -0.4}, {0.4, 0.4}, {0.5, 1.0}};
auto vase = ivf::MeshNode::create();
vase->createFromMeshData(ivf::geometry::lathe(profile, 48));
```

## Parametric surfaces

For any surface you can describe with a formula, `parametric()` calls your function over a grid of (u, v) values from 0 to 1. The normals come from the partial derivatives, and the texture coordinates are (u, v):

```cpp
auto wave = ivf::geometry::parametric(
    [](double u, double v) {
        const double x = (u - 0.5) * 10.0, z = (0.5 - v) * 10.0;
        return glm::dvec3(x, 0.3 * std::sin(x) * std::cos(z), z);
    },
    64, 64);
```

The surface faces the side from which u and v turn counter-clockwise: here u along +X and v along -Z, so it faces up.

## Changing the data

`MeshData` is plain data, so you can transform or combine meshes before you create the node:

```cpp
auto data = ivf::geometry::cylinder(0.1, 1.0, 16, 1);
for (auto &p : data.positions)
    p.x += 2.0f;                       // move it
data.colors.assign(data.positions.size(), glm::vec4(1.0f, 0.5f, 0.0f, 1.0f)); // vertex colours
node->createFromMeshData(data);
```

Leave `colors` empty unless you need vertex colours.

## Sweeps along paths

To sweep a profile along a path, with control over caps, twist and scaling along the way, use `Extrusion` and `ExtrusionBuilder`, which also produce `MeshData`. See [Complex Primitives](../primitives/complex_primitives.md).

## Surfaces of scalar fields (marching cubes)

`ivf::marchingCubes()` (`ivf/marching_cubes.h`) builds the surface where a grid of values
crosses an iso value. The grid is borrowed through a `ScalarGridView`; values above the iso value
are inside, and the normals point outwards:

```cpp
std::vector<float> values(n * n * n);                    // x fastest, then y, then z
...                                                      // fill
ivf::ScalarGridView grid{{n, n, n}, glm::vec3(-1.0f), glm::vec3(2.0f / (n - 1)), values};
node->createFromMeshData(ivf::marchingCubes(grid, 0.5f).toMeshData());
```

`ivfvis` uses it for isosurfaces of data sets, and [`ivfproc`](../procedural/index.md) for meshes
of distance fields (`meshField()`), with noise, mesh operations and sampling.

## The generator library (optional)

Earlier versions of ivf2 built their primitives with the *generator* library by Markus Ilmola. It has about 80 building blocks: knots, springs, the teapot, and modifiers that repeat, mirror, subdivide and merge meshes. It is no longer part of ivf2, but the optional `ivfgenerator` library still uses it, from [jonaslindemann/generator](https://github.com/jonaslindemann/generator) (a fork with the changes ivf2 needs). Its licence is the LGPL-2.1-or-later: see [THIRD_PARTY_NOTICES.md](https://github.com/jonaslindemann/ivf2/blob/main/THIRD_PARTY_NOTICES.md) for what the LGPL asks of programs you distribute.

Build ivf2 with `-DIVF2_WITH_GENERATOR=ON` and link `ivf2::ivfgenerator`. CMake looks for an installed generator package (add its prefix to `CMAKE_PREFIX_PATH`); with `-DIVF2_FETCH_GENERATOR=ON` it downloads and builds generator if none is found, and installs it along with ivf2. `ivfgenerator::GeneratorMesh` is a scene node made from any generator mesh:

```cpp
#include <generator/generator.hpp>
#include <ivfgenerator/generator_mesh.h>

auto knot = ivfgenerator::GeneratorMesh::create(generator::TorusKnotMesh(2, 3, 16, 256));
knot->setMaterial(material);
add(knot);
```

`ivfgenerator::toMeshData(mesh)` converts a generator mesh to `MeshData` instead, for example to change it first. Both convert generator's Z-up axes to ivf2's Y-up and keep the triangles counter-clockwise. The headers of the generator library (`include/generator/` in its repository) document the parameters of every building block.

## When to use what

- **Fixed, parameterised shape:** a builder, converted once in `onSetup()`.
- **Shape that changes every frame:** build it once, then animate it with [deformers](deformers.md); rebuilding every frame is much slower.
- **Profile swept along a path:** `Extrusion`. See [Complex Primitives](../primitives/complex_primitives.md).
- **Many copies of the same shape:** instancing (see `instancing1`), so each copy can move independently.

## Related

- [Basic Primitives](../primitives/basic_primitives.md) and [Complex Primitives](../primitives/complex_primitives.md)
- [Deformers](deformers.md)
