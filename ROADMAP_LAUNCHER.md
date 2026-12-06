# ivf2 Example Launcher — Roadmap

A launcher shipped with the ivf2 examples: a walkable 3D **museum corridor** where each
example hangs as a framed picture in the hall of its section, with **ImGui** panels for the
example's description and source code and a button that runs it.

Written December 2026 from a read of the ivf2 tree. API names below were checked against the
headers listed, but verify signatures before relying on them.

**Status (December 2026): phases 1-6 implemented** in `examples/launcher/` and
`cmake/ivf2_example_catalog.cmake`; user guide page `docs/docs/examples/launcher.md`. The
decisions taken and what differs from the plan are under "Decisions" at the end, with the
open items.

## Goals and constraints

- **Examples stay separate executables.** Nothing in `examples/<name>/` changes. The launcher
  is one more executable that starts them as child processes.
- **No hand-maintained list.** Halls, exhibits and descriptions are generated from what the
  build and the docs already know; a new example appears in the corridor without anyone
  placing it.
- **Works from an installed tree**, not just the build tree (sources and thumbnails are copied
  next to the launcher).
- **Desktop only.** Under `EMSCRIPTEN` the launcher is not built; the web build already has its
  start page (`docs/tools/make_gallery.py --web`).

## What already exists and is reused

| Need | Existing piece |
|------|----------------|
| Halls and descriptions | `docs/docs/examples/index.md`: `## Section` headings, each with a table `\| Example \| Shows \| Guide \|` (9 example sections after "Running the examples") |
| Thumbnails | `tests/visual/reference/<name>.png` (CI-rendered with llvmpipe, no UI) |
| Rendering a missing thumbnail | Env vars read in `src/ivfui/glfw_window.cpp`: `IVF2_HIDE_WINDOWS`, `IVF2_EXIT_AFTER_FRAMES`, `IVF2_FIXED_TIMESTEP`, `IVF2_SCREENSHOT` (same as `tests/visual/run_visual_test.cmake`) |
| Log from a failed run | `IVF2_LOG_FILE` |
| Example registration | `add_ivf2_example()` in `examples/CMakeLists.txt`; all binaries in `IVF2_RUNTIME_OUTPUT_DIR` with `shaders/`, `fonts/`, `assets/` beside them (`copy_example_assets`) |
| Feature switches | `IVF2_HAS_*` in `ivf/config.h`; `IVF2_BUILD_PHYSICS`, `IVF2_BUILD_VIS`, `IVF2_WITH_ASSIMP`, … in CMake |
| Window/app | `ivfui::GLFWSceneWindow`, `ivfui::GLFWApplication` |
| Navigation | `ivfui::FlyCameraManipulator` (`fly_camera_manipulator.h`), `ivfui::CameraAnimation` (`camera_animation.h`), `ivf/tween.h` |
| Scene | primitives (`ivf/box.h`, `ivf/plane.h`, `ivf/tube.h`, …), `ivf::TextNode` (`text_node.h`, needs `IVF2_WITH_FREETYPE`), textures (`texture.h`), `ivf::FogEffect`, `ivf/picking.h` |
| Input | `ivf::Key`, `ivf::MouseButton`, `ivf::Modifiers` (`ivf/input.h`), not GLFW codes |

## Layout

```
examples/launcher/
  CMakeLists.txt
  main.cpp
  catalog.h / catalog.cpp            # loads catalog.json → std::vector<Exhibit>
  corridor_builder.h / .cpp          # catalog → scene graph + floor plan
  process_runner.h / .cpp            # spawn / poll / kill one child process
  code_view.h / .cpp                 # ImGui source viewer + C++ tokenizer
  launcher_window.h / .cpp           # GLFWSceneWindow subclass, panels, navigation
cmake/ivf2_example_catalog.cmake     # index.md + registered targets → catalog.json
```

Open decision: `examples/launcher/` (built and installed with the examples, proposed) or
`tools/launcher/`. Name: `ivf2_launcher` (proposed), `ivf2_gallery` or `ivf2_museum`.

---

## Phase 1 — Catalog and a flat launcher

