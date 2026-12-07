# Procedural Generation

`ivfproc` generates geometry and patterns from code: seeded noise, operations on meshes,
evenly spread random points and meshes of scalar fields. It is a separate library: link
`ivf2::ivfproc` (or `ivf2::proc`; CMake option `IVF2_BUILD_PROC`, vcpkg feature `proc`) and
include `<ivfproc/ivfproc.h>`.

```cmake
target_link_libraries(app PRIVATE ivf2::ivf2 ivf2::ivfproc)
```

Two rules hold for everything in the library:

- **Generators need no OpenGL.** They take parameters and return `ivf::MeshData`, points or
  values, so they can run on a worker thread and in tests. `ProceduralNode` puts their results
  in the scene.
- **A seed describes a result.** The same parameters and seed give the same output on every
  platform and compiler, so a seed can be saved, shared and used in visual tests.
  `ivfproc::Random` is the generator behind it (the standard library's distributions differ
  between implementations).

The example [`proc_noise1`](../examples/index.md#procedural-generation) shows the noise on a
displaced sphere and a terrain, and the same noise computed on the CPU and in a shader.

## Random numbers

```cpp
ivfproc::Random rng(42);
float x = rng.uniform(-1.0f, 1.0f);   // [lo, hi)
int i = rng.range(0, 10);             // [0, 10)
glm::vec3 d = rng.onSphere();          // unit vector; inSphere(), inDisk() too
```

`hash32()` and `hashCombine()` turn integers into well-mixed bits, for example a seed per object:
`ivfproc::Random rng(ivfproc::hashCombine(seed, objectIndex));`.

## Noise

```cpp
ivfproc::Noise noise(1234);                       // the seed

float a = noise.simplex(glm::vec3(x, y, z));      // about [-1, 1]
float b = noise.fbm(p, {.type = ivfproc::NoiseType::Perlin, .octaves = 6, .frequency = 0.5f});
float c = noise.ridged(p);                        // [0, 1], sharp crests
glm::vec3 q = noise.warp(p, 0.8f);                // domain warping: sample at q for swirls
```

| Function | Shape |
|----------|-------|
| `perlin()` | Gradient noise on a cube lattice (2D, 3D, 4D); `perlin(p, gradient)` also returns its exact gradient |
| `simplex()` | Gradient noise on a simplex lattice: fewer grid artefacts, cheaper in 4D |
| `value()` | Interpolated random values: blockier, softer |
| `worley()` | Cellular noise: distances to the nearest and second nearest feature point (`f1`, `f2`) and a random id per cell |
| `fbm()` | Octaves of noise summed (fractal Brownian motion): clouds, terrain |
| `ridged()` | Octaves of `(1 - |n|)^2`: mountain ridges, veins |
| `billow()` | Octaves of `|n|`, centred: rounded hills, puffy clouds |
| `turbulence()` | Octaves of `|n|`: fire, marble |
| `warp()` | The point moved by a vector of fBm: swirling, marbled patterns |

`FractalSettings` sets the octaves: the noise type, the number of octaves, the frequency of the
first, the lacunarity (frequency factor per octave, usually 2) and the gain (amplitude factor
per octave, usually 0.5). The 4D functions animate 3D noise smoothly (use time as the fourth
coordinate).

### The same noise on the GPU

`noise_glsl` is the noise in GLSL, giving the same values as the C++ functions for the same seed.
Append it to a fragment (or vertex) shader and give the material the seed's permutation table:

```cpp
auto table = ivfproc::NoiseTexture::create(ivfproc::Noise(1234));
auto material = ivf::ShaderMaterial::createFromStrings(vertexSource,
                                                       std::string(fragmentHead) + ivfproc::noise_glsl + fragmentMain,
                                                       "noisy");
table->apply(*material); // sampler ivfNoisePerm on texture unit 7, uniform ivfNoiseSeed
```

```glsl
float h = ivfFbm(worldPos, IVF_NOISE_SIMPLEX, 5, 1.0, 2.0, 0.5);
vec2 cells = ivfWorley(worldPos);   // (F1, F2)
```

The GLSL functions are `ivfPerlin`, `ivfSimplex`, `ivfValue`, `ivfWorley` (2D and 3D),
`ivfNoise(type, p)`, `ivfFbm`, `ivfRidged`, `ivfBillow`, `ivfTurbulence` (type, octaves,
frequency, lacunarity, gain) and `ivfWarp`. They work with WebGL 2 too. A terrain can be built on
the CPU and textured with the same noise on the GPU, and the two agree.

## Mesh operations

`mesh_ops.h` works on `ivf::MeshData`, for example the output of the
[geometry builders](../core/procedural_geometry.md):

```cpp
auto mesh = ivf::geometry::icoSphere(1.0, 4);
ivfproc::displace(mesh, [&](glm::vec3 p) { return noise.fbm(p * 2.0f); }, 0.3f);
mesh = ivfproc::subdivideLoop(mesh, 1);
node->createFromMeshData(mesh);
```

| Function | Does |
|----------|------|
| `append()`, `merge()` | Several meshes in one |
| `transform()` | Positions by a matrix, normals by its inverse transpose (mirrors keep the winding) |
| `flip()` | Turn the mesh inside out |
| `weld()` | Join vertices closer than a tolerance |
| `computeNormals()` | Normals weighted by corner angles; above a crease angle edges stay sharp |
| `computeTangents()` | Tangents for normal maps |
| `subdivideLoop()` | Loop subdivision: four triangles from each, smoothed |
| `subdivideCatmullClark()` | Catmull-Clark subdivision: quads (the builders' quads are recovered from their triangle pairs), smoothed; also on a `PolyMesh` |
| `PolyMesh` | Faces of any number of corners on shared positions: `fromMeshData()` joins positions and pairs flat triangles into quads, `toMeshData()` triangulates |
| `triangulate()`, `polygonMesh()` | Triangles of a simple polygon (ear clipping); a flat mesh of a polygon in 3D |
| `projectPlanar()`, `projectBox()`, `projectCylindrical()`, `projectSpherical()` | Texture coordinates |
| `displace()` | Move vertices along their normals by a function |
| `surfaceArea()`, `volume()` | Measures |

Displace smooth meshes: vertices at a hard edge have different normals and move apart.

Catmull-Clark rounds a box into a soft cube and keeps quads as quads, which suits modelled
shapes; Loop subdivision is the natural choice for triangle meshes such as spheres or scans.
Texture coordinates are interpolated per face; boundaries are smoothed as curves and their
corners stay put.

## Evenly spread points

Poisson-disk sampling gives random points that are never closer than a radius: natural spacing
for trees, rocks or stars, without clumps and gaps.

```cpp
auto trees = ivfproc::poissonDisk({-20.0f, -20.0f}, {20.0f, 20.0f}, 1.5f, seed);          // 2D
auto stars = ivfproc::poissonDisk(glm::vec3(-50.0f), glm::vec3(50.0f), 4.0f, seed);      // 3D
auto dense = ivfproc::poissonDisk(min, max, [](glm::vec2 p) { return 0.5f + 0.1f * p.x; },
                                  0.5f, 2.5f, seed);                                      // varying spacing
auto onRock = ivfproc::poissonSampleSurface(rockMesh, 0.05f, seed);                      // on a mesh
```

`sampleSurface()` gives a number of random points on a mesh (by area, they may clump);
both return positions, normals and the triangle each point is on.

## Fields and meshes from them

A field is a function of position. A signed distance field is negative inside a shape and
positive outside; `meshField()` samples one on a grid and builds the surface with marching
cubes:

```cpp
auto blob = [&](glm::vec3 p) { return glm::length(p) - 1.0f + 0.2f * noise.simplex(p * 3.0f); };
auto mesh = ivfproc::meshField(blob, {glm::vec3(-1.5f), glm::vec3(1.5f)}, glm::ivec3(96));
```

The bounds must enclose the shape, otherwise the surface is cut open at them. Marching cubes
itself is part of the core library (`ivf/marching_cubes.h`, `ivf::marchingCubes()`) and is
shared with the isosurfaces of `ivfvis`.

## ProceduralNode

`ProceduralNode` is a `MeshNode` whose geometry comes from generation jobs. A job is a function
returning `MeshData`; it runs on a worker thread, so it captures what it needs by value:

```cpp
auto node = ivfproc::ProceduralNode::create();
add(node);

// When a parameter changes (a slider):
node->generate([seed = m_seed, amount = m_amount] {
    ivfproc::Noise noise(seed);
    auto mesh = ivf::geometry::icoSphere(1.0, 5);
    ivfproc::displace(mesh, [&](glm::vec3 p) { return noise.fbm(p); }, amount);
    return mesh;
});
```

One job runs at a time; requests made meanwhile are reduced to the newest. The finished mesh
replaces the old one before the next frame is drawn, so the scene never shows a half-built mesh
and the window stays responsive while large meshes are built. `stats()` gives the build time and
size, `building()` whether a job is running.

Jobs run synchronously instead (inside `generate()`) after `setAsync(false)`, in web builds and
in unattended runs (`IVF2_EXIT_AFTER_FRAMES`, `IVF2_SCREENSHOT`), so screenshots and visual
tests always show the finished geometry. `finish()` waits for running jobs.

Subclasses with their own parameters override `job()` and call `regenerate()`; properties
edited in the scene inspector call it too.

Shapes built from signed distance fields, meshed with marching cubes or dual contouring and
previewed on the GPU, are described in [Distance Fields](sdf.md); landscapes with erosion and a
terrain material in [Terrain](terrain.md); rocks, bushes and grass placed by rules in
[Scattering](scatter.md); trees and plants from L-systems and space colonisation in
[Plants](plants.md); buildings and city blocks from rules in [Shape Grammars](grammars.md); grids of tiles by Wave
Function Collapse and voxel meshes in [Tiles and Voxels](wfc.md); reaction-diffusion,
differential growth and aggregation in [Growth](growth.md).

## What comes next

`ivfproc` grows in phases (see `ROADMAP_PROCEDURAL.md` in the repository): the planned phases
are done; GPU compute versions of the heavier generators will follow with compute shader
support in the core.
