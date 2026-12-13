# Differences from C++

The Python package wraps the same library, so the concepts and most names of the C++ guide apply.
How they are written differs:

| C++ | Python |
|-----|--------|
| `auto cube = ivf::Cube::create();` | `cube = ivf2.Cube()` |
| `cube->setPosition(glm::vec3(1, 0, 0));` | `cube.position = (1, 0, 0)` or `ivf2.Cube(position=(1, 0, 0))` |
| `cube->position()` returns `glm::vec3` | `cube.position` is a NumPy array (a copy) |
| `setMaterial()`, `setVisible()`, ... | properties in `snake_case`: `material`, `visible`, `euler_angles` |
| `ivf::ToneMapping::ACES` | `ivf2.ToneMapping.ACES` or the string `"aces"` |
| `ivf::Result<T>` (`std::expected`) | the value, or an exception: `ivf2.Error` for failures of the library, `ValueError`/`TypeError` for wrong arguments, `RuntimeError` without OpenGL |
| subclass `GLFWSceneWindow`, override `onSetup()`, `onUpdate()`, ... | `SceneWindow` with the decorators `@window.on_update`, or a subclass overriding `on_setup()`, `on_update()`, ... |
| `GLFWApplication::create()`, `app->addWindow(win)`, `app->run()` | `window.run()`; several windows: `run()` draws all open ones |
| `ivfui::UiWindow` subclasses with ImGui calls | `@window.on_ui` with `ivf2.ui` widgets, or `window.parameters()` |
| `std::vector<glm::vec3>`, raw arrays | NumPy arrays `(n, 3)` |
| `ivfvis::`, `ivfphysics::`, `ivfproc::` | `ivf2.vis`, `ivf2.physics`, `ivf2.proc` |

## What is different by design

- **Nodes are not subclassed.** Nodes are made by the library's factories, so their virtual
  functions cannot be overridden in Python. Behaviours (`ivf2.Behavior` subclasses) and the
  window's events do what a subclass would.
- **One window class.** `SceneWindow` is C++'s `GLFWSceneWindow` with its scene, camera, lights,
  effects and tools. The low-level `GLFWWindow` with your own drawing code is C++ only.
- **Properties instead of getter/setter pairs,** and keyword arguments for everything that C++
  sets after `create()`. A property that returns an array gives a copy; assign the whole value
  to change it.
- **Functions receive arrays.** Where C++ takes a function of one point (fields, densities,
  colour rules), Python's is called once with all points, `(n, 3)`, and returns `(n,)`.
- **The GIL is released** in long computations (physics steps, erosion, meshing), so other Python
  threads go on. Python functions are never stored in C++ to be called from another thread.
- **Exceptions in callbacks** do not pass through C++: they are kept until the frame or step is
  over, then raised by `run()`, `step()` or the next call from a notebook cell.
- **Logging** goes to Python's `logging` module, logger `"ivf2"`, instead of the console.
- **Resources** are found relative to the working directory, as in C++; the fonts are part of
  the package.

## What is C++ only

- Custom OpenGL drawing: `GLFWWindow`, `Node::doDraw()` overrides, embedding in other windowing
  toolkits (`examples/embedding1`).
- `ivfmidi` (MIDI control), `ivfmusic` (song-driven scenes), `ivfgenerator`.
- In `ivfproc`: `ProceduralNode` (background jobs), `TerrainLodNode` and terrain chunks,
  `ShapeGrammar`, `PolyMesh`; build meshes in Python and show them with `MeshNode.from_mesh()`.
- The browser (WebAssembly) target and the example launcher.

## Performance

Python code that runs per node and frame is slow for thousands of nodes. Put many copies of one
shape in an `InstancedMeshNode`, change vertices with `update_vertices()` and arrays, and use
`ivf2.vis` for data: the work then happens in C++ and on the GPU, and Python only hands over
arrays.
