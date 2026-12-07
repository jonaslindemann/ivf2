# Growth

Growth methods are small simulations that run step by step: chemicals reacting on a grid, a
curve pushing itself apart, particles sticking to a cluster. Their rules are local, but what
grows looks organic: animal markings, folded coral, frost and lightning. All three run on the
CPU, give the same result for the same seed, and can be advanced a few steps per frame to watch
them grow. The examples are `proc_reaction1` and `proc_growth1`.

## Reaction-diffusion

The Gray-Scott model has two chemicals on a grid. A is fed in everywhere, B turns A into more B
and is removed, and both diffuse, B slower than A. Depending on the feed and kill rates, B
settles into spots, stripes, mazes or keeps moving (Pearson, 1993; Sims' tutorial has a map of
the rates). `ReactionDiffusion` holds the grid, which wraps around at its edges:

```cpp
#include <ivfproc/ivfproc.h>

ivfproc::ReactionDiffusion rd(256, 128, ivfproc::grayScottPreset(ivfproc::GrayScottPreset::Coral));
rd.seedRandom(24, 5.0f, seed); // spots of B to start from
rd.step(4000);                 // or a few steps per frame
```

`GrayScottPreset` names well-known rates (coral, mitosis, spots, maze, worms, holes, waves);
`setSettings()` changes them while it runs, and `setVariation()` sets them per cell, so the
pattern changes across the grid.

Two ways to use the result:

- **As a texture:** `toRgba(low, high)` maps B to colours; upload the pixels with
  `Texture::setImage()` and use the texture as a material's albedo map. Uploading every frame
  animates it.
- **As a displacement:** `sample(uv)` gives B at texture coordinates (bilinear, wrapping). Move a
  mesh's vertices along their normals by it and recompute the normals. A torus is a good match:
  its texture coordinates wrap both ways, like the grid.

```cpp
for (std::size_t i = 0; i < mesh.positions.size(); ++i)
    mesh.positions[i] += mesh.normals[i] * (0.2f * rd.sample(mesh.texCoords[i]));
ivfproc::computeNormals(mesh);
```

## Differential growth

A curve grows when its points push away the points near them while springs hold neighbouring
points together; edges stretched past a length split in two. The curve lengthens, cannot cross
itself, and folds into the patterns of brain coral and lettuce leaves (Hoff's differential line):

```cpp
ivfproc::DifferentialGrowthSettings settings;
settings.splitLength = 0.16f;     // edges longer than this split
settings.repulsionRadius = 0.32f; // points closer than this push apart
ivfproc::DifferentialGrowth growth(circle, true, settings); // closed
growth.setConstraint([](glm::vec3 p) { return glm::vec3(p.x, 0.0f, p.z); }); // stay on the floor
growth.step(300);
node->createFromMeshData(ivfproc::curveMesh(growth.points(), true, 0.04f));
```

`setConstraint()` moves the points back onto a surface after each step: a plane for a flat
pattern, a sphere (`normalize(p - c) * r + c`) for brain coral. `setGrowthRate()` lets edges
split only where a function allows, so one side folds more. `maxPoints` stops the splitting.
`curveMesh()` draws any curve as a tube with rotation-minimising frames; on a closed curve the
leftover twist is spread along it, so the tube joins without a seam.

## Diffusion-limited aggregation

Particles start around a cluster, walk at random and stick where they first touch it. Tips catch
the walkers before they reach the inside, so the cluster grows thin branches: frost, lightning,
mineral dendrites and corals (Witten and Sander, 1981). `Dla` grows one from seed points:

```cpp
ivfproc::DlaSettings settings;
settings.radius = 0.1f;        // particle radius
settings.aboveGround = true;   // walkers that reach y = 0 start again
settings.drift = {0, -0.08f, 0}; // a slight sinking: corals grow up towards it
ivfproc::Dla dla(seeds, settings);
dla.grow(2500);
```

Walkers far from the cluster jump as far as is safe, so growing is fast. `stickiness` below 1
makes denser clusters, `planar` grows in the XZ plane. `cluster()` lists the particles in the
order they stuck with the particle each touched, so the growth can be replayed; draw them as
instanced spheres, or turn them into branches with `dlaSkeleton()`, which follows each seed
along the child with the most particles behind it and gives the branches pipe-model radii for
`branchMesh()` (see [Plants](plants.md)).

## Performance

Reaction-diffusion costs about the same for every cell and step: a 256 x 128 grid at 16 steps
per frame runs comfortably; the browser example uses a smaller grid. Differential growth and DLA
use a hash grid for their neighbour searches, so a step costs about the number of points.
