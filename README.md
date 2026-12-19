# Interactive Visualisation Framework - Ivf++ 2

[![Build](https://github.com/jonaslindemann/ivf2/actions/workflows/build.yml/badge.svg)](https://github.com/jonaslindemann/ivf2/actions/workflows/build.yml)
[![CodeQL](https://github.com/jonaslindemann/ivf2/actions/workflows/codeql-analysis.yml/badge.svg)](https://github.com/jonaslindemann/ivf2/actions/workflows/codeql-analysis.yml)
[![Docs](https://github.com/jonaslindemann/ivf2/actions/workflows/docs.yml/badge.svg)](https://github.com/jonaslindemann/ivf2/actions/workflows/docs.yml)

Lightweight scene graph library and wrapper over modern OpenGL. 

**[Run the examples in your browser](https://jonaslindemann.github.io/ivf2/web/)** - the same
C++ code compiled to WebAssembly, rendering with WebGL 2.

![alt text](docs/docs/images/logo.png "Logo")

## Features

- **Modern OpenGL wrapper** with scene graph architecture
- **Rendering** - PBR materials with image-based lighting, HDR with tone mapping, cascaded,
  point and spot light shadows with soft edges, SSAO and screen-space reflections, and a render
  queue with culling and automatic instancing
- **Modern CMake build** - presets, automatic vcpkg detection, `find_package(ivf2)` / FetchContent support
- **Unified library target** (`ivf2::ivf2`) for easy integration
- **Automatic asset management** - shaders, fonts, and models copied automatically
- **Cross-platform** - Windows, Linux, and macOS support
- **Runs in the browser** - the preset `wasm` builds applications as web pages with
  Emscripten and WebGL 2 (ImGui panels and `ivfvis` included); CI tests every example in
  headless Chrome and publishes them as [live examples](https://jonaslindemann.github.io/ivf2/web/)
- **Scientific visualisation** (`ivf2::ivfvis`) - data on grids and at points shown as point
  clouds, isosurfaces, slices, glyphs, streamlines and volumes, with colormaps, colour bars, 3D
  axes, readers for CSV, NumPy and VTK files, and 2D plots with ImPlot
- **Rigid-body physics** (`ivf2::ivfphysics`) - bodies on scene nodes with fixed steps and
  interpolation, shapes from nodes, compound shapes, raycasts, contact and trigger events,
  joints with limits, motors and break thresholds, dragging and throwing with the mouse
- **Python** - `pip install --pre ivf2`: scenes, NumPy arrays as data, figures and notebooks,
  `ivf2.vis`, `ivf2.physics` and `ivf2.proc`
  ([guide](https://interactive-visualisation-framework-2.readthedocs.io/en/latest/python/))
- **Music-driven scenes** (`ivf2::ivfmusic`) - song playback as the master clock, bar-keyed automation with live reload, note events from Renoise songs, presentation mode and frame export
- **Rich examples** demonstrating lighting, animations, physics, UI, and more - see the
  [Example Gallery](https://interactive-visualisation-framework-2.readthedocs.io/en/latest/examples/gallery/),
  or run them [in your browser](https://jonaslindemann.github.io/ivf2/web/)

# Documentation

Documentation for Ivf++ can be found at https://interactive-visualisation-framework-2.readthedocs.io/en/latest/. The documentation is generated from the source code and is available in the **docs** folder.

# Getting Started

**Starting an application?** Use the template repository
[ivf2-template](https://github.com/jonaslindemann/ivf2-template) (**Use this template** on
GitHub): a ready-to-build project with CMake presets in which vcpkg fetches and builds ivf2, so
you don't need this repository. `tools/ivf2_new_project.py` makes a project from it with your
name and the optional libraries you choose (a window with the Python package `ivf2`, otherwise
questions or command-line options). See
[Your first Application](https://interactive-visualisation-framework-2.readthedocs.io/en/latest/getting_started/your_first_app/).

To build ivf2 itself and run its examples:

## 1. Clone the repository

```bash
git clone https://github.com/jonaslindemann/ivf2.git
cd ivf2
```

## 2. Install vcpkg

Ivf++ uses vcpkg for dependency management. Installation instructions for your platform can be found here:

https://learn.microsoft.com/sv-se/vcpkg/get_started/overview

The build system automatically detects vcpkg - no manual configuration needed!

## 3. Build the library

See the [Building ivf2](#building-ivf2) section below for detailed instructions.

# Building ivf2

## Prerequisites

1. **CMake** 3.24 or higher (3.26+ recommended)
2. **vcpkg** package manager
3. **Compiler** with C++23 support (`std::expected`):
   - Windows: Visual Studio 2022 or 2026
   - Linux: GCC 12+ or Clang 15+
   - macOS: Xcode 15+ / Apple Clang
4. **Ninja** (optional, recommended on Linux/macOS)

## vcpkg

Dependencies are declared in `vcpkg.json` (manifest mode, pinned with a `builtin-baseline`) and
installed automatically during configuration. The build finds vcpkg in this order:

1. `-DCMAKE_TOOLCHAIN_FILE=...` if given
2. The `VCPKG_ROOT` environment variable (recommended)
3. Common locations: `c:/vcpkg`, `e:/vcpkg` (Windows), `~/vcpkg`, `/usr/local/vcpkg`, `/opt/vcpkg`
4. The vcpkg bundled with Visual Studio, as a last resort

## Quick start with presets

```bash
cmake --list-presets              # show available presets

# Windows (Visual Studio)
cmake --preset vs
cmake --build --preset vs-debug
cmake --build --preset vs-release
ctest --preset vs-debug

# Linux / macOS (Ninja)
cmake --preset release            # or: debug, ninja (multi-config)
cmake --build --preset release
ctest --preset release
```

Each preset builds into `build/<preset>/`. Personal tweaks belong in a `CMakeUserPresets.json`
(ignored by git).

Without presets, the usual commands work too:

```bash
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

## Build options

| Option | Default | Description |
|--------|---------|-------------|
| `IVF2_BUILD_EXAMPLES` | ON (top level) | Build the example programs |
| `IVF2_BUILD_TESTS` | ON (top level) | Build the CTest unit tests |
| `IVF2_VISUAL_TESTS` | OFF | Visual regression tests: render the examples and compare with reference images (`ctest -L visual`) |
| `IVF2_BUILD_MUSIC` | ON | Build `ivfmusic` (music-driven scenes) |
| `IVF2_WITH_RENOISE` | ON | Renoise song (.xrns) support in ivfmusic (miniz, pugixml) |
| `IVF2_WITH_ASSIMP` | ON | Model loading (`ivf::ModelLoader`) with assimp |
| `IVF2_WITH_FREETYPE` | ON | Text rendering (`ivf::TextNode`) with FreeType |
| `IVF2_WITH_AUDIO` | ON | Audio playback/analysis (`ivf::AudioManager`) with miniaudio; required by ivfmusic |
| `IVF2_WITH_MIDI` | ON | MIDI input (`ivf::MidiController`) with RtMidi |
| `IVF2_WITH_IMPLOT` | ON | 2D plots in ImGui windows with ImPlot (ivfui) |
| `IVF2_BUILD_VIS` | ON | Build `ivfvis` (scientific visualisation) |
| `IVF2_WITH_VTK_XML` | ON | VTK XML file reading (.vtu, .vtp, .vti) in ivfvis (miniz, pugixml) |
| `IVF2_BUILD_PHYSICS` | ON | Build `ivfphysics` (rigid body physics, ReactPhysics3D) |
| `IVF2_WITH_GENERATOR` | OFF | Build `ivfgenerator`, which shows meshes of the [generator](https://github.com/jonaslindemann/generator) library (LGPL-2.1-or-later) as nodes |
| `IVF2_FETCH_GENERATOR` | OFF | With `IVF2_WITH_GENERATOR`: download and build generator if no installed package is found |
| `IVF2_INSTALL` | ON (top level) | Install rules and CMake package config |
| `IVF2_USE_PCH` | ON | Precompiled headers |
| `IVF2_WARNINGS` | ON (top level) | Warnings for ivf2's own code: `/W4` (MSVC), `-Wall -Wextra -Wpedantic` |
| `IVF2_WARNINGS_AS_ERRORS` | OFF | Treat those warnings as errors (`/WX`, `-Werror`) |
| `IVF2_OUTPUT_IN_SOURCE_TREE` | OFF | Legacy layout: put `bin/` and `lib/` in the source tree |

The `IVF2_WITH_*` options switch optional dependencies. Each also selects the matching vcpkg
feature, so a disabled library is not downloaded or built. With a feature off, its classes still
exist but log an error and do nothing (`ModelLoader::load` returns an error). Check what a build
supports with the macros in the generated `<ivf/config.h>` (`IVF2_HAS_ASSIMP`, ...) or with
`find_package(ivf2 REQUIRED COMPONENTS Assimp FreeType Audio Midi Music)`. The `minimal`
preset turns all of them off.

## Build output

Everything goes into the build directory:

- **Executables** and runtime data (shaders, fonts, assets): `build/<preset>/bin/`
- **Libraries**: `build/<preset>/lib/`

Multi-config generators (Visual Studio, Xcode, Ninja Multi-Config) build several configurations
into one tree and add a `<Config>` level: `build/vs/bin/Debug/`, `build/vs/bin/Release/`.
  - `ivf` - core scene graph and rendering
  - `ivfui` - windows, input, cameras, ImGui
  - `ivfmath` - spline and keyframe math
  - `ivfmusic` - music-driven scenes
  - `ivfgenerator` - meshes of the optional generator library (`IVF2_WITH_GENERATOR`, LGPL)
  - Library files are `ivf2_core` (ivf), `ivf2_ui`, `ivf2_math`, `ivf2_music`, `ivf2_vis`, `ivf2_physics` and `ivf2_generator` (`ivf2_core.lib`, `libivf2_ui.a`); debug builds add a `d` (`ivf2_cored.lib`)

# Using ivf2 in your own projects

The easiest start is the template [ivf2-template](https://github.com/jonaslindemann/ivf2-template).
It takes ivf2 from this repository, which is a vcpkg registry for its port (`versions/`); any
project can do the same in its `vcpkg-configuration.json`:

```json
{
  "default-registry": { "kind": "builtin", "baseline": "<vcpkg commit>" },
  "registries": [
    {
      "kind": "git",
      "repository": "https://github.com/jonaslindemann/ivf2",
      "baseline": "<ivf2 commit on main>",
      "packages": ["ivf2"]
    }
  ]
}
```

and `"dependencies": [{ "name": "ivf2", "features": ["physics", "vis"] }]` in its `vcpkg.json`.

Or install ivf2 from its port in this repository (`ports/ivf2/`, used as an overlay
port; features select the optional parts):

```bash
vcpkg install "ivf2[physics,vis]" --overlay-ports=<ivf2>/ports --overlay-ports=<ivf2>/overlay-ports
```

See the [installation guide](https://interactive-visualisation-framework-2.readthedocs.io/) for
the features. Then use it like any installed package (below).

All libraries are exported as `ivf2::` targets, each with a short alias; both names work in
`target_link_libraries()`:

| Target | Short alias | Library file | Contents |
|--------|-------------|--------------|----------|
| `ivf2::ivf2` | | | Everything except music, vis, physics, proc and generator |
| `ivf2::ivf` | `ivf2::core` | `ivf2_core` | Scene graph, rendering |
| `ivf2::ivfui` | `ivf2::ui` | `ivf2_ui` | Windows, input, ImGui |
| `ivf2::ivfmath` | `ivf2::math` | `ivf2_math` | Splines, keyframes |
| `ivf2::ivfmusic` | `ivf2::music` | `ivf2_music` | Music-driven scenes |
| `ivf2::ivfvis` | `ivf2::vis` | `ivf2_vis` | Scientific visualisation |
| `ivf2::ivfphysics` | `ivf2::physics` | `ivf2_physics` | Rigid-body physics |
| `ivf2::ivfproc` | `ivf2::proc` | `ivf2_proc` | Procedural generation |
| `ivf2::ivfgenerator` | `ivf2::generator` | `ivf2_generator` | generator meshes (optional) |

## As an installed package

```bash
cmake --install build/release --prefix /path/to/ivf2-install
```

```cmake
find_package(ivf2 CONFIG REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE ivf2::ivf2)
ivf2_copy_runtime_files(my_app)          # copies shaders/ and fonts/ next to my_app
```

Configure your project with the same vcpkg toolchain and add the install prefix to
`CMAKE_PREFIX_PATH`.

## As a subproject (FetchContent / add_subdirectory)

```cmake
include(FetchContent)
FetchContent_Declare(ivf2
    GIT_REPOSITORY https://github.com/jonaslindemann/ivf2.git
    GIT_TAG main)
FetchContent_MakeAvailable(ivf2)       # examples/tests are off when not top level

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE ivf2::ivf2)
ivf2_copy_runtime_files(my_app)
```

The dependencies from ivf2's `vcpkg.json` must be available to the parent project (add them
to your own manifest).

## Music-driven scenes

Link `ivf2::ivfmusic`, or use the `ivfmusic_add_executable()` helper, which also copies the
application's assets:

```cmake
ivfmusic_add_executable(my_scene SOURCES main.cpp ASSETS ${CMAKE_CURRENT_SOURCE_DIR}/assets)
```

## In the browser (WebAssembly)

With the [Emscripten SDK](https://emscripten.org) active (ivf2 is tested with 3.1.70) and Ninja
on the path:

```
cmake --preset wasm
cmake --build --preset wasm
python -m http.server -d build/wasm/bin 8000    # then open http://localhost:8000/hello_ivf.html
```

Every example except five (several windows, audio, Assimp) becomes a page in `build/wasm/bin/`.
`ivf2_web_executable(<target> ASSETS ...)` builds your own application as a page, also with an
installed ivf2 (`find_package(ivf2)`). See
[Running in the Browser](https://interactive-visualisation-framework-2.readthedocs.io/en/latest/getting_started/web/).

## Adding an example to this repository

```cmake
add_ivf2_example(my_example)                                   # uses my_example.cpp
add_ivf2_example(my_example SOURCES main.cpp utils.cpp)
add_ivf2_example(physics_demo SOURCES demo.cpp EXTRA_LIBS ivf2::ivfphysics)
```

Examples share one output directory; shaders and fonts from `data/` and the assets from `examples/assets/` are copied there once
per build.

# Troubleshooting

## vcpkg not found

If CMake can't find vcpkg, set the `VCPKG_ROOT` environment variable:

**Windows:**
```powershell
# PowerShell
$env:VCPKG_ROOT = "C:\path\to\vcpkg"

# CMD
set VCPKG_ROOT=C:\path\to\vcpkg
```

**Linux/macOS:**
```bash
export VCPKG_ROOT=/path/to/vcpkg
```

Or specify it directly when configuring:
```bash
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake
```

## Build fails with "cannot find library"

Make sure you're using a C++23 compiler and the same vcpkg triplet for ivf2 and your
application. On Windows, the `vs` preset picks the newest installed Visual Studio.

## Examples can't find shaders or assets

Inside this repository, use `add_ivf2_example`. In your own project, call
`ivf2_copy_runtime_files(<target> [ASSETS <dirs...>])` so shaders, fonts and your assets are
copied next to the executable.

## Library naming (Debug vs Release)

- Library files are named `ivf2_core.lib` (target `ivf2::ivf`), `ivf2_ui.lib` (`ivf2::ivfui`), `ivf2_math.lib` (`ivf2::ivfmath`), etc.
- Debug builds append 'd': `ivf2_cored.lib`, `ivf2_uid.lib`, etc.
- The unified `ivf2::ivf2` target handles this automatically - no need to specify different libraries for different configurations.

# License

ivf2 is licensed under the MIT licence ([LICENSE](LICENSE)), with a font under the OFL and the
turbo colormap of ivfvis under the Apache 2.0 licence. The optional `ivfgenerator` library uses the procedural geometry library
[generator](https://github.com/jonaslindemann/generator), which is not part of ivf2 and is
**LGPL-2.1-or-later**. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for all licences and
for what the LGPL asks of programs that use generator.

# Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for building, coding conventions and the release process,
and [CHANGELOG.md](CHANGELOG.md) for the changes in each version.
