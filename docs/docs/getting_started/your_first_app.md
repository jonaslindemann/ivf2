# Your first Application

The quickest way to start an application of your own is the template repository
[ivf2-template](https://github.com/jonaslindemann/ivf2-template). It is a small, complete
project: a scene window with a few lit shapes, a custom shader and an ImGui panel, built with
CMake presets and vcpkg. vcpkg downloads and builds ivf2 itself, so you don't need a copy of the
ivf2 repository.

## Create the project

On GitHub, open [ivf2-template](https://github.com/jonaslindemann/ivf2-template) and click
**Use this template** to make a repository of your own from it, then clone that. Or clone the
template directly:

```bash
git clone https://github.com/jonaslindemann/ivf2-template.git my_app
cd my_app
```

## What you need

- CMake 3.24 or newer and a C++23 compiler (Visual Studio 2022 or newer, GCC 13+, Clang 17+ or
  Xcode 16+).
- [vcpkg](https://vcpkg.io), with the environment variable `VCPKG_ROOT` pointing at it (see
  [Installation](installation.md#2-install-vcpkg)).
- On Linux, the system packages listed in the template's README.

## Build and run

Windows (Visual Studio):

```bash
cmake --preset vs
cmake --build --preset vs-release
build\vs\bin\Release\ivf2_app.exe
```

Linux and macOS (Ninja):

```bash
cmake --preset release
cmake --build --preset release
./build/release/bin/ivf2_app
```

The first configure builds ivf2 and its dependencies, which takes a while; vcpkg caches the
result, so later projects start quickly. Use the `debug` preset (or `vs-debug`) for a debug
build. Visual Studio, VS Code with CMake Tools and CLion pick up the presets when you open the
folder.

## What is in it

| Path | What it is |
|------|-----------|
| `src/main.cpp` | The application: a `GLFWSceneWindow` subclass |
| `assets/` | Your data (shaders, textures, models), copied next to the program after each build |
| `CMakeLists.txt` | The build, with options for the optional ivf2 libraries |
| `vcpkg.json` | Dependencies: ivf2, and the features the options turn on |
| `vcpkg-configuration.json` | Where vcpkg finds ivf2 |
| `CMakePresets.json` | Presets `vs`, `debug` and `release` |

The application is a window class with a few overrides:

```cpp
class AppWindow : public ivfui::GLFWSceneWindow {
public:
    using GLFWSceneWindow::GLFWSceneWindow;

    int onSetup() override
    {
        auto cube = ivf::Cube::create();   // build the scene once
        add(cube);
        return 0;
    }

    void onUpdate() override { /* every frame, before drawing */ }
    void onDrawUi() override { /* ImGui panels */ }
};

int main()
{
    auto app = ivfui::GLFWApplication::create();
    app->addWindow(std::make_shared<AppWindow>(1280, 720, "ivf2 application"));
    return app->loop();
}
```

The scene window brings a camera you move with the mouse, lighting, and built-in tools; press
**?** for its keyboard shortcuts. The sphere in the template uses a shader from
`assets/shaders/`, which is reloaded when you save it, so you can edit it while the program
runs. [Basic Concepts](basic_concepts.md) explains the scene graph, and the
[examples](../examples/index.md) show most features in short programs.

## Optional libraries

The visualisation, physics, procedural generation and music libraries are switched on with
CMake options when you configure the first time:

```bash
cmake --preset vs -DAPP_WITH_PHYSICS=ON -DAPP_WITH_PROC=ON
```

| Option | Library | Header |
|--------|---------|--------|
| `APP_WITH_VIS` | [Visualisation](../visualisation/index.md) (`ivf2::vis`) | `<ivfvis/ivfvis.h>` |
| `APP_WITH_PHYSICS` | [Physics](../physics/index.md) (`ivf2::physics`) | `<ivfphysics/ivfphysics.h>` |
| `APP_WITH_PROC` | [Procedural Generation](../procedural/index.md) (`ivf2::proc`) | `<ivfproc/ivfproc.h>` |
| `APP_WITH_MUSIC` | [Music-driven scenes](../creative/music_scenes.md) (`ivf2::music`) | `<ivfmusic/ivfmusic.h>` |

Each option turns on the vcpkg feature of the same name, links the library and defines
`APP_WITH_<NAME>` for your code. After changing an option, delete the build directory
(`build/<preset>`), so vcpkg installs the new features.

## Updating ivf2

ivf2 is not in vcpkg's official registry yet; the template takes it from the ivf2 repository,
which is a vcpkg registry of its own. In `vcpkg-configuration.json`, the `baseline` of that
registry is the ivf2 commit whose version you get. To move to a newer release, set it to the
latest commit of ivf2's `main` branch:

```bash
git ls-remote https://github.com/jonaslindemann/ivf2 refs/heads/main
```

To use ivf2 in an existing project instead, see
[Installing with vcpkg](installation.md#installing-with-vcpkg) and
[Integrating with Your Project](installation.md#integrating-with-your-project).
