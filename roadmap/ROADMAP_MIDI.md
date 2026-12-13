# ivf2 MIDI Control — Roadmap

A plan for controlling ivf2 applications with MIDI controllers (knobs, faders, encoders, pads
and buttons): a library `ivfmidi` that maps controls to any parameter of a scene, its effects
or its nodes, with MIDI learn, a panel, persistence and feedback to the controller, for
creative coding and live performance.

Written December 2026 from a read of the ivf2 tree and of the flowfield demo application
(`ivf2_app`, target `flow_field_demo`), where most of the ideas were tried first. Names of
existing APIs were checked against the headers listed; verify signatures before relying on them.

**Status (December 2026):** phases 1 and 2 are done (library `ivf2::ivfmidi` with panel, on-screen
controller, `ControlSurface` and example `midi_controls1`; see the *Done:* notes); phase 2b (MIDI
in every scene window) and phase 3 (`LiveControls` on ivfmidi, learn in the music scenes) are
done too, and so is phase 4 (feedback and snapshots); the port of the demo application (phase 2's last check) and phase 5 are next. Decisions 1 and 2 are taken; phase 1 follows the proposals of decisions 4 and 5,
which are still open (see the end).

## Goals and constraints

- **Any parameter, no code per object.** Everything that is a `ivf::PropertyInspectable`
  (nodes, effects, deformers, timeline scenes) can be controlled through its properties, as in
  the demo. Applications without such a class get named parameters and callbacks.
- **The mapping is GL-free and testable.** Devices deliver `ivf::MidiMessage`s; the mapping
  engine turns them into values and events and is unit-tested by feeding messages in, without
  hardware, a window or OpenGL.
- **Never block the application.** A stuck MIDI driver (seen with RtMidi's WinMM backend and
  loopback ports) must not freeze startup or the frame loop.
- **Opt-in.** No MIDI port is opened unless the application asks for MIDI, so other programs
  keep access to the devices (as `LiveControls` does today). Unattended runs
  (`IVF2_EXIT_AFTER_FRAMES`, hidden windows, visual tests) never open ports.
- **One mapping engine.** `ivfmusic::LiveControls` moves onto `ivfmidi` (decision 2), so the
  music scenes and other applications share bindings, learn, the panel and the file format.
- **Works without a controller.** An on-screen controller sends the same messages, for
  development, the documentation and the browser.
- **Shown in examples.** Each phase that adds user-visible features ends with an example, a row in
  `docs/docs/examples/index.md` (so it appears in the launcher), a visual test reference and a
  guide page.

## What already exists and is reused

| Need | Existing piece | Notes |
|------|----------------|-------|
| MIDI input ports | `ivf::MidiController` (`ivf/midi_controller.h`) | RtMidi behind a pimpl, private to `ivf`; messages queued on RtMidi's thread and drained with `poll()` on the main thread. Stays in the core (decision 1). Input only; `create()`/`openPort()` can block on a stuck driver |
| Optional dependency | `IVF2_WITH_MIDI`, `IVF2_HAS_MIDI`, vcpkg feature `midi` (rtmidi) | Without RtMidi every call is a no-op |
| Parameters | `ivf::PropertyInspectable` (`ivf/property_inspectable.h`) | `properties()`, `Property` with value pointer variant, range, category, read-only; `notifyPropertyChanged()`; `componentName()` for vector components. Implemented by `Node`, `Effect`, `Deformer`, `TimelineScene` |
| Device handling, bindings, smoothing | `ivfmusic::LiveControls` (`ivfmusic/live_controls.h`) | Devices by part of the port name, opened when plugged in; JSON `devices` + `bindings`; override/offset/scale modes, range, component, smoothing, pickup, pads, toggle, velocity, triggers, actions; reload on change; message monitor |
| Recording live takes | `ivfmusic::AutomationRecorder` | Records parameters while a control is active; unchanged by this plan |
| Property UI | `ivfui::EffectInspector`, `ivfui::ObjectInspector`, `UiWindow`, `panel_layout.h` | Learn from their context menus needs a hook (phase 2) |
| File reloading | `ivf::ResourceWatcher` | For reloading a bindings file edited by hand |
| From the demo (`ivf2_app/src`) | `MidiParameterBinder` (`midi_binder.*`), MIDI setup in `creative_app.cpp` | Targets keyed by stable id + property + component; learn; JSON save/load; port creation and opening on a worker thread with a timeout; first hardware port opened automatically, virtual ports (loopMIDI, MIDI Through) skipped. Uses pre-2.0 names (`getProperties()`, `getComponentName()`) |

## Layout

```
include/ivfmidi/                src/ivfmidi/
  midi_devices.h                  midi_devices.cpp       # devices by name, hot plug, guarded open, output
  control.h                       control.cpp            # sources, responses, binding model
  control_map.h                   control_map.cpp        # mapping engine, learn, events
  targets.h                       targets.cpp            # property, parameter and callback targets
  bindings_file.h                 bindings_file.cpp      # JSON load/save (LiveControls format + targets)
  snapshots.h                     snapshots.cpp          # stored values, recall and blend (phase 4)
  midi_panel.h                    midi_panel.cpp         # ImGui panel: devices, learn, bindings, monitor
  virtual_controller.h            virtual_controller.cpp # on-screen knobs, faders, pads
  control_surface.h               control_surface.cpp    # what a window sets up: devices + map + panel
  ivfmidi.h                                              # convenience header
examples/midi_controls1/, examples/midi_*/
tests/test_ivfmidi.cpp
docs/docs/creative/midi_control.md
```

Library `ivfmidi` (option `IVF2_BUILD_MIDI`, default ON with the other libraries, target
`ivf2::ivfmidi`, short alias `ivf2::midi`, namespace `ivfmidi`), created with
`ivf2_add_library()`, depending on `ivfui` (for the panels, like `ivfmusic`) and privately on
nlohmann-json. Package component `Midi`, vcpkg port feature `midi-control` (the existing feature
`midi` stays the RtMidi switch of the core). `ivfmusic` links `ivfmidi` from phase 3. RtMidi stays
private to `ivf`: `ivfmidi` reaches devices only through `ivf::MidiController`.

---

## Phase 1 — Core: devices and the mapping engine

### 1.1 Guarded ports in the core

- `ivf::MidiController` gains non-blocking use: `createAsync()`/`openPortAsync(index)` (or a
  `MidiController::Options{timeout}`) that run RtMidi's constructor and `openPort()` on a
  worker and report "not responding" after a timeout instead of blocking, as the demo does in
  `createMidiGuarded()`/`openMidiPortGuarded()`. A controller whose open timed out is not used
  again (the late completion would race).
- `isVirtualPort(name)`: loopMIDI, "MIDI Through" and similar loopback ports, which are skipped
  when opening automatically.
- MIDI output (`listOutputPorts()`, `openOutputPort()`, `send(MidiMessage)`) for phase 4, in the
  same pimpl, so RtMidi stays in one translation unit.
- `MidiMessage` gets the missing types used below: `PolyPressure`, `ChannelPressure`,
  `ProgramChange` (today they arrive as `Other`). Existing users keep working.

### 1.2 Devices (`MidiDevices`)

- Devices by alias and part of the port name (case-insensitive), opened when found and again
  when plugged back in (moved from `LiveControls`). Without configured devices: open all
  hardware inputs, or only the first (option), skipping virtual ports.
- Status per device (alias, match, port in use, connected / not responding) and the list of
  ports, for the panel. `poll()` returns messages tagged with their device alias.
- `inject(device, message)` for tests, the on-screen controller and replay.
- Never opens ports in unattended runs; `IVF2_MIDI=0` turns MIDI off.

### 1.3 Controls and responses (`control.h`)

- **Sources:** CC (7-bit), 14-bit CC pairs (MSB n, LSB n+32), note (pads, keys), pitch bend,
  channel pressure, program change; relative encoders in the three common encodings (two's
  complement, binary offset 64, sign-magnitude) with a step size; optional device and channel.
- **Responses:** range, curve (linear, exponential, logarithmic, or a power), invert, smoothing
  time constant, pickup (soft takeover: no jump until the control passes the current value),
  momentary / toggle / trigger for buttons and pads (CC 127/0 or notes), velocity scaling,
  steps for integer, boolean and enum-like parameters.
- One `Binding` type that covers `LiveBinding` and the demo's `Binding`.

### 1.4 Targets (`targets.h`)

1. **Properties:** a `PropertyInspectable` registered with a stable id
   (`map.addTarget("effect:Bloom", "Bloom", effect.get())`), a property name and an optional
   vector component; the property's range is the default range. Types: float, double, int,
   uint, bool, vec3/vec4 and uvec3/uvec4 components (as the demo). Writes call
   `notifyPropertyChanged()`.
2. **Named parameters** for applications without a `PropertyInspectable`:
   `float& speed = map.param("speed", 0.0f, 5.0f, 1.0f)` (stable storage owned by the map),
   or read-only use through `map.value("speed")`.
3. **Callbacks:** `map.onTrigger("shockwave", fn)`, `map.onAction("record", fn)`, and events
   returned by `update()` for code that prefers polling (as `LiveControls::update()` does).

Targets that disappear (a node removed from the scene) are unregistered with `removeTarget(id)`;
bindings to unknown targets are kept in the file and shown as missing, so they work again when
the target returns.

### 1.5 Mapping engine (`ControlMap`)

- `update(dt)`: drain devices on the main thread, apply bindings, advance smoothing, return
  events. All writes happen on the main thread.
- Collision rules from the demo: a control drives one target component, and a target component
  is driven by one control, unless the file binds several on purpose (layers, decision 4).
- **Learn:** arm a target component; the next control that moves is bound. The kind of control is
  detected (CC or note, absolute or relative from the value pattern, 14-bit from MSB/LSB
  pairs). Cancel and re-learn; learn times out.
- **Bindings file** (`bindings_file.h`): the `LiveControls` format (`devices`, `bindings` with
  `cc`/`note`, `param`/`trigger`/`action`, `range`, `mode`, `component`, `smoothing`, `pickup`,
  `toggle`, `velocity`) extended with `"target"`/`"property"` for property targets and the new
  source and response fields. Existing `LiveControls` files load unchanged; a test loads
  `examples/music_scene1/assets/music_scene1_controls.json`. Saved after learn; reloaded when
  edited (through `ResourceWatcher`). Errors return `ivf::Result`.

**Tests:** `tests/test_ivfmidi.cpp`: sources and encodings, curves and ranges, pickup,
toggles, 14-bit pairs, relative encoders, learn, collisions, property writes of every type,
file round trip, the music scene's controls file, devices with injected messages.

**Done when:** the library builds on all CI platforms (a no-op where RtMidi is missing, including
the web build), the tests pass, and the core's guarded open is used by `MidiDevices`.

*Done:* (December 2026) `ivf2::ivfmidi` (option `IVF2_BUILD_MIDI`, port feature `midi-control`,
package component `MidiControl`; GL-free, built in every preset). Core: `MidiMessage` with all
channel messages, factories and `bytes()`/`fromBytes()`; `MidiController::createGuarded()`,
`openPortGuarded()` (`MidiOpenResult`), `isVirtualPort()` and MIDI output. ivfmidi:
`control.h`, `targets.h` (`PropertyTarget`, `ParameterSet`), `midi_devices.h`, `control_map.h`,
`bindings_file.h`; 23 tests in `tests/test_ivfmidi.cpp`. Deviations from the plan:
- the bindings file is reloaded by `ControlMap::reloadIfChanged()` (the application calls it, e.g.
  every second), not through `ResourceWatcher`, which belongs to a `RenderContext`;
- saving after learn is left to the application (the panel of phase 2 will do it);
- a parameter bound with a component (`"param": "color", "component": 1`) is the parameter
  `color[1]`; parameters only named in a file appear when their control is first moved;
- a control is ignored while its property target is not registered (it has no range to map to),
  and learn times out after 10 s (`setLearnTimeout()`, event `LearnTimedOut`);
- `CombineMode` is read and written but only `LiveControls` (phase 3) uses offset and scale.

---

## Phase 2 — Panel, learn and the first example

- **`MidiPanel`** (`UiWindow`, `PanelPlacement::TopRight` like the built-in tools): devices and
  ports with their state; targets grouped by id and category, each property component with
  its binding, Learn and clear; editing of a binding's range, curve, smoothing, pickup and mode;
  a MIDI monitor (recent messages with device, channel, control and value); Save and Revert.
- **On-screen controller** (`VirtualController`): a window of knobs, faders and pads (count
  and layout configurable) that injects messages as device "virtual", so learn and bindings
  work the same without hardware.
- **Learn from the inspectors:** `EffectInspector` and `ObjectInspector` get a property context
  menu hook in `ivfui` (a callback with the object, property and component), which `ivfmidi`
  fills with "MIDI learn" and "Clear MIDI binding". `ivfui` does not depend on `ivfmidi`.
- **`ControlSurface`:** what a window sets up in `onSetup()`: devices, a `ControlMap`, the
  panel and the on-screen controller, the window's effects registered as targets
  (`effect:<name>`), a bindings file path; `update()` from `onUpdate()`. The panel opens with
  F5 (as the music scenes' live panel) and is listed in the shortcuts window. Effects need names
  for stable ids (as in the demo).
- **Example `midi_controls1`:** a scene with materials, a deformer and a few effects, all
  controllable; starts with the on-screen controller visible; learn shown in the guide. Its
  visual test runs with a replay of recorded messages (below), so the mapping is tested in CI.
- **Replay for tests and demos:** `IVF2_MIDI_REPLAY=<file>` feeds timestamped messages (frame
  based under `IVF2_FIXED_TIMESTEP`) through `inject()`; also useful for reproducing reports.
- **Guide page** `docs/docs/creative/midi_control.md` in the creative coding section: devices,
  learn, the bindings file, the panel, controlling effects and nodes, named parameters,
  callbacks, performance tips (pickup, smoothing), troubleshooting (ports held by other
  programs, stuck drivers, virtual ports).

**Done when:** the example runs on the desktop and the web (on-screen controller only), its visual
reference exists, and the demo application could replace `midi_binder.*` and its guarded open
with `ControlSurface` (checked by porting the demo's MIDI part on a branch of `ivf2_app`).

*Done:* (December 2026) `MidiPanel`, `VirtualController`, `ControlSurface`, `MidiReplay` and
`MidiRecorder` in ivfmidi, which now links ivfui; `ivfui::PropertyMenu` (`property_menu.h`), called
by the three inspectors; example `midi_controls1` (bindings and demo replay in
`examples/assets/midi/`, visual test); guide page `docs/docs/creative/midi_control.md`. Notes:
- the panel opens with F5 and the on-screen controller with F6 through
  `ControlSurface::handleKey()`, which the window calls from `onKey()` (F5/F6 are the music
  scenes' keys too: phase 3 has to settle that for `GLFWMusicSceneWindow`);
- the on-screen controller's knobs and faders follow the bound values (at start, after learn
  and after messages from other devices), a first step towards phase 4's feedback;
- replays are played in file order, each message at its `time` or `frame`; a "Record replay"
  button in the panel writes `<bindings>.replay.json`;
- autosave writes the bindings file a second after a change (not in unattended runs) and drops
  the file's comments;
- open: porting the demo's MIDI part to `ControlSurface` (on a branch of `ivf2_app`, which first
  needs the 2.0 renames).

---

## Phase 2b — MIDI in every scene window

Every `GLFWSceneWindow` (all examples, and applications that opt in) can be controlled with a
controller without code of its own: learn from the inspectors, the panel and the on-screen
controller, bindings saved per application.

- **Window extensions in ivfui:** a small registry (`ivfui::SceneWindowExtensions`, or a hook
  list like `PropertyMenu`'s) of factories; `GLFWSceneWindow` creates the extensions after
  `onSetup()`, updates them every frame before `onUpdate()`, and offers them keys before
  `onKey()` (and after its own built-in keys). ivfui stays free of MIDI; the extension
  interface is generic (setup, update, key, destroy).
- **`ivfmidi::enableForSceneWindows(options)`** registers a factory that gives each scene window a
  `ControlSurface`. Bindings file: `<application>_midi.json` in the working directory unless the
  options name one; created on the first learn, not at start. A window that already has its own
  `ControlSurface` (as `midi_controls1`) gets none.
- **Turning it on:** static initialisers in static libraries are dropped by the linker, so the
  call is explicit. `add_ivf2_example()` adds a generated source that calls it when
  `ivf2::ivfmidi` exists (examples then link ivfmidi), and other applications call it in
  `main()`. `IVF2_MIDI=0` turns it off; unattended runs never open ports (as now).
- **Targets without code:** effects (`effect:<name>`, as now), named nodes through the scene and
  object inspectors, and the window's output settings (exposure, gamma, tone mapping, FXAA) as a
  `PropertyInspectable` target `window`. Example variables still need `param()`.
- **Keys:** F5/F6 by default; a window can reserve them (`setReservedKeys()` or an option) so
  the extension uses others or none. This settles the F5/F6 question for the music scenes
  together with phase 3.
- **Names:** examples whose interesting nodes have no names get names, so bindings survive
  restarts; the panel's warning for generated ids stays.

**Done when:** any example started from the launcher or the build directory shows the MIDI panel
with F5, learns effect and node properties from the inspectors' right-click menu, and keeps the
bindings between runs; the visual tests are unchanged.

*Done:* (December 2026) `ivfui::SceneWindowExtensions` (`scene_window_extension.h`) with
`GLFWSceneWindow::reserveKey()`, `setExtensionsEnabled()` and `extensions()`;
`ivfmidi::enableForSceneWindows()` (`scene_window_midi.h`; bindings `<name>_midi.json`, the
second window `<name>_midi_2.json`); `add_ivf2_example()` generates `<name>_midi_autostart.cpp`
(option `NO_MIDI`, used by the launcher); `ControlSurface` adds the target `window` and resolves
`node:<name>` bindings in the scene (also nodes added later, checked every second); the music
scenes reserve F5/F6. Notes:
- the extension is created in unattended runs too (no ports, no file), so the visual tests run
  it;
- open: naming the interesting nodes of the examples (most have none, so only their effects and
  output settings can be learned); the shortcuts window lists F5/F6 in every example.

---

## Phase 3 — `LiveControls` on `ivfmidi`

- `ivfmusic` links `ivfmidi`. `LiveControls` keeps its public API and file format but is built
  on `MidiDevices` and `ControlMap`; the override/offset/scale combination with the automation
  value stays in `LiveControls::apply()`, since it is specific to automated parameters.
- `GLFWMusicSceneWindow`'s live panel (F5) becomes `MidiPanel` plus the music-specific parts
  (recording, takes), so the music scenes gain learn, the new controls and the on-screen
  controller. Learned bindings are saved to the controls file.
- `AutomationRecorder` is unchanged; it keeps reading `LiveControls::active()`.
- `music_scene1` and its controls file work as before (test with the existing file, visual
  reference unchanged).

**Done when:** `ivfmusic` has no MIDI code of its own beyond the automation combination, and the
music scene guide describes learn and the panel.

*Done:* (December 2026) `LiveControls` converts between `LiveBinding` and `ivfmidi::Binding` and
applies the map's binding values in `apply()`; it owns a `ControlMap` and `MidiDevices` or shares
them (`attach()`). `GLFWMusicSceneWindow` has a `ControlSurface` (with a controls file) whose
panel (F5) shows the recording controls through `MidiPanel::setHeader()` and the combine mode
through `setCombineModes()`; the on-screen controller is on F7 (`ControlSurfaceKeys`), F6 still
records. ivfmusic links ivfmidi (`IVF2_BUILD_MUSIC` needs `IVF2_BUILD_MIDI`; port feature
`music` depends on `midi-control`). Tests: `tests/test_live_controls.cpp`. Notes:
- `apply()` writes the automation value of every parameter the scene reads into the map's
  parameters (`name`, or `name[c]` for vectors), so the panel lists them for learn and pickup
  takes over from the automation; an active override owns its parameter;
- the window registers the built-in actions and every trigger the scene reads
  (`triggerAge()`, `triggerVelocity()`) with the map, so they can be learned;
- learned bindings autosave to the controls file, which drops its comments (the example's file
  says so);
- behaviour changes are listed in the changelog (hardware ports only without "devices", no ports
  in unattended runs, unknown device aliases are warnings).

---

## Phase 4 — Feedback and snapshots

- **Feedback to the controller:** MIDI output through `MidiController` (phase 1.1). Bound
  controls send the current value (CC, note on/off for pad LEDs) when a file is loaded, after
  learn, after a snapshot recall and when a value changes from elsewhere (UI, automation), so
  LED rings and motorised faders follow. Output device per input device by name, or set in the
  file (`"feedback": "<port name part>"`); rate limited.
- **Snapshots:** store the values of all bound targets (or a group) under a name; recall at once
  or blended over a time; morph between two snapshots with a control; saved in the bindings file.
  Pads and buttons can recall snapshots (`"action": "snapshot:<name>"`).
- **Example `midi_snapshots1`** (or an extension of `midi_controls1`): snapshots morphed with a
  fader, feedback shown with the on-screen controller standing in for the device.

*Done:* (December 2026) Feedback: `ControlMap` works out what each bound control shows (CC
position, both CCs of a 14-bit pair, pitch bend, note on/off for pads and buttons, toggle
actions, the pad of the current snapshot) and queues a message when it changes; `update(dt,
devices)` sends it through `MidiDevices::send()`. `MidiDevices::setFeedback()` (the file's
`feedback`: alias -> part of the output port name, `""` = named like the input, `true` = every
device) opens outputs with the core's new `openOutputPortGuarded()`; `setVirtualOutput()` lets
the on-screen controller receive feedback (`VirtualController::receive()`: knobs and faders move,
pads light). Snapshots (`snapshots.h`, in `ControlMap`): `storeSnapshot()` (optionally a group of
target ids), `recallSnapshot()` blended with smoothstep over `snapshotBlendTime()`,
`morphSnapshots()`, action `snapshot:<name>`, parameter `morph:<a>/<b>` (`"morph": [a, b]`);
saved in the bindings file. Panel: Snapshots tab, Feedback per device, feedback settings per
binding. Example `midi_snapshots1`. Notes:
- feedback is opt-in per hardware device (a keyboard would play notes it is sent); virtual
  outputs always get it;
- a moved control gets no feedback for 0.25 s and none while waiting for pickup; at most one
  message per 1/30 s per control; while a control drives its value the feedback is the
  control's own position (not the smoothed value), so nothing is echoed;
- bindings in offset or scale mode (ivfmusic) send no feedback: their value is not the
  control's;
- a recall or morph releases the bindings of the targets it sets (they wait for their controls,
  with pickup until they reach the new value); a control that moves during a blend takes its
  target out of the blend;
- decision 4 (several controls on one target) is unchanged: snapshots store each target once;
- `syncControllerPositions()` now refreshes feedback; the on-screen controller mirrors replays.

---

## Phase 5 — Browser (Web MIDI)

- A Web MIDI backend for `ivf::MidiController` in the Emscripten build (`EM_JS` around
  `navigator.requestMIDIAccess()`; inputs, outputs, hot plug from `onstatechange`), so the same
  bindings work in Chrome and Edge (Firefox asks for permission; Safari has no Web MIDI).
- Access is requested after a user gesture (a button in the panel), as browsers require.
- The web examples (`midi_controls1`, the music scene) then work with a real controller;
  `tests/web/smoke_test.mjs` keeps running without MIDI.

---

## Phase 6 — Template and new-project script

- `ivf2-template` gets an option `APP_WITH_MIDI` (the vcpkg feature that builds `ivfmidi`), and
  a commented `ControlSurface` setup in `src/main.cpp` behind `#ifdef APP_WITH_MIDI`.
- `tools/ivf2_new_project.py`: the option in `TEMPLATE_CHANGES` (the template change merges
  first, as before), and `--ivf2-source` builds `ivfmidi` from the clone like the other libraries.

---

## Shipping, per phase

- `CHANGELOG.md` entries, `ROADMAP.md` status (item 3.10), `CLAUDE.md` architecture notes.
- Example rows in `docs/docs/examples/index.md` and visual test references (from CI's
  `visual-tests` artifact; the launcher's reference changes with them).
- Port feature and package component in step with the CMake option; the package consumer test
  (`tests/package/`) links `ivf2::midi`.
- The demo application (`ivf2_app`) is updated to 2.0 and moved to `ControlSurface` after
  phase 2, outside this repository.

## Risks and notes

- **Stuck drivers:** RtMidi's WinMM backend can block in `RtMidiIn()` and `openPort()`; the
  guarded open abandons the worker after a timeout, which leaks a thread and a controller.
  Acceptable (it happens rarely and the alternative is a frozen program), but the controller
  must never be used after a timed-out open.
- **Threading:** RtMidi calls back on its own thread; everything beyond the queue stays on the
  main thread, so property writes need no locks. Output is sent from the main thread too.
- **Port sharing:** on Windows a MIDI input can be opened by one program at a time; the panel
  says so when opening fails, and nothing is opened without an application asking for MIDI.
- **Stable target ids:** bindings refer to targets by id; nodes and effects without names get
  generated ids that change between runs. The panel warns, and the guide recommends names.
- **Determinism:** live input is not deterministic by nature; visual tests use the replay file
  and never open ports.
- **Web:** Web MIDI is not available in every browser, and only in secure contexts (GitHub Pages
  is HTTPS; a local server on localhost counts as secure).
- **Scope:** phases 1-2 are useful alone; 3 removes duplication; 4-6 are independent of each
  other.

## Decisions

1. **Where the MIDI ports live:** *Taken:* `ivf::MidiController` stays in the core as the
   low-level port class (guarded open and output added there); `ivfmidi` builds on it, and
   RtMidi stays private to `ivf`.
2. **`LiveControls`:** *Taken:* moved onto `ivfmidi` in phase 3, keeping its API and file format.
3. **Scope of the first release:** phases 1-2 as `ivfmidi` in beta.3 (proposed, next to or before
   the Python bindings, ROADMAP 3.2), or the whole plan before a release.
4. **Several controls on one target:** allowed only when the file says so (layers: a coarse and a
   fine knob, or a fader plus an LFO), or never (proposed for phase 1: never, as in the demo;
   revisit with phase 4).
5. **Named parameters:** owned by the `ControlMap` (proposed; references stay valid), or bound to
   variables the application owns (`map.bind("speed", &m_speed, 0, 5)`), or both.
6. **MIDI in every scene window (phase 2b):** *Taken:* on for all examples through
   `add_ivf2_example()` (off with `NO_MIDI` or `IVF2_MIDI=0`), opt-in for other applications
   (`enableForSceneWindows()` in `main()`).