Useful on its own: a working launcher without the corridor.

### 1.1 CMake

- [x] Option `IVF2_BUILD_LAUNCHER`, default `${IVF2_BUILD_EXAMPLES}`; forced off under `EMSCRIPTEN`.
- [x] In `add_ivf2_example()`: append `${name}` to global property `IVF2_EXAMPLE_TARGETS` and
      store its absolute sources in `IVF2_EXAMPLE_SOURCES_${name}`.
- [x] `cmake/ivf2_example_catalog.cmake`, included after the last `ivf2_example_subdirectory()`:
  - Parse `docs/docs/examples/index.md`: track the current `## ` heading; match table rows
    `` | `name` | shows | guide | ``. Skip "Running the examples". Extract the guide link
    (relative `.md` path → published docs URL `https://jonaslindemann.github.io/ivf2/...`).
  - Also list examples that are in `index.md` but not built (feature off) with
    `"available": false` and a `"requires"` string (e.g. `IVF2_BUILD_PHYSICS=ON`). Map known
    names → option from the `if(...)` guards in `examples/CMakeLists.txt` (a small table in
    the script is fine).
  - Registered targets missing from `index.md` → hall `"Unsorted"` + `message(WARNING)`.
  - Write `$<TARGET_FILE_DIR:ivf2_launcher>/launcher/catalog.json` with `file(GENERATE)` so
    `"exe": "$<TARGET_FILE_NAME:x>"` resolves per config (Debug `d` postfix, `.exe`).
- [x] Target `copy_launcher_data`: copy each example's sources to `bin/launcher/src/<name>/`
      and `tests/visual/reference/*.png` to `bin/launcher/thumbs/`.
- [x] `add_dependencies(ivf2_launcher copy_launcher_data <all example targets>)`.
- [x] Not in `_ivf2_visual_examples` yet (see Phase 6).

`catalog.json`:

```json
{
  "version": 1,
  "halls": ["Getting started", "Geometry", "..."],
  "exhibits": [
    { "name": "ssao1", "hall": "Effects",
      "shows": "Screen-space ambient occlusion ...",
      "guide": "https://jonaslindemann.github.io/ivf2/...",
      "exe": "ssao1", "sources": ["src/ssao1/ssao1.cpp"],
      "thumb": "thumbs/ssao1.png", "available": true, "requires": "" }
  ]
}
```

Hall order = order of sections in `index.md`; exhibit order = row order.

### 1.2 `ProcessRunner`

- [x] `start(exe, workDir, env)`, `poll() → {Running, Exited(code)}`, `kill()`.
- [x] Windows: `CreateProcessW` with an environment block; POSIX: `posix_spawn` + `waitpid(WNOHANG)`.
- [x] Working directory = launcher's own directory (examples need `shaders/`, `fonts/`, `assets/`).
- [x] Always set `IVF2_LOG_FILE=<temp>/ivf2_launcher/<name>.log`.
- [x] One child at a time; Run disabled while one is active.
- [x] Kill the child when the launcher exits.

### 1.3 Minimal window

- [x] `LauncherWindow : GLFWSceneWindow` over a plain grid.
- [x] ImGui **Directory**: tree hall → example, search box (name + "shows").
- [x] ImGui **Plaque** for the selected example: name, hall, shows, guide link (open with
      `start` / `open` / `xdg-open`), thumbnail (`ImGui::Image` from an `ivf::Texture`),
      buttons **Run**, **Open source folder**.
- [x] **Run status**: "Running `ssao1`… [Stop]", elapsed time; on non-zero exit, the tail of
      the log file in a scroll box.
- [x] While a child runs, throttle rendering (e.g. ~5 fps) and dim the view.

**Done when:** every built example starts from the list in Release and Debug, a crash shows
its log, and unavailable examples show what they need.

---

## Phase 2 — Code viewer

- [x] `CodeView` panel (toggle `Tab`, docked right): line numbers, one tab per source file,
      read from `launcher/src/<name>/`.
- [x] Hand-written C++ tokenizer, per-line state for block comments: keywords, types,
      strings/chars, numbers, comments, preprocessor. `ivf::` / `ivfui::` / `ivfvis::` …
      qualified names get their own colour so the library API stands out.
