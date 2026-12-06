# Example Launcher

`ivf2_launcher` shows all examples as pictures in a museum you can walk through. Each hall is
one section of the [Example Index](index.md), and each picture is an example with its
thumbnail. Walk up to a picture to read what the example shows and its source code, and press
**Enter** to run it.

The launcher is built with the examples (`IVF2_BUILD_LAUNCHER`, on by default when
`IVF2_BUILD_EXAMPLES` is on; not in web builds) and is placed next to them:

```
build/release/bin/ivf2_launcher
build/vs/bin/Release/ivf2_launcher.exe
```

Debug builds are called `ivf2_launcherd`, like the examples. It can be started from anywhere: it
changes to its own directory, where the examples find their `shaders/`, `fonts/` and
`assets/`.

## Getting around

| Input | Action |
|-------|--------|
| **W A S D** (or the arrow keys up and down) | Walk; Shift walks faster |
| Drag with the left (or right) mouse button | Look around |
| Mouse wheel | Step forward or back |
| Click on a picture | Walk to it |
| Double click on a picture | Run its example |
| **Left** / **Right** | Previous / next example, in the order of the index |
| **1** - **9** | Go to a hall; **0** goes back to the lobby |
| **Enter** | Run the current example |
| **Escape** | Stop the running example |
| **Tab** | Show or hide the source code |
| **M** | Show or hide the map |
| **?** | All keyboard shortcuts |

The picture you stand in front of and look at becomes the current one. The panels follow it:

- **Directory**: the halls and their examples. Click a hall or an example to go there. The
  search box filters by name and description and dims the other pictures in the museum. A
  `*` marks examples you have run.
- **Plaque**: name, hall, thumbnail, what the example shows and the summary from its source
  file. **Run** starts it, **Guide** opens its page of this guide in the browser, **Source
  folder** opens the copied sources, **Code** shows them.
- **Source**: the example's files with line numbers and syntax colouring. ivf2's own names
  (`ivf::`, `ivfui::`, `ivfvis::`, ...) have a colour of their own, so the library calls stand
  out. The file header comment is folded; Ctrl+F searches.
- **Map**: the floor plan with the halls numbered, your position and the pictures (gold: the
  current one, a green ring: run before). Click to go there.

When nobody uses the launcher for a minute, it walks from picture to picture by itself until
a key or the mouse is touched.

## Running an example

An example runs as a separate program, started from the launcher's directory. While it runs,
the launcher dims its view and draws only a few frames per second, and the plaque shows the
elapsed time and a **Stop** button. Only one example runs at a time.

Each run writes its log to `ivf2_launcher/<name>.log` in the temporary directory
(`IVF2_LOG_FILE`). If the example exits with an error, the plaque shows the end of that log.

Examples that are in the index but not part of the build (for example the physics examples
with `IVF2_BUILD_PHYSICS=OFF`) hang behind a rope with a grey picture; the plaque says which
option they need.

An example without a thumbnail shows its name instead. **Generate thumbnail** on the plaque
runs it hidden for 30 frames, as the [visual tests](../advanced/diagnostics.md#visual-regression-tests) do, and
hangs the screenshot.

## Where the content comes from

Nothing in the launcher lists the examples by hand. When CMake configures the build,
`cmake/ivf2_example_catalog.cmake` reads

- the sections and table rows of `docs/docs/examples/index.md` (hall, name, "Shows", guide
  link), and
- the examples that are part of the build (`ivf2_example_subdirectory()` in
  `examples/CMakeLists.txt` records them),

and writes `launcher/catalog.json` next to the launcher. A build step copies each example's
sources to `launcher/src/<name>/` and the visual test references (`tests/visual/reference/`)
to `launcher/thumbs/`. So a new example appears in the museum when it gets a row in the index;
an example that is built but not in the index is shown in a hall "Unsorted", and CMake warns
about it.

The launcher keeps the examples you ran, your position and the current example in
`launcher.ini` next to it.

`cmake --install` installs the examples only on request: with `-DIVF2_INSTALL_EXAMPLES=ON`
they go, with the launcher and the data they need, to one directory
(`IVF2_INSTALL_EXAMPLES_DIR`, default `bin/ivf2-examples` below the prefix).

The launcher is also a larger example itself (`examples/launcher/`): a `GLFWSceneWindow` with
its own camera control, geometry generated from data, ray picking of the pictures, several
ImGui panels and child processes. The museum is open to a procedural HDR sky
(`EnvironmentMap::loadSky()`) that lights the PBR materials and shows as the skybox; the sun
casts cascaded soft shadows (PCSS), six spot lights follow the viewer and fade between the
nearest pictures (three of them with shadows), and the image is rendered with 4x MSAA and
`SsaoEffect`.

For screenshots and testing, `IVF2_LAUNCHER_EXHIBIT=<name>` starts the launcher in front of an
example, `IVF2_LAUNCHER_HALL=<n>` at the entrance of hall n, and `IVF2_LAUNCHER_CODE=1` opens its source. Runs with `IVF2_SCREENSHOT` or
`IVF2_EXIT_AFTER_FRAMES` (the visual tests) ignore `launcher.ini` and have no attract mode.
