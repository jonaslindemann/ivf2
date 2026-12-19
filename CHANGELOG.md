# Changelog

All notable changes to ivf2 are listed here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and ivf2 uses
[semantic versioning](https://semver.org/) (see [CONTRIBUTING.md](CONTRIBUTING.md#versioning-and-releases)).
The alpha releases changed the API freely; 2.0.0 removed their deprecated functions. From
2.0.0 on, renamed functions keep a `[[deprecated]]` alias until the next major release.

## [Unreleased]

### Changed

- `tools/ivf2_new_project.py` opens its window with the Python package `ivf2`
  (`pip install --pre ivf2`) instead of Qt for Python. Without the package it asks in the
  terminal, as before.

## [2.0.0-rc.1] - 2026-12-17

The release candidate of 2.0: the API is frozen, and until 2.0.0 only fixes follow. This
round finishes the API before the freeze. Materials get the render context they draw into,
failures of effects, shaders, programs, watchers, image writers and the ivfmusic files are
reported as `ivf::Result`, and the core library no longer uses ImGui. Names spell
abbreviations as words (`PbrMaterial`, `GlBase`, `loadHdr()`) and enum values are
CamelCase, with the old names kept as deprecated aliases until 3.0. The new guide page
"Migrating to 2.0" lists what code written for the alphas and betas changes. The Python
package keeps its names; `tools/python_release_check.py` checks it on a computer with OpenGL.

### Added

- Guide page "Migrating to 2.0" (Getting Started): what changes in code written for an alpha or
  beta.

- `GpuProceduralTexture::update()` generates the texture again only if a setting changed (call it
  every frame); `needsRegeneration()`.
- `tools/python_release_check.py`: the release check of the Python package on a computer with
  OpenGL (installs it into a new virtual environment from TestPyPI, PyPI, a wheel or the
  checkout, runs all Python tests, the examples and the notebook, then the guide's first script
  in a window with a checklist). The Python guide states the deprecation rule.

### Changed

- **Breaking:** `Material::apply()` and `unapply()` take the `RenderContext &` being drawn into
  (`apply(RenderContext &context)`), passed by the renderer, `Node` and `Mesh`; the stock
  materials use it instead of `RenderContext::currentOrFallback()`. Custom materials change
  their overrides to the new signature and use `context.shaders()`, `context.lights()`, ... A
  call of the old form does not compile, so no override is skipped unnoticed.
- **Breaking:** `Effect::load()` returns `ivf::Result<void>` (`CompileFailed` if the effect has no
  shader program afterwards). `GLFWSceneWindow::addEffect()` loads effects that are not loaded yet
  (and leaves out, with a logged error, those that fail), so `load()` is no longer needed before
  it; call it to react to a failure.
- **Breaking:** `GpuProceduralTexture::regenerate()` returns `ivf::Result<void>` (no generator
  shader, unusable framebuffer) and logs at debug level instead of info.
- `GPUProceduralTexture`, `GPUCheckerboardTexture`, `GPUNoiseTexture` and `GPUGradientTexture` (and
  their `...Ptr` aliases) are renamed `GpuProceduralTexture`, ...; the old names are deprecated
  aliases.
- **Breaking:** `ShaderWatcher::watch()` returns `ivf::Result<void>` (no program, missing file).
  `ResourceWatcher`'s reload functions return `ivf::Result<void>` (`ReloadFunction`), its
  `setOnReload()` callback gets the `const ivf::Result<void> &` (`ReloadCallback`), so the
  reason of a failed reload (for shaders the compiler's messages) reaches it, and `reloadNow()`
  returns the result. Reload functions returning `bool` and callbacks taking `bool` still work
  through deprecated overloads.

- **Breaking:** `ivf` (`ivf2::core`) no longer uses ImGui. `DebugDraw::flush()` projects the text
  labels into the window and `DebugDraw::labels()` returns them; `GLFWSceneWindow` draws them.
  `DebugDraw::drawUi()` is removed: other hosts draw `labels()` themselves.
- **Breaking:** `Shader::read()`, `Shader::compile()` (overridden by `VertexShader` and
  `FragmentShader`; subclasses change their overrides) and `Program::link()` return
  `ivf::Result<void>`; compile and link errors carry the driver's output. `ivf::writePng()` and
  `writeHdr()` return `ivf::Result<void>` (`WriteFailed`, logged). Conditions such as
  `if (!program->link())` compile unchanged.
- **Breaking:** ivfmusic's `Automation::loadFile()`/`saveFile()`, `LiveControls::loadFile()`,
  `Score::load()` and `RenoiseScoreReader::read()` return `ivf::Result<void>`; the forms with a
  `std::string *error` are deprecated overloads (now without a default argument).
- Names spell abbreviations as words: `PBRMaterial` → `PbrMaterial`, `PBRMeshNode` →
  `PbrMeshNode`, `GLBase` → `GlBase`, `setPBRMaterial()` → `setPbrMaterial()`,
  `ShaderManager::loadPBRShader()` → `loadPbrShader()`, `Program::uniformUInt()` →
  `uniformUint()`, `Billboard::setUVRegion()` → `setUvRegion()`, `setAOMap()`/`setAO()` →
  `setAoMap()`/`setAo()`, `Texture::loadHDR()` → `loadHdr()`, `lerpHSV()` → `lerpHsv()`,
  `enable/disableGLDebugOutput()` → `enable/disableGlDebugOutput()`,
  `setAutoCalcBBox()`/`autoCalcBBox()` → `setAutoCalcBoundingBox()`/`autoCalcBoundingBox()`;
  `linearAttenutation()` of point and spot lights is spelled `linearAttenuation()`. The old
  names are deprecated aliases. In Python the names are unchanged.
- Enum values are CamelCase: `TextAlignX`/`TextAlignY` (`Center`, ...),
  `RandomDeformer::NoiseType`, `DeformationMode`, `PlacementMode`, `InteractionMode`; the CAPS
  values are deprecated aliases (Python keeps its member names).
- The free functions `smLoadProgramFromFiles()`, ... (`shader_manager.h`) and `mm*()`
  (`mesh_manager.h`) are deprecated: use `renderContext()->shaders()` and
  `renderContext()->meshes()`. The `FontManagerPtr`, `LightManagerPtr`, `ShaderManagerPtr`, ...
  aliases, raw pointers despite their names, are deprecated: write `LightManager *`.
- Public headers use `using` instead of `typedef`; functions returning `Result` are
  `[[nodiscard]]` throughout (GCC and Clang did not warn for `Texture::load()`,
  `GltfModel::reload()`, `Cubemap`, `EnvironmentMap`, `FontManager`, `ShaderManager` and
  `PhysicsWorld::addBody()`); getters that only read are `const`. `PostProcessor::id()`, declared
  but never defined, is removed.

### Fixed

- `DebugDraw` text labels with a duration never expired, and labels behind the camera were drawn
  mirrored in front of it.
- The debug text labels and the rubber-band selection rectangle of `GLFWSceneWindow` went to the
  foreground list of the viewport of ImGui's current window instead of the main viewport, and were
  missing at least from images of hidden windows (screenshots); the launcher's background drawing
  likewise.
- A shader reload whose new version did not link left the watched program without a working
  OpenGL program; the new version is now linked separately first, and the old one kept.
- `textures3`: "Reset to Defaults" applies the defaults to the textures.

## [2.0.0-beta.4] - 2026-12-13

The fourth beta brings ivf2 to Python: `pip install --pre ivf2` installs the whole library as one
package for Python 3.10 and later on Windows, Linux and macOS, with scenes built from
constructors and properties, events as decorators, behaviours, tweens and timers, panels
(`ivf2.ui`), NumPy arrays as data, figures and films without a visible window, windows beside
Jupyter notebooks, scientific visualisation (`ivf2.vis`), rigid body physics (`ivf2.physics`) and
procedural generation (`ivf2.proc`). The guide has a new section "Python" with an API reference.
For C++ it brings rendering to images without the application loop, resizable hidden windows,
windows that throw instead of ending the process, and fixes for several windows and for scenes
changed while the mouse is over them.

### Added

- **Python package `ivf2` on PyPI** (`pip install --pre ivf2`): one wheel per platform for Python
  3.10 and later on Windows, Linux and macOS, with `ivf2.ui`, `ivf2.vis`, `ivf2.physics` and
  `ivf2.proc`; the release workflow publishes it through trusted publishing (TestPyPI first),
  and the wheels carry the licences of the libraries linked into them (`ivf2/licenses/`). Guide
  section "Python" with an API reference generated from the package's type stubs
  (`docs/tools/make_python_api.py`), and the Python examples in the gallery.
- `GLFWWindow::renderToImage()` draws a frame and returns its pixels (`FrameImage`: RGB, top row
  first), also without the application loop and for hidden windows; `setCreateHidden()`,
  `show()`, `hide()` and `isHidden()`.
- `ivf::setResourcePath()`, `resourcePath()` and `findResource()` (`ivf/resources.h`): a directory
  where fonts and shader files are found when they are not in the working directory.
- `GLFWSceneWindow::prepare()` creates the default shaders, light, font and helpers of a window
  before its first frame, so lights, textures and effects can be set up without a subclass.
- `ivf::GlOwner` (`ivf/gl_owner.h`) remembers the render context of OpenGL objects and frees them
  there.
- `GLFWApplication::removeWindow()` lets go of a closed window, so that it can be freed while the
  application goes on; `CameraManipulator::applyMatrices()`.
- Inspector properties for `Disk`, and the sweep angle of `CappedCylinder`.
- `BehaviorHost::behaviors()`, `ParticleSystem::particles()` (the live particles, to read or change)
  and getters for the settings of `ParticleSystem` and `FlowField`.
- `ivfvis::Glyphs::setVectors()` draws vectors known only at their positions, without a field; getters
  for the remaining settings of `Glyphs`, `Streamlines`, `SlicePlane`, `Axes3D` and `ColorBar`.
- `ivfphysics::RigidBody::canSleep()`.
- Getters for `ivfproc::SdfPreview`'s colour, steps, step scale and light direction.
- `GLFWWindow::setSize()` changes the size of a window in window units, also for windows that the
  application does not run (`renderToImage()` of another size).

### Changed

- `GLFWApplication` and `GLFWWindow` throw `std::runtime_error` when GLFW, the window or its
  OpenGL context cannot be created, instead of ending the process with `exit()`; a failed window
  no longer terminates GLFW for the other windows.
- `GLFWSceneWindow` writes changed lights to the shaders before each frame;
  `LightManager::apply()` is no longer needed after changing them in a scene window.
- `GLFWSceneWindow::pick()` tests the scene as it is now instead of the items of the last frame,
  also before the first one, and leaves out the window's own axis, grid and 3D cursor.
- `onLeaveNode()` is also called when selection is turned off while the mouse is over a node.
- Behaviors on groups and models get the clicks and hover events of the nodes in them
  (`GLFWSceneWindow::doClickNode()`); before, only those on the node itself did.

### Fixed

- `TextNode` can be created before the window's shaders and font are loaded, or without OpenGL
  at all, like other nodes (it crashed); it takes the current font when it is first measured or
  drawn if none was loaded when it was created.
- Textures, cube maps, environments, programs, shadow maps, skyboxes, billboards, particle systems
  and instanced meshes released while another window is current no longer delete that window's
  OpenGL objects, and can be released after their window is closed. Skyboxes, billboards,
  particle systems and instanced meshes can be drawn in another window afterwards.
- Removing a node from the scene while the mouse is over it, or changing the scene before `pick()`,
  no longer leaves the window with pointers to freed nodes.
- Nodes added after `onSetup()` can be selected with the selection buffer (`SelectionMethod::Buffer`).
- Windows can be added to the application from the callbacks of another window.
- Changing the size of a `Cube` in the scene inspector changes the cube.
- Callbacks of `TimerManager` can add and clear timers (it could crash), and cancelled repeating
  timers are freed. Behaviors can add and remove behaviors of their node.
- A click in a panel no longer reaches the behaviors of the node behind it.

## [2.0.0-beta.3] - 2026-12-09

The third beta adds MIDI control (`ivf2::ivfmidi`): controllers mapped to properties,
parameters, triggers and actions with MIDI learn, a MIDI panel and an on-screen controller in
every scene window, feedback to controllers (LED rings, motorised faders, pad lights) and
snapshots that are recalled, blended and morphed. ivfmusic's `LiveControls` now runs on it.
It also brings `tools/ivf2_new_project.py`, which creates application projects from
ivf2-template, and the examples `midi_controls1` and `midi_snapshots1`.

### Added

- `tools/ivf2_new_project.py`: creates an application project from
  [ivf2-template](https://github.com/jonaslindemann/ivf2-template): the name in the CMake
  project, program, vcpkg package, window title and licence, the chosen optional libraries
  switched on, a git repository, and optionally the latest ivf2 release in
  `vcpkg-configuration.json`. `--ivf2-source <clone>` adds presets `*-local` that build ivf2
  from a clone together with the application (dependencies from the clone's `vcpkg.json`; the
  path in `CMakeUserPresets.json`, outside git). A single file for Python 3.9+ without dependencies: a window when
  Qt for Python (qtpy, PySide6 or PyQt6) and a display are available, questions in the terminal
  otherwise, or command-line options.
  Tested by `test_new_project` (ctest) and, against the installed port, in the port workflow.
  See "Your first Application" in the guide.
- `ivf2::ivfmidi` (option `IVF2_BUILD_MIDI`, vcpkg feature `midi-control`, package component
  `MidiControl`): MIDI controllers mapped to properties of any `PropertyInspectable`, named
  parameters, triggers and actions. `MidiDevices` opens inputs by name when they are plugged in,
  without ever blocking; `ControlMap` applies bindings with ranges, curves, smoothing, pickup,
  momentary and toggle buttons, velocity, 14-bit controllers, pitch bend, pressure and relative
  encoders, and has MIDI learn (the kind of control is detected); bindings are read and written
  as JSON, a superset of ivfmusic's controls files. First phase of `roadmap/ROADMAP_MIDI.md`.
- `ivf::MidiController`: `createGuarded()` and `openPortGuarded()` give up after a timeout on a
  stuck driver; `isVirtualPort()`; MIDI output (`openOutputPort()`, `send()`). `MidiMessage`
  reports poly and channel pressure and program changes (before: `Other`), and gains factories,
  `value14()`, `bytes()` and `fromBytes()`.
- ivfmidi user interface (ivfmidi now links ivfui): `ControlSurface` sets up MIDI control for a
  `GLFWSceneWindow` in a few lines (devices, bindings file with autosave and reload, the
  window's effects as targets `effect:<name>`, `addNode()`); `MidiPanel` (F5: targets with
  Learn, Edit and Clear, triggers and actions, devices, a MIDI monitor, Save and Revert);
  `VirtualController` (F6: on-screen knobs, faders and pads, also in the browser; follows the
  bound values); `MidiReplay`/`MidiRecorder` and `IVF2_MIDI_REPLAY=<file>` (recorded messages
  played back; unattended runs play a demo replay). Example `midi_controls1` and the guide page
  "MIDI Control".
- `ivfui::PropertyMenu` (`property_menu.h`): a right-click menu on the property widgets of
  `EffectInspector`, `ObjectInspector` and `SceneInspector` that other libraries fill (ivfmidi:
  "MIDI learn", "Clear MIDI binding"); hooks belong to an ImGui context.
- MIDI control in every scene window: `ivfmidi::enableForSceneWindows()`
  (`scene_window_midi.h`) gives each `GLFWSceneWindow` a `ControlSurface` (F5 panel, F6
  on-screen controller, learn from the inspectors, bindings in `<name>_midi.json`, written on
  the first learn). All examples call it through a source generated by `add_ivf2_example()`
  (option `NO_MIDI`; the launcher has none); `IVF2_MIDI=0` turns it off. It is built on
  `ivfui::SceneWindowExtensions` (`scene_window_extension.h`): factories whose extensions every
  scene window creates after `onSetup()`, updates before `onUpdate()` and offers keys;
  `GLFWSceneWindow::reserveKey()` keeps a key for the application (the music scenes keep F5/F6),
  `setExtensionsEnabled(false)` opts a window out. `ControlSurface` adds the target `window`
  (exposure, gamma, tone mapping, FXAA) and finds the nodes of `node:<name>` bindings in the
  scene by name; the warning for unnamed effects comes at learn time instead of at start.
- Music scenes gain MIDI learn and an on-screen controller: `GLFWMusicSceneWindow` has an
  `ivfmidi::ControlSurface` when it has a controls file (`midi()`). F5 is the MIDI panel with the
  recording controls on top (it lists the scene's parameters, triggers, built-in actions, effects
  and output settings; the binding editor sets override, offset or scale), F7 the on-screen
  controller, F6 still records a take. Learned bindings are saved to the controls file.
- ivfmidi: `ControlMap::release(index)`, `revision()` and `loadError()`; `ControlSurfaceKeys`
  (the keys of the panel and the on-screen controller) and `ControlSurface::loadError()`;
  `MidiPanel::setHeader()` and `setCombineModes()`.
- MIDI feedback and snapshots (ivfmidi phase 4). Feedback: bound controls get their values
  back (CC, 14-bit pairs, pitch bend, pad lights for buttons, toggle actions and the current
  snapshot) at the start, after learn, after recalls and when values change elsewhere, with a
  hold-off for moving controls and a rate limit; hardware outputs only for devices named in
  the bindings file's `feedback` (or ticked in the panel), opened with
  `MidiController::openOutputPortGuarded()`; per binding `"feedback": false` or `[off, on]`.
  `MidiDevices::setFeedback()`, `send()`, `setVirtualOutput()`; the on-screen controller is a
  virtual output (`VirtualController::receive()`, lit pads) and mirrors replays.
  Snapshots (`snapshots.h`): `ControlMap::storeSnapshot()`, `recallSnapshot()` (blended over
  `snapshotBlendTime()`), `morphSnapshots()`, the action `snapshot:<name>` and the morph
  parameter `morph:<a>/<b>` (`"morph": [a, b]` in files); saved in the bindings file
  (`snapshots`, `snapshotBlend`). The panel has a Snapshots tab, a Feedback checkbox per device
  and feedback settings in the binding editor. Example `midi_snapshots1`.

### Changed

- `ivfmusic::LiveControls` is built on `ivfmidi` (`ControlMap`, `MidiDevices`), keeping its API
  and file format; ivfmusic now needs ivfmidi (`IVF2_BUILD_MUSIC` requires `IVF2_BUILD_MIDI`,
  the port's `music` feature depends on `midi-control`). Controls files can use everything an
  ivfmidi bindings file can (curves, 14-bit and relative controls, pitch bend, properties).
  New: `attach()` to share a `ControlMap` and `MidiDevices`, `map()`, `midiDevices()`,
  `events()`. Differences: without a `devices` section only hardware ports are opened (not
  virtual or loopback ports); no ports are opened in unattended runs or with `IVF2_MIDI=0`;
  ports are opened with a timeout; a binding to a device missing from `devices` is a warning,
  not an error; `reloadIfChanged()` no longer returns the error text (it is logged, and the
  window shows it). The music window's own live panel (devices, bindings, monitor) is replaced
  by the MIDI panel.
- `ControlSurface::syncControllerPositions()` now asks for feedback again; the on-screen
  controller follows the bound values through feedback instead of being synced after messages.

## [2.0.0-beta.2] - 2026-12-07

The second beta adds procedural generation (`ivf2::ivfproc`): noise with a GLSL twin, signed
distance fields, terrain with erosion, scattering, L-systems and space colonisation, shape
grammars for buildings, Wave Function Collapse and voxels, and growth methods; eleven `proc_*`
examples and the guide section "Procedural Generation". It also brings the example launcher
(`ivf2_launcher`, all examples in a walkable museum), moves marching cubes into the core, fixes
texture state in the stock shader and reorganises the documentation into six tabs.

### Added

- `ivf2_launcher` (`examples/launcher/`, CMake option `IVF2_BUILD_LAUNCHER`, on with the
  examples, desktop only): all examples as pictures in a walkable museum, one hall per section
  of the example index. Panels show each example's description, thumbnail, guide link and
  source code (syntax colouring, find); Enter runs it as a child process, with its log shown if
  it fails. Walking (WASD, mouse look), travel by click, hall and next/previous keys, a map,
  search, visited markers and an attract mode. The catalog is generated by CMake from
  `docs/docs/examples/index.md` and the examples in the build
  (`cmake/ivf2_example_catalog.cmake`); built examples missing from the index give a warning.
  See the guide page "Example Launcher".

- `ivfproc` (CMake option `IVF2_BUILD_PROC`, target `ivf2::ivfproc` / `ivf2::proc`, vcpkg
  feature `proc`, package component `Proc`): procedural generation, phase 1 of
  `roadmap/ROADMAP_PROCEDURAL.md`. Seeded `Random` (PCG32) and `Noise` (Perlin with analytic gradient,
  simplex, value, Worley; fBm, ridged, billow, turbulence, domain warping) that give the same
  values on every platform; `noise_glsl` and `NoiseTexture`, the same noise in shaders; mesh
  operations (merge, transform, weld, crease-aware normals, tangents, Loop subdivision, UV
  projections, displacement); Poisson-disk sampling in 2D, 3D and on surfaces; fields meshed
  with marching cubes; `ProceduralNode`, a mesh node rebuilt on a worker thread. Example
  `proc_noise1`, guide section "Procedural Generation".
- `ivfproc::Sdf`: signed distance fields as immutable expression trees (phase 2 of
  `roadmap/ROADMAP_PROCEDURAL.md`): sphere, box, rounded box, torus, capsule, cylinder, cone, plane and
  metaballs; union, intersection, subtraction and their smooth versions; translate, rotate,
  scale, twist, bend, infinite and limited repetition, shell, rounding and noise displacement;
  bounds worked out from the tree. `meshSdf()` with marching cubes (normals from the field) or
  dual contouring (`dualContour()`: sharp edges and corners), sampled on all cores.
  `SdfPreview` ray marches a shape on the GPU from GLSL generated by `Sdf::glsl()`. Examples
  `proc_sdf1` and `proc_sdf2`, guide page "Distance Fields".
- `ivfproc` terrain (phase 3 of `roadmap/ROADMAP_PROCEDURAL.md`): `HeightField`; `addNoise()` with
  ridges, domain warping and an island falloff; `terrace()`, `stampCrater()`, `stampPlateau()`;
  `erodeThermal()` (talus angle) and `erodeHydraulic()` (raindrop simulation with a flow map);
  `terrainMesh()` and `terrainChunks()` (with skirts), `colorizeTerrain()`; `TerrainMaterial`,
  sand, grass, rock and snow per pixel from height, slope and noise, wet ground along the flow,
  lit with the scene's lights and shadows. Example `proc_terrain1`, guide page "Terrain".
- `ivfproc` scattering (phase 4 of `roadmap/ROADMAP_PROCEDURAL.md`): `scatter()` on a `HeightField` or a
  mesh (Poisson-disk spacing; density, height, slope and exclusion rules; alignment to the
  normal, random turn, tilt, scale, squash and sink), `addInstances()` for
  `InstancedMeshNode`; procedural assets `rock()`, `bush()` and `grassTuft()`. Example
  `proc_scatter1`, guide page "Scattering". `erodeHydraulic()` works on heights normalised to
  the field's range (in world units steep terrains were dug into pits).
- `ivfproc` grammars (phase 5 of `roadmap/ROADMAP_PROCEDURAL.md`): `LSystem`, parametric and
  stochastic L-systems written as text (constants, conditions, weights, expressions with
  `rand()`); `interpret()`, a 3D turtle that reads them into a `PlantSkeleton` (branches with
  radii, leaves; tropism); `colonize()`, trees by space colonisation; `pipeModel()` radii;
  `branchMesh()` tubes along rotation-minimising frames; `addLeaves()` and the `leaf()` asset.
  `ShapeGrammar`, CGA-style rules in C++ for buildings: extrude, split, repeat, faces, part,
  inset, fill, roofs (flat, gable, hip, shed) and modules for instancing; per-shape random
  numbers and attributes. `bakeInstances()` merges placements of a model into one mesh.
  Examples `proc_lsystem1` and `proc_city1`, guide pages "Plants" and "Shape Grammars".
- `ivfproc` open items of phases 1-5: context-sensitive L-system rules (`left < pred > right`,
  `ignore:`) and turtle polygons (`{ }`, `.`, `polygonMesh()`; preset "Flowering plant" in `proc_lsystem1`); `triangulate()` (ear clipping)
  and `polygonMesh()` for polygons in 3D. Shape grammar outlines (polygon footprints, prisms,
  clipped splits, offset insets, a side per edge, hip roofs on convex outlines from their
  straight skeleton), occlusion queries (`Shape::occluder()`, `occlusion()`) and rules in JSON
  (`ShapeGrammar::parseJson()`/`loadJson()` with expressions, `if`, `choose`, attributes and
  constants from the application). `PolyMesh` and Catmull-Clark subdivision
  (`subdivideCatmullClark()`, quads recovered from triangle pairs). Adaptive dual contouring
  (`SdfMeshOptions::tolerance`: cells merged octree-style while the surface stays within the
  tolerance), and corners that poke into a cell without an inside grid point stay sharp. Terrain
  level of detail (`terrainLodChunks()`, `TerrainLodNode`), drainage networks
  (`flowAccumulation()`) and river water surfaces (`riverMesh()`). `proc_city1` has terraced
  rows (blind walls where houses touch), L-shaped and cut-corner offices and its rules also as
  `assets/grammars/city.json`, and a walk mode (P: eye height in the streets, W A S D, walls
  and steps by ray casts with `ivf::pick()`); `proc_terrain1` has rivers and level of detail; `proc_sdf1` an
  "Adaptive" slider. The heavy `proc_*` examples have lighter defaults in the browser.
- `ivfproc` grid and tile methods (phase 6 of `roadmap/ROADMAP_PROCEDURAL.md`): Wave Function Collapse
  (`wfc.h`) with a tiled model (`WfcTileSet`: sockets per face, turned copies, `connect()`,
  turning vertical sockets, boundary sockets, periodic grids) and an overlapping model
  (`WfcOverlapModel`: n x n or n x n x n patterns of a sample, turned and mirrored), in 2D and
  3D; `WfcSolver` decides cell by cell (fewest options first, deterministic per seed) with
  backtracking, `restrict()` for fixed cells; `tileInstances()` places tile modules for
  instancing. Voxels (`voxels.h`): `VoxelGrid`, `voxelize()` from fields or WFC grids,
  `greedyMesh()` (merged faces per material and direction, closed, palette colours) and
  `smoothVoxelMesh()` (blurred occupancy, marching cubes). Examples `proc_wfc1` (terraces,
  paths, stairs and walls filled step by step) and `proc_voxels1` (an island with overhangs as
  blocks or smooth, a maze from a sample), guide page "Tiles and Voxels".
- `ivfproc` growth methods (phase 7 of `roadmap/ROADMAP_PROCEDURAL.md`, `growth.h`):
  `ReactionDiffusion` (Gray-Scott on a wrapping grid, presets from coral to waves, rates per
  cell, `toRgba()` for textures and `sample()` for displacement); `DifferentialGrowth` (a curve
  that folds as its points push apart and its edges split, held to surfaces with
  `setConstraint()`, growth rates per position) and `curveMesh()` (tubes with
  rotation-minimising frames); `Dla` (diffusion-limited aggregation, off lattice, with drift,
  stickiness, planar and above-ground modes) and `dlaSkeleton()` (branches for
  `branchMesh()`). Examples `proc_reaction1` (a live pattern as a texture and on a displaced
  torus) and `proc_growth1` (a curve folding on a plane or a sphere, a coral grown particle by
  particle), guide page "Growth".
- `ivf::marchingCubes()` (`ivf/marching_cubes.h`): marching cubes moved from ivfvis into the
  core, on a plain grid view; `ivfvis::extractIsosurface()` uses it.

### Changed

- Documentation: the top menu has six tabs instead of fifteen. The core library's pages are
  grouped in "User Guide" (scene graph, appearance, animation and time, effects, user interface,
  internals), the optional libraries in "Modules" (visualisation, physics, procedural generation,
  music and creative coding), and the per-topic example pages in one section of "Examples".
  No pages moved, so links stay valid.

### Fixed

- Texture state of the stock shader: `useTexture`, `blendMode` and `blendFactor` were uniforms
  shared by all draws, so a textured node drawn after a `TextNode` (which turns texturing off)
  was drawn untextured, untextured nodes were textured while `TextureManager::setUseTexture(true)`
  was on, and a texture's local blend mode was left in place for the next node. Now
  `Node::bindTextures()` sets them for each node's draw (the texture's own blend mode, else the
  `TextureManager`'s) and the renderer turns texturing off for nodes without textures. The
  shader's defaults are the `TextureManager`'s (Normal, factor 1); `Texture::bind()` no longer
  changes the `TextureManager`.
- `proc_terrain1` never ran its hydraulic erosion: the number of raindrops overflowed an `int`
  and became negative. The default is now 20 000 drops (60 000 smoothed the island too much).

## [2.0.0-beta.1] - 2026-12-05

The first beta: the API is meant to stay as it is until 2.0.0. This release adds rigid body
physics (`ivf2::ivfphysics`, with the interactive `physics_sandbox1`), runs the examples live in
the browser (Emscripten, WebGL 2), brings a vcpkg port and makes ivf2 MIT throughout: the
primitives' meshes come from ivf2's own builders and the LGPL generator library is now an
optional external package. It also finishes the API for 2.0: input events use `ivf::Key`,
`ivf::MouseButton`, `ivf::InputAction` and `ivf::Modifiers`, managers are reached through the
render context, and the functions deprecated in the alpha releases are gone (see "Changed" for
how to migrate). Library files are named `ivf2_core`, `ivf2_ui`, ... with short target aliases
(`ivf2::core`, `ivf2::ui`, ...).

### Added

- A vcpkg port, `ports/ivf2/` (overlay port for now): static libraries, the CMake package and
  runtime data, with features `assimp`, `freetype`, `implot` (default), `audio`, `midi`,
  `music`, `renoise`, `vis`, `vtk-xml` and `physics`. `vcpkg install ivf2 --head
  --overlay-ports=ports --overlay-ports=overlay-ports` builds the tip of `main`.
- Mesh builders in `ivf/geometry_builders.h` (namespace `ivf::geometry`): `box`, `roundedBox`,
  `sphere`, `capsule`, `cylinder`, `cone`, `tube`, `disk`, `plane`, `dodecahedron`, `torus`,
  `icoSphere`, `lathe` and `parametric`. They return `ivf::MeshData` (now in `ivf/mesh_data.h`)
  for `MeshNode::createFromMeshData()`, need no OpenGL context, and are written for ivf2 (MIT).
  ivf2's primitives use them instead of the generator library.
- `ivfgenerator` (CMake option `IVF2_WITH_GENERATOR`, default OFF, target
  `ivf2::ivfgenerator`, package component `Generator`):
  `ivfgenerator::GeneratorMesh::create(generator::TorusKnotMesh(...))` shows any generator mesh
  as a node; `ivfgenerator::toMeshData()` converts one (Z-up to Y-up).
- The generator library is no longer part of ivf2. ivf2's modified copy, with its history, is
  now a fork, <https://github.com/jonaslindemann/generator> (release v1.0.0, with a CMake
  package), which `ivfgenerator` finds with `find_package(generator)`; `IVF2_FETCH_GENERATOR=ON`
  downloads and builds it instead. ivf2 itself is now MIT (fonts OFL and Apache), and the
  package licence is `MIT AND OFL-1.1 AND Apache-2.0`.
- Licences stated in full: `THIRD_PARTY_NOTICES.md` and `LICENSES/` (MIT, LGPL-2.1-or-later,
  OFL-1.1, Apache-2.0). ivf2 is MIT, but the bundled procedural geometry library *generator* is
  LGPL-2.1-or-later (and linked statically) and the installed fonts are OFL/Apache: the
  package's licence was `MIT AND LGPL-2.1-or-later AND OFL-1.1 AND Apache-2.0` (`vcpkg.json`)
  until generator moved out (see above).
  Files of generator changed for ivf2 say so in their header. Installs add the notices and
  licence texts to `share/doc/ivf2/`.
- A startup screen in every `GLFWSceneWindow`: while `onSetup()` runs, the window shows a spinner
  in ivf yellow and the latest log messages (from a log sink) instead of an empty window, and stays
  responsive; input reaches the application after setup. If setup fails, the window keeps showing
  the messages with the error and a Quit button instead of closing. `StartupScreen` draws it;
  `GLFWWindow::setStartupScreen()` (on in `GLFWSceneWindow`), `inStartup()`,
  `IVF2_STARTUP_SCREEN=0|1`. Not shown for hidden or scripted runs, music frame exports or in the
  browser. `UiRenderer::monoFont()`: a monospace ImGui font (ImGui's built-in vector font).
  `setStartupDelay(seconds)` / `IVF2_STARTUP_DELAY` keep it after setup ("Scene loaded", the
  messages that fit, a countdown bar; a click or key continues), with time standing still.
- `IVF2_LOG_FILE=path`: the Logger also writes to that file.
- `ivf2_windows_gui_executable(<target> [CONFIGS ...])` (CMake, also after `find_package(ivf2)`):
  on Windows, link a program as a GUI application in Release and MinSizeRel, so it opens no
  console window; `main()` stays the entry point. The examples use it (`IVF2_WINDOWS_GUI_RELEASE`,
  default ON); `music_scene1`, a command-line program, keeps its console.
- A keyboard shortcuts window in every `GLFWSceneWindow`: **?** or Help > Keyboard shortcuts
  lists the application's shortcuts (`addShortcutHelp(keys, description, group)`) followed by
  the built-in mouse, view and window shortcuts. `ShortcutsWindow` is the reusable window behind
  it. The menu bar has a Help menu.
- A common panel layout (`ivfui/panel_layout.h`): `placeNextWindow(PanelPlacement, index, cond)`
  positions the next ImGui window at the top left (application panels, below the menu button),
  top right (built-in tools), bottom left (status, transport, hints), bottom right (FPS) or the
  centre (dialogs), relative to the application window and scaled with the font.
  `UiWindow::setPlacement()` (default top left) and `setStartCollapsed()`; `addUiWindow()` stacks
  application panels and starts them collapsed when there are several. The built-in windows and
  all examples follow it.
- `GLFWWindow::doChar()`/`onChar()`: typed characters (Unicode code points, after the keyboard
  layout), from a GLFW character callback that ImGui chains to.
- `ivfphysics` (see `ROADMAP.md` phase 3.7): rigid body physics for scene nodes,
  a separate library `ivf2::ivfphysics` (CMake option `IVF2_BUILD_PHYSICS`, vcpkg feature
  `physics`, package component `Physics`). ReactPhysics3D is private to it: applications need no
  physics headers. `PhysicsWorld` steps with a fixed time step (default 1/240 s) and interpolates
  the nodes to the frame time, deterministically; pause, single steps, time scale and `reset()`.
  `addBody(node, shape, {mass, friction, bounciness, type, ...})` attaches a static, kinematic
  (follows its node) or dynamic (drives its node) `RigidBody`, with forces, impulses and
  velocities. Shapes: box, sphere, capsule, plane, convex hull (built by ivfphysics, robust for
  coplanar mesh points; large meshes are reduced to their extreme points), triangle mesh, and
  `Shape::fromNode()` from primitives and meshes. Unit tests run without OpenGL.
  Queries and events: `raycast()`/`raycastAll()` (body, point, normal, distance; category mask,
  triggers, skip), contact callbacks (Begin/End, optional Stay, contact points and impact speed)
  and trigger bodies with enter/leave callbacks, delivered after each step so they may add and
  remove bodies; collision categories and masks (`BodyDesc::category`/`collidesWith`,
  `setCollisionFilter()`); step callbacks for forces applied every fixed step; `stats()`.
  Interaction: `DragController` (drag a body with camera rays through a mass-independent damped
  spring) and `throwBody()`. `drawDebug()` draws colliders, contact points, velocities and the drag
  spring through `DebugDraw`. `rigid_body1` drags bodies with the mouse, throws balls (Space) and shows
  the debug view (L) and statistics.
  Joints: ball and socket (cone limit), hinge and slider (limits, motors) and fixed joints between
  two bodies or a body and the world (`addHingeJoint(body, nullptr, anchor, axis)`), breakable above
  a force or torque (`JointDesc`, break callback; `reset()` mends them), with reaction forces,
  angles and translations. Compound shapes (`Shape::compound()`, parts placed by their offsets,
  nestable) give one body several colliders. The debug view draws joints. New example
  `physics_joints1`: a hinged bridge, a pendulum chain, a motor-driven windmill with a compound
  rotor, a piston, a welded tower to knock apart and a table.
  New example `physics_sandbox1`, the complete physics application: five presets (brick wall,
  domino run, tower and wrecking ball, Newton's cradle and chain, ramp course), dragging, throwing,
  sliders for gravity, friction, bounciness and speed, bodies coloured by speed with an `ivfvis`
  colormap and colour bar, PBR materials under a procedural sky; `IVF2_SANDBOX_PRESET` picks the
  preset (also as a page URL parameter in the browser).
  Guide section "Physics" (overview and first program, bodies and shapes, queries and events,
  joints and compound bodies, interaction and debugging), the page "Physics Examples", a
  Physics section in the example index, gallery, home page and cheat sheet, and `ivfphysics` in
  the API reference.
- Web builds (work in progress, see `ROADMAP.md` phase 3.3): the CMake preset `wasm` compiles
  the libraries and examples to WebAssembly with Emscripten; programs render with WebGL 2
  (OpenGL ES 3.0) in a full-window canvas. `ivf2_web_executable()` (in `ivf2Helpers.cmake`) builds an application as a web page with
  its data files preloaded. All examples except `multi_window1`, `embedding1`, `audio_reactive1`,
  `music_scene1` and `assimp1` build for the browser, ImGui/ImPlot panels and `ivfvis` included;
  `shader_check` (`tests/web`) compiles every built-in shader with WebGL 2. The canvas follows
  the size of its parent element and uses device pixels on high-DPI screens; `IVF2_*` query
  parameters in the page URL become environment variables (`page.html?IVF2_FIXED_TIMESTEP=0.016`).
  The installed package works in Emscripten projects (`find_package(ivf2)`; `ivf2Emscripten.cmake`).
  Guide page "Running in the Browser".
- The examples run live in the browser: CI builds them (`.github/workflows/web.yml`, for pull
  requests and releases), tests every page in headless Chrome (`tests/web/smoke_test.mjs`) and
  publishes them with the documentation at <https://jonaslindemann.github.io/ivf2/web/>, with a
  start page from `docs/tools/make_gallery.py --web`. Guide pages link to their live examples,
  and every tile of the Example Gallery has a "Run" badge; README section on web builds.
- `RenderContext::isGles()`; `ivf/glsl_es.h`: shaders are translated to GLSL ES 3.00 when
  compiled on OpenGL ES (version line, default precisions; uniform initialisers become values
  set after linking, `Shader::uniformDefaults()`). One shader source serves both.
- `GLFWApplication::frame()`: one frame of every window, used as the browser's main loop.
- `RenderContext::pixelRatio()`: framebuffer pixels per window unit (above 1 on high-DPI displays),
  set by `GLFWWindow` each frame; `OverlayNode::pixelRatio()`.

### Changed

- **Breaking:** input events take `ivf::Key`, `ivf::MouseButton`, `ivf::InputAction` and
  `ivf::Modifiers` (new header `ivf/input.h`) instead of GLFW's integer codes:
  `onKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods)`,
  `onMouseButton(ivf::MouseButton, ivf::InputAction, ivf::Modifiers)`, `onMouseDrag(...,
  ivf::MouseButton)`, `onDoubleClick()`, `doKey()`/`doMouseButton()`, `Behavior::onClick()`,
  `ClickCallbackBehavior`, the placement manipulator callbacks and `mouseButton()`,
  `mouseAction()`, `mouseMods()`. The values are GLFW's. Migrating: `GLFW_KEY_A` ->
  `ivf::Key::A`, `GLFW_KEY_1` -> `ivf::Key::Digit1`, `GLFW_KEY_KP_ADD` -> `ivf::Key::KeypadAdd`,
  `GLFW_MOUSE_BUTTON_LEFT` -> `ivf::MouseButton::Left`, `GLFW_PRESS` ->
  `ivf::InputAction::Press`, `mods & GLFW_MOD_CONTROL` -> `mods.control()`.
- **Breaking:** the GL-bound managers have no global accessors any more: `ShaderManager`,
  `LightManager`, `TextureManager`, `FontManager`, `MeshManager`, `SelectionManager`,
  `TransformManager`, `DebugDraw`, `ShaderWatcher` and `ResourceWatcher` lose `instance()` (and
  `create()`/`drop()`). Use `renderContext()->shaders()`, `lights()`, ... in a window, or
  `RenderContext::current()`.
- **Breaking:** the functions deprecated in the alpha releases are removed: the `get*` aliases
  (`getTexture()`, `getAmplitude()`, `getFFT()`, `getProperties()`, `getPointLight()`, ...),
  `ModelLoader::loadModel()`, `SceneSerializer::load()`/`save()`,
  `ShaderManager::loadProgramFromFiles()`/`loadProgramFromStrings()`/`compileLinkErrors()`,
  `smLoadProgramFromFiles()`, `smLoadProgramFromStrings()`, `smCompileLinkErrors()` and the
  `AudioManager::*FileAnalysis()` names of the music stream functions.
- **Breaking:** virtual functions renamed without the `get` prefix (overrides must be renamed
  too): `Deformer::getOutput()` -> `output()`, `ProceduralTexture::getPixel()` -> `pixel()`,
  `EffectListProvider::getEffect()`/`getEffectCount()` -> `effect()`/`effectCount()` (also in
  `GLFWSceneWindow` and `EffectInspector`).
- Shader loading and program linking are logged at debug level instead of info, so example
  start-up logs show only what matters (`ivf::setLogLevel(ivf::LogLevel::Debug)` brings them back).
- The unused Roboto font (`data/fonts/Roboto-Regular.ttf`) is no longer installed. The package
  licence stays `MIT AND OFL-1.1 AND Apache-2.0`: the turbo colormap of ivfvis is Apache-2.0,
  which `THIRD_PARTY_NOTICES.md` now lists.
- The vcpkg baseline moved to a current vcpkg (December 2026); the overlay port for kubazip,
  which corrected a source hash, is gone because vcpkg fixed it. The port supports no Android.
- **Breaking:** ivf no longer uses or links the generator library. `MeshNode::createFromGenerator()`
  and `debugFromGenerator()` are gone (use `createFromMeshData()`, or `ivfgenerator` for generator
  meshes), `ivf2::ivf2` no longer links generator (there is no `ivf2::generator` target any
  more), and public ivf headers no longer include `<generator/...>`. `PointPath`, an unused wrapper of `generator::ParametricPath`, is
  removed. `SolidPolyLine` takes `glm::dvec3` (formerly the identical `gml::dvec3`).
- Primitives keep their shape, size and placement (including partial sweeps), but their meshes
  are new: triangles are counter-clockwise around outward normals (generator's were clockwise
  after the Y/Z swap; `Mesh::clockwise()` handles both), degenerate triangles at poles and apexes
  are left out, and texture coordinates follow one layout: images appear upright and unmirrored
  seen from outside (formerly rotated and mirrored), u runs around shapes of revolution, v = 0 is
  at the top (ivf2 loads images top row first). Textured primitives therefore look different.
- `Dodecahedron` keeps its orientation; `roundedBox` subdivides each rounded edge in `slices`
  steps as before.
- Library files are named `ivf2_` plus a short name, so they cannot clash with other packages'
  libraries in a shared directory such as vcpkg's: `ivf2_core` (ivf), `ivf2_ui`, `ivf2_math`,
  `ivf2_music`, `ivf2_vis`, `ivf2_physics` and `ivf2_generator` (for example `ivf2_core.lib`,
  `libivf2_ui.a`, debug `ivf2_cored.lib`). Headers and namespaces are unchanged
  (`#include <ivf/...>`, `ivf::`).
- Short target aliases matching the file names: `ivf2::core` (`ivf2::ivf`), `ivf2::ui`,
  `ivf2::math`, `ivf2::music`, `ivf2::vis`, `ivf2::physics` and `ivf2::generator`
  (`ivf2::ivfgenerator`), in the build and in the installed package. The old target names
  keep working.
- The CMake option `IVF_WITH_RENOISE` is now `IVF2_WITH_RENOISE`, like the other options; the
  old name still works with a deprecation message.
- glad (the OpenGL loader) comes from vcpkg instead of being bundled: the port `glad` with the
  OpenGL 4.6 compatibility API (`glad::glad`, linked publicly by `ivf`; `find_package(ivf2)`
  finds it). The `ivf2::glad` target and the bundled `include/glad/`, `include/KHR/` and
  `src/glad/` are gone; `#include <glad/glad.h>` is unchanged. Applications that linked
  `ivf2::glad` directly link `glad::glad` instead.
- `Program::printAttribs()` (called when a shader program is linked) logs its attribute table at
  debug level instead of info: ten lines per program filled the console and the startup screen.

- The main menu bar of `GLFWSceneWindow` is hidden by default, so the scene is not covered. A
  small button in the top-left corner (faint while the mouse rests, brighter when it moves) and
  **Ctrl+M** show it; `showMainMenu()` in `onSetup()` starts with it visible,
  `setMenuButtonVisible(false)` hides the button too. `GLFWMusicSceneWindow` hides the button in
  presentation and export mode.
- Built-in shortcuts of `GLFWSceneWindow` react to key presses only (holding a key no longer
  flickers a toggle), letter keys only without Ctrl, Alt or Super (**Ctrl+G** no longer also
  toggles the grid), and none while an ImGui text field has the keyboard. In placement mode
  (`EnhancedSceneWindow`) C, L and M ignore Ctrl.
- `procedural1`, `procedural2`, `textures1`, `textures2`, `textures3` and `extrusions1` are
  `GLFWSceneWindow`s instead of plain `GLFWWindow`s (menu button, shortcuts window, inspectors;
  their keys are listed under **?** instead of in a panel); the images are unchanged. `hello_ivf`,
  `hello_pipeline`, `ui1` and `ui2` stay plain windows on purpose.
- `GLFWSceneWindow` no longer moves the 3D cursor on **T** (a leftover test shortcut); T is free
  for applications.
- `rigid_body1` is rewritten on `ivfphysics` (a pile of boxes, spheres, capsules and cylinders;
  drop, pause, step, reset). The vcpkg feature `examples` is replaced by `physics`.
- `solar_system` is reworked: all planets are one `InstancedMeshNode` (800 by default, up to
  5000), their orbit trails one fading line mesh instead of a `TraceNode` per planet, the stars a
  second instanced node; suns are `GlowMaterial` spheres with a coloured point light each, the
  planets PBR, with bloom and ACES tone mapping. Frame-rate independent substeps, seeded
  randomness (`IVF2_RANDOM_SEED`), a reorganised panel.
- `OverlayNode` lays out in window units instead of framebuffer pixels (`onLayout()`,
  `viewportWidth()`, `project()`), so overlays keep their size on high-DPI displays (macOS Retina,
  browsers); `ColorBar` and `Axes3D` render their labels at `pixelRatio()` times the resolution.
  `PointCloud` sizes in pixels are window units too. Unchanged on ordinary displays.
- Multisampled offscreen rendering uses a multisampled renderbuffer instead of a multisampled
  texture (same result; available in OpenGL ES 3 too).
- The colour picking buffer (`BufferSelection`) is RGBA8 with a 24-bit depth buffer.
- Render targets, the output step and the post-processing chain no longer leave their textures
  bound to texture units after use.

### Fixed

- `RoundedBox` had its height and depth swapped (`size.y` was the depth), and `Box` applied the
  y and z segment counts to the wrong axes. Both now follow x, y, z.
- `Mesh::updateNormals()` (used by deformers and glTF skinning and morph targets) computed
  normals for clockwise triangles only, so counter-clockwise meshes, such as animated glTF
  models, were lit from inside. It now follows the mesh's winding.
- **Ctrl+M** (shown in the View menu) now hides and shows the main menu; nothing handled it.
- Example panels positioned with fixed coordinates (`SetNextWindowPos({10, 10})`) opened relative
  to the screen corner, outside the application window, because ImGui viewports are on: they now
  use `placeNextWindow()`. `UiWindow::setPosition()` no longer calls `SetNextWindowPos()`
  immediately (outside a frame, where it applied to whichever window began next).

- Glyph textures and one- or two-channel images used the unsized internal formats `GL_RED`/`GL_RG`,
  which OpenGL ES rejects; they are `GL_R8`/`GL_RG8` now (what desktop drivers chose anyway).
- `RenderContext::wideLinesSupported()` queried `GL_CONTEXT_FLAGS`, which OpenGL ES does not have.
- `generator::SubdivideShape` did not compile with newer Clang (Emscripten).
- Multitexturing in the stock and bump shaders indexed the sampler array with a variable,
  which GLSL 3.30 and GLSL ES do not allow.
- Blur, pixelation and halftone effects used `textureSize()` (an integer vector) as a float
  vector; `default.frag` and `standard_lighting.fs` passed an integer exponent to `pow()`; the
  phong sample shaders in `data/shaders` used interface blocks. All are now valid GLSL ES too.
- Shader compile time: the shadow filter code (`shadow_glsl`) was inlined once per shadow map
  at every call, and sampled the maps with implicit derivatives inside loops. Now only the
  fetch branches on the map (`ivfShadowFetch()`, `textureLod()`) and multitexturing uses
  `textureGrad()`. With ANGLE's Direct3D backend (WebGL on Windows) the stock shader links in
  about 7 s instead of 25 s; desktop drivers and SwiftShader compile faster too. Same images.

## [2.0.0-alpha.3] - 2026-11-26

The rendering pipeline and scientific visualisation release: scenes are drawn through a render
queue (culling, sorting, transparency, automatic instancing) with camera and light uniform blocks,
an HDR pipeline (tone mapping, FXAA, MSAA), image-based lighting, cascaded and soft shadows for
directional, point and spot lights, SSAO and screen-space reflections, glTF 2.0 models with
skinning, morph targets and animations, hot reload of resources and CPU picking. The new
`ivf2::ivfvis` library adds data sets, colormaps, colour bars, point clouds, isosurfaces, slices,
glyphs, streamlines, volume rendering, 3D axes, readers for CSV, NumPy and VTK files, and 2D
plots with ImPlot.

### Changed (may require changes in your code)

- `PBRMaterial`: an albedo map is now multiplied by `setAlbedo()` (it replaced it before; the
  default albedo is white, so materials that set only the map look the same). The shader writes
  alpha 1 unless `setAlphaMode(AlphaMode::Blend)`.
- Shadows: the `IvfLights` block has `ShadowData shadows[4]` and a `shadowIndex` per directional
  and point light instead of `lightSpaceMatrices`; shadow maps are sampled as `shadowMaps[i]`
  on texture units 8-11 (`ivf::ShadowMapUnit`) instead of 1-4. Shaders that sampled
  `shadowMaps[i]` with `lightSpaceMatrices[i]` use `ivf::shadow_glsl` and `ivfShadowFactor()`.
  Only opaque nodes cast shadows (transparent ones did before). A light's `ShadowMap` is created
  by the first shadow pass instead of `setCastShadows(true)`.
- Meshes are uploaded to the GPU when first drawn instead of in `end()`: creating and changing
  geometry (primitives, `MeshNode`, `Mesh::updateVertices()`/`updateNormals()`) needs no OpenGL
  context, so scenes can be built before the window exists. `Mesh::vertexArray()` uploads on
  demand and returns the vertex array of the current context.
- Mesh vertex attributes use the fixed locations bound by `ShaderManager` (`aPos` 0, `aColor` 1,
  `aTex` 2, `aNormal` 3) instead of querying the program that was current at creation.
- Selection (`setSelectionEnabled(true)`) is rendered only after mouse movement, button presses,
  resizing or camera changes instead of every frame, so `onOverNode()` is no longer called every
  frame while the cursor rests on a node. Clicks pick the node under the cursor afresh.
- `GLFWSceneWindow` traverses the scene once per frame; the shadow, reflection, main and selection
  passes draw the same items (`LightManager::renderShadowMaps(const RenderQueue &)`,
  `PlanarReflection::render(const RenderQueue &)`).
- Scenes are drawn through a render queue: `Node::draw()` collects draw items
  (`Node::collect()`, `RenderQueue`) and draws them with a `Renderer`. Nodes keep their
  `doPreDraw()`/`doDraw()`/`doPostDraw()` hooks.
- Opaque objects are drawn sorted by shader program and material, then front to back (fewer
  state changes); `RenderQueue::sortForView()`.
- Nodes without any material (own or inherited) are drawn with a neutral default material instead
  of the material of the previously drawn node. `LineTrace` has its own unlit material.
- Material inheritance follows the scene: a node without a material uses its nearest ancestor's.
  Before, it used whatever material was applied last (often a previous sibling's).
- The built-in shaders (stock, PBR, bump, `GlowMaterial`, `MistMaterial`, `WaterMaterial`,
  `GradientSkyMaterial`) read the camera from the `IvfCamera` uniform block instead of plain
  `view`, `projection` and `viewPos` uniforms. Setting those by name on a built-in program (e.g.
  `program->uniformMatrix4("view", ...)`) no longer has an effect; use `TransformManager`.
  Your own shaders with plain camera uniforms keep working.
- The built-in stock, PBR and bump shaders read the lights from the `IvfLights` uniform block
  instead of plain `pointLights[]`/`dirLights[]`/`spotLights[]` uniforms. Call
  `LightManager::apply()` after changing lights (as before). The PBR shader uses at most 4
  directional lights (was 8). Your own shaders with plain light uniforms keep working.
- `MeshNode` adds one draw item per mesh: meshes of one node are culled, sorted and blended
  separately, and a mesh with its own transparent material is drawn with the transparent
  objects. The node's `doPreDraw()`/`doPostDraw()` run once per mesh, and `MeshNode::doDraw()`
  draws only the mesh being drawn; subclasses overriding `doDraw()` should call
  `MeshNode::doDraw()`.
- `CompositeNode` uses a material set on it (`setMaterial()` on a group used to be ignored
  because groups had `setUseMaterial(false)` by default).

### Added

- `ivfvis`, a new library for scientific visualisation (`ivf2::ivfvis`, `<ivfvis/ivfvis.h>`,
  option `IVF2_BUILD_VIS`): data sets with named scalar and vector arrays (`UniformGrid` with
  trilinear `sample()` and `gradient()`, `PointSet`), `VectorField` (from grids, functions or
  `FlowField`), `Colormap` (viridis, magma, inferno, plasma, cividis, turbo, coolwarm, gray, or
  your own stops; range, log scale, reversal, steps, out-of-range and NaN colours),
  `colorVertices()`/`useVertexColors()` for colouring meshes by values, `ColorBar` and
  nice-number ticks (`niceTicks()`, `logTicks()`, `formatTick()`). New example `vis_colormaps1`.
- `ivfvis::PointCloud`: draws a `PointSet` as point sprites (discs, shaded spheres or squares) in
  one draw call, coloured by a scalar array through a colormap looked up on the GPU, sized in
  world units or pixels and optionally by an array, with transparency and point picking
  (`RayHit::point`). New example `vis_points1`.
- `Node::intersectRay()`: nodes without triangles can provide their own ray test for `pick()`.
- `ivfvis::Isosurface` (marching cubes on a `UniformGrid`, gradient normals, colouring by another
  array, live iso value) and `ivfvis::SlicePlane` (axis-aligned or any plane through the grid,
  unlit colormapped values, contour lines); `extractIsosurface()`, `extractSlice()` and
  `contourLines()` return the geometry as `SurfaceData` without OpenGL. New example `vis_scalar1`.
- `ivfvis::Glyphs` (arrows, cones or lines on a sample grid or given positions, scaled by
  magnitude or constant, coloured through a colormap, picked per glyph) and
  `ivfvis::Streamlines` (RK4 tracing forward, backward or both, as lines or tubes coloured by
  field strength); `traceStreamline()`/`traceStreamlines()` without OpenGL and seed helpers
  (`seedLine`, `seedPlane`, `seedCircle`, `seedRandom`). New example `vis_vectors1`.
- `ivfvis::Volume`: volume rendering of a grid's scalar array by ray marching, with a transfer
  function (colormap colours, opacity curve; `opacityAt()`, `transferTable()`), density, sample
  count and gradient shading; rays stop at opaque geometry. New example `vis_volume1`.
- `ivfvis::Axes3D`: axes around a box with grid lines on the walls facing away from the camera,
  ticks and screen-space labels on one outline edge per axis, and titles; `axisEdge()`. New example
  `vis_axes1`.
- 2D plots with ImPlot: ivfui creates an ImPlot context per window with its ImGui context (CMake
  option `IVF2_WITH_IMPLOT`, vcpkg feature `implot`, `IVF2_HAS_IMPLOT` in `<ivf/config.h>`); ivfvis
  prepares plot data with `sampleLine()` (`LineSamples`) and `histogram()` (`Histogram`). New example
  `vis_dashboard1`.
- ivfvis readers: `readCsv()` (`Table`, `pointsFromTable()`), `readNpy()` (`gridFromNpy()`,
  `pointsFromNpy()`) and `readVtk()` for legacy `.vtk` files (ASCII and binary, versions up to 5.1)
  and VTK XML `.vtu`, `.vtp` and `.vti` files (ASCII, base64 and appended data, zlib); results as
  `VtkData` (grid or points with arrays, triangles, lines) and `createMeshNode()`. XML reading uses
  pugixml and miniz behind the new CMake option `IVF2_WITH_VTK_XML` (vcpkg feature `vtk-xml`).
  New example `vis_readers1`.
- `OverlayNode::project()`, `sceneView()`, `sceneProjection()`, `parentWorld()`: overlays can
  place children at the screen positions of 3D points.
- `Texture3D`: single-channel 3D textures(R8, R16F, R32F) kept on the CPU and uploaded per render
  context when bound.
- `OverlayNode`: children drawn in window pixel coordinates over the scene (HUDs, legends).
- `TextNode::setResolution()` (glyph pixel size, for sharp text at a known size),
  `TextNode::setColor()`/`setUseColor()` (fixed colour independent of lighting).
- `Mesh::colors()`, `Mesh::updateColors()`, `MeshNode::updateColors()` and `Mesh::vertexCount()`:
  change vertex colours after a mesh was built.
- Transparency: materials with alpha < 1 are drawn after all opaque objects, back to front, with
  alpha blending (`setAlpha()` had no visible effect before). Blended materials (`GlowMaterial`,
  `MistMaterial`, ...), particles and billboards are ordered the same way, so blended nodes no
  longer need to be added last. `Node::setRenderLayer()` chooses a layer explicitly
  (`RenderLayer::Background`, `Opaque`, `Transparent`, `Overlay`). New example `transparency1`.
  Transparent meshes are drawn in two passes (back faces, then front faces), so their own
  triangles blend in the right order; `Mesh::clockwise()` tells which winding faces outwards.
- Frustum culling: `GLFWSceneWindow` skips items outside the camera (main and selection passes),
  the light (shadow maps) or the mirrored camera (reflections). `ivf::Frustum`,
  `Renderer::execute(queue, frustum)` and `Renderer::stats()` are public.
- A node can be shown in several windows: each OpenGL context gets its own GPU copy of a mesh
  (`multi_window1` shares a floor between two windows).
- `RenderContext::lifetime()` and `RenderContext::deleteLater()` for objects that hold GL
  resources in several contexts.
- The renderer draws into an explicit render context: `Renderer(RenderContext &, RenderPass)`,
  `LightManager::renderShadowMaps(context, queue)`, `PlanarReflection::render(context, queue)`,
  `Node::draw(context)`, `Mesh::draw(context)`. Nodes can override `Node::doDrawPass(const
  DrawContext &)` to see the pass (`RenderPass::Main`, `Shadow`, `Reflection`, `Selection`),
  the render context and the camera; its default calls `doDraw()`.
- Render statistics: `Renderer::stats()` also counts draw calls, shader program changes and
  material applications; `GLFWSceneWindow::renderStats()` reports them per pass, the
  *Windows > Render Statistics* window shows them, and `IVF2_RENDER_STATS=n` logs them every n
  frames. `RenderContext::counters()` gives the running totals. New user guide page
  *Render Queue*.
- `Program` caches uniform locations: the driver is queried once per name after each `link()`
  (switching to a `ShaderMaterial` or `BumpMaterial` used to query dozens per draw). Render
  statistics count the remaining driver queries (`uniformLookups`, *Lookups* column).
- Camera uniform block `IvfCamera` (`ivf/uniform_blocks.h`): view, projection, view-projection
  and camera position in a std140 uniform buffer shared by all programs of a render context.
  Shaders declare the block (`IVF_CAMERA_BLOCK_GLSL` for C++ strings) and need no per-program
  upload; `Program::link()` binds it, `TransformManager::syncCameraBlock()` writes it when the
  camera changes.
- Ray picking: `ivf::pick(queue, ray)` and `GLFWSceneWindow::pick(x, y)` return the nearest object
  under a ray with the exact surface point, normal and triangle (`RayHit`), tested against the
  meshes' triangles through a bounding volume hierarchy per mesh (`Mesh::bvh()`, `MeshBvh`);
  `pickAll()`, `PickOptions`, `Ray`, `rayFromScreen()`, `cameraRay()`.
  `setSelectionMethod(SelectionMethod::Ray)` drives hover and click events by ray casting
  instead of the selection buffer. New example `picking1`.
- Hot reload: `ResourceWatcher`(`RenderContext::resourceWatcher()`) reloads textures
  (`watchTexture()`, into the same texture), models (`watchModel()`; `GltfModel::reload()` keeps
  the animation and time) and any other files (`watch()` with a reload function) when they are
  saved, after the file has stopped changing. Failed reloads keep the old version. Shader hot
  reload (`ShaderWatcher`) uses it and no longer retries a broken shader every half second.
  `Texture::filename()`. New example `hot_reload1` and guide page *Hot Reload*.
- glTF 2.0 models:`GltfModel::load()` reads `.gltf`/`.glb` files (also without assimp) into
  the scene graph with their node hierarchy, PBR materials (base colour, metallic-roughness,
  normal, occlusion and emissive textures, alpha modes, vertex colours), skinned meshes, morph
  targets and animations (`setAnimation()`, `setTime()`, `setLooping()`, `setMorphWeights()`).
  `ModelLoader::load()` uses it for glTF files. `TransformNode::setRotation()` takes a quaternion.
  `PBRMaterial` gains `setMetallicRoughnessMap()`, `setEmissiveMap()`, `setAlphaMode()` with
  `setAlphaCutoff()`, and `setUseVertexColors()`; `Texture::loadFromMemory()` and `setImage()`.
  New example `gltf1`.
- Screen-space effects:`SsaoEffect` (ambient occlusion from the depth buffer: darker creases,
  corners and contacts) and `ScreenSpaceReflectionEffect` (reflections of the visible scene in
  floors and other surfaces facing one direction, with roughness and Fresnel). Effects also get
  the `projection` and `view` matrices. New examples `ssao1` and `ssr1`, guide page
  *Ambient Occlusion and Reflections*.
- Better shadows: cascaded shadow mapsfor directional lights
  (`DirectionalLight::setShadowCascades()`, `setShadowDistance()`, `setCascadeSplitLambda()`),
  shadows from point lights in all directions (`setCastShadows(true)` on a `PointLight`,
  `setShadowRange()`) and from spot lights (`SpotLight::setShadowRange()`), and soft shadows(`Light::setShadowFilter()` with `ShadowFilter::Hard`,
  `Pcf` or `Pcss`, `setShadowFilterRadius()`, `setShadowSoftness()`), with `setShadowBias()`
  and `setShadowNormalBias()` against acne. PBR materials receive shadows. `Node::setCastShadows()`
  leaves a node out of the shadow maps; `setDebugShadow(5)` shows the cascades. Custom shaders
  can sample shadows with `ivf::shadow_glsl` and `ivfShadowFactor()`. New examples
  `cascaded_shadows1` and `point_shadows1`.
- Image-based lighting: `EnvironmentMap` loadsan equirectangular `.hdr` environment (or
  generates an HDR sky with `loadSky()`) and precomputes irradiance, prefiltered reflections and a
  BRDF table on the GPU; `PBRMaterial::setEnvironment()` lights materials with it (diffuse light
  and reflections that blur with roughness), `Skybox::create(env->cubemap())` shows it and
  `Skybox::setLod()` blurs it. `PBRMaterial::setEnvironmentIntensity()`, `setToneMapping(false)`
  for linear HDR output, `Cubemap::allocate()`, `ivf::writeHdr()`. New example `ibl1` and user
  guide page *PBR and Image-Based Lighting*.
- HDR output: `GLFWSceneWindow::setToneMapping()` (`ivf::ToneMapping`: None, Reinhard, ACES, AgX),
  `setExposure()`, `setGamma()` and `setFxaa()` map the floating-point scene image to the display
  as the last step after all effects; `setMsaaSamples()` sets the multisampling of the offscreen
  image (was fixed at 4). Tone mapping or FXAA turn render to texture on. The defaults leave
  images unchanged. `MipBloomEffect::setToneMapping(false)` leaves tone mapping to the window. New
  example `hdr1` and user guide page *HDR and Tone Mapping*.
- Automatic instancing: copies of a mesh that an `InstanceNode` draws with the same material and
  textures are drawn with one instanced draw call (opaque objects, all passes). Custom shaders
  without the instance attributes get one draw per copy, so images do not change.
  `RenderContext::setAutoInstancing()` and `IVF2_AUTO_INSTANCING=0` turn it off; render
  statistics count `instances`. `Mesh::drawInstances()` and `DrawContext::instances` are public;
  `ivf/instancing.h` (`InstanceAttributes`, `bindInstanceAttributes()`) is shared with
  `InstancedMeshNode`. New example `auto_instancing1`.
- Lights uniform block `IvfLights`: all lights, shadow matrices and counts in one uniform buffer
  shared by all programs, uploaded by `LightManager::apply()` only when a light changed
  (`IVF_LIGHTS_BLOCK_GLSL`, `LightsBlock`). Switching to a lit `ShaderMaterial`, `PBRMaterial` or
  `BumpMaterial` no longer uploads every light to that program.

### Fixed

- API reference: examples grouped by topic, wrong parameter names and duplicate example names in
  the documentation comments fixed, `ivfvis` and `ivfmath` included, styled like the user guide.
- Lit materials with vertex colours (`Material::setUseVertexColor(true)`) used the material's
  diffuse and ambient colour for the light; the vertex colour now takes their place.
- Every `TextNode` rendered its own 128 glyph textures (never freed); glyphs are now created once
  per font and size by the `FontManager` (`FontManager::glyphs()`) and shared.
- A window with selection enableddrew its first frame into the selection buffer
  (`BufferSelection::initialize()` left its framebuffer bound).
- Nodes with a `PBRMaterial`, `BumpMaterial` or `ShaderMaterial`were drawn into shadow maps
  with their own program (the camera's projection) instead of the light's: their shadows were
  wrong or missing. The shadow pass now keeps the depth program (`ShaderManager::lockProgram()`).
- Shadow maps were bound to texture units 1-4, shared with multitexturing and the PBR maps.
- The shadow pass left the cull face mode at `GL_FRONT`.
- `FrameBuffer` leaked its multisampled objectswhen multisampling was turned off.
- Loaded models: a node with several meshes of different materials showed all of them with the
  last mesh's material; further meshes now get their own material (`Mesh::material()`).
- A mesh's own `ShaderMaterial` (`Mesh::setMaterial()`) stayed applied after the mesh was
  drawn.
- `MeshNode::showNormals()` always returned false.
- Shadows of a directional light that is not the first shadow caster: shadow maps and their
  matrices were packed by caster while the shaders read them by light index.
- `Program::uniformLoc()`, `attribId()` and `bindAttribLoc()` passed `std::string_view` data to
  OpenGL without a terminating null; `uniformMatrix4Array()` sets the whole array in one call.
- Bounding boxes of `Box`, `RoundedBox` and `Plane` were half their real size (and those of the
  other generator primitives were approximations): primitives now use the box computed from their
  vertices. Code using scene extents (camera framing, `Extents`) sees the correct size.
- `MeshNode::updateVertices()` updates the bounding box.
- Selection on high-DPI displays (macOS Retina): the selection buffer and its viewport now use window
  coordinates like the mouse position, so hovering and clicking pick the object under the cursor.
- Hovering only reports a node while the cursor is over the window; outside it (or in hidden
  windows) the selection buffer was read at undefined pixels.
- Automatic shadow framing (`LightManager::setAutoCalcBBox(true)`, the default) used an empty,
  infinitely large scene box; it now fits the shadow maps to the scene's bounding boxes, and the
  shadow and main passes use the same light matrix.
- With selection enabled, every frame rendered the shadow maps twice and called `onDraw()` twice;
  the selection pass now draws the frame's collected items only.
- Line widths above 1 (`Mesh::setLineWidth`) now work on Windows and Linux: windows no longer
  request a forward-compatible OpenGL context there (macOS still needs one and keeps
  1-pixel lines). Scenes with wide lines look different from before.

## [2.0.0-alpha.2] - 2026-11-22

### Changed (may require changes in your code)

- C++23 is required (MSVC 2022, GCC 13, Clang 17, Xcode 16 or newer).
- Loaders and shader compilation report failures as `ivf::Result<T>`
  (`std::expected<T, ivf::Error>`): `ShaderManager::compileProgramFromFiles`/`FromStrings`,
  `load*Shader()`, texture, font and model loading. The old functions remain as `[[deprecated]]`
  wrappers. Results are `[[nodiscard]]`.
- GL state lives in a per-context `ivf::RenderContext` (`renderContext()->lights()`, ...).
  `XxxManager::instance()` still works and forwards to the current context.
- glm is the only math library (also in the generator); the bundled glm and dirent are gone.
- Getters are named after the property: `getTexture(i)` -> `texture(i)`, `getAmplitude()` ->
  `amplitude()`, `getProperties()` -> `properties()` and 18 more, with deprecated aliases.
  101 getters are now `const`, `create()` factories are `[[nodiscard]]`, and string parameters are
  `const std::string &`.
- Public headers no longer include assimp, FreeType, miniaudio, RtMidi, stb, nlohmann-json or ImGui
  (ivf core); stb is available through `ivf/image_io.h`.
- Repository layout: library runtime data moved from `bin/` to `data/` (`shaders/`, `fonts/`),
  example assets to `examples/assets/`. Build output goes to `build/<preset>/bin/` and `lib/`, with a
  `<Config>` level only for multi-config generators such as Visual Studio
  (`IVF2_OUTPUT_IN_SOURCE_TREE=ON` puts them in the source tree).

### Added

- Modern CMake build: presets, static targets exported as `ivf2::<name>`, install rules and
  `find_package(ivf2)`, vcpkg auto-detection, precompiled headers, `ivf2_copy_runtime_files()`.
- Optional dependencies `IVF2_WITH_ASSIMP`, `IVF2_WITH_FREETYPE`, `IVF2_WITH_AUDIO`,
  `IVF2_WITH_MIDI` (default ON) with `IVF2_HAS_*` macros in the generated `<ivf/config.h>`.
- CI on Windows, Linux and macOS with warnings as errors, unit tests, a package consumer build,
  a minimal (all options off) build, CodeQL and visual regression tests (`IVF2_VISUAL_TESTS`).
- Diagnostics: OpenGL debug output routed to the Logger, `ivf::glLabel()`, logger sinks, compact
  log format with wrapping.
- Unattended runs: `IVF2_HIDE_WINDOWS`, `IVF2_EXIT_AFTER_FRAMES`, `IVF2_SCREENSHOT`,
  `IVF2_SCREENSHOT_UI`, `IVF2_FIXED_TIMESTEP`, `IVF2_RANDOM_SEED` (`ivf::automaticSeed()`).
- `ivfmusic`: song-driven scenes (`GLFWMusicSceneWindow`, `Automation`, Renoise `.xrns` scores,
  MIDI `LiveControls`, `AutomationRecorder`), blend materials (`GlowMaterial`, `MistMaterial`,
  `GradientSkyMaterial`), `PathCameraManipulator`.
- Effects framework and post-processing effects (bloom, mip bloom, fog, depth of field, ...),
  planar reflections, procedural and GPU-generated textures, multitexturing, bump mapping,
  frame export, particle systems, flow fields, tweens and timers.
- `SECURITY.md`, `CONTRIBUTING.md`, this changelog, issue and pull request templates.

### Fixed

- Crash on exit on Linux: windows and their scenes are now destroyed before `glfwTerminate()`.
- High-DPI displays (macOS Retina): the camera manipulator mixed window and framebuffer sizes,
  so the mouse ray for the 3D cursor was wrong and the projection was recomputed every frame
  while a mouse button was held.
- Bugs found by enabling `/W4` and `-Wall -Wextra`: `Capsule` ignored its constructor
  arguments, keyframe tension was ignored, `GridLayout` setters were stubs,
  `PolyLinePath::setSegments` did nothing, `TransformManager::rotateToVector` used the wrong axis,
  click callbacks in `GLFWSceneWindow` never fired, missing virtual destructors.
- A window whose `onSetup()` fails is closed instead of crashing in `onDraw()`.

### Removed

- Unused files: `test_span.cpp`, `include/ivf/logger.cpp`, the outdated root `shaders/`
  directory, `examples/_example8`, the embedded font `ivf_font.cpp` and the `python/` scripts.

### Security

- Vulnerabilities are reported privately through GitHub (see [SECURITY.md](SECURITY.md)).

## [2.0.0-alpha] - 2025-06-22

First public pre-release of ivf2: scene graph, primitives, materials and lighting, textures,
text rendering, model loading with assimp, keyframe animation, procedural geometry (generator),
ImGui-based user interface and around 20 examples.

[Unreleased]: https://github.com/jonaslindemann/ivf2/compare/v2.0.0-rc.1...HEAD
[2.0.0-rc.1]: https://github.com/jonaslindemann/ivf2/compare/v2.0.0-beta.4...v2.0.0-rc.1
[2.0.0-beta.4]: https://github.com/jonaslindemann/ivf2/compare/v2.0.0-beta.3...v2.0.0-beta.4
[2.0.0-beta.3]: https://github.com/jonaslindemann/ivf2/compare/v2.0.0-beta.2...v2.0.0-beta.3
[2.0.0-beta.2]: https://github.com/jonaslindemann/ivf2/compare/v2.0.0-beta.1...v2.0.0-beta.2
[2.0.0-beta.1]: https://github.com/jonaslindemann/ivf2/compare/v2.0.0-alpha.3...v2.0.0-beta.1
[2.0.0-alpha.3]: https://github.com/jonaslindemann/ivf2/compare/v2.0.0-alpha.2...v2.0.0-alpha.3
[2.0.0-alpha.2]: https://github.com/jonaslindemann/ivf2/compare/2.0.0-alpha...v2.0.0-alpha.2
[2.0.0-alpha]: https://github.com/jonaslindemann/ivf2/releases/tag/2.0.0-alpha
