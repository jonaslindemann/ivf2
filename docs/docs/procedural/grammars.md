# Shape Grammars

A shape grammar builds structured models, typically buildings, by repeatedly replacing boxes
with smaller boxes: a lot becomes a building, the building's sides become facades, a facade
becomes floors, a floor tiles with windows. `ivfproc::ShapeGrammar` follows the ideas of CGA
shape (Müller et al., 2006) with rules written in C++. The example `proc_city1` builds a city
district (blocks, lots, three kinds of buildings, parks and street trees) from one grammar.

```cpp
#include <ivfproc/ivfproc.h>

using ivfproc::ScopeAxis, ivfproc::Shape, ivfproc::SplitSize;

ivfproc::ShapeGrammar g;
g.rule("Lot", [](Shape &s) { s.extrude(s.random().uniform(9.0f, 20.0f), "Mass"); });
g.rule("Mass", [](Shape &s) { s.faces({.sides = "Facade", .top = "Roof"}); });
g.rule("Facade", [](Shape &s) { s.repeat(ScopeAxis::Y, 3.0f, "Floor"); });
g.rule("Floor", [](Shape &s) { s.repeat(ScopeAxis::X, 2.5f, "Tile"); });
g.rule("Tile", [](Shape &s) {
    s.split(ScopeAxis::X, {{SplitSize::fill(), "Wall"}, {SplitSize::units(1.2f), "WindowColumn"}, {SplitSize::fill(), "Wall"}});
});
g.rule("WindowColumn", [](Shape &s) {
    s.split(ScopeAxis::Y, {{SplitSize::units(0.9f), "Wall"}, {SplitSize::units(1.5f), "Window"}, {SplitSize::fill(), "Wall"}});
});
g.rule("Wall", [](Shape &s) { s.fill("wall"); });
g.rule("Window", [](Shape &s) { s.insert("window"); });
g.rule("Roof", [](Shape &s) { s.roof(ivfproc::RoofType::Hip, 30.0f, 0.4f, "roof"); });

auto result = g.derive(ivfproc::Scope::footprint({0, 0, 0}, 12.0f, 10.0f), "Lot", seed);
walls->createFromMeshData(result.meshes["wall"]);
ivfproc::addInstances(*windows, result.modules["window"]);   // an InstancedMeshNode
```

## Shapes and scopes

A shape has a **scope**, an oriented box (corner `origin`, `rotation` and `size` along its local
axes), and a **symbol**. `derive()` takes the first shape and applies the rule for each symbol,
breadth first; a rule's operations make new shapes, which are derived in turn. Shapes whose
symbol has no rule are dropped. Y is up:

- A **footprint** is flat on the ground (`size.y = 0`): `Scope::footprint(corner, width, depth,
  yaw)`.
- A box's **faces** are flat scopes in their local x, y plane with +Z pointing out of the box;
  on the sides x runs to the right seen from outside and y up.

## Operations

| Operation | Makes |
|-----------|-------|
| `extrude(height, symbol)` | A box from a footprint |
| `split(axis, parts)` | Parts along an axis; sizes `SplitSize::units(m)`, `fraction(f)` or `fill(weight)` (a share of what is left); a part with an empty symbol is skipped |
| `repeat(axis, size, symbol)` | As many tiles of about `size` as fit, stretched to fill the scope |
| `faces({.sides, .front, .back, .left, .right, .top, .bottom})` | The faces of a box (`index()`: front 0, right 1, back 2, left 3, top 4, bottom 5) |
| `part(offset, size, symbol)` | A box or face anywhere relative to the scope |
| `inset(amount, symbol)` | The scope shrunk on each side (a box keeps its height) |
| `derive(symbol)` | The same scope under another symbol |

Terminal operations end a branch of the derivation:

| Operation | Adds |
|-----------|------|
| `fill(material)` | The scope's geometry to `meshes[material]`: a box, a face or a footprint, textured in metres |
| `roof(type, pitch, overhang, material, gableMaterial)` | A roof on a footprint or a box's top face: `Flat` (a slab), `Gable` (ridge along the longer side), `Hip` (a pyramid on a square), `Shed`; gable ends and the walls under a shed roof go to `gableMaterial` |
| `insert(name)` | A placement of module `name` in `modules[name]` |

A rule may use several operations, for example `fill()` a box and `faces()` it too.
Modules are modelled in a unit box: x and y in [0, 1] are stretched over the scope (a window
fills its tile); on faces, z stays in metres (a window frame stands out of the wall, the glass is
set back). Placements are `ScatterInstance`s: `addInstances()` draws each module with one
instanced draw call, however many there are.

## Choices and attributes

- `random()` gives random numbers per shape: derived from the seed and the shape's place in
  the derivation, so a seed always gives the same district, on every platform.
- `index()` and `count()` tell a shape's place among the shapes made by the same `split()`,
  `repeat()` or `faces()`: a door in the middle tile of the front, a different top floor.
- `setAttribute(name, value)` passes a value down to everything a shape makes, read with
  `attribute(name)`: `proc_city1` chooses a building style per lot (tower, office, house) and its
  facades, windows and roofs follow it.
- `derive()` stops at `maxDepth` levels and `maxShapes` shapes (`truncated` in the result), so a
  rule that refers to itself cannot run forever.
