# Your first Application

The quickest way to start an application of your own is the template repository
[ivf2-template](https://github.com/jonaslindemann/ivf2-template). It is a small, complete
project: a scene window with a few lit shapes, a custom shader and an ImGui panel, built with
CMake presets and vcpkg. vcpkg downloads and builds ivf2 itself, so you don't need a copy of the
ivf2 repository.

## Create the project

### With the new-project script

The script `ivf2_new_project.py` (in `tools/` of the ivf2 repository) makes a project from the
template with your name in it: CMake project and program, vcpkg package, window title and
licence. It switches on the optional libraries you choose and creates a git repository with a
first commit. It needs only Python 3.9 or newer:

```bash
curl -O https://raw.githubusercontent.com/jonaslindemann/ivf2/main/tools/ivf2_new_project.py
python ivf2_new_project.py
```

Started without arguments, it opens a window if the [Python package](../python/index.md) `ivf2` is
installed (`pip install --pre ivf2`, Python 3.10 or newer) and asks its questions in the terminal
otherwise. With a project name it asks nothing:

```bash
python ivf2_new_project.py my_viewer --with vis,proc --dir ~/projects
```

| Argument | Meaning |
|----------|---------|
| `name` | Project name: letters, digits, `_` and `-`; also the folder and the program |
| `--with LIBS` | Optional libraries, comma-separated or `all` (`--list-libraries` shows them) |
| `--title`, `--description`, `--author` | Window title (default made from the name), description, name in the licence (default git's `user.name`) |
| `--dir DIR` | Folder to create the project in (default: the current one) |
| `--latest-ivf2` | Use the latest ivf2 release instead of the one the template names (see [Updating ivf2](#updating-ivf2)) |
| `--ivf2-source DIR` | Also build ivf2 from a clone (see [Developing with an ivf2 clone](#developing-with-an-ivf2-clone)) |
| `--no-git` | Don't create a git repository |
| `--gui`, `--no-gui` | Insist on the window, or never open it |
| `--template`, `--ref` | Another template repository or a local folder, and its branch, tag or commit |

If the template has changed in a way the script doesn't know yet, it stops with a message
instead of making a half-renamed project; get the latest script, or use an older template with
`--ref`.

### From GitHub

On GitHub, open [ivf2-template](https://github.com/jonaslindemann/ivf2-template) and click
**Use this template** to make a repository of your own from it, then clone that. Or clone the
template directly:

```bash
git clone https://github.com/jonaslindemann/ivf2-template.git my_app
cd my_app
```

Then rename the project yourself (see the template's README, "Making it yours").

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
(`build/<preset>`), so vcpkg installs the new features. `ivf2_new_project.py` sets the options of
the libraries you chose to `ON` in `CMakeLists.txt`, so they need no `-D` flags.

## Updating ivf2

ivf2 is not in vcpkg's official registry yet; the template takes it from the ivf2 repository,
which is a vcpkg registry of its own. In `vcpkg-configuration.json`, the `baseline` of that
registry is the ivf2 commit whose version you get. To move to a newer release, set it to the
latest commit of ivf2's `main` branch:

```bash
git ls-remote https://github.com/jonaslindemann/ivf2 refs/heads/main
```

`ivf2_new_project.py --latest-ivf2` does this when it creates the project, and also sets the
default registry's `baseline` to the vcpkg commit that ivf2 uses.

## Developing with an ivf2 clone

To work on ivf2 and an application at the same time, create the project with
`--ivf2-source <clone>` (in the window: **Also build ivf2 from a local clone**). The project
then has presets `vs-local`, `debug-local` and `release-local` that build ivf2 from the clone
together with the application, so a change in the clone is in the next build:

```bash
python ivf2_new_project.py my_app --ivf2-source ~/src/ivf2
cd my_app
cmake --preset release-local         # Windows: cmake --preset vs-local
cmake --build --preset release-local # Windows: cmake --build --preset vs-local-release
```

With these presets vcpkg installs ivf2's dependencies from the clone's own `vcpkg.json`, so they
always fit its source, and the `APP_WITH_*` options choose which of ivf2's libraries are built.
The clone's path is in `CMakeUserPresets.json`, which stays out of git: the normal presets
still take ivf2 from vcpkg, for everyone else who builds the project. In an existing project
made from the template, the same works with `-DIVF2_SOURCE_DIR=<clone>` once its
`CMakeLists.txt` has the `IVF2_SOURCE_DIR` block, which only the script adds.

To use ivf2 in an existing project instead, see
[Installing with vcpkg](installation.md#installing-with-vcpkg) and
[Integrating with Your Project](installation.md#integrating-with-your-project).
