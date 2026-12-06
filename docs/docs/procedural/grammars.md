# Shape Grammars

A shape grammar builds structured models, typically buildings, by repeatedly replacing boxes
with smaller boxes: a lot becomes a building, the building's sides become facades, a facade
becomes floors, a floor tiles with windows. `ivfproc::ShapeGrammar` follows the ideas of CGA
shape (Müller et al., 2006) with rules written in C++ or JSON. The example `proc_city1` builds a
city district (blocks, lots, four kinds of buildings, parks and street trees) from one grammar;
press P to walk its streets at eye height (W A S D, drag to look around).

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
- A shape can have an **outline**: a polygon in its plane (x, z of a footprint or a box, x, y of
  a face) instead of its whole rectangle; the scope is then the polygon's bounding rectangle.
  `derive(scope, outline, symbol)` starts with one, `outline(points, symbol)` makes one in a
  rule (an L-shaped or cut-corner building on a rectangular lot). Boxes with outlines are
  prisms. The operations follow the outline: `extrude()` keeps it, `split()`, `repeat()` and
  `part()` clip it, `inset()` offsets it, `faces()` makes a side per edge, `fill()` and `roof()`
  cover it.

## Operations

| Operation | Makes |
|-----------|-------|
| `extrude(height, symbol)` | A box from a footprint |
| `split(axis, parts)` | Parts along an axis; sizes `SplitSize::units(m)`, `fraction(f)` or `fill(weight)` (a share of what is left); a part with an empty symbol is skipped |
| `repeat(axis, size, symbol)` | As many tiles of about `size` as fit, stretched to fill the scope |
| `faces({.sides, .front, .back, .left, .right, .top, .bottom})` | The faces of a box (`index()`: front 0, right 1, back 2, left 3, top 4, bottom 5); of a prism, a side per outline edge (symbol by the way it faces, `index()` the edge), then top and bottom |
| `part(offset, size, symbol)` | A box or face anywhere relative to the scope |
| `inset(amount, symbol)` | The scope shrunk on each side (a box keeps its height) |
| `derive(symbol)` | The same scope under another symbol |
| `outline(points, symbol)` | A shape with a polygon outline in the scope's plane |

Terminal operations end a branch of the derivation:

| Operation | Adds |
|-----------|------|
| `fill(material)` | The scope's geometry to `meshes[material]`: a box, a face or a footprint, textured in metres |
| `roof(type, pitch, overhang, material, gableMaterial)` | A roof on a footprint or a box's top face: `Flat` (a slab), `Gable` (ridge along the longer side), `Hip` (a pyramid on a square; on any convex outline the faces of its straight skeleton), `Shed`; outlines that are not convex, and other types on outlines, get flat roofs; gable ends and the walls under a shed roof go to `gableMaterial` |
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
  `attribute(name)`: `proc_city1` chooses a building style per lot (tower, office, house,
  terraced row) and its
  facades, windows and roofs follow it.
- `derive()` stops at `maxDepth` levels and `maxShapes` shapes (`truncated` in the result), so a
  rule that refers to itself cannot run forever.

## Occlusion

Shapes can ask whether they are hidden by other shapes: `occluder()` registers a shape's volume
(a box, or a prism with its outline), and `occlusion(distance)` tells how much of a shape lies
inside occluders registered before: `Occlusion::None`, `Partial` or `Full`. For a flat shape,
points `distance` in front of it are tested (a facade that touches the neighbouring building),
for a box points inside it; a shape's own volume does not count. Shapes are derived breadth
first, so all shapes of lower depths have registered. `proc_city1` makes every building an
occluder: floors against a neighbour (terraced houses) become blind walls, and partly hidden
floors check their tiles.

## Rules in JSON

The same rules can be written as data and loaded at run time (`ShapeGrammar::parseJson()`,
`loadJson(path, constants)`; errors name the rule and the problem). `proc_city1` has its rules
in C++ and in `assets/grammars/city.json`, chosen in its panel:

```json
{
    // Comments are allowed
    "axiom": "Lot",
    "constants": {"floor": 3.1, "tall": "floor * 6"},
    "rules": {
        "Lot": [{"extrude": "rand(2, 6) * floor", "symbol": "Mass"}],
        "Mass": [{"occluder": true}, {"faces": {"sides": "Facade", "top": "Roof"}}],
        "Facade": [{"repeat": "y", "size": "floor", "symbol": "Floor"}],
        "Floor": [{"if": "occlusion == 2", "then": {"fill": "wall"},
                   "else": {"repeat": "x", "size": 2.8, "symbol": "Tile"}}],
        "Tile": [{"split": "x", "parts": [["~", "Wall"], [1.2, "Window"], ["~", "Wall"]]}],
        "Wall": [{"fill": "wall"}],
        "Window": [{"insert": "window"}],
        "Roof": [{"choose": [{"weight": 2, "do": {"roof": "hip", "pitch": 30, "material": "roof"}},
                             {"weight": 1, "do": {"roof": "flat", "overhang": 0.3, "material": "roof"}}]}]
    }
}
```

- A rule is a list of operations (or one). Numbers can be expressions: `+ - * / % ^`,
  comparisons, `&& || !`, `sin cos tan sqrt abs floor min max pow`, `rand(lo, hi)` (the
  shape's random numbers), constants and these names: `sx`, `sy`, `sz` (the scope's size),
  `index`, `count`, `depth`, `occlusion` (0 none, 1 partial, 2 full; computed only when used)
  and attributes.
- Operations: `extrude` (+ `symbol`), `split` (an axis, `parts`: `[size, symbol]` with sizes in
  units, `"~w"` fill weights or `"'f"` fractions), `repeat` (an axis, `size`, `symbol`),
  `faces` (symbols as in C++), `part` (`offset` and `size` lists of three), `inset`, `derive`,
  `outline` (a list of `[u, v]` points), `fill`, `roof` (`flat`, `gable`, `hip`, `shed`;
  `pitch`, `overhang`, `material`, `gable`), `insert`, `occluder`, `set` (attributes: an object
  of name: value), `if` (`then`, `else`) and `choose` (options with a `weight` and `do`).
- Constants given to `parseJson()`/`loadJson()` replace the file's: application settings (the
  city's park share and tower height) reach the rules this way.
