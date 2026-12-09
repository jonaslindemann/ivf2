# MIDI Control

The **ivfmidi** library connects MIDI controllers to a scene. Knobs, faders, encoders and pads can drive:

- **properties** of effects, nodes, deformers or any other `ivf::PropertyInspectable`;
- **named parameters**, floats that your code reads;
- **triggers** (one-shot events, such as a burst on a pad hit) and **actions** (commands with press and release, or on and off).

You bind a control by pressing **Learn** and moving it. Bindings are saved to a JSON file, which you can also edit by hand. Without a controller, an on-screen one with knobs, faders and pads works the same way, also in the browser. Controllers with LED rings, motorised faders or lit pads can show the values ([feedback](#feedback)), and [snapshots](#snapshots) store and morph sets of values.

The examples are `midi_controls1` (bindings, learn) and `midi_snapshots1` (snapshots, feedback).

## Setting it up

`ivfmidi::ControlSurface` sets everything up for a `GLFWSceneWindow`:

- the MIDI devices and a `ControlMap` with the window's effects registered as targets;
- the MIDI panel (F5) and the on-screen controller (F6);
- MIDI learn in the inspectors' right-click menus;
- the bindings file and replays.

Create it at the end of `onSetup()`, after adding the effects. Call `update()` every frame and pass keys to `handleKey()`:

```cpp
#include <ivfmidi/ivfmidi.h>

class MyWindow : public ivfui::GLFWSceneWindow {
    ivfmidi::ControlSurfacePtr m_midi;
    float *m_speed{nullptr};

    int onSetup() override
    {
        // ... the scene ...
        auto bloom = ivf::BloomEffect::create();
        bloom->setName("Bloom"); // the target id becomes "effect:Bloom"
        bloom->load();
        addEffect(bloom);

        m_midi = ivfmidi::ControlSurface::create(*this, "assets/my_bindings.json");
        m_midi->addNode(m_sphere);                           // "node:<name>", the node needs a name
        m_midi->addTarget("deformer:twist", "Twist", m_twist); // any PropertyInspectable

        m_speed = &m_midi->map()->param("speed", 0.0f, 5.0f, 1.0f);
        m_midi->map()->onTrigger("burst", [this](float velocity) { burst(velocity); });
        m_midi->map()->onAction("freeze", [this](bool on) { m_frozen = on; });
        return 0;
    }

    void onUpdate() override
    {
        m_midi->update(frameTime());
        rotate(*m_speed * frameTime());
    }

    void onKey(ivf::Key key, int, ivf::InputAction action, ivf::Modifiers mods) override
    {
        if (m_midi->handleKey(key, action, mods))
            return;
    }
};
```

Link the library with `target_link_libraries(app PRIVATE ivf2::midi)` (CMake option `IVF2_BUILD_MIDI`, vcpkg feature `midi-control`, package component `MidiControl`).

A control does nothing until it is moved, so the scene starts as you set it up. Values are written in `update()`, on the main thread.

### MIDI in every scene window

Applications don't need any code in their windows. Call `ivfmidi::enableForSceneWindows()` in `main()` before running, and every `GLFWSceneWindow` gets its own `ControlSurface`:

```cpp
#include <ivfmidi/scene_window_midi.h>

int main()
{
    ivfmidi::enableForSceneWindows({"my_app"}); // bindings in my_app_midi.json
    auto app = ivfui::GLFWApplication::create();
    ...
}
```

All examples do this through a source that `add_ivf2_example()` generates, so any example can be played with a controller: press F5, right-click a property in the effect or scene inspector (E, S) and choose **MIDI learn**. The bindings are saved in `<example>_midi.json` in the working directory, once the first binding is learned. Set `IVF2_MIDI=0` to turn it off.

- Each window can control its effects, its named nodes, and its output settings (target `window`: exposure, gamma, tone mapping, FXAA). Variables of the application still need `param()`.
- A window that creates its own `ControlSurface` in `onSetup()` gets no second one. Neither does a window that calls `setExtensionsEnabled(false)`.
- `reserveKey(ivf::Key::F5)` keeps a key for the window's own use. The music scenes keep F5 and F6 this way.

Music scenes (`ivfmusic::GLFWMusicSceneWindow`) have their own `ControlSurface` when they have a controls file: there F5 is the MIDI panel with the recording controls on top, F6 records a take and F7 shows the on-screen controller. Their `LiveControls` combine the bindings with the automation; see [Music-Driven Scenes](music_scenes.md#live-control).

The mechanism is general: `ivfui::SceneWindowExtensions` (`scene_window_extension.h`) holds factories whose extensions every scene window creates after `onSetup()`. Each frame it updates them before `onUpdate()`, and it offers them the keys its built-in shortcuts don't use.

## Targets and ids

Bindings refer to targets by id, so a bindings file still works the next time the program runs. Effects are registered as `effect:<name>`, and nodes added with `addNode()` as `node:<name>`. A binding to `node:<name>` also finds the node in the window's scene by its name, so nodes learned from the scene inspector work again after a restart. Give them names: an unnamed effect gets its position in the effect list as id, which changes when effects are reordered, and an unnamed node cannot be learned. The window's output settings are the target `window`.

A property's range is the default range of a binding. Properties without a range use [0, 1], so give the binding a `"range"`. Vectors (colours, positions) are bound per component. Booleans switch at the middle of the range, and integers are rounded.

**Named parameters** (`map()->param(name, min, max, initial)`) are floats owned by the map. The reference that `param()` returns stays valid, so read it every frame. A binding with a component, such as `"param": "color", "component": 1`, drives the parameter `color[1]`.

## MIDI learn

There are two ways to learn a binding:

- **In the panel (F5):** press **Learn** next to a value, trigger or action, then move a control.
- **In an inspector:** right-click a property in the effect inspector (E), the scene inspector or an `ObjectInspector`, and choose **MIDI learn**.

Learn works out what kind of control you moved:

- a knob or fader (CC);
- a high-resolution 14-bit knob (a pair of controllers *n* and *n* + 32);
- an endless encoder that sends steps (two's complement, binary offset or sign-magnitude);
- a pad or key (note);
- pitch bend, aftertouch or a program change.

Turn an encoder a few clicks rather than one, so learn can tell it from a knob. Pads bound to a switch (a boolean property) toggle it.

Learning a binding replaces the target's previous binding and any other use of the control. Learn gives up after 10 seconds without movement.

## The panel

F5 opens the panel, which has four tabs:

- **Controls** lists the targets and their values. Each value has its control (green once in effect), **Learn**, **Edit** and **x** (clear). Triggers, actions and bindings whose target is missing follow at the end.
- **Snapshots** stores the bound values under a name, recalls and morphs them (see [Snapshots](#snapshots)).
- **Devices** lists the MIDI inputs. Tick the controllers to use: the choice is saved as `devices` in the bindings file, so it holds for the next run. With none ticked, every hardware input is used. **Feedback** next to a connected device sends it the bound values (see [Feedback](#feedback)).
- **Monitor** shows the latest messages, which tells you what a control sends.

**Edit** sets how a control responds:

| Setting | |
|---------|--|
| Device, channel | Which device (an alias) and MIDI channel the binding listens to; *any* by default |
| Range | The values at the ends of the control; by default the property's range |
| Curve | Linear, exponential (slow start: sizes, frequencies), logarithmic, or a power |
| Invert | The top of the control gives the minimum |
| Smoothing | Time constant in seconds (default 0.08); 0 follows the control at once |
| Pickup | The control takes over only once it passes the current value, so nothing jumps |
| Button | Momentary (maximum while held) or toggle (each press switches) |
| Velocity | Pads: the pressed value follows how hard the pad is hit |
| Step | Rounds values to steps, for counts and modes |
| Encoding, sensitivity | Endless encoders: the encoding, and how far one step moves through the range |
| Feedback, light off / on | Whether the value is sent back to the control, and the values a pad's light gets (colours on many pads) |

Changes are saved to the bindings file a second after you make them. **Save** and **Revert** do it by hand. The file is reloaded when you edit it in another program.

## The on-screen controller

F6 shows knobs (CC 16-23), faders (CC 0-7) and pads (notes 36-43) on channel 1, which send as the device `virtual`. Drag a knob up or down (hold Shift for fine steps, or use the mouse wheel), and click and hold a pad. Learn, bindings and the monitor treat it like hardware. It also gets [feedback](#feedback), like a controller with LED rings and pad lights: its knobs and faders move to the values they are bound to, so taking over does not jump, and pads light up while their toggle is on or their snapshot is the current one.

Change the layout with `controller()->setLayout()`:

```cpp
ivfmidi::ControllerLayout layout;
layout.knobs = 6;
layout.faders = 4;
layout.pads = 4;
m_midi->controller()->setLayout(layout);
m_midi->controller()->show();
```

## Feedback

Controllers with LED rings, motorised faders or lit pads can show the values they control. ivfmidi sends each bound control its value:

- at the start, and when a device is plugged in;
- after learn;
- after a snapshot recall or morph;
- when the value changes from elsewhere: the inspectors, automation, code.

A control you are moving gets nothing back for a quarter of a second, so a motorised fader does not fight your hand. A control waiting for [pickup](#the-panel) gets nothing until it has taken over. Each control gets at most 30 messages a second.

What is sent:

| Control | Feedback |
|---------|----------|
| `cc` (knob, fader, encoder) | The value's position as a CC on the same number and channel |
| `cc14` | The two CCs of the pair |
| `pitchbend` | A pitch bend (motorised faders of Mackie-style controllers) |
| `note`, buttons | Note on with velocity 127 while on, note off while off (or a CC 127/0) |
| Toggle actions | Their state; momentary actions and triggers send nothing |
| `snapshot:<name>` actions | On while that snapshot is the current one |

Hardware gets feedback only when you ask for it, because a keyboard or synthesizer would play what it is sent. Tick **Feedback** in the Devices tab, or name the devices in the bindings file:

```json
{
  "devices": { "mixer": "X-Touch", "pads": "APC" },
  "feedback": { "mixer": "", "pads": "APC mini mk2 Out" },
  "bindings": [
    { "device": "pads", "note": 36, "action": "freeze", "toggle": true, "feedback": [0, 5] },
    { "device": "mixer", "cc": 9, "param": "noise", "feedback": false }
  ]
}
```

- `"feedback"` maps a device alias to part of its output port's name. An empty string finds the output named like the input (`MIDIIN2 (X-Touch)` and `MIDIOUT2 (X-Touch)`, `nanoKONTROL2 1` in and out). `"feedback": true` sends to every device.
- A binding's `"feedback": false` sends nothing for that control. `"feedback": [off, on]` sets the velocities (or CC values) a pad gets: many pads choose their colour from it.
- Outputs are opened with the same timeout as the inputs, and never in unattended runs.

In code, `ControlMap::takeFeedback()` returns the messages of the last `update(dt)`, and `MidiDevices::send()` and `setVirtualOutput()` pass them on.

## Snapshots

A snapshot stores the values of the bound targets (properties and parameters) under a name. The example `midi_snapshots1` has three, recalled by pads and morphed by faders.

In the **Snapshots** tab of the panel:

- **Store** takes the current values. Without a name of your own the snapshots are called A, B, C...
- **Recall** sets them. With a **Blend time** they move there over that many seconds. A control that moves during the blend takes its value out of the blend.
- **Learn** binds a pad (or button) to a snapshot: the action `snapshot:<name>`.
- **Morph** sets the values between two snapshots with a slider. **Learn morph control** binds a fader to it.

After a recall or morph, the bindings of the changed targets wait until their controls move again. With pickup they take over once they reach the new value. Controls with feedback move to the new values.

In the bindings file:

```json
{
  "snapshotBlend": 1.5,
  "snapshots": {
    "calm":  [ { "param": "speed", "value": 0.5 },
               { "target": "effect:Bloom", "property": "intensity", "value": 0.2 } ],
    "storm": [ { "param": "speed", "value": 3.0 },
               { "target": "effect:Bloom", "property": "intensity", "value": 0.9 },
               { "target": "node:column", "property": "Scale", "component": 1, "value": 1.4 } ]
  },
  "bindings": [
    { "cc": 0, "morph": ["calm", "storm"] },
    { "note": 36, "action": "snapshot:calm" },
    { "note": 37, "action": "snapshot:storm" }
  ]
}
```

A morph is the parameter `morph:calm/storm`: 0 gives the first snapshot, 1 the second. Values that only one of the two snapshots has are taken from that one.

In code:

```cpp
auto &map = *m_midi->map();
map.storeSnapshot("calm");                 // every bound value
map.storeSnapshot("fx", "effect:");        // only the effects
map.recallSnapshot("calm", 2.0);           // blended over two seconds
map.morphSnapshots("calm", "storm", 0.3f);
```

## The bindings file

The file is JSON with comments allowed. It reads the controls files of ivfmusic's `LiveControls` unchanged.

```json
{
  "devices": { "mixer": "nanoKONTROL", "pads": "MPD" },
  "bindings": [
    { "device": "mixer", "cc": 0, "param": "speed", "range": [0.0, 5.0] },
    { "device": "mixer", "cc": 16, "target": "effect:Bloom", "property": "intensity",
      "range": [0, 2], "curve": "exponential", "pickup": true },
    { "device": "mixer", "cc": 2, "target": "node:column", "property": "Scale", "component": 1 },
    { "cc14": 3, "param": "fine", "smoothing": 0 },
    { "cc": 20, "encoding": "twos-complement", "param": "angle", "range": [0, 360], "sensitivity": 0.005 },
    { "device": "pads", "note": 36, "trigger": "burst", "velocity": true },
    { "device": "pads", "note": 37, "action": "freeze", "toggle": true },
    { "pitchbend": true, "channel": 1, "param": "bend", "range": [-1, 1] }
  ]
}
```

- **`devices`** maps an alias to part of a MIDI port name (case-insensitive). Each device is opened when its port appears, also when it is plugged in later. Without a `devices` section, every hardware input is opened, and virtual and loopback ports are skipped. The Devices tab of the panel writes this section for you. A binding whose `device` is not listed waits for it (a warning, not an error).
- **Sources:** `cc`, `cc14` (0-31), `note` or `polypressure` (with a number), or `pitchbend`, `pressure` or `program` (`true`).
- **Optional filters:** `channel` (1-16) and `device` (an alias).
- **Targets:** exactly one of `param`, `trigger`, `action`, `morph` (two snapshot names), or `property` together with `target`.
- **Response settings:** the same as in the panel: `range`, `curve`, `exponent`, `invert`, `smoothing`, `pickup`, `toggle` or `button`, `velocity`, `step`, `encoding`, `sensitivity`, `feedback`, and `component` for vectors.
- **Feedback and snapshots:** `feedback`, `snapshots` and `snapshotBlend` at the top (see [Feedback](#feedback) and [Snapshots](#snapshots)).

The file can bind several controls to one target, for example a coarse and a fine knob. Learning in the panel keeps one control per target. Saving rewrites the file without its comments.

## Without the window: ControlMap and MidiDevices

`ControlSurface` is a convenience. The engine works without a window, for example in a tool or a test:

```cpp
auto devices = ivfmidi::MidiDevices::create();
devices->setDevices({{"mixer", "nanoKONTROL"}});
auto map = ivfmidi::ControlMap::create();
map->addTarget("effect:Bloom", "Bloom", bloom);
float &speed = map->param("speed", 0.0f, 5.0f, 1.0f);
(void)map->loadFile("bindings.json");

// every frame
for (const auto &event : map->update(dt, *devices))
    if (event.type == ivfmidi::ControlEvent::Type::Trigger)
        handle(event.name, event.value);
```

`MidiDevices::inject()` feeds messages as if they came from a device. Tests and the on-screen controller use it.

## Replays

`IVF2_MIDI_REPLAY=<file>` plays recorded messages instead of reading ports. **Record replay** in the panel saves what you play, next to the bindings file. A replay reproduces a session exactly, which makes it useful for demos and bug reports.

Unattended runs (`IVF2_EXIT_AFTER_FRAMES`, `IVF2_SCREENSHOT`) never open MIDI ports. `setDemoReplay()` gives them a replay to play, which is how the visual test of `midi_controls1` checks the bindings. The format:

```json
{
  "messages": [
    { "frame": 1, "cc": 16, "value": 45 },
    { "time": 0.5, "device": "pads", "note": 36, "velocity": 110 },
    { "time": 0.6, "note": 36, "velocity": 0 },
    { "time": 1.0, "bytes": [176, 7, 64] }
  ]
}
```

## Performance tips

- **Pickup** on faders that share values with automation or the panel avoids jumps when you take over.
- **Smoothing** of 0.05-0.2 s hides the 128 steps of a 7-bit control. Use 0 for switches and for values that must follow at once.
- **Exponential curves** suit sizes, speeds and frequencies, where the useful values span decades.
- **14-bit controls or encoders** give fine control. Encoders also never jump, since they move from the current value.

## Troubleshooting

- **A device does not connect.** On Windows a MIDI input can be open in only one program at a time: close other MIDI software. The Devices tab shows the ports and what each device waits for.
- **"Not responding".** Some drivers hang when a port is opened, typically loopback ports held by another program. ivfmidi gives up after two seconds instead of freezing, and leaves that device alone for the session.
- **The controller's lights or faders do not follow.** Is **Feedback** ticked for the device in the Devices tab, and does its tooltip name an output port? Some controllers need a mode switched on (an "external" LED mode, or a template that accepts MIDI in). If the output is named differently from the input, give part of its name in `"feedback"`.
- **Nothing happens when a control moves.** Look at the Monitor tab: does the control send what the binding expects (CC or note, number, channel)? Is the target registered? Bindings to missing targets are listed at the end of the Controls tab.
- **`IVF2_MIDI=0`** turns MIDI ports off, for example on a machine with a misbehaving driver. The on-screen controller and replays still work.
