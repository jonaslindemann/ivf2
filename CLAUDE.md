# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

**ivf2** (Interactive Visualisation Framework 2) is a modern C++23 scene graph-based graphics and visualization library built on OpenGL 3.3+. It is a complete rewrite of the original ivfplusplus library. Documentation: https://interactive-visualisation-framework-2.readthedocs.io/

## Status

Latest release 2.0.0-beta.2 (December 2026: procedural generation, example launcher; beta.1 brought physics, the web target, the vcpkg port and the 2.0 API cleanup; see `CHANGELOG.md`). `ROADMAP.md` tracks the plan: phases 0 (build) and 1 (foundations) are done apart from listed open items, phase 2 item 1 (render queue, steps 1-7) is done, and phase 2 item 2 (uniform handling: uniform location cache, `IvfCamera`/`IvfLights` uniform blocks, one draw item per mesh, automatic instancing) is done, phase 2 item 3 (HDR pipeline: output step with exposure, tone mapping, gamma, FXAA; MSAA samples) is done, phase 2 item 4 (image-based lighting: `EnvironmentMap`, `PBRMaterial::setEnvironment()`) is done, phase 2 item 5 (better shadows: cascades, PCF/PCSS, point and spot light shadows) is done, phase 2 item 6 (`SsaoEffect`, `ScreenSpaceReflectionEffect`) is done, phase 2 item 7 (`GltfModel`: glTF 2.0 with PBR materials, skinning, morph targets, animations) is done, phase 2 item 8 (`ResourceWatcher`: hot reload of textures, models and shaders) is done, and phase 2 item 9 (CPU picking: `pick()`, `MeshBvh`, `SelectionMethod::Ray`) is done, which completes phase 2. Phase 3 item 1 (`ivfvis`: data sets, colormaps, colour bars, `OverlayNode`, point clouds, isosurfaces, slices, glyphs, streamlines, volumes with core `Texture3D`, `Axes3D`, readers for CSV, `.npy` and VTK, 2D plots with ImPlot) is done; phase 3 item 3 (web target: preset `wasm`, Emscripten/WebGL 2; all examples but five run in the browser and are published by CI as live examples at https://jonaslindemann.github.io/ivf2/web/) is done; phase 3 item 7 (`ivfphysics` with the interactive sandbox `physics_sandbox1`, guide section "Physics" in `docs/docs/physics/`) is done; procedural generation (item 9, `ivfproc`, plan and decisions in `ROADMAP_PROCEDURAL.md`) is done with phases 1-7 (GPU compute versions open); MIDI control (item 10, `ivfmidi`, plan and decisions in `ROADMAP_MIDI.md`) is planned; next are the Python bindings (item 2), aimed at beta.3. The "Status" section at the top of `ROADMAP.md` lists what is open; when finishing roadmap work, update that section and add a *Done:* note to the item.

## Build Commands

**Requirements**: CMake 3.24+, C++23 compiler (MSVC 2022+, GCC 13+, Clang 17+, Xcode 16+), vcpkg (auto-detected: `CMAKE_TOOLCHAIN_FILE` > `VCPKG_ROOT` > common paths > VS-bundled), C++20 compiler. Build files live in `cmake/` (`IvfVcpkgBootstrap`, `IvfTargets`, `IvfInstall`, `ivf2Helpers`, `ivfmusic`).

**Windows (Visual Studio)**:
```
cmake --preset vs
cmake --build --preset vs-debug
cmake --build --preset vs-release
ctest --preset vs-debug
```

**Linux/macOS (Ninja)**:
```
cmake --preset debug        # or release, ninja (multi-config), lib-only
cmake --build --preset debug
ctest --preset debug
```

**Web (Emscripten, WebGL 2)**: with the Emscripten SDK active (`EMSDK` set) and Ninja on the path, `cmake --preset wasm` and `cmake --build --preset wasm` build the examples (all but `IVF2_WEB_EXCLUDED_EXAMPLES` in `examples/CMakeLists.txt`) as `build/wasm/bin/<name>.html` (+ `.js`, `.wasm`, `.data`); serve the directory over HTTP to open them. `IVF2_*` query parameters in the page URL become environment variables (`cmake/ivf2_web_pre.js`). The canvas follows its parent element and has device pixels on high-DPI screens: window/mouse coordinates are CSS pixels, the framebuffer is `RenderContext::pixelRatio()` times larger (as on macOS Retina); `OverlayNode` lays out in window units. OpenGL ES has no unsized `GL_RED`/`GL_RG` internal formats (use `GL_R8`/`GL_RG8`) and no `GL_CONTEXT_FLAGS`. Shaders stay desktop GLSL: on OpenGL ES `Shader::compile()` translates them (`ivf/glsl_es.h`: `#version 300 es` on the first line, precisions, uniform initialisers set after linking), so keep them valid in both (constant sampler-array indices, no `layout(binding)`); check `RenderContext::isGles()` before desktop-only GL calls (`glPolygonMode`, `glDrawBuffer`, border clamping, timer queries, debug output) - in the browser a missing function is a "null function" trap. Don't leave render-target textures bound to texture units: WebGL refuses draws into a texture a sampler of the program can see. No `texture()` (implicit derivatives) inside loops with a non-constant count: use `textureLod()` (shadow maps, no mipmaps) or `textureGrad()` with derivatives taken before the loop - otherwise ANGLE's D3D backend (WebGL on Windows) unrolls them and links the stock shader for tens of seconds. `tests/web/smoke_test.mjs <bin dir> [pages]` (Node 22+, headless Chrome with SwiftShader) checks that pages start, render and log no errors; `.github/workflows/web.yml` runs it in CI (from `build.yml` with the full matrix, and `docs.yml`, which publishes the pages under `web/` on GitHub Pages; `docs/tools/make_gallery.py --web` writes their start page, `--guides` the "Run in the browser" boxes on guide pages). `shader_check.html` (`tests/web`) compiles all shaders with WebGL 2. `add_ivf2_example(... WEB_ASSETS <paths below assets/>)` lists what a page preloads.

Everything is built under `build/<preset>/`: libraries in `lib/`, executables plus copied runtime data (`shaders/`, `fonts/` from `data/`, `assets/` from `examples/assets/`) in `bin/` (`build/release/bin/`); multi-config generators (Visual Studio, Xcode, Ninja Multi-Config) add a `<Config>` level (`build/vs/bin/Debug/`). `-DIVF2_OUTPUT_IN_SOURCE_TREE=ON` puts `bin/` and `lib/` in the source tree instead.

Library targets are static, created with `ivf2_add_library()` and exported as `ivf2::<name>`, with a short alias `ivf2::<name without "ivf">` (`ivf2::core` for ivf, `ivf2::math`, `ivf2::vis`, ...; recreated in the installed package by `ivf2Config.cmake`); dependencies are linked per target (no global include dirs). New `.cpp`/`.h` files in `src/<lib>/` and `include/<lib>/` are picked up automatically (`CONFIGURE_DEPENDS` globs). Unit tests (GL-free) live in `tests/`. The vcpkg port is `ports/ivf2/` (overlay; `overlay-ports/` patches dependencies): keep its features in step with the CMake options, and update its version and SHA512 after a release (CONTRIBUTING.md). Builds use `/W4` (MSVC) or `-Wall -Wextra -Wpedantic` (`IVF2_WARNINGS`, on for top-level builds); keep new code warning-free (unused parameters: comment out the name; narrowing: `static_cast`). Optional dependencies (`IVF2_WITH_ASSIMP`, `IVF2_WITH_FREETYPE`, `IVF2_WITH_AUDIO`, `IVF2_WITH_MIDI`, all default ON; ReactPhysics3D is private to `ivfphysics`, `IVF2_BUILD_PHYSICS`) are private to `ivf` (`IVF2_WITH_IMPLOT` is public in ivfui like ImGui; `IVF2_WITH_VTK_XML` private to ivfvis): public headers must not include assimp/FreeType/miniaudio/RtMidi/stb/nlohmann-json/ImGui (ivf core) — the `header_check_<lib>` targets built with the tests enforce this and header self-containment; guard implementations with the `IVF2_HAS_*` macros from the generated `<ivf/config.h>` and keep a no-op fallback. The `minimal` preset (all off) runs in CI.

**CI**: `.github/workflows/build.yml` runs the same presets on Windows (`vs`/`vs-release`), Ubuntu and macOS (`release`), then `ctest` and a package consumer build (`tests/package/`, a standalone project using `find_package(ivf2)`). With the full matrix, `port.yml` installs the vcpkg port (`ivf2[*]`, built from the checkout) on all three OSes and builds `tests/package` against it. To save runner minutes its `plan` job builds only Linux (GCC, no visual tests) on pushes to `main`; pull requests, the nightly schedule (skipped without new commits), manual runs and `release.yml` (version tags; creates the release only if the build passes) get the full matrix. Linux/macOS use ccache. CodeQL runs weekly, docs only when their sources change. vcpkg is pinned to `builtin-baseline` from `vcpkg.json`; keep code portable (GCC 13 / AppleClang, case-sensitive includes).

## Error handling

Expected failures (files, formats, compile errors) return `ivf::Result<T>` (`std::expected<T, ivf::Error>`, `ivf/result.h`); use `return ivf::makeError(ErrorCode::..., "message incl. file name", "Context");`, which also logs. Exceptions only for programming errors. Results are `[[nodiscard]]` — callers check them (`if (!tex->load(...)) return -1;`) or `static_cast<void>(...)` with a comment. Old APIs renamed after 2.0 are kept as `[[deprecated]]` wrappers until the next major release (MSVC shows them via `/w14996`); 2.0 removed the alpha releases' wrappers.

## Diagnostics and unattended runs

- Debug builds (or `IVF2_GL_DEBUG=1`) get an OpenGL debug context; driver messages are logged with context `OpenGL` (`ivf/gl_debug.h`). Breakpoint on `ivf::logError` gives the stack of the offending GL call. Expect zero `ERROR`/`WARN` lines from examples. Log line format: `HH:MM:SS.mmm LEVEL Context16 message` (see `Logger::formatMessage`; `setShowDate`, `setContextWidth`, `setWrapColumn` - wraps at column 100 by default).
- Run examples without showing windows: `IVF2_HIDE_WINDOWS=1 IVF2_EXIT_AFTER_FRAMES=90 IVF2_SCREENSHOT=out.png` (PowerShell: set `$env:...`). `embedding1` uses raw GLFW and ignores these. `IVF2_FIXED_TIMESTEP`, `IVF2_RANDOM_SEED` and `IVF2_SCREENSHOT_UI=0` make runs repeatable.
- Visual regression tests (`-DIVF2_VISUAL_TESTS=ON`, `ctest -L visual`, `tests/visual/`): every example except `embedding1`/`music_scene1` is compared with `tests/visual/reference/`, rendered by CI with Mesa llvmpipe (Linux job, artifact `visual-tests`). Examples must not use the wall clock (`glfwGetTime`) or unseeded randomness (use `ivf::automaticSeed()`); intended visual changes need updated references from that artifact.
- Use the Logger (`ivf::logInfo/logWarning/logError/logDebug`, `ivf::logStr(...)` for mixed values) instead of `std::cout`; `std::cout` is only for explicit `print()`/dump helpers.
- Label new GL objects with `ivf::glLabel(GL_TEXTURE, id, "name")` after they are first bound.

## Running Examples

Examples are the primary way to validate functionality. Each example is a standalone executable built alongside the library:

```
build/vs/bin/Debug/hello_ivfd       # Basic primitives and scene setup
build/vs/bin/Debug/lighting1d       # Lighting configuration
build/vs/bin/Debug/textures1d       # Texture mapping
build/vs/bin/Debug/animation1d      # Keyframe animation
build/vs/bin/Debug/procedural1d     # Geometry generation
build/vs/bin/Debug/music_scene1d  # ivfmusic: song-driven scene (--help for options)
```

Music scenes can be smoke-tested with a short frame export, which renders a few PNGs and exits by itself: `music_scene1 --export <dir> --start 10 --end 11 --fps 5`.

`tools/ivf2_new_project.py` makes application projects from https://github.com/jonaslindemann/ivf2-template (stdlib only, Python 3.9+; Qt dialog if qtpy/PySide6/PyQt6 and a display, else terminal questions, or CLI options). Its `TEMPLATE_CHANGES` lists the replacements in the template's files (an empty `new` removes template-only text), the `APP_WITH_*` options and the names that must vanish; the script stops if a text is missing, so changes to the template's names, options or README need the list updated in step (users of an older script can use `--ref`). `tests/tools/test_ivf2_new_project.py` (ctest `test_new_project`) tests it with a template made on the fly; `port.yml` builds a generated project with all libraries against the port (`workflow_dispatch` input `template_ref`), and one with `--ivf2-source` on the checkout. `--ivf2-source` inserts `IVF2_SOURCE_BLOCK` before `project()` (`VCPKG_MANIFEST_DIR` = the clone, its vcpkg features read with `string(JSON)`), replaces `find_package(ivf2)` with `add_subdirectory(<clone> EXCLUDE_FROM_ALL)` (`IVF2_BUILD_*` from `APP_WITH_*`) and writes `CMakeUserPresets.json` (`<preset>-local`); ivf2 must keep working as a subproject.

`ivf2_launcher` (`examples/launcher/`, `IVF2_BUILD_LAUNCHER`) shows all examples as a walkable museum; its catalog is generated by `cmake/ivf2_example_catalog.cmake` from the tables of `docs/docs/examples/index.md` and the examples registered by `ivf2_example_subdirectory()`, so a new example needs a row in the index (CMake warns otherwise) and a visual test reference for its thumbnail. `IVF2_LAUNCHER_EXHIBIT=<name>` starts it in front of an example. The launcher's own visual reference shows the other references, so it changes with them.

## Code Formatting

Clang Format is configured (`.clang-format`): Microsoft `BasedOnStyle`, 4-space indent, Microsoft-style braces, sorted includes disabled.

## Architecture

### Layer Overview

1. **ivfui** — GLFW window/event management + ImGui integration
2. **ivf** — Core scene graph, rendering, primitives, materials, shaders, effects, animation
3. **ivfgenerator** (optional, `IVF2_WITH_GENERATOR`, default OFF) — `ivfgenerator::GeneratorMesh`, `toMeshData()`: meshes of the external LGPL generator library (https://github.com/jonaslindemann/generator, a fork with ivf2's changes; `find_package(generator)`, or `IVF2_FETCH_GENERATOR=ON` downloads release v1.0.0) as nodes, Z-up converted to Y-up. ivf itself does not use it. Library files are `ivf2_<target without "ivf">` (`lib/*/ivf2_core.lib` for ivf, `ivf2_ui`, `ivf2_math`, `ivf2_music`, `ivf2_vis`, `ivf2_physics`, `ivf2_generator`), targets stay `ivf2::<name>`
4. **ivfmath** — Keyframe/spline interpolation, spherical math
5. **ivfmusic** — Scenes driven by a song: `GLFWMusicSceneWindow`, `SongTransport`, `Automation` (bar-keyed parameters from JSON), `Score`/`TrackEnvelope` (Renoise `.xrns` notes), `LiveControls` (MIDI bindings from JSON applied in `param()`; opens ports only with a controls file) and `AutomationRecorder` (live takes saved punch-in style to `<automation>.take.json`, laid over the automation only inside their regions). Separate target `ivf2::ivfmusic`, not part of `ivf2::ivf2`; apps use `ivfmusic_add_executable()` from `cmake/ivfmusic.cmake`. Renoise support is behind the CMake option `IVF2_WITH_RENOISE` (miniz, pugixml); ivfvis reads VTK XML behind `IVF2_WITH_VTK_XML` (same libraries, vcpkg feature `vtk-xml`)
6. **ivfvis** — Scientific visualisation (`IVF2_BUILD_VIS`, separate target `ivf2::ivfvis`, depends on `ivf` only, namespace `ivfvis`): `DataSet`/`UniformGrid`/`PointSet` (named scalar and vector arrays), `VectorField`, `Colormap` (built-in tables generated from matplotlib by `src/ivfvis/make_colormap_data.py`), `colorVertices()`, `ColorBar` (an `ivf::OverlayNode`), ticks, `PointCloud` (own program per context via the context's `ShaderManager`, GPU colormap texture, `Node::intersectRay()` for picking), `Isosurface`/`SlicePlane` (`MeshNode`s built from GL-free `extractIsosurface()`/`extractSlice()`; marching cubes is the core's `ivf::marchingCubes()`, `ivf/marching_cubes.h`, cases generated in `marching_cubes.cpp`), `Glyphs`/`Streamlines` (merged meshes; GL-free `traceStreamline()`), `Volume` (ray marching in the transparent layer; copies the main pass's depth by blit to stop at opaque geometry), `Axes3D` (walls/edges choose visibility in `doDrawPass()`; labels via `OverlayNode::project()`). `CompositeNode::add()` calls `shared_from_this()`, so nodes cannot add children in their constructor. Examples link it with `EXTRA_LIBS ivf2::ivfvis` and are named `vis_*`
7. **ivfphysics** — Rigid body physics on scene nodes (`IVF2_BUILD_PHYSICS`, separate target `ivf2::ivfphysics`, see Physics below)
8. **ivfproc** — Procedural generation (`IVF2_BUILD_PROC`, separate target `ivf2::ivfproc`, depends on `ivf` only, namespace `ivfproc`, guide `docs/docs/procedural/`, plan `ROADMAP_PROCEDURAL.md`): generators are GL-free and deterministic per seed on every compiler — use `ivfproc::Random` (PCG32), never `std::*_distribution`; `tests/test_ivfproc.cpp` pins noise and hash values so CI catches platform differences. `Noise` (Perlin with analytic gradient, simplex, value, Worley; fBm/ridged/billow/turbulence, warp) has a line-by-line GLSL twin `noise_glsl` (`noise_glsl.cpp`; keep both in step; `NoiseTexture` binds the permutation table, sampler `ivfNoisePerm` on unit 7, `int ivfNoiseSeed`); `mesh_ops.h` on `MeshData` (weld, crease normals, Loop subdivision, UV projections, displace, `triangulate()`; `PolyMesh` with Catmull-Clark); `sampling.h` (Poisson disk 2D/3D/surface); `field.h` (`meshField()`: negative inside, via `ivf::marchingCubes()`); `sdf.h` (`Sdf`: immutable expression trees of primitives and operators with bounds; `meshSdf()` marching cubes or dual contouring (adaptive with `tolerance`); `glsl()` writes the tree as GLSL, kept in step with `evaluate()` in `sdf.cpp`; `SdfPreview` ray marches it); `terrain.h` (`HeightField` centred on the origin, `addNoise()`, stamps, `erodeThermal()`, `erodeHydraulic()` with a flow map, `terrainMesh()`/`terrainChunks()`, `terrainLodChunks()` + `TerrainLodNode` (`update(eye)` per frame), `flowAccumulation()` + `riverMesh()`; `TerrainMaterial` layers per pixel, lit through `IvfLights` and `shadow_glsl`, wetness from the vertex colour's red); `scatter.h` (`scatter()` on a `HeightField` or mesh by rules, `addInstances()` into an `InstancedMeshNode`, `bakeInstances()`) and `assets.h` (`rock()`, `bush()`, `grassTuft()`, `leaf()`); `lsystem.h` (`LSystem::parse()`: parametric, stochastic, context-sensitive rules as text with an expression compiler; randomness only from the derive seed) and `plant.h` (`PlantSkeleton`: branches listed parents first, used by `pipeModel()`; turtle `interpret()`, `colonize()`, `branchMesh()`, `addLeaves()`); `shape_grammar.h` (`ShapeGrammar` rules in C++ or JSON (`parseJson()`; expressions share `src/ivfproc/expression.h` with the L-systems) on `Shape`s with oriented `Scope`s and optional polygon outlines, breadth first, occlusion queries; `ScopeAxis`, not `Axis`, which is an ivf node; output meshes per material and module placements); `wfc.h` (Wave Function Collapse: `WfcTileSet` sockets with turned copies and `connect()` (vertical ones one way), `WfcOverlapModel` from samples, `WfcSolver` fewest options first with integer tie-breaks (deterministic) and backtracking, `tileInstances()` for unit-cube modules); `voxels.h` (`VoxelGrid`, `voxelize()`, `greedyMesh()`, `smoothVoxelMesh()`); `growth.h` (`ReactionDiffusion` Gray-Scott on a wrapping grid, `toRgba()`/`sample()`; `DifferentialGrowth` with `setConstraint()` and `curveMesh()` tubes; `Dla` off-lattice aggregation, `stalled()` when walkers stop reaching it, `dlaSkeleton()` for `branchMesh()`); `ProceduralNode` (a `MeshNode`; `generate(job)` runs the job on a worker thread, newest wins, result applied in `collect()`; synchronous on the web and in unattended runs). Examples are named `proc_*` (`EXTRA_LIBS ivf2::ivfproc`)

### Scene Graph

All drawable entities inherit from `Node`. The hierarchy is:

- `Node` — base class (materials, textures, visibility, selection, property inspection)
  - `TransformNode` — adds position/rotation/scale transform
    - Primitives (`Cube`, `Sphere`, `Cylinder`, `Cone`, `Box`, `RoundedBox`, `Capsule`, `Plane`, `Disk`, `Dodecahedron`, `Extrusion`, ...)
    - `MeshNode` — mesh from Assimp-loaded models
    - `TextNode` — text rendering
  - `CompositeNode` — groups child nodes (Composite pattern)

Drawing goes through a render queue (`render_queue.h`, `renderer.h`): `Node::draw()` calls `collect()` (one `DrawItem` per drawable node; `CompositeNode`/`InstanceNode` pass transform, material and textures down via `CollectState`) and `Renderer::execute()`, which sets each item's parent matrix, applies the inherited material/textures if the node has none, and calls the node's `doPreDraw()`/`doDraw()`/`doPostDraw()`. `GLFWSceneWindow` collects once per frame and draws that queue in the shadow, reflection, main and selection passes (selection only after mouse input or camera changes); items carry world-space `bounds`, and each pass culls them with its frustum (`frustum.h`). Bounding boxes must enclose what a node draws: primitives get them from `createFromMeshData()`; nodes that change vertices call `MeshNode::updateVertices()` (or `updateBoundingBox()`); nodes without a box are never culled. Materials inherit from the nearest ancestor (a group's material applies to children without their own); a mesh's own material (`Mesh::setMaterial()`) wins over its node's. `MeshNode` adds one item per enabled mesh (`DrawItem::mesh`); the node's hooks run per item and `MeshNode::doDraw()` draws only that mesh, so subclasses overriding `doDraw()` should call `MeshNode::doDraw()` to draw. Automatic instancing: consecutive opaque items of the same node, mesh, material and textures (`InstanceNode` copies; `Renderer::instanceable()`) are drawn as one batch through `DrawContext::instances` and `Mesh::drawInstances()` (falls back to one draw per copy for shaders without `useInstancing`); `RenderContext::setAutoInstancing()`, `IVF2_AUTO_INSTANCING=0`. Per-instance attributes (locations 4-9) are defined in `instancing.h`. See ROADMAP phase 2.1 for the design and next steps.

Input: event functions take `ivf::Key`, `ivf::MouseButton`, `ivf::InputAction` and `ivf::Modifiers` (`ivf/input.h`, GLFW's values; `mods.control()`), never GLFW codes; only code polling GLFW directly (`glfwGetKey`) uses `GLFW_*`.

UI conventions: `GLFWSceneWindow`'s menu bar is hidden by default (a menu button in the top-left corner and Ctrl+M show it); **?** opens the keyboard shortcuts window (`ShortcutsWindow`), where applications list their keys with `addShortcutHelp()` in `onSetup()`. Built-in letter shortcuts fire on press only, without Ctrl/Alt/Super, and not while an ImGui text field is active. Panels open where `ivfui/panel_layout.h` says: `placeNextWindow(PanelPlacement::TopLeft)` before `ImGui::Begin()` for application panels (never fixed `SetNextWindowPos` coordinates: with ImGui viewports they are desktop coordinates), `TopRight` built-in tools, `BottomLeft` status/hints, `BottomRight` FPS, `Center` dialogs; `UiWindow::setPlacement()` (default TopLeft; `addUiWindow()` stacks several and starts them collapsed). Examples are `GLFWSceneWindow`s, except the deliberately low-level `hello_ivf`, `hello_pipeline`, `ui1` and `ui2`. While `doSetup()` runs, `GLFWWindow` shows a `StartupScreen` (spinner and the latest log messages from a log sink, redrawn between messages with `glfwPollEvents()`; input callbacks skip windows that are `inStartup()`; a failed setup keeps the screen with a Quit button). It is on in `GLFWSceneWindow` and off for hidden windows, `IVF2_EXIT_AFTER_FRAMES`, music exports and the web; `IVF2_STARTUP_SCREEN=1` forces it on for testing; `setStartupDelay()`/`IVF2_STARTUP_DELAY` keep it after setup (time stands still). On Windows, Release/MinSizeRel examples are GUI programs without a console (`ivf2_windows_gui_executable()` in `cmake/ivf2Helpers.cmake`, option `IVF2_WINDOWS_GUI_RELEASE`): redirected output still works, `IVF2_LOG_FILE=path` writes the log to a file.

Screen-space overlays: `OverlayNode` children are drawn in window pixels (origin bottom left) after the scene in the main pass only, in insertion order, with a nested render queue; use unlit materials, and `TextNode::setResolution(size * pixelRatio())` + `setColor()` for sharp labels (window units: on high-DPI displays a unit is `pixelRatio()` framebuffer pixels) (glyphs are cached per font and size in `FontManager::glyphs()`).

### Render Context and Managers

GL-bound state lives in an `ivf::RenderContext` (`include/ivf/render_context.h`) — one per OpenGL context, defined in `ivf` with no windowing dependency. It owns, created lazily on first use: `ShaderManager` (`shaders()`), `LightManager` (`lights()`), `TextureManager` (`textures()`), `FontManager` (`fonts()`), `MeshManager` (`meshes()`), `SelectionManager` (`selection()`), `TransformManager` (`transforms()`, caches uniform locations of the context's program), `DebugDraw`, `ResourceWatcher` (`resourceWatcher()`: hot reload of textures, models, shaders; `ShaderWatcher` registers with it), and the fallback textures.

- `GLFWWindow` creates its context (loading GL via `RenderContext::create(glfwGetProcAddress)`), and `makeCurrent()` switches GL, RenderContext and ImGui context together — before drawing and before input callbacks. `GLFWSceneWindow` calls `renderContext()->setupDefaults()` (default shaders, font, light).
- In window code use `renderContext()->lights()` etc.; the GL-bound managers have no `instance()`. Library code without a context passed to it (materials, nodes) uses `RenderContext::currentOrFallback()` (the thread-local current context, or a leaked process-wide fallback with a warning if none is current). The render queue path takes the context explicitly (`Renderer(ctx, pass)`, `renderShadowMaps(ctx, queue)`, `PlanarReflection::render(ctx, queue)`, `Node::draw(ctx)`, `Mesh::draw(ctx)`, `DrawContext` in `Node::doDrawPass()`); materials and other library internals still use `currentOrFallback()`. Render statistics: `Renderer::stats()`, `GLFWSceneWindow::renderStats()`, `IVF2_RENDER_STATS=n`.
- Non-GL globals stay singletons: `Logger`, `TimeController`, `TweenManager`, `TimerManager`, `AudioManager`.
- Don't add function-local `static` GL objects or binding caches — they break with several contexts; put per-context GL state in `RenderContext`.
- `Mesh` holds CPU data only until drawn: building or changing geometry (`end()`, `updateVertices()`, `updateNormals()`, primitive setters) needs no GL context, and each `RenderContext` that draws a mesh gets its own GPU copy (so nodes can be shared between windows). Attribute locations are fixed (`aPos` 0, `aColor` 1, `aTex` 2, `aNormal` 3, bound by `ShaderManager`). GL objects of a context that is not current are freed with `RenderContext::deleteLater()`; `RenderContext::lifetime()` tells whether a context still exists. `tests/test_scene_without_gl.cpp` builds scenes with no GL functions loaded.
- Other hosts (Qt, SDL, EGL): see `examples/embedding1`; several windows: `examples/multi_window1`.

### Key Patterns

- **Factory methods**: All major classes use `ClassName::create(...)` returning `std::shared_ptr<ClassName>`. Never use raw `new`.
- **Naming**: getters are named after the property and are `const` where they only read (`texture()`, `material() const`), setters `setX()`; a `get` prefix only for functions that return through reference parameters (`getColor(r, g, b, a)`). Factories are `[[nodiscard]]`; strings are passed as `const std::string &` or `std::string_view`. Renamed APIs keep a `[[deprecated]]` alias (from 2.0 on, until the next major release).
- **Smart pointers**: `std::shared_ptr` throughout. Type aliases follow the pattern `using NodePtr = std::shared_ptr<Node>`.
- **Property inspection**: `PropertyInspectable` interface enables runtime editor integration.
- **Visitor pattern**: `NodeVisitor` for scene traversal.

### Application Entry Point

Subclass `ivfui::GLFWWindow` and override event methods. Launch via `ivfui::GLFWApplication`:

```cpp
#include <ivfui/glfw_application.h>
#include <ivfui/glfw_window.h>
#include <ivf/gl.h>  // includes all core ivf classes

class MyWindow : public ivfui::GLFWWindow {
    int onSetup() override { /* scene setup, renderContext()->lights() ... */ return 0; }
    void onDraw() override { /* per-frame updates */ }
    // onResize, onKey, onMouseButton, onMouseMove, onScroll, ...
};

int main() {
    auto app = ivfui::GLFWApplication::create();
    auto win = MyWindow::create(800, 600, "Title");
    app->addWindow(win);
    app->run();
}
```

### Effects / Post-Processing

Effects belong to the `GLFWSceneWindow`: call `setRenderToTexture(true)`, create the effect, call `load()`, then `addEffect()`; they run in the order added. The scene image and effect chain are RGBA16F (HDR); the final output step (the `render_to_texture` program, `post_shaders.h`) applies `setExposure()`, `setToneMapping()` (`ivf::ToneMapping`, `tone_mapping.h`), `setGamma()` and `setFxaa()` after all effects (defaults copy unchanged; tone mapping or FXAA turn render to texture on); `setMsaaSamples()` sets the offscreen multisampling (default 4). With window tone mapping use `MipBloomEffect::setToneMapping(false)`. Image-based lighting: `EnvironmentMap` (`.hdr` file, float data or `loadSky()`) precomputes environment, irradiance and prefiltered cube maps and the BRDF LUT on the GPU (needs a current context); `PBRMaterial::setEnvironment()` uses them (texture units 12-14), `Skybox::create(env->cubemap())` shows it. PBR materials tone map in their shader unless `setToneMapping(false)` (then use window tone mapping with `setGamma(2.2f)`). Effects get `screenTexture`, `previousFrame`, `depthTexture`, `projection`, `view`, `invProjection`, `invView` and `time`; `SsaoEffect` and `ScreenSpaceReflectionEffect` (`screen_space_shaders.h`) work from depth alone. Available effects include: `BlurEffect`,`BloomEffect`, `MipBloomEffect` (wide bloom from the mip chain with tone mapping; place last), `ChromaticEffect`, `DitheringEffect`, `FilmGrainEffect`, `FogEffect`, `PixelationEffect`, `TintEffect`, `VignetteEffect`, `EdgeDetectionEffect`.

Custom shaders on nodes use `ShaderMaterial`; `BlendShaderMaterial` adds additive, alpha or background blending without depth writes (the render queue draws blended and alpha < 1 nodes after opaque ones, back to front; no need to order them by hand); `GlowMaterial`, `MistMaterial` and `GradientSkyMaterial` are ready-made subclasses with built-in shaders and typed setters (same pattern as `WaterMaterial`). `ivfui::PathCameraManipulator` lets the viewer look around an authored camera path (`ivf::TimelineCamera`) and returns to it.

### Animation and Time

`ivf::Easing` (in `tween.h`, with `easingName()`/`EasingCount`) is shared by `Tween` and `ivfmusic::Automation`. Use `Automation` for seekable, song-synchronised parameters, `SceneTimeline` for sequencing scenes, `Tween` for event-driven transitions. `AudioManager`'s music stream (`startMusic`, `seekMusic`, `musicPosition`, ...) plays one file with transport control and feeds the analyser.

### Deformers

Mesh deformation is applied to geometry nodes. Available: `ScaleDeformer`, `TwistDeformer`, `BendDeformer`, `WaveDeformer`, `TurbulenceDeformer`, `RandomDeformer`, `FunctionDeformer`.

### Procedural Geometry

Primitives build their meshes with the GL-free builders in `ivf/geometry_builders.h` (namespace `ivf::geometry`: box, roundedBox, sphere, capsule, cylinder, cone, tube, disk, plane, dodecahedron, torus, icoSphere, lathe, parametric), which return `ivf::MeshData` (`ivf/mesh_data.h`) for `MeshNode::createFromMeshData()`. Conventions: Y up, counter-clockwise triangles around outward normals, angles from +X towards +Z, texture v = 0 at the top (images are loaded top row first); `tests/test_geometry_builders.cpp` checks areas, volumes and winding. They are a clean-room implementation (MIT): don't port code from the generator library into them.

The generator library is not part of ivf2 (fork: https://github.com/jonaslindemann/generator, LGPL; changes to it go there, with a new release tag and the URL/SHA256 in `CMakeLists.txt`). It always uses glm (`GENERATOR_USE_GLM` is forced in `generator/math.hpp`; `gml::` names are glm aliases); `ivfgenerator::GeneratorMesh`/`toMeshData()` convert its meshes (Z-up) to nodes; `tests/test_ivfgenerator.cpp` compares them with the builders. CI builds it on the full-platform jobs with `IVF2_FETCH_GENERATOR`.

### Physics

`ivfphysics` (`IVF2_BUILD_PHYSICS`, target `ivf2::ivfphysics`, namespace `ivfphysics`, depends on `ivf` only; examples link it with `EXTRA_LIBS ivf2::ivfphysics`): `PhysicsWorld` (fixed steps, default 1/240 s, nodes interpolated to the frame time; pass the window's `frameTime()` to `step()`), `RigidBody` attached to a `TransformNode` (dynamic bodies set the node's position and quaternion rotation, kinematic ones follow it; world coordinates, so no transformed parents), `Shape` (box, sphere, capsule, plane, convex hull, triangle mesh, `fromNode()`; `ivf::Box` sizes are half extents, `Cylinder` is open, `CappedCylinder` solid). ReactPhysics3D stays private (pimpl `Impl` structs in `src/ivfphysics/engine.h`); convex hulls are computed in `convex_hull.cpp` because the engine's QuickHull fails on coplanar points. Queries and events (`events.h`): `raycast()`/`raycastAll()`, contact and trigger callbacks (queued in the step by `detail::EventListener`, delivered after it; ivfphysics tracks active pairs so removed bodies get End events), collision category/mask, `addStepCallback()` (forces every fixed step), `stats()`; `DragController`/`throwBody()` (`interaction.h`, take `ivf::Ray`s from `GLFWSceneWindow::cameraRay()`); `drawDebug()` (`debug_view.h`, through `DebugDraw`). Joints (`joint.h`; ball and socket, hinge, slider, fixed; to another body or the world with `nullptr`; limits, motors, break force/torque, mended by `reset()`) and compound shapes (`Shape::compound()`, one collider per part). Engine quirks (ReactPhysics3D 0.10.2): changing filter bits of a collider whose pair sleeps crashes, so wake bodies before collider setters that ask for a broad-phase check; the hinge motor diverges, so `PhysicsWorld::runStep()` applies hinge motor torques itself; a body held to the world must be the engine's second body (angles, motors and cone limits are of body 2 relative to body 1), with the hidden world body mirrored through the anchor. GL-free tests in `tests/test_ivfphysics.cpp`. `rigid_body1` is the minimal example, `physics_joints1` shows joints and compound bodies, `physics_sandbox1` is the complete application (presets, `IVF2_SANDBOX_PRESET`). `GLFWSceneWindow` handles V, S, E, A, G, C, H, F, Ctrl+R/G/M, ? and 0-9 itself before `onKey()`: examples use other keys.

## Dependencies (vcpkg.json)

Licences: ivf2 is MIT and fonts in `data/fonts/` are MIT/OFL, the turbo colormap of ivfvis Apache-2.0 (`THIRD_PARTY_NOTICES.md`, texts in `LICENSES/`); the optional generator library (LGPL) is an external dependency of `ivfgenerator`. Any new third-party code goes in `THIRD_PARTY_NOTICES.md`.

GLFW3, glad, GLM (`glm::glm`, the only math library), OpenGL, ImGui (docking), cgltf (glTF, header-only, private to `gltf_model.cpp`), Assimp,FreeType, stb, nlohmann-json, miniaudio, RtMidi; vcpkg features `physics` (ReactPhysics3D) and `renoise` (miniz, pugixml) are enabled from the CMake options. glad (vcpkg port, features `gl-api-46` and the default loader: OpenGL 4.6 compatibility profile; `glad::glad`, public through `ivf`). No third-party libraries are bundled.

## Shaders

Camera data reaches shaders through the std140 uniform block `IvfCamera` (`view`, `projection`, `viewProjection`, `viewPos`; `include/ivf/uniform_blocks.h`, `IVF_CAMERA_BLOCK_GLSL` for C++ shader strings), bound by `Program::link()` and written by `TransformManager::syncCameraBlock()`. New shaders declare the block instead of plain `view`/`projection`/`viewPos` uniforms (those still work for old shaders, but a program can't mix both); don't set camera uniforms by name on the built-in programs. Lights likewise come from `IvfLights` (`IVF_LIGHTS_BLOCK_GLSL`: light structs, `pointLights`/`dirLights`/`spotLights`, `shadows`, counts; binding 1), written by `LightManager::apply()`/`syncLightsBlock()` when lights changed. Programs with plain light uniforms still get the old per-light upload. Shadows: up to four shadow-casting directional, point or spot lights; each has a `ShadowData` entry in the block (`shadowIndex` on the light) and a 2D depth atlas (cascades, six cube faces or one spot view as tiles)sampled through `shadowMaps[i]` on texture unit 8 + i (`ShadowMapUnit`, set by `Program::link()`); shaders append `ivf::shadow_glsl` (`shadow_shaders.h`) and call `ivfShadowFactor()`. The shadow pass draws every opaque item with `Node::castsShadows()` using the stock program in `shadowPass` mode (`ShaderManager::lockProgram()`), whatever its material.

The library's built-in shaders are embedded as C++ string constants (`stock_shaders.h`, `pbr_shaders.h`, `post_shaders.h`, ...). File-based shaders used by examples live in `data/shaders/` and are copied next to the executables at build time (`copy_example_assets` / `ivf2_copy_runtime_files`) and installed with the library; `ShaderManager::compileProgramFromFiles` (returns `Result<ProgramPtr>`) resolves them relative to the working directory. Example models, textures and sounds are in `examples/assets/`.

## Documentation

- User guide (Zensical): `docs/docs/`, configured by `docs/zensical.toml`
- API reference (Doxygen): `Doxyfile` at repo root; generated output in `docs/docs/doxygen/html/`
- Build docs: `.readthedocs.yaml` (Python 3.11, doxygen, graphviz, zensical required)
