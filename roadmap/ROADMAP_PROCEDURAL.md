# ivf2 Procedural Generation — Roadmap

A plan for bringing procedural 3D generation techniques into ivf2: noise, implicit surfaces,
terrain, scattering, grammars, tile-based and growth methods, as a library of generators that
fit the scene graph, the render queue and the examples.

Written December 2026 from a read of the ivf2 tree. Names of existing APIs were checked against
the headers listed; verify signatures before relying on them.

**Status (December 2026):** phases 1-7 done (GPU compute versions of phase 7 stay open, with
ROADMAP 3.6) (library, noise with its GLSL twin, mesh
operations, sampling, fields, `ProceduralNode`; signed distance fields with two meshers and a GPU
preview; terrain with erosion and a terrain material; scattering with procedural assets;
L-systems, space colonisation and a shape grammar; Wave Function Collapse and voxels; reaction-diffusion,
differential growth and aggregation; examples `proc_noise1`, `proc_sdf1`, `proc_sdf2`,
`proc_terrain1`, `proc_scatter1`, `proc_lsystem1`, `proc_city1`, `proc_wfc1`, `proc_voxels1`,
`proc_reaction1`, `proc_growth1`; guide section "Procedural Generation"). Decisions 1, 2, 3 and
5 are taken (see the end).

## Goals and constraints

- **Generators are GL-free functions.** Parameters and a seed in, `ivf::MeshData`, point sets
  or fields out. They need no OpenGL context, are unit-tested in `tests/` and can run on a
  worker thread. Nodes wrap them for the scene.
- **Deterministic.** The same parameters and seed give the same result on every platform, so
  the visual tests stay stable. No unseeded randomness and no wall clock (use
  `ivf::automaticSeed()` for "random" defaults, `IVF2_RANDOM_SEED` in tests).
- **MIT, written for ivf2.** Clean-room implementations from the literature; nothing ported
  from the LGPL generator library. A third-party library only by decision (see the end), from
  vcpkg, recorded in `THIRD_PARTY_NOTICES.md`.
- **Web compatible.** Everything that runs on the CPU also runs in the wasm build;
  background generation falls back to synchronous there.
