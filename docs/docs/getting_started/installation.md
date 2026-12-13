# Installation

This guide will help you install and set up the ivf2 library for C++. For Python,
`pip install --pre ivf2` is enough: see [Python](../python/index.md).

## Prerequisites

- **CMake** 3.24 or higher
- **vcpkg** package manager (handles all library dependencies automatically)
- **Compiler**:
  - Windows: Visual Studio 2022 (17.x) or 2026
  - Linux: GCC 13+ or Clang 17+
  - macOS: Xcode 16+ (Apple Clang)

  ivf2 uses C++23 (`std::expected`); applications using ivf2 are compiled as C++23 too.
- **OpenGL** 3.3 or higher

All library dependencies (GLFW3, ImGui, Assimp, FreeType, stb, nlohmann-json, miniaudio, RtMidi, ReactPhysics3D, etc.) are managed automatically by vcpkg and do not need to be installed manually.

## 1. Clone the Repository

```bash
git clone https://github.com/jonaslindemann/ivf2.git
cd ivf2
```

## 2. Install vcpkg

ivf2 uses vcpkg for dependency management. Instructions for installing vcpkg can be found in the [vcpkg getting started guide](https://learn.microsoft.com/en-us/vcpkg/get_started/overview).

The build system detects vcpkg automatically in the following locations (in order):

1. An explicit `-DCMAKE_TOOLCHAIN_FILE=...`
2. `VCPKG_ROOT` environment variable *(recommended)*
3. Windows: `c:/vcpkg` or `e:/vcpkg`; Linux/macOS: `$HOME/vcpkg`, `/usr/local/vcpkg` or `/opt/vcpkg`
4. The vcpkg bundled with Visual Studio (last resort)

Dependency versions are pinned by the `builtin-baseline` in `vcpkg.json`.

Setting `VCPKG_ROOT` is the most portable approach:

**Windows (PowerShell):**

```powershell
$env:VCPKG_ROOT = "C:\path\to\vcpkg"
```

**Linux/macOS:**

```bash
export VCPKG_ROOT=/path/to/vcpkg
```

If vcpkg is in a non-standard location you can also pass the toolchain file directly:

```bash
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake
```

## 3. Configure and Build

The repository ships `CMakePresets.json`. Each preset builds into `build/<preset>/`.

### Windows (Visual Studio)

```powershell
cmake --preset vs                 # newest installed Visual Studio, x64
cmake --build --preset vs-debug
cmake --build --preset vs-release
ctest --preset vs-debug           # run the unit tests
```

Open `build/vs/ivf2.sln` to work in the IDE.

### Linux / macOS (Ninja)

```bash
cmake --preset release            # or: debug, ninja (multi-config), lib-only, minimal
cmake --build --preset release
ctest --preset release
```

Without presets the usual commands work as well:

```bash
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

vcpkg will download and compile all required dependencies on the first run. This may take several minutes depending on your internet connection and machine.

### Build options

| Option | Default | Description |
|--------|---------|-------------|
| `IVF2_BUILD_EXAMPLES` | ON (top level) | Build the example programs |
| `IVF2_BUILD_TESTS` | ON (top level) | Build the CTest unit tests |
| `IVF2_VISUAL_TESTS` | OFF | Visual regression tests: render the examples and compare with reference images (`ctest -L visual`) |
| `IVF2_BUILD_MUSIC` | ON | Build `ivfmusic` |
| `IVF2_WITH_RENOISE` | ON | Renoise (.xrns) support in ivfmusic |
| `IVF2_WITH_ASSIMP` | ON | Model loading (`ivf::ModelLoader`) with assimp |
| `IVF2_WITH_FREETYPE` | ON | Text rendering (`ivf::TextNode`) with FreeType |
| `IVF2_WITH_AUDIO` | ON | Audio playback/analysis (`ivf::AudioManager`) with miniaudio; required by ivfmusic |
| `IVF2_WITH_MIDI` | ON | MIDI input (`ivf::MidiController`) with RtMidi |
| `IVF2_WITH_IMPLOT` | ON | 2D plots in ImGui windows with ImPlot (ivfui) |
| `IVF2_BUILD_VIS` | ON | Build `ivfvis` (scientific visualisation) |
| `IVF2_WITH_VTK_XML` | ON | VTK XML file reading (.vtu, .vtp, .vti) in ivfvis (miniz, pugixml) |
| `IVF2_BUILD_PHYSICS` | ON | Build `ivfphysics` (rigid body physics, ReactPhysics3D) |
| `IVF2_WITH_GENERATOR` | OFF | Build `ivfgenerator` for the generator library (LGPL-2.1-or-later); see [Procedural Geometry](../core/procedural_geometry.md) |
| `IVF2_FETCH_GENERATOR` | OFF | With `IVF2_WITH_GENERATOR`: download and build generator if no installed package is found |
| `IVF2_INSTALL` | ON (top level) | Install rules and CMake package |
| `IVF2_USE_PCH` | ON | Precompiled headers |
| `IVF2_WARNINGS` | ON (top level) | Warnings for ivf2's own code: `/W4` (MSVC), `-Wall -Wextra -Wpedantic` |
| `IVF2_WARNINGS_AS_ERRORS` | OFF | Treat those warnings as errors (`/WX`, `-Werror`) |
| `IVF2_OUTPUT_IN_SOURCE_TREE` | OFF | Legacy layout: `bin/` and `lib/` in the source tree |

The `IVF2_WITH_*` options switch optional dependencies. Each also selects the matching vcpkg
feature, so a disabled library is not downloaded or built. With a feature off, its classes still
exist but log an error and do nothing (`ModelLoader::load` returns an error). Check what a build
supports with the macros in the generated `<ivf/config.h>` (`IVF2_HAS_ASSIMP`, ...) or with
`find_package(ivf2 REQUIRED COMPONENTS Assimp FreeType Audio Midi Music)`. The `minimal`
preset turns all of them off.

## Build Output

| Artifact     | Location                          |
| ------------ | --------------------------------- |
| Libraries    | `build/<preset>/lib/`             |
| Executables  | `build/<preset>/bin/`             |

Multi-config generators (Visual Studio, Xcode, Ninja Multi-Config) build several configurations into one tree and add a `<Config>` level, e.g. `build/vs/bin/Debug/` and `build/vs/bin/Release/`.

Library files are named `ivf2_` plus the library's short name, so they cannot clash with other packages in a shared library directory: `ivf2_core` (target `ivf2::ivf`), `ivf2_ui` (`ivf2::ivfui`), `ivf2_math`, `ivf2_music`, `ivf2_vis`, `ivf2_physics` and `ivf2_generator` (`ivf2::ivfgenerator`), for example `ivf2_core.lib` or `libivf2_ui.a`; debug builds add a `d` (`ivf2_cored.lib`). Link the CMake targets (`ivf2::ivf2`, `ivf2::core`, ...), not the file names.

Shaders and fonts from `data/shaders/` and `data/fonts/`, and the example assets from `examples/assets/`, are copied next to the examples by CMake so they work out of the box.

## Installing with vcpkg

ivf2 has a vcpkg port in `ports/ivf2/` of the repository (not yet in the official vcpkg
registry). For a new application, start from the template
[ivf2-template](https://github.com/jonaslindemann/ivf2-template) (see
[Your first Application](your_first_app.md)).

The ivf2 repository is a vcpkg registry for its port, so a project with its own `vcpkg.json`
can depend on ivf2 by adding the registry to its `vcpkg-configuration.json`:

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

The ivf2 `baseline` chooses the version: the latest commit on `main` gives the latest release.
Alternatively, use the port as an overlay port, from a project with its own `vcpkg.json` or in
classic mode:

```bash
vcpkg install ivf2 --overlay-ports=<ivf2>/ports --overlay-ports=<ivf2>/overlay-ports
vcpkg install "ivf2[physics,vis,music]" --overlay-ports=...   # with optional features
```

Add `--head` to build the latest version from `main` instead of the release the port names.
The port builds static libraries and installs the CMake package, the runtime data (`shaders/`,
`fonts/`) and the licences.

| Feature | Default | CMake option | Adds |
|---------|---------|--------------|------|
| `assimp` | yes | `IVF2_WITH_ASSIMP` | Model loading |
| `freetype` | yes | `IVF2_WITH_FREETYPE` | Text rendering |
| `implot` | yes | `IVF2_WITH_IMPLOT` | 2D plots in ImGui windows |
| `audio` | | `IVF2_WITH_AUDIO` | Audio playback and analysis |
| `midi` | | `IVF2_WITH_MIDI` | MIDI input |
| `music` | | `IVF2_BUILD_MUSIC` | `ivf2::music` (adds `audio`) |
| `renoise` | | `IVF2_WITH_RENOISE` | Renoise songs in ivfmusic (adds `music`) |
| `vis` | | `IVF2_BUILD_VIS` | `ivf2::vis` |
| `vtk-xml` | | `IVF2_WITH_VTK_XML` | VTK XML files in ivfvis (adds `vis`) |
| `physics` | | `IVF2_BUILD_PHYSICS` | `ivf2::physics` |
| `proc` | | `IVF2_BUILD_PROC` | `ivf2::proc` |

The optional generator library (`IVF2_WITH_GENERATOR`) is not a port feature; build ivf2 from
source to use it.

## Integrating with Your Project

All libraries are exported as `ivf2::` targets, each with a short alias; both names work in `target_link_libraries()`:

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

**Installed package:**

```bash
cmake --install build/release --prefix /path/to/ivf2-install
```

```cmake
find_package(ivf2 CONFIG REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE ivf2::ivf2)
ivf2_copy_runtime_files(my_app)   # shaders/ and fonts/ next to the executable
```

**FetchContent:**

```cmake
include(FetchContent)
FetchContent_Declare(ivf2 GIT_REPOSITORY https://github.com/jonaslindemann/ivf2.git GIT_TAG main)
FetchContent_MakeAvailable(ivf2)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE ivf2::ivf2)
ivf2_copy_runtime_files(my_app)
```

On Windows, `ivf2_windows_gui_executable(my_app)` links release builds (Release and MinSizeRel, or the configurations given with `CONFIGS`) as GUI programs, so starting them opens no console window; `main()` stays the entry point. Debug builds keep the console for the log, and `IVF2_LOG_FILE=path` writes the log to a file. On other platforms the function does nothing.

!!! note "Licences"
    ivf2 is MIT licensed (a font OFL, the turbo colormap of ivfvis Apache 2.0). The generator library used by the
    optional `ivfgenerator` (`IVF2_WITH_GENERATOR`, off by default) is LGPL-2.1-or-later: if
    you distribute a program that uses it, read
    [THIRD_PARTY_NOTICES.md](https://github.com/jonaslindemann/ivf2/blob/main/THIRD_PARTY_NOTICES.md)
    for what the LGPL asks of you. Installs put the notices and licence texts in
    `share/doc/ivf2/`.

In both cases your project needs the same dependencies available (use the same vcpkg toolchain and add ivf2's dependencies to your own `vcpkg.json`).

See [Your First App](your_first_app.md) for a complete getting-started example.
