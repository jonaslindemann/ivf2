# Terrain

`ivfproc` builds landscapes in three steps: shape a height field with noise and stamps, erode it
so it looks weathered, and turn it into a mesh with a material that paints it by height and
slope. The example `proc_terrain1` does all three for an island under a sky, with reflecting
water.

```cpp
#include <ivfproc/ivfproc.h>

ivfproc::HeightField terrain(257, 257, 0.4f);     // 257 x 257 points, 0.4 apart: about 100 units

ivfproc::TerrainNoise shape;
shape.height = 30.0f;                             // peaks above valleys
shape.ridges = 0.6f;                              // 0 rolling hills ... 1 sharp ridges
shape.warp = 0.5f;                                // bent, flowing shapes
shape.island = 0.85f;                             // the edges sink into the sea
ivfproc::addNoise(terrain, ivfproc::Noise(7), shape);

std::vector<float> flow;
ivfproc::erodeHydraulic(terrain, {.droplets = 60000}, &flow);
ivfproc::erodeThermal(terrain, 20, 38.0f);

auto material = ivfproc::TerrainMaterial::create();
material->setUseWetness(true);
node->createFromMeshData(ivfproc::terrainMesh(terrain, {.wetness = flow}));
node->setMaterial(material);
```

All of it is deterministic for a seed and needs no OpenGL except the material, so the building
can run in a `ProceduralNode` job (see `proc_terrain1`).

## Height fields

A `HeightField` is a grid of heights: `width` x `depth` points, `cellSize` apart, centred on the
origin in the XZ plane. `at(i, j)` reads and writes a point, `sample(x, z)` interpolates at a
world position, `normal()` and `slope()` (0 flat, 1 vertical) describe the surface, `range()` and
`bounds()` its extent.

## Shaping

| Function | Does |
|----------|------|
| `addNoise(terrain, noise, settings)` | Adds fractal relief: fBm hills blended with ridged mountains, optionally domain-warped, optionally sinking towards the edges (an island) |
| `stampCrater(terrain, centre, radius, depth, rim)` | A bowl with a raised rim |
| `stampPlateau(terrain, centre, radius, height, falloff)` | Levels an area, blended into its surroundings |
| `terrace(terrain, step, sharpness)` | Steps: flat treads with risers, from soft to vertical |

`TerrainNoise::fractal` sets the noise (type, octaves, frequency in 1 / world units, lacunarity,
gain); its frequency decides the size of the features: 0.02 gives mountains about 50 units apart.

## Erosion

- **Hydraulic erosion** (`erodeHydraulic()`) lets raindrops run downhill. They pick up material
  where they speed up and drop it where they slow down, carving valleys, sharpening ridges and
  filling basins with sediment. `HydraulicErosion` sets the number of drops (more: deeper
  valleys; about one per point is a good start), their inertia, capacity, erosion and deposition
  rates and the brush radius. The simulation runs on the heights normalised to the field's range,
  so its strength does not depend on how high the terrain is. The optional flow map records where the water ran (0 to 1): rivers
  and gullies, used by the material.
- **Thermal erosion** (`erodeThermal()`) lets material slide down wherever the slope is steeper
  than the talus angle: cliffs crumble into screes. A few dozen iterations soften the terrain;
  the total amount of material stays the same.

Hydraulic erosion is the slow step: 60 000 drops on 257 x 257 points take about a second in a
release build. In `proc_terrain1` the number of drops scales with the resolution, so the
landscape looks alike at every resolution.

## Rivers

The flow map of the raindrops shows where water ran, but spread out: good for wet ground, too
scattered for rivers. `flowAccumulation(terrain, seaLevel)` computes a drainage network instead:
depressions are filled (priority flood), every point drains to its steepest lower neighbour,
and the area draining through each point is accumulated (0 to 1). Its channels are connected and
end at the sea or the field's edge.

`riverMesh(terrain, flow, settings)` makes water surfaces where a flow map is high:
`threshold` (or `coverage`, the share of the land with water, which adapts to any terrain),
`depth` and `minDepth` above the ground, `width` (extra points on each side at full flow),
`seaLevel` (no rivers below it) and `smoothing` of the water level. The surface reaches one
point into the banks, under the ground there, so the terrain draws its edges:

```cpp
const auto drainage = ivfproc::flowAccumulation(terrain, 0.0f);
river->createFromMeshData(ivfproc::riverMesh(terrain, drainage,
                                             {.coverage = 0.012f, .depth = 0.25f, .seaLevel = 0.05f, .width = 2.0f}));
```

## Meshes and materials

`terrainMesh(terrain, options)` makes one vertex per point with normals from the heights and
texture coordinates from 0 to 1 over the field. `options.skirt` hangs a strip down from the
edges; `options.wetness` (for example the flow map) is stored in the vertex colour's red for
`TerrainMaterial`. `terrainChunks(terrain, cells, skirt)` splits the field into square chunks
that share their borders, each with a skirt, for culling large terrains.

**Level of detail:** `terrainLodChunks(terrain, cells, levels, skirt, wetness)` makes each chunk at
several resolutions (every point, every second, every fourth, ...), and `TerrainLodNode` shows
each chunk at the level its distance from the camera asks for: level 0 nearer than
`setLodDistance()`, one level coarser for every doubling of the distance. Call `update()` with
the camera position every frame; skirts that grow with the level hide the cracks between
neighbouring chunks of different levels, and materials set on the node apply to all chunks:

```cpp
auto terrainNode = ivfproc::TerrainLodNode::create();
terrainNode->setMaterial(material);
terrainNode->setChunks(ivfproc::terrainLodChunks(terrain, 32, 4, 0.3f, flow));
add(terrainNode);
// onUpdate():
terrainNode->update(cameraManipulator()->cameraPosition());
```

`colorizeTerrain(mesh, layers)` gives the vertices colours from height and slope rules (with no
rules: sand, grass, rock and snow). `TerrainMaterial` does the same per pixel in its shader,
which looks sharp at any mesh resolution:

| Setting | Meaning |
|---------|---------|
| `setWaterLevel()`, `setSandBand()` | Sand from the water up to the band's height |
| `setSnowLine()` | Snow above it, on gentle slopes |
| `setRockSlope()` | Rock where the slope (0 flat ... 1 vertical) is steeper |
| `setDetailScale()`, `setDetailStrength()` | Noise that breaks up the layers' edges and varies their colours |
| `setUseWetness()`, `setWetStrength()` | Darker, greener ground along the flow (needs wetness in the mesh) |
| `setSandColor()` ... `setWetColor()`, `setSkyAmbient()` | Colours |

The material is lit by the scene's directional and point lights and receives their shadows. The
sea in `proc_terrain1` is a large `Plane` with `WaterMaterial` and a `PlanarReflection` at the
water level; the rivers are a glossy `PBRMaterial` reflecting the sky's environment map.
