# ivf2 Roadmap

The plan for making ivf2 a high-quality, widely usable C++ library for interactive 3D
visualisation, scientific visualisation and creative coding. It started from a review of the
code base in November 2026. Finished work is summarised here in a few lines; `CHANGELOG.md` and
the user guide have the details, and the git history of this file has the full design notes.

## Status (December 2026)

Latest release: **2.0.0-beta.4** (13 December 2026; the Python package on PyPI). Procedural generation (3.9,
`roadmap/ROADMAP_PROCEDURAL.md`) is done apart from GPU compute versions. MIDI control (3.10,
`roadmap/ROADMAP_MIDI.md`): phases 1-2 (the `ivfmidi` library, panel, learn, example), 2b (MIDI in every scene window), 3 (`LiveControls` on ivfmidi) and 4 (feedback, snapshots) are done. The Python bindings (3.2, `roadmap/ROADMAP_PYTHON.md`) are released with beta.4:
everything but `ivf2.midi` (phase 6.3), with the open items listed there.
2.0.0 after the API changes listed under "Towards 2.0.0" (the API is frozen at 2.0.0: renames
then keep `[[deprecated]]` aliases until 3.0), a release candidate, and some use of the beta.

| Phase | State |
|-------|-------|
| 0 - Build system | Done |
| 1 - Foundations | Done (open items below) |
| 2 - Rendering | Done (open items below) |
| 3 - Differentiators | 3.1 `ivfvis`, 3.3 web target and 3.7 `ivfphysics` done; 3.9 procedural generation (phases 1-7) done |
| 4 - Reach | vcpkg port in the repository; registry submission open |

### Towards 2.0.0

Done (December 2026):

- **Dependencies and packaging:** glad from vcpkg; library files `ivf2_core`, `ivf2_ui`,
  `ivf2_math`, ... with short target aliases (`ivf2::core`, `ivf2::ui`, ...); `IVF2_WITH_RENOISE`.