- [x] The leading Doxygen block (`/** @file … */`) collapsed by default; its `@brief` shown as
      a one-line summary in the plaque.
- [x] Ctrl+F find (highlight + next/prev), Copy file, font size follows the UI scale.
- [x] Render with `ImGuiListClipper` so long files stay cheap.

**Done when:** every example's source displays correctly, including multi-file examples.

---

## Phase 3 — The corridor (`CorridorBuilder`)

Generated from the catalog; no hand placement.

- [x] **Lobby** at the origin: a large `hello_ivf` exhibit facing the start position and a
      wall sign with the library version (`ivf/version.h`).
- [x] **Spine corridor** leading away from the lobby. Each hall is a **wing** branching off it,
      alternating left/right, in hall order.
- [x] **Wing length** = `ceil(n / 2) * spacing` (spacing ≈ 3 m); exhibits alternate between
      the two walls.
- [x] **Wing entrance**: `TextNode` banner with the hall name + a coloured floor strip; one
      colour per hall from `ivf/palette.h`/`colors.h`.
- [x] **Exhibit**: thin `Box` frame, `Plane` canvas textured with the thumbnail, small plinth,
      `TextNode` label. Unavailable → grey canvas and a rope (two posts + `Tube`).
- [x] **Lighting**: one ceiling light per wing plus an emissive/unlit canvas material so
      pictures are readable regardless of light count. Optional `FogEffect` down the spine.
- [x] Keep a **floor plan** struct alongside the scene: wall AABBs, wing entrance points,
      per-exhibit `{canvas node, standing point, view direction}`. Navigation and the
      minimap use it; nothing queries the scene graph for layout.
- [x] Missing thumbnail → placeholder canvas with the example name.

**Done when:** all halls from `index.md` appear with their exhibits, and adding a row to
`index.md` adds an exhibit after a rebuild.

---

## Phase 4 — Navigation and interaction

| Mode | Input | Implementation |
|------|-------|----------------|
| Walk | WASD + mouse look (right button held) | `FlyCameraManipulator`, eye height clamped, collision against floor-plan AABBs |
| Travel | Click in Directory, minimap, or on a canvas | `CameraAnimation`/tween to the exhibit's standing point |
| Hall jump | `1`–`9` | Tween to that wing's entrance |
| Next / previous | `→` / `←` | Tween along catalog order |
| Run | `Enter` | Run the current exhibit |

- [x] **Picking** on canvases (`ivf/picking.h`): node → exhibit index; hover highlight on the frame.
- [x] **Proximity**: within ~3 m and facing it (dot > 0.8) → becomes the current exhibit;
      plaque and code view follow it.
- [x] **Minimap** panel: floor plan drawn with `ImDrawList`, "you are here" arrow, current
      exhibit highlighted, click to travel.
- [x] Directory search also dims non-matching exhibits in 3D.
- [x] Input handlers ignore events while ImGui wants the mouse/keyboard.

**Done when:** you can walk or travel to any exhibit and run it from there.

---

## Phase 5 — Polish

- [x] **Generate thumbnail** action for exhibits without one: run the example with
      `IVF2_HIDE_WINDOWS=1 IVF2_EXIT_AFTER_FRAMES=30 IVF2_FIXED_TIMESTEP=0.0333333
      IVF2_SCREENSHOT=launcher/thumbs/<name>.png`, then reload the canvas texture.
- [x] **Visited** markers (dot on the minimap, small tick on the plaque) persisted in
      `launcher.ini` next to the ImGui settings.
- [x] Remember last position and current exhibit across runs.
- [x] **Attract mode** after ~60 s idle: tween slowly from exhibit to exhibit; any input stops it.
- [x] Shortcuts window entries for all launcher keys.

---

## Phase 6 — Shipping

- [x] Install rules: examples are **not installed today** (`cmake/IvfInstall.cmake` installs
      libraries, headers, shaders/fonts, docs). Decide whether to install examples + launcher
      (e.g. `IVF2_INSTALL_EXAMPLES`, default OFF) into `bin/` with `shaders/`, `fonts/`,
      `assets/` and `launcher/` beside them.
