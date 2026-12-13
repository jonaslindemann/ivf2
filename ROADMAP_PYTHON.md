# ivf2 Python Bindings — Roadmap

A plan for using ivf2 from Python (ROADMAP 3.2): `pip install ivf2`, a scene in ten lines,
NumPy arrays as data, figures in notebooks, aimed at scientists, students and creative coders.

Written December 2026, after 2.0.0-beta.3, from a read of the ivf2 tree and of the nanobind 3.1
documentation. Phase 0 tested the assumptions marked *(to verify)* there; its findings are
in its *Done:* note.

**Status (December 2026):** phases 0 to 4 are done (see their *Done:* notes; windows on macOS are
untested), 6.1 (`ivf2.physics`) and 6.2 (`ivf2.proc`). Phase 5 (PyPI, guide) is ready in the
repository: it is done when beta.4 is on PyPI and installs on all three systems. Decisions 1, 3, 4, 5 and 7 are taken; the work follows the proposals of the
others (see the end).

## Goals and constraints

- **Ten lines to a scene.** A window, a lit scene and an orbiting camera without subclassing
  anything, and `pip install ivf2` without a compiler, CMake or vcpkg.
- **Python, not C++ in Python.** Constructors instead of `create()`, properties instead of
  getter/setter pairs, exceptions instead of `Result`, `snake_case`, keyword arguments.
- **NumPy in and out.** Every bulk array (positions, scalars, vectors, indices, images) is a
  NumPy array, checked for shape and type once at the border.
- **Never take the interpreter down.** No `exit()`, no crash at interpreter shutdown, Ctrl+C works,
  an exception in a callback is a Python traceback.
- **Figures without a visible window.** Rendering to an array works in scripts, tests and
  notebooks.
- **The C++ API stays as it is.** The bindings adapt to the library. Where the library itself has
  to change (phase 0), C++ users benefit too.
- **Tested like the rest.** Bindings are tested on all three platforms, and Python examples have
  visual references.

What it should look like:

```python
import ivf2 as ivf
import numpy as np

x, y = np.meshgrid(np.linspace(-1, 1, 64), np.linspace(-1, 1, 64), indexing="ij")
points = np.stack([x, np.sin(4 * x) * np.cos(4 * y) * 0.2, y], axis=-1).reshape(-1, 3)

win = ivf.SceneWindow(800, 600, "Hello")
win.add(ivf.Sphere(radius=0.3, position=(0, 0.8, 0), material=ivf.Material(diffuse=(1, 0.5, 0.2))))
win.add(ivf.vis.PointCloud(points, scalars=points[:, 1], colormap="viridis"))

@win.on_update
def update(dt):
    win.scene[0].rotate_y(30 * dt)

win.run()                        # or: image = win.render()   -> (600, 800, 3) uint8 array
```

## What the code says

Findings that shape the plan:

| Finding | Where | Consequence |
|---------|-------|-------------|
| Objects are made by `create()` and held by `std::shared_ptr` | all nodes, materials, data sets | Fits nanobind: `nb::new_(&Cube::create)` gives Python constructors. But virtual functions of classes bound this way cannot be overridden in Python, so nodes are not subclassed; callbacks and behaviours replace that (phase 2) |
| `Node` has `enable_shared_from_this` | `ivf/node.h` | Supported by nanobind. Raw `Node *` from picking and `onEnterNode()` comes back as a proper shared reference |
| Windows are used by overriding `onSetup()`, `onUpdate()`, ... | `ivfui/glfw_window.h`; public constructors | Windows can have a trampoline (`NB_TRAMPOLINE`) and be subclassed, with `nb::init` instead of `nb::new_` |
| Four classes have several bases: `Node`, `Effect`, `Deformer` (with `PropertyInspectable`), `GLFWSceneWindow` | `ivf/`, `ivfui/` | nanobind allows one bound base. `PropertyInspectable` is not bound as a base; a template adds its functions to the three classes |
| `exit(EXIT_FAILURE)` when GLFW, the window or GL fails | `glfw_application.cpp:113`, `glfw_window.cpp:143` and `:151` | Would kill the interpreter or the notebook kernel. Must become an error (phase 0) |
| `GLFWApplication` terminates GLFW in its destructor and releases windows first | `glfw_application.cpp` | Python objects can outlive it. Needs a defined shutdown through `atexit` (phase 1) |
| `frame()` and `pollEvents()` are public | `ivfui/glfw_application.h` | The loop can be driven from Python, IPython's event loop hook or a test |
| `readFramePixels()` is private; screenshots go to files on a background thread | `ivfui/glfw_window.h` | Rendering to an array needs a small public function (phase 0) |
| The default font is loaded from `fonts/Gidole-Regular.ttf`, relative to the working directory | `ivf/render_context.h`, `setupDefaults()` | In a wheel there is no such directory: text would be missing. Needs a resource path (phase 0). The stock shaders are embedded |
| Failures are `Result<T>`; programming errors throw | `ivf/result.h` | One type caster turns an `Error` into a Python exception |
| `DataSet` arrays are `std::span<float>` / `std::span<glm::vec3>` over `std::vector`s | `ivfvis/data_set.h` | Can be NumPy views without copies, but adding an array or resizing makes them dangle: see 3.1 |
| Grids store x fastest; `gridFromNpy()` already reads arrays as `[k][j][i]` | `ivfvis/uniform_grid.cpp`, `readers.h` | The NumPy convention exists; Python follows it (decision 5) |
| Singletons (`Logger`, `TweenManager`, `TimerManager`, ...) and ImGui's context are process-wide; the libraries are static | `ivf/`, `ivfui/` | Everything goes into **one** extension module. Several modules would each get their own copy |
| Library targets are built with `POSITION_INDEPENDENT_CODE` | `cmake/IvfTargets.cmake` | Can be linked into a Python module as they are |

