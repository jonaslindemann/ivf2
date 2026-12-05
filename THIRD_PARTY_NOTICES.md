# Licences and third-party notices

ivf2 is licensed under the **MIT licence** ([LICENSE](LICENSE)), except for the third-party
components below, which are distributed with it under their own licences. The full licence
texts are in [LICENSES/](LICENSES/).

In SPDX terms, the source distribution as a whole is
`MIT AND LGPL-2.1-or-later AND OFL-1.1 AND Apache-2.0`. A default build (without
`IVF2_BUILD_GENERATOR`) contains no LGPL code: its libraries are MIT, its fonts OFL-1.1 and
Apache-2.0.

| Component | Where | Licence | Built into |
|-----------|-------|---------|------------|
| ivf2 | everything not listed below | MIT | all libraries |
| generator (procedural geometry), Markus Ilmola, modified for ivf2 | `include/generator/`, `src/generator/` | LGPL-2.1-or-later | the optional `generator` library (`IVF2_BUILD_GENERATOR`, default off), linked by `ivfgenerator` |
| Gidole font, Andreas Larsen | `data/fonts/Gidole-Regular.ttf`, embedded in `include/ivfui/ui_font.h` | MIT or OFL-1.1 (dual licensed; ivf2 uses it under MIT) | installed runtime data; ImGui font |
| Gidolinya font, Andreas Larsen | `data/fonts/Gidolinya-Regular.otf` | OFL-1.1 (`data/fonts/License.txt`) | installed runtime data |
| Roboto font, Google | `data/fonts/Roboto-Regular.ttf` | Apache-2.0 | installed runtime data |
| ImGuiFileDialog, Stephane Cuillerdier | `examples/assimp1/ImGuiFileDialog.*` | MIT (in the files) | the `assimp1` example only |

Libraries that ivf2 depends on but does not include (GLFW, glad, glm, Dear ImGui, Assimp,
FreeType, stb, nlohmann-json, miniaudio, RtMidi, ReactPhysics3D, ...) come from vcpkg or the
system, each with its own licence.

## generator (LGPL-2.1-or-later)

The procedural geometry library *generator* (Copyright 2015 Markus Ilmola,
<https://github.com/ilmola/generator>) is licensed under the GNU Lesser General Public License,
version 2.1 or (at your option) any later version ([LICENSES/LGPL-2.1-or-later.txt](LICENSES/LGPL-2.1-or-later.txt)).
ivf2 includes a modified copy of it, taken in November 2023. The modifications are:

- glm is the only math library: the `gml` names are aliases for glm types and functions
  (`math.hpp`, `utils.hpp`), and return-type traits use `std::declval`.
- Fixes for current compilers and warnings (`ExtrudeMesh.hpp`, `Iterator.hpp`, `LatheMesh.hpp`,
  `SubdivideMesh.hpp`, `SubdivideShape.hpp`, `ConvexPolygonMesh.cpp`, `DodecahedronMesh.cpp`).
- A new path generator, `PolyLinePath` (`PolyLinePath.hpp`, `PolyLinePath.cpp`), under the same
  licence.
- A CMake build (`src/generator/CMakeLists.txt`).

ivf2's own primitives do not use generator: their meshes come from `ivf/geometry_builders.h`, an
independent implementation under the MIT licence. generator is built only with
`IVF2_BUILD_GENERATOR=ON`, for programs that want its meshes (`ivf2::ivfgenerator`).

Modified files say so in their header; the git history of this repository records every change.
The modified source is part of every ivf2 source distribution.

**What this means for applications.** This applies only to programs built with
`IVF2_BUILD_GENERATOR=ON` that link `ivf2::ivfgenerator` (or `ivf2::generator`). ivf2's libraries
are static, so such a program contains the generator code. The LGPL then asks that whoever distributes such a program
lets its users relink it with a modified generator library: for example by providing the
program's object files (or source) together with the generator source, or by building
`generator` as a shared library (`-DBUILD_SHARED_LIBS=ON` is not supported yet). The LGPL text
has the details. Programs that are not distributed (in-house use, research code) are not
affected. The rest of ivf2 stays MIT and can be used without these conditions.

## Fonts

- **Gidole** (Copyright (c) 2015 Andreas Larsen, <https://github.com/larsenwork/Gidole>):
  dual licensed under MIT and the SIL Open Font License 1.1; ivf2 uses it under MIT. It is
  ImGui's default font in ivf2 (compressed into `include/ivfui/ui_font.h`) and the default font
  of `ivf::FontManager`.
- **Gidolinya** (Copyright (c) 2015 Andreas Larsen): SIL Open Font License 1.1, text in
  `data/fonts/License.txt` and [LICENSES/OFL-1.1.txt](LICENSES/OFL-1.1.txt).
- **Roboto** (Copyright 2011 Google Inc.): Apache License 2.0,
  [LICENSES/Apache-2.0.txt](LICENSES/Apache-2.0.txt).