- **Licences:** stated in `THIRD_PARTY_NOTICES.md` and `LICENSES/`; ivf2 is MIT. The primitives'
  meshes come from ivf2's own builders (`ivf/geometry_builders.h`); the LGPL generator library
  moved to a fork (<https://github.com/jonaslindemann/generator>), used only by the optional
  `ivfgenerator` (`IVF2_WITH_GENERATOR`). The unused Roboto font is removed.
- **vcpkg port** in `ports/ivf2/` (overlay; features for the optional parts). CI (`port.yml`)
  installs it with all features from the checked-out source on Windows, Linux and macOS and
  builds `tests/package` against it. vcpkg baseline of December 2026.
- **API cleanup for the beta:** the deprecated wrappers and the managers' `instance()`
  forwarders are removed (managers are reached through `renderContext()`); the virtual `get*`
  functions are renamed (`Deformer::output()`, `ProceduralTexture::pixel()`,
  `effect()`/`effectCount()`); input uses `ivf::Key`, `ivf::MouseButton`, `ivf::InputAction`
  and `ivf::Modifiers` (`ivf/input.h`) instead of GLFW codes. Shader loading is logged at
  debug level.

Open (decided December 2026; each on its own branch; renames keep `[[deprecated]]` aliases):

1. **API changes that must come before the freeze:**
   - a. `Material::apply()`/`unapply()` take the `RenderContext &` being drawn into.
     *Done* (December 2026): the renderer, `Node` and `Mesh` pass it; the stock materials use it
     instead of `RenderContext::currentOrFallback()`. `Node::doPreDraw()`/`doDraw()`/
     `doPostDraw()` keep their signatures (decided: nodes that need the context override
     `doDrawPass(const DrawContext &)`); lights and managers still use `currentOrFallback()`
     internally (no API change, 2.x).
   - b-d. *Done* (December 2026): `Effect::load()` returns `Result<void>` (checks the program
     after `doLoad()`, which stays `void`); `addEffect()` loads effects that are not loaded yet,
     so examples and guide no longer call `load()`. `GpuProceduralTexture::regenerate()` returns
     `Result<void>`, `update()` regenerates when a setting changed; the `GPU*` texture classes
     are renamed `Gpu*` (deprecated aliases). `ShaderWatcher::watch()` returns `Result<void>`;
     `ResourceWatcher`'s reload functions, `reloadNow()` and the `setOnReload()` callback carry
     `Result<void>`, so reload errors (compiler messages) reach the callback (the `bool` forms
     are deprecated overloads); a shader reload that does not link keeps the old program.
   - e. ImGui out of the core. *Done* (December 2026): `DebugDraw::flush()` projects the text
     labels, `labels()` returns them and `GLFWSceneWindow` draws them with ImGui; `drawUi()` is
     removed and `ivf` no longer links ImGui. Fixed on the way: labels with a duration never
     expired, labels behind the camera were drawn mirrored, and ImGui's foreground list without a
     viewport (the current window's) left the labels out of screenshots.
   - f. A review of the public headers (abbreviations in names, `typedef`, `get` prefixes,
     `const`, `[[nodiscard]]` on `Result`, string parameters; clang-tidy
     `readability-identifier-naming`), including names the Python bindings work around. Found
     *Done* (December 2026): `using` everywhere, `[[nodiscard]]` on all `Result` functions,
     `const` getters; abbreviations as words (`PbrMaterial`, `GlBase`, `loadHdr()`, ...; `GLFW*`
     kept, decided), CamelCase enum values, `sm*`/`mm*` and the raw-pointer manager aliases
     deprecated (all with deprecated aliases); `Result` for file I/O and shaders (`Shader`,
     `Program::link()`, `writePng()`/`writeHdr()`, the ivfmusic loaders; device functions such as
     `AudioManager::init()` and `MidiController::openPort()` stay `bool`, decided). Strings by
     value where they are kept are allowed (CONTRIBUTING.md). Left for 2.x:
     `GLFWWindow::width()`/`height()` are not `const` (they return the framebuffer size and
     update the stored size as they do; a pure getter and an explicit update would be cleaner),
     `TextNode::textWidth()`/`textHeight()` compute lazily; clang-tidy
     `readability-identifier-naming` as a CI job (with the other clang-tidy checks).
2. **Python:** windows on a real Mac (`first_scene.py`, `run()` on the main thread, `render()` on
   Retina displays, notebooks, Ctrl+C, the stock shaders on OpenGL 4.1); a release check script
   that installs the wheel from TestPyPI and runs `python/tests`, the examples and the notebook
   with OpenGL, listed in `CONTRIBUTING.md`; the same deprecation rule for Python
   (`DeprecationWarning` until 3.0) stated in the guide. `ivf2.midi` (phase 6.3) comes with 2.1.
   *Done* (December 2026): `tools/python_release_check.py` (fresh virtual environment, ivf2
   from TestPyPI, PyPI, a wheel or the checkout, all of `python/tests` with OpenGL, the guide's
   first script hidden and in a window with a checklist), in CONTRIBUTING.md's release steps;
   passes on Windows with 2.0.0b4. The rule is in the guide ("Versions and deprecations").
   Open: the run on a real Mac (the script's checklist covers the items above).
3. **Release:** 2.0.0-rc.1 after 1, then fixes only; submit the port to the vcpkg registry (at
   the release candidate or 2.0.0; vcpkg's CI must support C++23 on all triplets ivf2
   supports); a migration guide from the alphas and betas to 2.0.
   *Prepared* (December 2026): the guide page "Migrating to 2.0"
   (`docs/docs/getting_started/migration.md`); the version is 2.0.0-rc.1 in `CMakeLists.txt`
   and `vcpkg.json` with its changelog section. Open: tagging `v2.0.0-rc.1` (after the Mac run
   of item 2), then the port and registry update (CONTRIBUTING.md steps 4-5) and the
   submission to the vcpkg registry.

### Open items from finished work

- **Render queue and context (1.2, 2.1):** lights and managers without
  `RenderContext::currentOrFallback()` (materials get the context since 1a above);
  `setMaterialOverride()` (decided, opt-in).
- **Dependencies (1.3), error handling (1.6):** see "Towards 2.0.0" (1b-1e).
- **CI and tests (1.1, 1.8, 1.9):** Ubuntu/Clang, sanitizer, `clang-format` and `clang-tidy`
  jobs; EGL instead of Xvfb; Windows/macOS visual references; `music_scene1` in the visual
  tests (`--export`); Git LFS for assets and references.
- **Rendering (2.3-2.7):** SMAA, automatic exposure; `.exr` environment maps; PBR alpha;
  per-material reflectivity and normals for SSR (needs a normal/material pass), temporal
  accumulation; glTF GPU skinning, lights, cameras, texture transforms, Draco/meshopt,
  alpha-mask shadows.
- **Visualisation (3.1):** GPU colormap path for crisp band edges; overlay size on high-DPI
  screens; picking acceleration and shadows for very large point clouds; instanced glyphs;
  transparent objects inside volumes, empty-space skipping, a transfer function editor; axis
  labels hidden behind data, minor ticks, log axes; readers for cell data, `.vts`/`.vtr`,
  `.vtm`, `.npz`.
- **Web (3.3):** shadows evaluated once per map instead of once per light loop (shader link
  time with ANGLE/D3D, ~7 s to ~2 s; needs shadows computed in `main()`); ccache hits for the
  wasm build; mobile browsers untested.

## Done

### Phase 0 - Build system

Modern target-based CMake (`ivf2_add_library()`, per-target dependencies, `cmake/`), presets
for Visual Studio, Ninja and the web, out-of-source builds under `build/<preset>/`, install and
export with `find_package(ivf2)` and components, vcpkg manifest with features per optional
dependency.

### Phase 1 - Foundations

1. **CI:** `build.yml` on Windows, Linux and macOS (full matrix on pull requests, nightly,
   manual runs and releases; Linux only on pushes to `main`), minimal preset, package consumer
   test, ccache, CodeQL, docs, web and port workflows.
2. **Render context:** `ivf::RenderContext` owns the GL-bound managers of one OpenGL context;
   hosts create it (`create(loader)`, `setupDefaults()`); several windows and embedding in
   other toolkits (`multi_window1`, `embedding1`). The render queue takes the context
   explicitly.
3. **Private third-party headers:** assimp, FreeType, miniaudio, RtMidi, stb and nlohmann-json
   are private to `ivf`, the first four optional (ImGui is used only from ivfui on); `header_check_<lib>` targets
   enforce it.
4. **One math library:** glm (from vcpkg) only.
5. **Diagnostics:** GL debug output to the Logger, labels on GL objects, log sinks,
   automation variables (`IVF2_HIDE_WINDOWS`, `IVF2_EXIT_AFTER_FRAMES`, `IVF2_SCREENSHOT`, ...).
6. **Error handling:** `ivf::Result<T>` (`std::expected`) for loaders and shader compilation.
7. **API polish:** warning-free at `/W4` and `-Wall -Wextra -Wpedantic` (warnings as errors in
   CI), `[[nodiscard]]` factories, `const` getters, naming without `get` prefixes.
8. **Visual regression tests:** the examples rendered with Mesa llvmpipe and compared with
   `tests/visual/reference/`.
9. **Repository hygiene:** `data/` and `examples/assets/`, `CONTRIBUTING.md`, `CHANGELOG.md`,
   templates, versioned releases from tags (`release.yml`).

### Phase 2 - Rendering

1. **Render queue:** `collect()` builds draw items (world bounds, resolved material and
   textures), `Renderer::execute()` draws them per pass with frustum culling; opaque front to
   back, transparent back to front; statistics.
2. **Uniform handling:** location cache, `IvfCamera` and `IvfLights` uniform blocks, one item
   per mesh, automatic instancing.
3. **HDR pipeline:** RGBA16F scene and effect chain, output step with exposure, tone mapping
   (Reinhard, ACES, AgX), gamma and FXAA; MSAA control.
4. **Image-based lighting:** `EnvironmentMap` (irradiance, prefiltered maps, BRDF LUT on the
   GPU), `PBRMaterial::setEnvironment()`.
5. **Shadows:** cascades for directional lights, PCF/PCSS, point and spot light shadows in a
   depth atlas per light.
6. **SSAO and screen-space reflections** as effects working from depth.
7. **glTF 2.0:** `GltfModel` with PBR materials, hierarchy, skinning, morph targets and
   animations.
8. **Hot reload:** `ResourceWatcher` for textures, models and shaders.
9. **CPU picking:** `pick()` with per-mesh BVHs, `SelectionMethod::Ray`.

Decisions that still shape the code:

- *Material inheritance follows the scene:* a node's own material, else the nearest
  ancestor's, else a neutral default; `Mesh` material > node material > ancestor material;
  textures inherit by the same rule; instances resolve per path.
- *Transparency is automatic:* alpha < 1 puts an item in the transparent bucket (blended,
  back to front).
- *Selection on demand:* the selection buffer is redrawn only after mouse input or camera
  changes.
- *Meshes in several windows:* CPU data in the mesh, one GPU copy per render context created
  on first draw.
- *Custom `doDraw()` nodes* stay supported permanently through callback items.

### Phase 3 - Differentiators (so far)

1. **`ivfvis`:** data sets, colormaps and colour bars, `OverlayNode`, point clouds,
   isosurfaces, slices, glyphs, streamlines, volumes (`Texture3D`), `Axes3D`, readers (CSV,
   `.npy`, VTK legacy and XML), 2D plots with ImPlot.
3. **Web target:** preset `wasm` (Emscripten, WebGL 2), shaders translated to GLSL ES at
   compile time, all examples but five live at <https://jonaslindemann.github.io/ivf2/web/>,
   smoke tests in headless Chrome in CI.
7. **`ivfphysics`:** ReactPhysics3D behind ivf2 types (pimpl): worlds with fixed steps and
   interpolation, bodies and shapes, queries and events, joints and compound bodies, dragging
   and throwing, debug drawing; the sandbox `physics_sandbox1`; guide section "Physics".

## Next

### Phase 3 - Differentiators (remaining)

2. **Python bindings** (nanobind) for the scene graph, primitives, materials and windowing;
   wheels on PyPI. Opens the library to scientists, students and Jupyter users. Plan and
   decisions in `roadmap/ROADMAP_PYTHON.md`; phases 0 (groundwork, prototype wheels), 1 (scene, windows, events, picking), 2 (behaviors, animation, panels), 3 (`ivf2.vis`), 4 (notebooks and figures), 6.1 (`ivf2.physics`) and 6.2 (`ivf2.proc`) are done; phase 5 (release
   on PyPI, guide section "Python") is done: released with 2.0.0-beta.4.
4. **Headless and offline rendering:** rendering without a visible window (EGL/OSMesa), video
   export through an ffmpeg pipe from `FrameWriter`, deterministic time stepping; for
   figures, CI and music videos. Images larger than the display: the passes draw into the window's
   default framebuffer (`glBindFramebuffer(..., 0)` in the post processor, shadow maps and
   selection), so `renderToImage()` and Python's `render()` are limited to the size of a window.
5. **Text and 2D overlay:** SDF/MSDF fonts for crisp scalable text; a 2D drawing layer (thick
   lines, shapes, images) for HUDs and creative coding.
6. **GPU compute:** compute-shader particles and fields where GL 4.3 is available, transform
   feedback on macOS.
8. **Editor:** `editor1` grown into a scene editor with gizmos (ImGuizmo), undo/redo and
   saving through `SceneSerializer`.
9. **Procedural generation** (`ivfproc`): seeded noise with GLSL twins, mesh operations and
   sampling, implicit surfaces (SDF) meshed with marching cubes, terrain with erosion,
   scattering through instancing, L-systems, trees and shape grammars, Wave Function
   Collapse and voxels, growth methods. Plan and decisions in `roadmap/ROADMAP_PROCEDURAL.md`.
   *Done* (December 2026, phases 1-7; GPU compute versions open with 3.6): `ivfproc` with noise and its GLSL twin, mesh
   operations, sampling, fields, `ProceduralNode`; marching cubes moved to the core; signed
   distance fields (`Sdf`, marching cubes and dual contouring, `SdfPreview`); terrain (height
   fields, erosion, `TerrainMaterial`); scattering with procedural rocks, bushes and grass;
   L-systems, space colonisation and a shape grammar for buildings; `proc_noise1`,
   `proc_sdf1`, `proc_sdf2`, `proc_terrain1`, `proc_scatter1`, `proc_lsystem1`, `proc_city1`.
   Their open items are done too (context-sensitive L-systems, JSON grammars, outlines and
   occlusion, Catmull-Clark, adaptive dual contouring, terrain level of detail, rivers,
   lighter web defaults). Phase 6: Wave Function Collapse (tiled and overlapping, 2D and 3D,
   backtracking) and voxels (greedy and smooth meshing); `proc_wfc1`, `proc_voxels1`. Phase 7:
   reaction-diffusion, differential growth and diffusion-limited aggregation;
   `proc_reaction1`, `proc_growth1`.
10. **MIDI control** (`ivfmidi`): MIDI controllers (knobs, faders, encoders, pads) mapped to any
    `PropertyInspectable` parameter, named parameters and callbacks, with MIDI learn, a panel,
    an on-screen controller, a bindings file, guarded port opening, feedback to the controller,
    snapshots and Web MIDI; `ivfmusic::LiveControls` moves onto it. Builds on
    `ivf::MidiController` and on the flowfield demo (`ivf2_app`). Plan and decisions in
    `roadmap/ROADMAP_MIDI.md`. *Phases 1-2 done* (December 2026): `ivf2::ivfmidi` with devices, the mapping
    engine, MIDI learn, bindings files, the panel, an on-screen controller, replays,
    `ControlSurface` and the example `midi_controls1`. *Phase 2b done:* every example (any
    `GLFWSceneWindow` after `ivfmidi::enableForSceneWindows()`) has MIDI control. *Phase 3 done:*
    ivfmusic's `LiveControls` runs on ivfmidi; music scenes have MIDI learn and the MIDI panel.
    *Phase 4 done:* feedback to controllers (LED rings, motorised faders, pad lights; the
    on-screen controller as a virtual output) and snapshots (recall, blend, morph; example
    `midi_snapshots1`).

### Phase 4 - Reach and distribution

- vcpkg registry (see "Towards 2.0.0"); optionally a Conan recipe.
- **Example launcher** `ivf2_launcher`: the examples as a walkable museum with descriptions,
  source code and a Run button, generated from the example index. *Done* (December 2026);
  plan, decisions and open items in `roadmap/ROADMAP_LAUNCHER.md`.
- A template repository (`ivf2-starter`) with a minimal app, presets and `vcpkg.json`,
  linked from "Your First App".
- Documentation: a concepts page on the render loop and resource lifetime, and a migration
  guide for each breaking change (first: alpha to 2.0).
- Long term: a backend abstraction behind the render queue (OpenGL now; WebGPU through Dawn
  or wgpu-native would cover desktop and web, since OpenGL is deprecated on macOS).
