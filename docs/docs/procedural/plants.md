# Plants

`ivfproc` grows plants in two ways. **L-systems** rewrite a string of symbols by rules and
read the result as drawing commands for a 3D turtle; they describe plants with a few lines of
rules. **Space colonisation** grows a tree towards points scattered in the shape of its crown;
it gives natural, irregular trees from a few parameters. Both produce a `PlantSkeleton` (branches
with radii, and leaf placements), which `branchMesh()` turns into tubes and the leaves into
instances. The example `proc_lsystem1` shows four L-systems, editable as text, next to a
colonised tree.

```cpp
#include <ivfproc/ivfproc.h>

auto system = ivfproc::LSystem::parse(R"(
    axiom: X
    X -> F-[[X]+X]+F[+FXL]-XL
    F -> FF
)");
if (!system)
    return -1; // system.error().message names the line
auto modules = system->derive(5, seed);

auto plant = ivfproc::interpret(*modules, {.angle = 22.5f});
ivfproc::pipeModel(plant, 0.02f);              // radii from the branching

auto wood = ivf::MeshNode::create();
wood->createFromMeshData(ivfproc::branchMesh(plant, {.sides = 8, .smoothing = 1}));
wood->setMaterial(bark);

auto leafModel = ivf::MeshNode::create();
leafModel->createFromMeshData(ivfproc::leaf(seed));
auto leaves = ivf::InstancedMeshNode::create(leafModel);
leaves->setMaterial(foliage);                  // a material with vertex colours
ivfproc::addInstances(*leaves, plant.leaves, 0.2f);
```

## L-systems

An L-system starts from an **axiom** and replaces every symbol that has a rule by the rule's
**successor**, all at once, a number of times (iterations). The text format follows *The
Algorithmic Beauty of Plants* (Prusinkiewicz and Lindenmayer):

```
# Comments start with #
r = 0.7                                   # constants: name = expression
iterations = 7                            # any constant; the example reads this one
axiom: !(0.1) F(1) A(1, 0.1)
A(l, w) : l > 0.1 -> !(w) F(l) [&(30) A(l*r, w*r)] /(137.5) A(l*0.9, w*0.8)
A(l, w) ~2 -> L(0.3)                      # weights: rules chosen at random
A(l, w) ~1 -> F(l*0.5) L(0.2)
```

- **Parametric:** a symbol carries up to six numbers, `F(1.5)`. A rule names them,
  `A(l, w)`, and its successor computes new ones: `+ - * / % ^`, comparisons, `&& || !`,
  parentheses, constants, `pi` and `sin cos tan sqrt abs floor min max pow` (radians).
- **Conditions:** `A(l, w) : l > 0.1 -> ...` applies only when the condition holds.
- **Stochastic:** when several rules match, one is chosen with probability proportional to
  the weights (`~2`, default 1); `rand(lo, hi)` gives a random number. Both come from the seed
  passed to `derive()`, so the same seed gives the same plant on every platform.
- A rule without parameter names (`F -> FF`) matches the symbol with any parameters.
- **Context-sensitive:** `A(a) < B(b) > C(c) : a < c -> B(a + b)` applies only where `B` has
  `A` before it and `C` after it (either side may be left out; the contexts' parameter names can
  be used too). Contexts follow the branching structure: to the left, side branches (`[...]`)
  are skipped and a branch's start leads to the module it grows from; to the right, side
  branches are skipped and the end of a branch stops the match. An `ignore: +-F` line lists
  symbols that contexts skip (turtle turns, say). Where a rule with a matching context exists,
  rules without one are not used; signals passing along a branch are written this way.

`derive()` returns an error when the string grows beyond a limit (rules that explode);
`parse()` errors name the line. `step()` does a single rewriting step.

## The turtle

`interpret()` reads the modules as commands for a turtle that starts at the origin heading up
(+Y):

| Symbol | Command (parameter, default) |
|--------|------------------------------|
| `F` | Move forward drawing a branch segment (length, `step`) |
| `f` | Move forward without drawing |
| `+` `-` | Turn left / right (degrees, `angle`) |
| `&` `^` | Pitch down / up |
| `\` `/` | Roll left / right |
| `|` | Turn around |
| `$` | Roll until the turtle's left points sideways (horizontal) |
| `[` `]` | Start a side branch / return to where it started |
| `!` | Set the radius, or multiply it by `radiusFactor` |
| `"` | Multiply the step by the parameter or `stepFactor` |
| `L` | A leaf (size, `leafSize`) |
| `{` `}` | Start / end a polygon (a leaf or petal shape); inside, `F`, `f` and `G` move without drawing a branch and add a vertex |
| `.` | Add the turtle's position to the polygon |

Polygons start at the turtle's position and are collected in `PlantSkeleton::polygons`;
`polygonMesh(plant)` triangulates them (any simple polygon, by ear clipping) into one mesh
facing the sky, for leaves drawn by the rules themselves:

```
axiom: [L]
L -> { -(30) f(0.5) +(60) f(0.5) +(120) f(0.5) +(60) f(0.5) }   # a diamond
```

Other symbols are ignored, so rules can use any letters for growing parts. `drawSymbols` adds
symbols that draw like `F`. `tropism` and `tropismStrength` bend branches towards a direction
as they grow: `(0, -1, 0)` lets them droop under their weight.

## Space colonisation

```cpp
auto crown = ivfproc::ellipsoidPoints({0.0f, 5.0f, 0.0f}, {2.5f, 2.0f, 2.5f}, 800, seed);
ivfproc::ColonizationSettings growth;
growth.influenceRadius = 2.0f;   // points this close pull on a branch tip
growth.killRadius = 0.4f;        // points this close are reached and removed
growth.segmentLength = 0.15f;
auto tree = ivfproc::colonize(crown, growth);
ivfproc::addLeaves(tree, {.maxRadius = 0.03f, .spacing = 0.12f});
```

The trunk grows from `root` along `trunkDirection` until it reaches the points; then every
branch node grows towards the average direction of the points closest to it, and points
are removed as branches reach them, until none is left or none can be reached (Runions,
Lane and Prusinkiewicz, 2007). The crown's shape is the point cloud's shape: an ellipsoid, a
cone, or any points, for example sampled inside a [distance field](sdf.md). `tropism` is
added to each growth direction (upwards for upright trees). The radii come from
`pipeModel()`.

## Radii, tubes and leaves

- `pipeModel(plant, tipRadius, exponent)` sets radii from the branching: tips have
  `tipRadius`, and where branches meet r^e of the parent is the sum of the children's r^e
  (Leonardo's rule; exponents of 2 to 3 look natural).
- `branchMesh()` sweeps a circle along each branch with rotation-minimising frames: fewer sides
  on thin branches (`sides`, `minSides`), Catmull-Rom smoothing between points (`smoothing`),
  nearly straight runs merged, tips closed, thin branches left out (`minRadius`). Texture u goes
  around, v along the branch.
- `addLeaves()` puts leaves along branches thinner than `maxRadius` and at their tips, at
  random angles, facing the sky, drooping if asked. `leaf()` is a leaf model; L-system plants
  place leaves with `L`.
- Leaves are `ScatterInstance`s, like [scattering](scatter.md) results: `addInstances()` puts
  them in an `InstancedMeshNode`, and `bakeInstances()` merges them into one mesh, to instance a
  whole tree (`proc_city1` does this for its street trees).