- [x] Visual test of the launcher: fixed lobby view, add to `tests/visual` with a reference
      image. The launcher must honour `IVF2_FIXED_TIMESTEP`/`IVF2_EXIT_AFTER_FRAMES` like the
      examples (it does if it uses `GLFWSceneWindow`) and skip attract mode / saved position
      when `IVF2_SCREENSHOT` is set.
- [x] Docs: a guide page ("Example Launcher"), a line in `docs/docs/examples/index.md`
      ("Running the examples"), a `CHANGELOG.md` entry, and a row in `ROADMAP.md`.
- [x] CI: the launcher builds in the existing matrix; the catalog warning about examples
      missing from `index.md` could become an error in CI.

---

## Risks and notes

- **`index.md` parsing is the coupling point.** Keep the regex tolerant (extra spaces, missing
  guide column) and fail loudly in CMake, not silently at runtime.
- **Reference images are llvmpipe renders without UI.** Fine for thumbnails; examples whose
  interest is mostly UI will look plain.
- **Text rendering needs FreeType.** If `IVF2_WITH_FREETYPE` is off, fall back to labels drawn
  with ImGui at the projected exhibit position (or require FreeType for the launcher).
- **macOS:** spawning a GUI child from a GUI app is fine with `posix_spawn`; the child gets its
  own Dock icon. Bundles are not used for examples today.
- **GPU contention:** the launcher keeps a context alive while the child runs; throttling to a
  few fps and skipping post-processing while waiting keeps it cheap.

## Decisions

1. Catalog source: `index.md` only. Rows naming several examples (`ui1`, `ui2`, `scene_ui1`)
   give one exhibit each with the shared description.
2. Location: `examples/launcher/`, added after all examples.
3. Name: `ivf2_launcher` (`ivf2_launcherd` in Debug).
4. Install: `IVF2_INSTALL_EXAMPLES` (default OFF) installs all examples, the launcher and their
   data to `IVF2_INSTALL_EXAMPLES_DIR` (default `bin/ivf2-examples`), not into `bin/` itself.

Differences from the plan:

- Examples register in `ivf2_example_subdirectory()` (global property `IVF2_EXAMPLE_TARGETS`),
  not in `add_ivf2_example()`, so `music_scene1` (built with `ivfmusic_add_executable()`) is
  included. Sources are the example directory's `*.cpp`, `*.h`, `*.hpp`, `*.md` and
  `CMakeLists.txt`, main file first.
- The copy step is the target `ivf2_launcher_data`.
- Lighting: no ceiling and no per-wing lights. A procedural HDR sky (`EnvironmentMap`) lights
  the PBR materials and is the skybox; a sun with cascaded PCSS shadows; six spot lights that
  follow the viewer and fade between the nearest pictures (three with shadows: four shadow
  maps in all); 4x MSAA and `SsaoEffect`. Pictures are unshaded textures (blend mode Normal;
  the texture state is set per draw since the fix of the stock shader's global texture state). No fog.
- Looking: drag with the left or the right mouse button; a left click without dragging goes
  to the picture.
- The scene window's A, S and digit shortcuts are taken over for walking and halls
  (`LauncherWindow::doKey()`); walking also works with the up and down arrow keys.
- Travel follows the doors (wing, spine, lobby) instead of a straight line through walls.
- Children are started with `CreateProcessW` (in a job object, so they die with the launcher)
  or `fork()`/`execve()`; the launcher's own `IVF2_HIDE_WINDOWS`, `IVF2_SCREENSHOT`, ... are
  removed from a child's environment.
- Thumbnails are reduced to 320 pixels wide on the CPU before upload.
- Without FreeType, exhibit names are drawn with ImGui at their projected positions.

Open:

- The visual test reference `tests/visual/reference/ivf2_launcher.png` has to come from CI's
  `visual-tests` artifact (llvmpipe). Its pictures are the other references, so it changes
  when they do.
- The catalog warning about examples missing from `index.md` is not an error in CI yet.