- **Shown in examples.** Each phase ends with one or two `proc_*` examples, a row in
  `docs/docs/examples/index.md` (so they appear in the launcher's own hall), visual test
  references and a guide section.

## What already exists and is reused

| Need | Existing piece |
|------|----------------|
| Mesh data and nodes from it | `ivf::MeshData` (`mesh_data.h`), `MeshNode::createFromMeshData()`, `MeshNode::updateVertices()` |
| Primitive builders | `ivf::geometry` in `geometry_builders.h`: box ... torus, `lathe`, `parametric` |
| Sweeps and tubes | `extrusion_builder.h`, `extrusion_profile.h`, `path_frames.h` (rotation-minimising frames), `solid_path.h`, `tube.h` |
| Deforming meshes | Deformers (`TwistDeformer`, `BendDeformer`, `WaveDeformer`, `TurbulenceDeformer`, `RandomDeformer`, `FunctionDeformer`), `DeformerStack` |
| 2D noise | `proc_utils.h`: `noise`, `fbm`, `voronoi`, `turbulence`, `marble`, `wood` (2D only, value noise) |
| 3D noise | `FlowField` (curl noise for particles; not a general noise API) |
| Meshing a scalar field | `ivfvis::extractIsosurface()` (marching cubes, GL-free, `surface_data.cpp`) |
| Many copies | `InstanceNode`, `InstancedMeshNode`, automatic instancing in the renderer |
| Procedural textures | `ProceduralTexture` (CPU), `GpuProceduralTexture` |
| Materials for the results | `PBRMaterial` with `EnvironmentMap`, shadows, `WaterMaterial` |
| Live parameters | `PropertyInspectable` (properties shown in the scene inspector) |
| Changing geometry at runtime | `DynamicMesh` (`custom_mesh1`) |

## Layout

```
include/ivfproc/            src/ivfproc/
  noise.h                     noise.cpp            # seeded 2D/3D/4D noise, fBm, ridged, warp
  noise_glsl.h                                     # the same noise as a GLSL include string
  mesh_ops.h                  mesh_ops.cpp         # merge, weld, normals, subdivide, UVs, displace
  sampling.h                  sampling.cpp         # Poisson disk, surface sampling
  field.h                     field.cpp            # scalar fields, SDF primitives and operators
  meshing.h                   meshing.cpp          # marching cubes (moved from ivfvis), dual contouring
  terrain.h                   terrain.cpp          # height fields, erosion, chunks
  scatter.h                   scatter.cpp          # placement rules -> instances
  lsystem.h                   lsystem.cpp          # L-systems and turtle geometry
  tree.h                      tree.cpp             # space colonisation
  shape_grammar.h             shape_grammar.cpp    # split/repeat/extrude rules
  wfc.h                       wfc.cpp              # wave function collapse
  voxels.h                    voxels.cpp           # voxel grids, greedy meshing
  procedural_node.h           procedural_node.cpp  # node wrapper, parameters, async rebuild
examples/proc_*/
tests/test_ivfproc*.cpp
docs/docs/procedural/
```

Library `ivfproc` (option `IVF2_BUILD_PROC`, target `ivf2::ivfproc`, short alias `ivf2::proc`,
namespace `ivfproc`), created with `ivf2_add_library()`, depending on `ivf` only, with a vcpkg
port feature `proc` and a package component `Proc`.

---

## Phase 1 — Foundations

Everything later builds on these.

### 1.1 Library and node wrapper

- [x] `ivfproc` target, CMake option, port feature, package component, header check, CI.
- [x] `ProceduralNode` (a `MeshNode`): holds a generator and its parameters (as
      `PropertyInspectable` properties, so the scene inspector edits them), a seed, and rebuilds
      when a parameter changes. `rebuild()` runs the generator on a worker thread and swaps the
      new `MeshData` in on the next frame; synchronous under `EMSCRIPTEN` and in visual tests
      (`IVF2_EXIT_AFTER_FRAMES`), so screenshots never catch a half-built scene.
- [x] Generation statistics (time, vertices, triangles) for the examples' panels.

### 1.2 Noise

- [x] Seeded generators with their own permutation tables (no global state): gradient (Perlin)
      and simplex noise in 2D, 3D and 4D, value noise, Worley/cellular (F1, F2, F2-F1, cell id).
- [x] Fractal combinators: fBm, ridged multifractal, billow, turbulence; domain warping.
- [x] Analytic derivatives where cheap (gradient noise), for normals and erosion.
- [x] `noise_glsl.h`: the same functions as a GLSL include string, giving identical values for
      the same seed (permutation table uploaded as a small texture or uniform array), for
      `ShaderMaterial`, `GpuProceduralTexture` and vertex displacement.
- [x] Tests: ranges, determinism per seed, values pinned at fixed points (the same on MSVC, GCC
      and Clang); CPU/GLSL agreement shown side by side in `proc_noise1`
      (`IVF2_NOISE_SETTINGS=type,sum,warp` for screenshots); the GLSL compiles in the web
      shader check.
- [x] `proc_utils.h` stays as it is; its guide page points to `ivfproc` noise.

### 1.3 Mesh operations

- [x] On `MeshData`: merge, transform, weld (by distance), flip, recompute normals (by angle
      threshold for hard edges), compute tangents.
- [x] Subdivision: Loop and Catmull-Clark (on `PolyMesh`: faces of any size; quads recovered from
      the builders' triangle pairs; texture coordinates per face corner).
- [x] UV projection: planar, box (triplanar), cylindrical, spherical.
- [x] Displacement along normals by a field or noise.
- [x] Tests: area/volume changes within tolerance, closed meshes stay closed, winding kept.

### 1.4 Sampling

- [x] Poisson-disk sampling (Bridson) in 2D rectangles, in 3D boxes and on mesh surfaces
      (area-weighted, then rejection); variable radius from a density field.
- [x] Tests: minimum distance holds, counts within expected bounds, determinism.

### 1.5 Fields and meshing

- [x] `Field`: a scalar function of position with bounds (`std::function<float(glm::vec3)>`
      plus an optional gradient), sampled into a `UniformGrid`-like dense grid.
- [x] Marching cubes moved from ivfvis to the core: `ivf::marchingCubes()` on a
      `ScalarGridView` (`ivf/marching_cubes.h`); `ivfvis::extractIsosurface()` wraps it.

**Example:** `proc_noise1`: the noise types on a displaced sphere and a height-mapped plane,
with sliders for frequency, octaves, gain and warp.

**Done when:** the library builds on all CI platforms and the web, the tests pass, and
`proc_noise1` is in the launcher.

---

## Phase 2 — Implicit surfaces (signed distance fields)

- [x] SDF primitives: sphere, box, rounded box, torus, capsule, cylinder, cone, plane.
- [x] Operators: union, subtraction, intersection, and their smooth versions (polynomial smooth
      min), shell, offset; transforms; twist and bend; repetition (finite and infinite);
      displacement by noise.
- [x] Metaballs as a field.
- [x] Meshing: marching cubes with normals from the field gradient; dual contouring (sharp
      edges, from Hermite data) as a second mesher; grid sampling on all cores; adaptive
      (octree-style) resolution by merging cells within a tolerance; corners that poke into a
      cell without an inside grid point stay sharp (planes from the nearest surface points).
- [x] A node that remeshes when the SDF tree's parameters change (with the async rebuild).
- [x] Optional GPU preview: ray marching the same SDF in a fragment shader (generated GLSL
      from the SDF tree), as a fast preview before meshing.

**Examples:** `proc_sdf1` (smooth-blended shapes and metaballs edited live),
`proc_sdf2` (a sculpted object: repetition, twist and noise displacement).

*Done* (December 2026): `ivfproc::Sdf` (immutable expression trees, bounds from the tree),
`meshSdf()`/`dualContour()`, `SdfPreview` (ray marching generated GLSL, depth written, back faces
so the camera can be inside), both examples, guide page "Distance Fields", the preview's shaders
for a tree of every node kind in the web shader check.

---

## Phase 3 — Terrain

- [x] Height fields from noise (fBm, ridged, domain-warped), with stamping (plateaus, craters)
      and terracing.
- [x] Erosion: thermal (talus angle) and simple particle-based hydraulic erosion, deterministic
      per seed.
- [x] Meshing in chunks with skirts (`terrainChunks()`); level of detail by distance
      (`terrainLodChunks()`, `TerrainLodNode`).
- [x] Materials by slope and height: vertex colours (`colorizeTerrain()`) or `TerrainMaterial`,
      which chooses sand, grass, rock and snow per pixel with the phase 1 noise in GLSL (lit by
      the scene's lights with shadows; not PBR yet).
- [x] Water plane with `WaterMaterial` / `PlanarReflection` (in the example); the erosion's flow
      map darkens wet ground in `TerrainMaterial`; river water surfaces (`riverMesh()`) along a
      drainage network (`flowAccumulation()`: priority flood, steepest descent).

**Example:** `proc_terrain1`: an eroded landscape with water, under a sky and the sun's
cascaded shadows; erosion steps adjustable live.
Lighter defaults in the web build (smaller shadow maps, 129 points per side).

*Done* (December 2026): `terrain.h` (`HeightField`, noise, stamps, terraces, thermal and
hydraulic erosion, meshes, chunks, colouring), `TerrainMaterial`, `proc_terrain1`, guide page
"Terrain", the material's shaders in the web shader check.

---

## Phase 4 — Scattering

- [x] Placement from phase 1 sampling on terrain or any mesh, with rules: density field,
      slope and height ranges, minimum spacing, alignment to the normal or up, random rotation
      and scale ranges, exclusion zones.
- [x] Output to `InstanceNode`s or an `InstancedMeshNode` (one draw call per kind).
- [x] Simple procedural assets to scatter: rocks (noise-displaced icospheres), grass tufts
      (curved blade strips), bushes (blended blobs from a distance field); the phase 5 trees
      are scattered in `proc_city1`.

**Example:** `proc_scatter1`: rocks and grass on the phase 3 terrain, thousands of instances.

*Done* (December 2026): `scatter.h` (`scatter()`, `addInstances()`), `assets.h` (`rock()`,
`bush()`, `grassTuft()`), `proc_scatter1` (about 4 500 instances in nine draw calls), guide page
"Scattering". Found on the way: `erodeHydraulic()` now runs on normalised heights (in world
units it dug pits into steep terrains).

---

## Phase 5 — Grammars

- [x] L-systems: parametric and stochastic rules written as text (constants, conditions,
      weights, expressions with `rand()`), string rewriting, a 3D turtle (yaw, pitch, roll,
      push/pop, tropism), branches turned into tubes along rotation-minimising frames
      (`path_frames`; the extrusion builder's per-station scaling did not fit per-point radii),
      tapering radii (explicit or the pipe model), leaves as instanced models.
      Context-sensitive rules (`<`, `>`, `ignore:`), polygons (`{ }`, `polygonMesh()`).
- [x] Trees by space colonisation (attraction points in a crown volume), with the same tube
      output.
- [x] A small shape grammar for buildings (CGA-style): split, repeat, component split,
      extrude, part, inset, roof (flat, gable, hip, shed); rules in C++; mass models with
      windows, shop fronts and doors as instanced modules; rules also in JSON (expressions,
      `if`, `choose`, attributes); polygon outlines (prisms, clipped splits, offset insets, hip
      roofs on convex outlines); occlusion queries between shapes.

**Examples:** `proc_lsystem1` (classic plants, rules editable in a text field),
`proc_city1` (a block of buildings from a grammar, with the phase 4 scattering for trees).

*Done* (December 2026): `lsystem.h` (`LSystem`), `plant.h` (`interpret()`, `colonize()`,
`pipeModel()`, `addLeaves()`, `branchMesh()`), `leaf()` in `assets.h`, `shape_grammar.h`
(`ShapeGrammar`, `Shape`, `Scope`), `bakeInstances()` in `scatter.h`; both examples (the city:
about 40 000 shapes in 20 ms, windows, shops, doors and trees in one draw call each); guide
pages "Plants" and "Shape Grammars". Then the open items of phases 1-5: L-system contexts and
polygons, JSON rules, outlines and occlusion in the shape grammar (`proc_city1`: terraced rows,
L-shaped and cut-corner offices, rules switchable between C++ and JSON), Catmull-Clark,
adaptive dual contouring with sharp poking corners, terrain level of detail and rivers
(`proc_terrain1`, which also had an overflow that turned hydraulic erosion off), lighter web
defaults for the heavy examples (smoke test locally: city 47 to 22 s, scatter 50 to 29 s).

---

## Phase 6 — Grid and tile methods

- [x] Wave Function Collapse, overlapping (from a sample) and tiled (adjacency rules), in 2D
      and 3D, deterministic per seed, with backtracking on contradictions.
- [x] Tiles mapped to module meshes placed through instancing.
- [x] Voxel grids from fields or WFC, greedy meshing, optional smooth meshing through the
      phase 1/2 marching cubes.

**Example:** `proc_wfc1`: a 3D tile set (paths, walls, stairs) generated step by step.

*Done* (December 2026): `wfc.h` (`WfcTileSet` with sockets, turned copies, `connect()` for
sockets that fit each other (one way for vertical faces), turning vertical sockets for tiles
that must line up with the tile below, boundary sockets, periodic grids; `WfcSolver`: bitsets
of options per cell, the cell with the fewest options first with ties broken by a seeded hash
(integer heuristics, so the same grid on every platform), an undo trail for backtracking,
`restrict()`; `WfcOverlapModel` for 2D and 3D samples; `tileInstances()`), `voxels.h`
(`VoxelGrid`, `voxelize()`, `greedyMesh()`, `smoothVoxelMesh()`). Examples `proc_wfc1` (a
14 x 5 x 14 grid of 12 tiles in 39 turned copies, filled a few cells per frame) and
`proc_voxels1` (an island bent by 3D noise into overhangs, greedy meshing at about a third of
the triangles of one quad per face; a maze from a 14 x 14 sample); guide page "Tiles and
Voxels".

---

## Phase 7 — Growth and simulation

- [x] Reaction-diffusion (Gray-Scott) on a grid, to textures and to displacement.
- [x] Differential growth of curves (surfaces later).
- [x] Diffusion-limited aggregation.
- [ ] GPU compute versions of the heavier generators where OpenGL 4.3 is available (with
      ROADMAP 3.6, GPU compute); CPU versions stay for macOS and the web.

**Examples:** `proc_reaction1` (a live reaction-diffusion texture and displaced torus) and
`proc_growth1` (a folding curve on a plane or a sphere, a coral grown by aggregation).

*Done* (December 2026, apart from the GPU versions): `growth.h`. `ReactionDiffusion`
(Gray-Scott on a wrapping grid, nine-point Laplacian, seven presets, rates per cell through
`setVariation()`, `toRgba()` and bilinear `sample()`); `DifferentialGrowth` (springs towards
half the split length, smoothing, repulsion between non-neighbours through a hash grid, edges
split past `splitLength`, `setConstraint()` onto surfaces, `setGrowthRate()`, `maxPoints`) and
`curveMesh()` (tubes with rotation-minimising frames, the twist of closed curves spread along
them); `Dla` (off-lattice walkers that jump far when far from the cluster, a coarse and a fine
hash grid, drift, stickiness, planar and above-ground modes, `stalled()` when walkers no longer
reach it) and `dlaSkeleton()` (branches for `branchMesh()` with pipe-model radii). Guide page
"Growth".

---

## Shipping, per phase

- Guide section `docs/docs/procedural/` (one page per phase), example rows in the index,
  `CHANGELOG.md` entries, `ROADMAP.md` status.
- Visual test references for the new examples (from CI's `visual-tests` artifact); the
  launcher's reference changes with them.
- Port feature `proc` in step with the CMake option.

## Risks and notes

- **Determinism across compilers:** `std::uniform_*_distribution` differs between standard
  libraries. Use ivf2's own seeded generator and mapping (e.g. PCG or SplitMix with explicit
  float conversion) so GCC, Clang and MSVC give the same output.
- **Floating point in visual tests:** generators that branch on thresholds (erosion, WFC) can
  diverge between platforms; references come from Linux CI as usual, and tests use
  tolerant comparisons for counts.
- **Performance:** dense fields grow with the cube of the resolution; meshing and erosion run
  on a worker thread on the desktop. The web build is single threaded unless built with
  pthreads, so its examples use smaller defaults.
- **Overlap with ivfvis:** marching cubes and grids exist there; sharing them (decision 3)
  avoids two implementations.
- **Scope:** each phase is useful alone; phases 2-4 give the most visible results soonest.

## Decisions

1. **Location:** *Taken:* a separate `ivfproc` library.
2. **Noise:** *Taken:* own implementation (clean-room, MIT) with a GLSL twin.
3. **Marching cubes:** *Taken:* in the core `ivf` (`ivf/marching_cubes.h`).
4. **Order after phase 1:** phases 2-4 (shapes, terrain, scattering; proposed) or phase 5
   (trees, cities) first.
5. **Web:** *Taken:* synchronous generation in the browser.
6. **Python bindings (ROADMAP 3.2):** postponed behind this work, or kept as the next item.