## Tools

- **nanobind 3.1** (BSD-3-Clause). The vcpkg baseline has the port; a build dependency from PyPI is
  simpler for wheels (phase 0 chooses). Since 3.0 its *split mode* (`BACKEND_MODULE
  nanobind_backend`) builds one wheel per platform for Python 3.10 and later; the small backend is
  a dependency on PyPI. Without it we would build one wheel per Python version, or use the stable
  ABI from 3.12.
- **scikit-build-core** as build backend (`pip install .` runs the existing CMake build),
  **cibuildwheel** for the wheels, nanobind's stub generator for type hints.
- **NumPy** is the only runtime dependency besides the backend. Matplotlib, IPython and Pillow are
  optional and only used if present.

## Layout

```
pyproject.toml                   # scikit-build-core, cibuildwheel; at the root so "pip install ." works
python/
  CMakeLists.txt                 # nanobind_add_module(_ivf2 ...), stubs, install rules
  src/
    module.cpp                   # NB_MODULE: submodules in order, shutdown, log sink
    casters.h                    # glm <-> tuples/arrays, ivf::Result -> value or exception
    arrays.h                     # ndarray checks, spans as arrays
    properties.h                 # PropertyInspectable functions as a template
    core_*.cpp  ui_*.cpp  vis.cpp  physics.cpp  proc.cpp  midi.cpp
  ivf2/
    __init__.py                  # public names, docstrings
    window.py                    # run(), decorators, the shared application
    notebook.py                  # _repr_png_, %gui support
    vis/  physics/  proc/  midi/ # submodules re-exporting _ivf2.vis, ...
    data/fonts/                  # copied from data/ at build time
    py.typed, *.pyi
  examples/                      # hello.py, vis_*.py, ...
  tests/                         # pytest
docs/docs/python/                # guide section
```

CMake option `IVF2_BUILD_PYTHON` (default OFF, so ordinary builds do not need Python). The module
links the static `ivf2::` targets. The C++ package and the vcpkg port are not affected.

---

## Phase 0 — Groundwork in C++ and a spike

Library changes, each useful without Python, with C++ tests where they are GL-free:

1. **No `exit()`.** `GLFWApplication` and `GLFWWindow` report failures instead. The constructors
   cannot return a `Result`, so throw `std::runtime_error` with the GLFW message (decision 4).
   `glfwTerminate()` in the window's constructor goes as well: other windows may be open.
2. **Resource path.** `ivf::setResourcePath()`/`resourcePath()`: where `fonts/` is looked for when
   it is not in the working directory. Wheels set it to the package; installed C++ applications
   can use it too.
3. **Rendering to an image.** `GLFWWindow::renderToImage(includeUi = false)` draws a frame and
   returns width, height and RGB pixels, also for a hidden window; a way to create a hidden
   window in code (today only `IVF2_HIDE_WINDOWS`).

**Spike** (throw-away quality, a few days): one module with `Cube`, `Material`, `CompositeNode`
and `SceneWindow`, built as a wheel on all three CI systems and installed in a clean environment.
It answers:

- does split mode work with our compilers, and does `std::expected` build in the manylinux image
  (GCC 13 or later through a toolset) *(to verify)*;
- do vcpkg's static libraries link into the module (`x64-windows-static-md` on Windows, the default
  triplets elsewhere) without DLLs beside it *(to verify)*;
- which shared libraries the Linux wheel pulls in. RtMidi's ALSA backend links `libasound`, so
  the first wheels are built without MIDI *(to verify)*;
- the wheel's size and the build time in CI;
- does a window that is closed, garbage collected or alive at interpreter exit shut down cleanly.

**Done when** `pip install <wheel>` and a script with a rotating cube work on Windows, Linux and
macOS, and the answers are written into this file.

*Done:* (December 2026)

