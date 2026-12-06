# Scattering

Scattering places many copies of a few models over a surface: rocks on slopes, bushes in patches,
grass in meadows. `ivfproc::scatter()` finds evenly spread positions (Poisson disk), keeps those
that pass a set of rules and gives each a random turn, lean and size; the procedural assets in
`assets.h` provide the models; `ivf::InstancedMeshNode` draws all copies of a model in one draw
call. The example `proc_scatter1` puts rocks, bushes and grass on a terrain.

```cpp
#include <ivfproc/ivfproc.h>

ivfproc::ScatterRules rules;
rules.spacing = 2.5f;                    // no two closer than this
rules.slopeRange = {0.1f, 0.8f};         // on slopes, not on flat ground
rules.alignToNormal = 0.6f;              // lean with the ground
rules.scaleRange = {0.4f, 1.2f};
rules.sink = 0.2f;                       // partly buried
auto placements = ivfproc::scatter(terrain, rules);   // a HeightField, or any MeshData

auto rock = ivf::MeshNode::create();
rock->createFromMeshData(ivfproc::rock(7));
auto rocks = ivf::InstancedMeshNode::create(rock);
rocks->setMaterial(stone);
ivfproc::addInstances(*rocks, placements, 0.2f);       // brightness varies by up to 20 %
add(rocks);
```

## Rules

| Rule | Meaning |
|------|---------|
| `spacing` | Smallest distance between two placements |
| `density(position, normal)` | Probability in [0, 1] to keep a placement: patches from noise, fading near paths, ... |
| `heightRange`, `slopeRange` | Where placements are allowed (slope 0 flat ... 1 vertical) |
| `exclusions` | Circles (in x, z) kept free |
| `alignToNormal` | 0 upright ... 1 perpendicular to the surface |
| `yawRange`, `tilt` | Random turn around the up axis and random lean (degrees) |
| `scaleRange`, `squash` | Random uniform scale, and extra variation of the height |
| `sink` | Moved down by this fraction of the size |
| `seed` | Same seed, same placements |

Every candidate position draws its random numbers whether it is kept or not, so tightening a
filter removes placements without moving the others.

Each `ScatterInstance` has its position, the surface normal there, its rotation and scale, and a
random number in [0, 1), useful to pick one of several model variants
(`proc_scatter1` splits the placements between four rock models by it) or to vary colours.
`addInstances()` stores that number in the instance data's x as well.

On a `HeightField` the positions are spread over the field's area; on a mesh over its surface
(distances in 3D), for example moss on a rock or flowers on a sculpture.

## Assets

| Function | Model |
|----------|-------|
| `rock(seed, settings)` | A stone: a noise-displaced, squashed icosphere with a flat base; faceted or smooth |
| `bush(seed, settings)` | Blobs blended into a rounded, leafy-noisy shape (a distance field, meshed) |
| `grassTuft(seed, settings)` | Tapered, curved blades with colours from a dark base to a light tip |

Each seed gives a different shape; all stand on y = 0, centred on the origin. Grass blades are
single sheets with vertex colours: use a material with vertex colours
(`PBRMaterial::setUseVertexColors(true)`) and leave shadows off for them.

Instanced nodes draw with the stock and PBR shaders, receive shadows and cast them. A few
thousand instances of a few hundred triangles each are cheap; the example draws about 4 500 in
nine draw calls.
