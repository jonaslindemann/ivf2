# Licences and third-party notices

ivf2 is licensed under the **MIT licence** ([LICENSE](LICENSE)), except for the third-party
components below, which are distributed with it under their own licences. The full licence
texts are in [LICENSES/](LICENSES/).

In SPDX terms, the distribution as a whole is `MIT AND OFL-1.1 AND Apache-2.0`: the libraries
are MIT except for the turbo colour table in ivfvis (Apache-2.0), and the installed Gidolinya font
is OFL-1.1.

| Component | Where | Licence | Built into |
|-----------|-------|---------|------------|
| ivf2 | everything not listed below | MIT | all libraries |
| Gidole font, Andreas Larsen | `data/fonts/Gidole-Regular.ttf`, embedded in `include/ivfui/ui_font.h` | MIT or OFL-1.1 (dual licensed; ivf2 uses it under MIT) | installed runtime data; ImGui font |
| Gidolinya font, Andreas Larsen | `data/fonts/Gidolinya-Regular.otf` | OFL-1.1 (`data/fonts/License.txt`) | installed runtime data |
| turbo colormap, Google LLC | colour table in `src/ivfvis/colormap_data.cpp` (via matplotlib) | Apache-2.0 | `ivfvis` |
| ImGuiFileDialog, Stephane Cuillerdier | `examples/assimp1/ImGuiFileDialog.*` | MIT (in the files) | the `assimp1` example only |

Libraries that ivf2 depends on but does not include (GLFW, glad, glm, Dear ImGui, Assimp,
FreeType, stb, nlohmann-json, miniaudio, RtMidi, ReactPhysics3D, ...) come from vcpkg or the
system, each with its own licence.

## Python wheels

The Python package `ivf2` on PyPI is built with the libraries above linked into one extension
module, so a wheel contains them (the source distribution does not). Each wheel carries their
licence texts in the folder `ivf2/licenses/` of the installed package: the copyright file of every
vcpkg port installed for the build (`python/CMakeLists.txt` copies them and stops if one is
missing, so the list follows what is really built) and nanobind's licence. In a wheel:

| Library | Licence |
|---------|---------|
| GLFW, zlib, minizip, ReactPhysics3D | Zlib |
| glad, glm, Dear ImGui, ImPlot, nlohmann-json, cgltf, miniz, pugixml, RapidJSON, Brotli, kuba zip, stb, miniaudio | MIT (stb and miniaudio: MIT or public domain) |
| Assimp, poly2tri, nanobind | BSD-3-Clause |
| Clipper (polyclipping), UTF8-CPP | BSL-1.0 |
| FreeType | FreeType License (FTL) |
| libpng | libpng-2.0 |
| bzip2 | bzip2-1.0.6 |
| Khronos headers (OpenGL, EGL registries) | Apache-2.0, MIT |

The Windows wheel also contains `msvcp140.dll`, Microsoft's C++ runtime, under the Visual C++
redistributable licence. Wheels are built without MIDI (RtMidi) and without the generator
library, which is never part of a wheel. The package metadata lists the SPDX expression of the
whole (`pyproject.toml`).

## The generator library (optional, LGPL-2.1-or-later)

The optional library `ivfgenerator` (CMake option `IVF2_WITH_GENERATOR`, default off) shows
meshes of the procedural geometry library *generator* (Copyright 2015 Markus Ilmola) as scene
nodes. generator is not part of ivf2: it comes from
<https://github.com/jonaslindemann/generator>, a fork of <https://github.com/ilmola/generator>
with the changes ivf2 needs, either as an installed package or, with `IVF2_FETCH_GENERATOR=ON`,
downloaded and built along with ivf2. It is licensed under the GNU Lesser General Public
License, version 2.1 or (at your option) any later version; the licence text comes with it.

ivf2's own primitives do not use generator: their meshes come from `ivf/geometry_builders.h`, an
independent implementation under the MIT licence. Until December 2026 ivf2 bundled a modified
copy of generator; that copy and its history now live in the fork.

**What this means for applications.** This applies only to programs that link
`ivf2::ivfgenerator` (or generator itself). If generator is linked statically (the default),
such a program contains the generator code, and the LGPL asks that whoever distributes it lets
its users relink it with a modified generator: for example by providing the program's object
files (or source) together with the generator source, or by building generator as a shared
library (`-DBUILD_SHARED_LIBS=ON` in the fork). The LGPL text has the details. Programs that are
not distributed (in-house use, research code) are not affected. The rest of ivf2 stays MIT and
can be used without these conditions.

## Fonts

- **Gidole** (Copyright (c) 2015 Andreas Larsen, <https://github.com/larsenwork/Gidole>):
  dual licensed under MIT and the SIL Open Font License 1.1; ivf2 uses it under MIT. It is
  ImGui's default font in ivf2 (compressed into `include/ivfui/ui_font.h`) and the default font
  of `ivf::FontManager`.
- **Gidolinya** (Copyright (c) 2015 Andreas Larsen): SIL Open Font License 1.1, text in
  `data/fonts/License.txt` and [LICENSES/OFL-1.1.txt](LICENSES/OFL-1.1.txt).

## Colormap data

The colour tables of ivfvis (`src/ivfvis/colormap_data.cpp`) are sampled from matplotlib.
viridis, magma, inferno and plasma are CC0; cividis and coolwarm are published colour maps
without licence conditions; **turbo** (Copyright 2019 Google LLC, Anton Mikhailov) is licensed
under the Apache License 2.0, [LICENSES/Apache-2.0.txt](LICENSES/Apache-2.0.txt).