- **In the library:** `std::runtime_error` instead of `exit()`; `ivf/resources.h`
  (`setResourcePath()`, `findResource()`); `GLFWWindow::renderToImage()` (RGB, top row first: the
  alpha of a window's framebuffer means nothing), `setCreateHidden()`, `show()`, `hide()`. Also
  found and fixed: `TextNode` crashed when created before the window's first frame.
  `tests/test_window.cpp` covers this with the visual tests.
- **The module** in `python/` is a small version of the planned layout (materials, groups, cube,
  sphere, text, `SceneWindow` with `on_setup()`/`on_update()`, `run()`, `render()`), built by
  `pip install .`; `.github/workflows/wheels.yml` builds the wheels and tests them installed, on
  pushes to `python-*` branches.

Answers:

- **Split mode works.** One wheel per platform (`cp310-abi3`) passes the tests on Python 3.10, 3.11,
  3.12 and 3.14.
- **Linking:** the static vcpkg libraries link into the module on all platforms. The wheel builds
  use their own vcpkg tree (`build/python/vcpkg_installed`); macOS needs its own triplet
  (`python/triplets/`) for the oldest supported system, 14.0.
- **manylinux:** the code builds in `manylinux_2_28`, and auditwheel finds the result good for glibc
  2.27. No library had to be bundled (without MIDI).
- **Windows** needs `msvcp140.dll`, which Python does not ship: delvewheel bundles it.
- **Size:** 1.9 MB on Windows, 4.7 on macOS, 7.5 on Linux (22 MB unpacked, probably parts of assimp
  nobody calls: try `--gc-sections`). Build about 10 minutes on Linux without a cache.
- **Shutdown** is clean with windows open, drawn or not, closed, in a reference cycle or
  collected. Windows are destroyed by `atexit`, before GLFW. nanobind reports no leaks.
- **Overridden methods** must also be defined on the bound class, and windows are constructed as the
  trampoline class also when not subclassed (`__init__` in `window.cpp` instead of `nb::init`).
- **GIL:** `run()` releases it around whole frames, callbacks take it. Simpler than only around the
  buffer swap, and other threads run.
- **Open: windows on macOS.** GitHub's virtual Macs have no OpenGL pixel format, so there only the
  tests without OpenGL run, and window creation fails with the intended exception. Needs a try on
  a real Mac before the first release.

## Phase 1 — Core: scene, window, loop

### 1.1 Conventions and casters

- **Names:** `Cube`, `SceneWindow` (for `GLFWSceneWindow`), `snake_case` functions and arguments.
  Getter/setter pairs become properties (`node.position`, `material.diffuse_color`); functions with
  an effect beyond setting a value stay functions. Constructors take common properties as
  keywords: `Cube(size=1, position=..., material=...)`, applied by one helper for all nodes.
- **Vectors:** every `glm::vec` argument takes a tuple, list or array. Results are small NumPy
  arrays, *copies*: `node.position[0] = 1` would silently change the copy, so they are returned
  read-only, and the attempt raises an error. Matrices are 4x4 in NumPy's row-major order
  (transposed from glm).
- **Errors:** `ivf2.Error` with `code` and `message`; `FileNotFound` is also a
  `FileNotFoundError`. A failed `Texture("x.png")` raises instead of returning.
- **Enums** as Python enums; arguments also take strings where it reads better
  (`tone_mapping="aces"`).

### 1.2 What is bound

Nodes (`Node`, `TransformNode`, `CompositeNode`, `MeshNode`, `InstanceNode`, `InstancedMeshNode`, `TextNode`, `OverlayNode`), the
primitives, `Extrusion`, materials (`Material`, `PBRMaterial`, `ShaderMaterial`), `Texture`,
`EnvironmentMap`, `Skybox`, lights, camera and camera manipulator, `GltfModel` and `ModelLoader`,
the post-processing effects, window output settings (exposure, tone mapping, FXAA, MSAA),
picking (`pick()`), `Logger`.

`MeshNode.from_arrays(positions, indices, normals=None, colors=None, uvs=None)` and
`update_vertices()` are the general way in for geometry from NumPy, through `MeshData`.

Not bound: the renderer and its queue, buffers, shader management, the managers, deprecated names.
`properties()`, `get_property()` and `set_property()` (`properties.h`) reach values without a
binding of their own; `set_property()` calls `notifyPropertyChanged()`.

### 1.3 Windows and the loop

- **Two styles:** decorators on an ordinary window (`@win.on_update`, `on_key`, `on_click`,
  `on_ui`), as in the sketch above, and subclassing `SceneWindow` with `on_setup()`,
  `on_update(dt)`, ... for larger programs, close to the C++ examples.
- The application object is created on first use and hidden; `win.run()` opens the window and runs
  until all windows are closed. `ivf2.show(node)` is the one-line version.
- **GL context rule:** building a scene needs no context (the meshes are CPU data until drawn),
  but some resources (`EnvironmentMap`) do. In Python the window's context is created with the
  window and made current, so code after `SceneWindow(...)` works; using such a resource without a
  window raises an error naming the reason.
- **GIL:** callbacks hold it. `run()` releases it while waiting for the buffer swap, so Python
  threads make progress. Scene objects belong to the main thread; calls from others are not
  supported. The log sink may be called from worker threads and takes the GIL itself.
- **Ctrl+C:** `run()` calls `PyErr_CheckSignals()` every frame.
- **Exceptions in callbacks:** GLFW's callbacks are C code, which exceptions must not cross. The
  trampoline stores the exception, the loop ends and `run()` raises it. In interactive use the
  window stays open and the traceback is printed once.
- **Logging** goes to Python's `logging` (logger `ivf2`), not to `std::cout`, which notebooks
  do not show reliably.

### 1.4 Lifetime

- Windows and callbacks make reference cycles (window → callback → closure → window) that Python's
  collector cannot see through C++. Closing a window drops its callbacks and its scene; bound
  classes that store callables implement `tp_traverse`/`tp_clear`.
- An `atexit` handler closes the windows, clears the singletons that hold callables
  (`TweenManager`, `TimerManager`, log sinks) and terminates GLFW while the interpreter is
  intact. nanobind's leak warnings stay on in our tests and are turned off in released wheels.

**Done when** Python versions of `hello_ivf`, `primitives1`, `textures1`, `gltf1` and `picking1`
run from a wheel, and the pytest suite passes on three platforms.

*Done:* the scene part (December 2026), everything in 1.1 and 1.2 but picking, and logging from 1.3:

- **In the library:** `GLFWSceneWindow::prepare()` creates what a window needs before `onSetup()`;
  `SceneWindow(...)` calls it, so lights, textures and effects work in the next line.
  `ivf::GlOwner` frees OpenGL objects in their own context: Python releases them whenever it likes,
  also after the window is closed. Changed lights reach the shaders without
  `LightManager::apply()`.
- **Fields** (`bindings.h`): a property and the constructor keyword of the same name come from one
  declaration, for materials, effects and lights. `node_args.h` has the keywords of all nodes.
- **Lights** are made by the window: `add_directional_light(direction=..., cast_shadows=True)`,
  `add_point_light()`, `add_spot_light()`, `lights`, `clear_lights()`. `window.camera` is a small
  object of the bindings that keeps the window alive in a way Python's garbage collector can
  see; otherwise a script with a global window and camera ended with leaks.
- **Textures** from files (`Texture(path)`) or arrays (`Texture.from_array()`). Resources that need
  OpenGL raise `RuntimeError` without a window and belong to the window that is current
  (`make_current()`).
- **Errors** have a `code` such as `"FILE_NOT_FOUND"` (text instead of an enum); a missing file is a
  `MissingFileError`, which is both `ivf2.Error` and `FileNotFoundError`.
- **Rotation:** `euler_angles` in degrees, or `quaternion` as (x, y, z, w) like SciPy.
- **Type hints:** `_ivf2.pyi` is generated during the build; the package has `py.typed`.

*Done:* windows and events (December 2026), the rest of phase 1 (`on_ui` comes with ImGui in phase 2):

- **One name for both styles:** `on_key()` and the others are methods to override; called with a
  function, the base method keeps it, which makes it a decorator (`@window.on_key`). A class that
  overrides a method cannot use the decorator of the same name; `super().on_key(event)` does nothing.
- **Events** (`events.cpp`): setup, update, resize, close, key and its release, mouse press, release,
  move, drag, click, double click, scroll, entering and leaving a node. Objects with named values
  (`event.key`, `event.control`, `event.x`) instead of long argument lists. A click is a press and
  release in one place, because dragging moves the camera. Input meant for panels is left out.
- **Picking:** `window.pick(x, y, skip=...)` and `event.hit` return a `Hit` or `None`. `event.hit` is
  looked up when asked for.
- **In the library:** picking, hovering and the selection buffer used pointers from earlier frames;
  Python removes nodes whenever it likes, so they follow the scene now (see the changelog).
- **Lifetime:** functions added with decorators are visible to Python's garbage collector. A closed
  window disappears, drops them and is let go by the application. Its scene stays readable.
- **Several windows:** `window.show()` opens one without waiting; `run()` draws all that are open.
- **Exceptions** from events end `run()` like those of `on_update()`. Keeping the window open in
  interactive use belongs to the notebook phase.
- `ivf2.show(node, ...)`, and the example `picking1`.
- **Tests** send input through private methods (`_key()`, `_mouse_move()`, ...), since hidden windows
  get none.
- **Tests:** `test_scene.py` and `test_classes.py` need no OpenGL; `test_window.py` also runs the
  scripts in `python/examples` (`hello`, `primitives1`, `textures1`, `mesh1`, `gltf1`).

Not bound: `EdgeDetectionEffect`, an empty class in C++.

## Phase 2 — Interaction, animation, UI

- **Behaviours:** `node.add_behavior(...)` with a Python class (`on_start`, `on_update`, `on_click`);
  `Behavior` is made with its constructor and has virtual functions, so it can have a trampoline. This is
  the replacement for subclassing nodes.
- Tweens, timers, keyframes and `TimelineCamera`.
- **UI:** a module `ivf2.ui` with the widgets applications need (window, slider, checkbox, button,
  combo, colour, text, plot lines), used in `on_ui`. Packages such as imgui-bundle contain their own
  copy of ImGui with a separate context and cannot draw into our windows. On top of it,
  `win.parameters(speed=(0, 5, 1.0), wireframe=False)` makes a panel from a description.
- Keys through `Key` and `Modifiers`; `add_shortcut_help()`.

**Done when** Python versions of `animation1`, `behaviors1`, `scene_ui1` and `flow_field1` (from
NumPy) exist.

*Done:* (December 2026)

- **Behaviors** (`behaviors.cpp`): `node.add_behavior()` takes an object of a `Behavior` class or a
  function `(node, dt)`, also as a decorator. `on_click()` comes with the release, like the window's
  (C++ sends it with the press). Groups and models get the events of what is in them; that is new in
  C++, too. `SpinBehavior`, `PulseBehavior`, `HoverHighlightBehavior` and `FollowSplineBehavior` are
  bound.
- **Lifetime:** Python's garbage collector cannot see what a node in C++ holds. Closing a window
  therefore takes behaviors made in Python from the nodes in it, and the rest goes at exit.
- **Timers and animation** are Python code (`_animation.py`) and belong to a window: `after()`,
  `every()`, `tween()` and `keyframes()` work on any property of any object. The C++ `TweenManager`
  writes to references, which Python does not have, and it is driven by every open window, so with
  two windows its time runs twice as fast.
- **No `TimelineCamera`:** `window.keyframes(window.camera, "position", ...)` moves the camera.
  Looking around such a path with the mouse (`PathCameraManipulator`) and `SceneTimeline` are not
  bound.
- **`ivf2.ui`** (`ui.cpp`) is a small set of widgets, not ImGui's API. A widget returns the new value,
  so `node.visible = ui.checkbox("Visible", node.visible)` is all it takes, and `ui.changed()` is there
  for values that are expensive to set. `with` closes what was opened, also after an exception;
  calls in the wrong place are errors instead of crashes. Panels of one corner are stacked.
- **`window.parameters(speed=(0.0, 5.0, 1.0), wireframe=False)`** (`_parameters.py`) returns an object
  with the values; `on_change` is a decorator.
- **Particles:** `ParticleSystem` and `FlowField`, with positions and velocities of all particles as
  arrays.
- No `imgui.ini` is written in the working directory, so places of panels are not remembered.
- Examples: `animation1`, `behaviors1`, `scene_ui1`, `flow_field1`, and `tweening1`.

## Phase 3 — `ivf2.vis` and NumPy

The reason many will install it, so it comes early; it needs phase 1 but not phase 2.

### 3.1 Data

- `UniformGrid.from_array(a, origin=, spacing=, name=)` with arrays `(nz, ny, nx)` or
  `(nz, ny, nx, 3)`, the convention of `gridFromNpy()`; `indexing="ij"` takes `(nx, ny, nz)`.
  `PointSet(positions)`.
- `grid["temperature"] = array` copies in (float64 is converted to float32). `grid["temperature"]`
  returns a read-only copy. Writable views into the C++ vectors would be faster but dangle when an array is resized;
  `grid.update(name, array)` covers the animated case with one copy and no allocation.
- Sizes are checked against `pointCount()` with a message that names both shapes.

### 3.2 Views

`PointCloud`, `Isosurface`, `SlicePlane`, `Glyphs`, `Streamlines`, `Volume`, `Axes3D`,
`ColorBar`, `Colormap` (also from a Matplotlib colormap object if Matplotlib is installed), the
readers (CSV, `.npy`, VTK). Shortcuts such as `ivf.vis.isosurface(array, 0.5)` make a data set
and a node in one call.

Scalar fields and vector fields given as Python functions are evaluated on arrays
(`f(points) -> values`), not called once per point.

**Done when** Python versions of `vis_scalar1`, `vis_vectors1`, `vis_points1` and `vis_volume1`
exist, and updating a 64³ grid every frame keeps the display's frame rate on an ordinary laptop.

*Done:* (December 2026)

- **`ivf2.vis`** (`vis_data.cpp`, `vis_views.cpp`) is a submodule with its own type hints, like
  `ivf2.ui`.
- **Arrays:** `grid["t"] = array` converts and reorders straight into the C++ memory and reuses it, so
  there is no `grid.update()`. Any type, order or masked array works (masked values are NaN). A name
  is either scalars or vectors. `indexing="ij"` belongs to the grid, not to each call. Grids are
  placed with `origin` and `spacing`, or with `bounds`.
- **Functions** get all points `(n, 3)` in one call: `grid["t"] = f`, `VectorField(f, bounds=...)`,
  `color_vertices(mesh, f)`. A vector field made from a function is sampled once on a grid
  (`resolution`): tracing lines would call Python for every step, and a function kept by C++ would be
  invisible to the garbage collector.
- **No separate shortcuts:** the constructors take arrays, `vis.Isosurface(array, 0.5)`, and
  `scalars` is only needed if a grid has several arrays.
- **Colormaps:** the name of a colormap gives one with the range of the data, a `Colormap` is used as
  it is and can be shared. Names and objects of Matplotlib work if it is installed.
- **Setters do nothing for the value they have**, so `surface.value = ui.slider(..., surface.value)` in
  each frame costs nothing until the slider moves. After changing data, call `view.update()`.
- **`Glyphs(positions=p, vectors=v)`** needs no field; that is new in C++, too (`setVectors()`).
- `Hit.point` is the point of a `PointCloud`; `read_csv()` returns a dictionary of columns,
  `read_vtk()` a grid, points and triangles. `.npy` files are read with NumPy.
- **Speed:** assigning a 64³ array takes 0.07 ms from float64. With drawing and reading the image, a
  frame that updates such a grid took 13 ms for an isosurface of 25 000 triangles, 9 ms for a slice and
  6 ms for a volume on the development machine (not a laptop).
- Not bound: the 2D plots with ImPlot.

## Phase 4 — Notebooks and figures

- `win.render(width, height, samples)` returns an array and works without `run()`;
  `win.save("figure.png")`. A window as the last expression of a cell shows a picture
  (`_repr_png_`).
- **Interactive window beside the notebook:** `%gui ivf2` runs `frame()` and `pollEvents()` from
  IPython's event loop hook. On macOS windows need the main thread, where the kernel runs its
  cells *(to verify)*.
- `win.export_frames(...)` for animations, with a fixed time step.
- **Servers without a display** (Colab, JupyterHub, CI) need EGL or OSMesa, which is ROADMAP 3.4.
  Until then Linux servers use `xvfb-run`, as our CI does; the documentation says so.
- An interactive view inside the notebook (streamed images, or the web build) is left for later.

**Done when** a notebook with a static figure, a parameter study and an interactive window runs on
Windows, macOS and Linux with a display.

*Done:* (December 2026; Windows and Linux under Xvfb, macOS untested)

- **`render(width=None, height=None, *, samples=None, ui=False)`** resizes the window for one frame
  (`GLFWWindow::setSize()`, new in C++, also for windows the application does not run) and puts back
  size and multisampling, also after an exception. One size keeps the shape of the window. The
  operating system keeps windows within the display, so a larger image is a `ValueError` that names
  the size it got; images below the smallest window are drawn at a multiple of their size and
  averaged down. Larger images need offscreen passes (ROADMAP 3.4).
- **`save(path, width, height, *, samples, ui)`** writes PNG without Pillow (`ivf2.png(image)` gives
  the bytes, `_figures.py`), other formats through Pillow. `_repr_png_` makes a window the picture of a
  cell.
- **`frames(count, fps=30, ...)`** is a generator of images with `time_step = 1/fps` (new property;
  0 is real time), which it puts back; `export_frames(directory, count, ...)` writes them as
  `frame_00000.png`, ... and returns the paths.
- **Event loop** (`_notebook.py`): `show()` in IPython turns on the event loop `ivf2` if none is
  active, so `%gui ivf2` is rarely needed. In a kernel (ipykernel's `register_integration`) the
  kernel calls it every millisecond between messages and it draws one frame of the open windows; in
  the terminal it is an input hook that draws until a line is typed. An exception in a callback is
  printed once, and the loop goes on; the window raises it at the next call from a cell.
- **Example** `python/examples/notebook1.ipynb`: an isosurface as a figure, a study of three values
  put together with NumPy, the window beside the notebook, a large `save()` and a film. Tests
  (`test_figures.py`) run it with nbclient where Jupyter is installed, and a kernel that draws
  between cells.
- `ColorBar.colormap` takes a name, too, keeping the range of the colormap before.

## Phase 5 — Release on PyPI

- `.github/workflows/wheels.yml` with cibuildwheel: Windows x64, Linux x86-64 (manylinux), macOS
  arm64; on tags, manually and nightly with the full matrix. Windows on Arm, Linux arm64 and Intel
  Macs when asked for. Published from `release.yml` through PyPI's trusted publishing (no stored
  token), first to TestPyPI.
- Version from `CMakeLists.txt` in Python's form: 2.0.0-beta.4 is `2.0.0b4`. While ivf2 is in beta,
  `pip install ivf2` finds it only if there is no final version, otherwise with `--pre`.
- The source distribution needs vcpkg and a C++23 compiler; it is for packagers, and the
  documentation says so.
- **Licences:** the wheel contains the statically linked dependencies. `THIRD_PARTY_NOTICES.md` and
  `LICENSES/` go into it, checked against what is really linked. The LGPL generator library is never
  part of a wheel.
- Guide section "Python" (installation, first scene, NumPy, notebooks, differences from C++), an
  API page generated from the stubs, Python examples in the gallery.

**Done when** `pip install ivf2` in a clean environment runs the first script of the guide on all
three systems.

*Ready:* (December 2026; published with beta.4)

- **Workflows.** `wheels.yml` builds the sdist first (`twine check`, version checked against
  `CMakeLists.txt`) and the wheels from it, so the sdist is tested by every run; nightly when main
  changed, on `python-*` branches, by hand (optionally to TestPyPI) and from `release.yml`. The
  release checks that `vcpkg.json` and `CMakeLists.txt` agree, uploads to TestPyPI, installs
  `ivf2==<version>` from there in a clean environment on Windows, Linux and macOS (the first
  script of the guide under Xvfb on Linux, the tests without OpenGL everywhere), attaches the
  files to the GitHub release and uploads to PyPI (environment `pypi`). Trusted publishing, no
  tokens; CONTRIBUTING.md lists the publishers to register.
- **Metadata:** classifiers, URLs, the extra `notebook` (ipykernel), `ivf2.__version__`
  (Python's form) and `ivf2.__cpp_version__`. The sdist leaves out the C++ examples, assets,
  docs and tests (1.2 MB).
- **Licences:** `python/CMakeLists.txt` installs the copyright file of every vcpkg port of the
  build (27 on Windows) and nanobind's licence into `ivf2/licenses/`, and stops if one is missing;
  the licence expression lists the licences in the wheels (THIRD_PARTY_NOTICES.md, "Python
  wheels"). `test_package.py` checks them and the version.
- **Guide** section "Python" (`docs/docs/python/`): installation, first scene (a script run by
  the release), NumPy, figures and notebooks, the modules, differences from C++, examples with
  pictures (also in the Example Gallery). **API pages** generated from the stubs
  (`docs/tools/make_python_api.py`; the Wheels workflow fails when they are out of date).
- Still open: registering the trusted publishers (Jonas), a TestPyPI dry run from `wheels.yml`
  and the tag.

## Phase 6 — The other libraries

In order of expected interest, each with an example:

1. `ivf2.physics`: worlds, bodies, shapes, joints, queries. `step()` releases the GIL; contact
   events are delivered after it, as in C++.

   *Done:* (December 2026)

   - **`World`** wraps the C++ world and keeps the Python functions of its decorators `on_contact`,
     `on_trigger`, `on_joint_break` and `on_step` (visible to the garbage collector). The engine calls
     Python only for events that have functions; they get the GIL back for each call. An exception
     in one is raised by `step()` when it is over, and the other functions of that step are skipped.
   - **`world.add(node, shape=None, type=..., mass=..., ...)`**: the keywords of `BodyDesc`; without a
     shape it is `Shape.from_node()`. `remove()` takes a body or a joint. Shapes are made by `Shape.box()`
     (half extents, as `ivf2.Box`), `sphere()`, `capsule()`, `plane()`, `convex_hull(points)`,
     `triangle_mesh(positions, triangles)`, `compound(parts)` and `from_node()`; the factories take
     `offset` and `offset_rotation`, which is handy for the parts of a compound.
   - **Bodies** have properties (`position`, `quaternion` as nodes have, velocities, `mass`,
     `friction`, `category`/`collides_with`, `trigger`, ...) and `apply_force(force, at=None)`,
     `apply_impulse()`. Bodies and joints compare equal when they are the same C++ object, also after
     Python made a new wrapper (`contact.other(body) == ground`). `RigidBody::canSleep()` is new in C++.
   - **Joints:** `add_ball_socket()`, `add_hinge()`, `add_slider()`, `add_fixed()`, with `None` for the
     world; `joint.limits = (lower, upper)` or `None`, `cone_limit`, `set_motor()`.
   - **Queries** `raycast(origin, direction, skip=body or list)` and `raycast_all()`; for the mouse,
     `window.camera_ray(x, y)` (new) gives `(origin, direction)`: `world.raycast(*window.camera_ray(x, y))`.
   - **`world.attach(window, drag=True, debug=False)`** (Python, `_physics.py`) steps the world in each
     frame and drags bodies with the left mouse button through a `DragController`, blocking the camera
     meanwhile (`window.camera.blocked`, new); `throw_body()`, `draw_debug(window)`.
   - Example `physics1.py` (after `rigid_body1`); `test_physics.py` runs without OpenGL on all three
     systems in CI.
2. `ivf2.proc`: noise on arrays (`noise.fbm(points)`), SDF expressions with Python operators
   (`a | b`, `a - b`, `smooth_union(a, b, k)`), terrain, scattering, L-systems, WFC. Results convert
   to arrays.

   *Done:* (December 2026)

   - **`ivf2.MeshData`** (core) holds `ivf::MeshData`: arrays in and out (`positions`, `normals`,
     `uvs`, `colors`, `triangles`, copies that can be assigned), `+`, `bounds`. `MeshNode.from_mesh()`,
     `node.set_mesh()`, and `MeshNode()` is an empty node. The operations of `mesh_ops.h` are module
     functions as in C++ (`weld()`, `subdivide_loop()`, `displace()`, ...), in place where C++ is.
   - **Python functions are called once with all points** (`valuesAt()` in `proc.cpp`), never stored
     in C++: `mesh_field(f, bounds)`, `displace(mesh, f)`, `voxelize(f, ...)`, `scatter(density=f)`
     (a first run collects the candidates that pass the other rules, the second applies the densities;
     the result is the same as in C++, because every candidate draws the same random numbers) and
     `ReactionDiffusion.set_variation(f)`. Arrays or numbers work where a function does.
   - **`Noise`** methods take a point or any array of points `(..., d)` and return a float or an array
     `(...)`; fractal keywords `type`, `octaves`, `frequency`, `lacunarity`, `gain`. **`Sdf`** with
     `|`, `&`, `-`, `smooth_union()`; evaluated on arrays; `mesh()` (marching cubes or dual contouring);
     `SdfPreview(sdf)` ray marches it on the GPU (getters are new in C++).
   - **`HeightField.heights`** is a writable view `(depth, width)` that keeps the field alive, as is
     `VoxelGrid.voxels` `(z, y, x)`; erosion returns the flow. `TerrainMaterial` gets its properties
     from the material's uniforms. **`Placements`** (scatter, leaves, WFC tiles): arrays of positions,
     rotations, scales, `transforms` (n, 4, 4), NumPy indexing (`placements[mask]`), `add_to(node)`,
     `bake(mesh)`.
   - **Grids in NumPy order**, as decision 5: WFC `shape=(z, y, x)` and cells `(z, y, x)`; a 2D sample
     for the overlapping model is `(rows, columns)` and gives a 2D result.
   - `LSystem(text)` (errors are `ivf2.Error` with the line), `interpret()`, `Plant` (`mesh()`,
     `pipe_model()`, `add_leaves()`), `colonize()`; `ReactionDiffusion`, `DifferentialGrowth`
     (constraints to a sphere or plane, built in, as a stored Python function would run on every
     step), `Dla`. Long computations release the GIL.
   - Not bound: `ProceduralNode` (Python jobs would need the GIL on a worker thread; build meshes and
     call `set_mesh()`), `TerrainLodNode`, terrain chunks, `ShapeGrammar`, `PolyMesh`, and the
     variable-radius Poisson disk.
   - Example `proc_scatter1.py` (after the C++ example, the same scene); `test_proc.py` runs without
     OpenGL on all three systems in CI.
3. `ivf2.midi`: `win.enable_midi()` and parameters, once the ALSA question is settled.
4. `ivfmusic`: not planned; its scenes are applications in C++.

---

## Testing

- **Without GL** (most tests): casters, shapes and error messages, data sets, readers, scene
  building, reference counts and cycles (`gc`, `weakref`, subprocesses that must exit with code 0).
- **With GL:** the Linux job under Xvfb and llvmpipe, as the visual tests (the Windows and macOS
  runners have no usable OpenGL: run `python/tests` on real machines before a release); `render()` is compared
  with references. Python versions of C++ examples can use the C++ example's reference image,
  which tests the bindings against the library.
- **In subprocesses:** Ctrl+C, an exception in a callback, a window left open at exit, two
  windows, a failing GL context.
- **Types:** stubs are generated in the build and checked with a type checker over the examples.
- **Coverage of the API:** a test lists public C++ classes with no binding and compares them with a
  written list of exceptions, so new classes are not forgotten.
- Pull requests and the nightly run build the module on three platforms; pushes to `main` only on
  Linux, as today.

## Order and size

| Step | Contents | Estimate | Release |
|------|----------|----------|---------|
| 0 | C++ groundwork, spike | small | - |
| 1 | Core, window, lifetime | large | - |
| 2 | Behaviours, animation, UI | medium | - |
| 3 | `vis` and NumPy | medium | - |
| 4 | `render()`, figures, notebook event loop | small | - |
| 6.1, 6.2 | physics, proc | medium each | - |
| 5 | Wheels, guide | medium | **beta.4**, first on PyPI |
| 6.3 | midi (after the ALSA question) | small | later |

The first release covers most of the library: scenes, NumPy data, figures, physics and procedural
generation, so the guide and the API page are written once, and the bindings of physics and proc can
still change shared helpers before anyone depends on them. The wheels are built and tested on all
three platforms from phase 0 on, so waiting costs little feedback on packaging. Each step is a
branch with the full CI, as usual.

## Risks and notes

- **Compiler and wheel images.** C++23 with `std::expected` and `std::format` needs recent
  toolchains. On macOS `std::format` sets a minimum system version. The spike comes first because
  this is the assumption most likely to change the plan.
- **OpenGL where Python runs.** Remote desktops, WSL, virtual machines and servers often have
  OpenGL older than the stock shaders need. The error must say which version was found and what is
  needed.
- **Upkeep.** Every new C++ feature now has a Python side. The coverage test, generated stubs and
  the property fallback keep that small; still, count on it in each roadmap item.
- **API changes found while binding** are a benefit, but only before 2.0.0: renames go through the
  usual `[[deprecated]]` alias.
- **Performance.** Python code per node and frame is slow for thousands of nodes. The documentation
  points to `InstancedMeshNode` and arrays early.
- **macOS** runs windows only on the main thread and has OpenGL 4.1, deprecated by Apple but
  working.

## Decisions

The proposals are what the plan assumes.

1. **Binding library:** *Taken:* nanobind 3.1 in split mode, one wheel per platform for Python 3.10+
   (works, see phase 0).
2. **Where the bindings live:** in this repository under `python/`, released together with the
   library (proposed), or in their own repository.
3. **Naming style:** *Taken:* `snake_case` and properties (`node.position`), differing from the C++
   names.
4. **Failing window creation in C++:** *Taken:* throw `std::runtime_error`, a documented exception to
   the error policy (constructors cannot return a `Result`).
5. **Axis order of grids:** *Taken:* `(nz, ny, nx)` as `gridFromNpy()` and VTK files, with
   `indexing="ij"` as an option for `(nx, ny, nz)`.
6. **First release:** *Taken* (December 2026): everything but midi, as beta.4: phases 6.1 and 6.2
   come before phase 5.
7. **Package name on PyPI:** *Taken:* `ivf2`, assuming it is available (Jonas checks and reserves
   it).
