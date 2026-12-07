# Tiles and Voxels

Grid methods fill a regular grid cell by cell. **Wave Function Collapse** (WFC; Gumin, 2016)
chooses a tile for every cell so that each tile fits its neighbours, which gives coherent
structures (paths that connect, walls that close, stairs that lead somewhere) from a handful of
local rules. **Voxels** store a material per cell and turn into meshes either as blocks or as a
smooth surface. The examples are `proc_wfc1` (a 3D tile set filled step by step) and
`proc_voxels1` (a voxel island and a maze grown from a sample).

## Wave Function Collapse

Every cell starts with all tiles possible. The solver repeatedly takes the undecided cell with
the fewest options (ties broken per seed), picks one of its tiles at random by weight and
removes from its neighbours every tile that no longer fits, which may remove more further away.
When a cell runs out of options, the latest decisions are undone and the tile that led there is
excluded (backtracking), so hard tile sets still find a solution. Grids are 2D (`size.y = 1`) or
3D.

There are two ways to say what fits.

### Tiled model: sockets

A tile has a **socket** per face, in the order +X, -X, +Y, -Y, +Z, -Z. Two neighbouring faces
fit when their sockets are equal or have been connected with `connect()`. `rotations` adds the
tile turned about +Y in quarter turns (from +X towards +Z), with its sockets turned along:

```cpp
#include <ivfproc/ivfproc.h>

ivfproc::WfcTileSet tiles;
tiles.add({.name = "grass", .sockets = {"g", "g", "", "", "g", "g"}, .weight = 4.0f});
tiles.add({.name = "road", .sockets = {"r", "r", "", "", "g", "g"}, .rotations = 2});
tiles.add({.name = "bend", .sockets = {"r", "g", "", "", "r", "g"}, .rotations = 4});
tiles.add({.name = "cross", .sockets = {"r", "r", "", "", "r", "r"}, .weight = 0.5f});

ivfproc::WfcSettings settings;
settings.size = {24, 1, 24};
settings.seed = 3;
settings.boundary = {"g", "g", "", "", "g", "g"}; // roads stay inside
auto grid = ivfproc::solveTiles(tiles, settings);  // ivf::Result<WfcGrid>, an error if none found
```

`connect(a, b)` lets socket `a` on a cell's +X, +Y or +Z face fit socket `b` on the neighbour's
opposite face, and by default also the other way round. Vertical connections usually go one way
only: grass may lie below air, but air may not lie below grass:

```cpp
tiles.connect("g+", "a-", false); // a grass top below an open bottom
tiles.connect("a+", "a-", false); // air above air
```

Some tiles must line up with the tile below them, like a stair on the block that carries the
path to its foot. With `topTurns` (the +Y socket) or `bottomTurns` (the -Y socket) a vertical
socket fits only sockets of copies turned the same way.

`WfcSettings::boundary` gives the socket that the cells' outer faces must have ("" for any),
e.g. ground at the bottom and open sky at the top of a 3D grid. `periodic` wraps the grid in x
and z instead, for tiles that repeat seamlessly.

### Placing the tiles

`tileInstances(grid, tiles, origin, cellSize)` turns a grid into placements by tile name. Model
each tile's mesh centred on the origin in a unit cube; the placements move, turn and scale it
into its cell, so one `InstancedMeshNode` per tile draws the whole grid:

```cpp
for (const auto &[name, placements] : ivfproc::tileInstances(*grid, tiles, origin, 2.0f))
    ivfproc::addInstances(*nodes[name], placements);
```

### Step by step

`WfcSolver` holds the state while solving. `step()` decides one cell (and backtracks if needed),
`run(n)` up to n cells; `value(cell)` is the decided option or -1, `grid()` all of them, so the
grid can be drawn while it fills. `restrict(cell, keep)` removes options before or during the
search, e.g. to put a crossing in the middle or an entrance at the edge:

```cpp
ivfproc::WfcSolver solver(tiles, settings);
solver.restrict({12, 0, 12}, [&](int v) { return tiles.variants()[v].tile == tiles.tileIndex("cross"); });
while (solver.status() == ivfproc::WfcSolver::Status::Running)
{
    solver.run(10);        // ten cells per frame
    draw(solver.grid());
}
```

`proc_wfc1` fills a 3D grid of terraces this way: blocks with grass, path pieces whose paths must
meet, stairs that stand on a foot block and end on a path one level up, and garden walls; a
grid that fails after `maxBacktracks` restarts with the next seed.

### Overlapping model: learning from a sample

Instead of sockets, the overlapping model takes a small sample of values (colours, materials)
and cuts it into every n x n pattern (n x n x n for a 3D sample), optionally turned and mirrored.
Patterns fit next to each other where they overlap with the same values, and occur as often as
in the sample, so the output has the sample's local structure everywhere:

```cpp
std::vector<int> sample = ...; // 14 x 14 values: 1 wall, 0 floor
auto model = ivfproc::WfcOverlapModel::fromSample(sample, {14, 1, 14}, {.n = 3});
auto solver = model->solver({.size = {48, 1, 48}, .seed = 7});
if (solver.run() == ivfproc::WfcSolver::Status::Done)
    ivfproc::WfcGrid maze = model->values(solver); // a sample value per cell
```

`solveOverlapping()` does both steps. Larger patterns copy more of the sample's structure but
need more backtracking; n = 3 is the usual choice.

## Voxels

`VoxelGrid` holds a byte per voxel: 0 is empty, other values are materials. `voxelize()` fills
it from any field (voxels whose centres are inside, negative values) with a material function,
or from a solved WFC grid:

```cpp
auto island = ivfproc::voxelize(
    [&](glm::vec3 p) { return p.y - height(p.x, p.z); }, {{-20, -2, -20}, {20, 12, 20}}, 0.4f,
    [&](glm::vec3 p) { return std::uint8_t(p.y > height(p.x, p.z) - 0.6f ? 3 : 1); }); // grass, stone
```

Two meshers:

- `greedyMesh(grid, palette)` makes the faces between filled and empty voxels and merges equal
  neighbouring faces into rectangles per material and direction (greedy meshing; Lysenko, 2012).
  The result is closed, has flat normals, texture coordinates in voxel units and vertex colours
  from the palette, and usually a fraction of the triangles of one quad per face
  (`voxelFaceCount()` gives that count for comparison).
- `smoothVoxelMesh(grid, smoothing, palette)` blurs the occupancy `smoothing` times and meshes
  it with marching cubes: rounded shapes from the same voxels, coloured by the nearest voxel.

`proc_voxels1` shows an island with overhangs (a height field bent by 3D noise, which a height
field alone cannot express) in both modes, and a maze grown by the overlapping model from a
small hand-drawn sample and raised into walls with voxels.

## Determinism

The solver chooses cells by integer counts and tiles with the PCG generator of `random.h`, so a
seed gives the same grid on every platform (`tests/test_ivfproc.cpp` checks that solutions fit
and repeat).
