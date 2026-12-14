// ivfmusic::LiveControls on ivfmidi: controls files, the combination with the automation
// (override, offset, scale, components), pickup against the automation value, pads, toggles,
// triggers and actions, release, and sharing a ControlMap (as the music window does with its
// ControlSurface). No MIDI hardware: messages are handled directly.

#include "test_main.h"

#include <ivfmusic/live_controls.h>

#include <filesystem>
#include <fstream>
#include <string>

using namespace ivfmusic;
using ivf::MidiMessage;

namespace {

std::filesystem::path writeFile(const std::string &name, const std::string &text)
{
    const auto path = std::filesystem::temp_directory_path() / ("ivf2_test_live_" + name);
    std::ofstream(path) << text;
    return path;
}

// A LiveControls that never opens a port of this machine
struct QuietLive : LiveControls {
    QuietLive()
    {
        midiDevices()->setEnabled(false);
    }
};

// Advance far past the smoothing
void settle(LiveControls &live)
{
    for (int i = 0; i < 20; ++i)
        static_cast<void>(live.update(0.1));
}

const char *kControls = R"({
  // comments are allowed, as before
  "devices": { "mixer": "nanoKONTROL" },
  "bindings": [
    { "device": "mixer", "cc": 0, "param": "fog", "range": [0.0, 0.2], "smoothing": 0 },
    { "device": "mixer", "cc": 1, "param": "bloom", "range": [-0.5, 0.5], "mode": "offset", "smoothing": 0 },
    { "device": "mixer", "cc": 2, "param": "speed", "range": [0, 2], "mode": "scale", "smoothing": 0 },
    { "device": "mixer", "cc": 3, "param": "color", "component": 1, "range": [0, 1], "smoothing": 0 },
    { "device": "mixer", "cc": 4, "param": "level", "range": [0, 1], "pickup": true, "smoothing": 0 },
    { "note": 36, "param": "blackout", "smoothing": 0 },
    { "note": 37, "param": "strobe", "toggle": true, "smoothing": 0 },
    { "note": 38, "trigger": "shockwave" },
    { "device": "mixer", "cc": 45, "action": "record" },
    { "device": "mixer", "cc": 46, "action": "freeze", "toggle": true }
  ]
})";

} // namespace

IVF_TEST(live_controls_file_and_bindings)
{
    QuietLive live;
    const auto path = writeFile("controls.json", kControls);
    IVF_CHECK(live.loadFile(path.string()).has_value());
    IVF_CHECK(live.path() == path.string());

    const auto &bindings = live.bindings();
    IVF_CHECK(bindings.size() == 10);
    IVF_CHECK(bindings[0].cc == 0 && bindings[0].name == "fog" && bindings[0].device == "mixer");
    IVF_CHECK(bindings[1].mode == LiveBinding::Mode::Offset);
    IVF_CHECK(bindings[2].mode == LiveBinding::Mode::Scale);
    IVF_CHECK(bindings[3].component == 1);
    IVF_CHECK(bindings[4].pickup);
    IVF_CHECK(bindings[5].note == 36 && bindings[5].target == LiveBinding::Target::Param);
    IVF_CHECK(bindings[6].toggle);
    IVF_CHECK(bindings[7].target == LiveBinding::Target::Trigger);
    IVF_CHECK(bindings[8].target == LiveBinding::Target::Action);
    IVF_CHECK_NEAR(bindings[1].min, -0.5, 1e-6);
    IVF_CHECK(live.map()->fileDevices().at("mixer") == "nanoKONTROL");

    // A broken file keeps the bindings and says why
    const auto broken = writeFile("broken.json", R"({ "bindings": [ { "cc": 1 } ] })");
    auto failed = live.loadFile(broken.string());
    IVF_CHECK(!failed.has_value() && !failed.error().message.empty());
    IVF_CHECK(live.bindings().size() == 10);
    std::filesystem::remove(path);
    std::filesystem::remove(broken);
}

IVF_TEST(live_controls_combine_with_automation)
{
    QuietLive live;
    const auto path = writeFile("combine.json", kControls);
    IVF_CHECK(live.loadFile(path.string()).has_value());
    std::filesystem::remove(path);

    // Nothing moved: the automation passes through unchanged
    IVF_CHECK_NEAR(live.apply("fog", glm::vec4(0.05f), 1).x, 0.05, 1e-6);
    IVF_CHECK(!live.active("fog"));

    live.handleMessage("mixer", MidiMessage::controlChange(0, 0, 127)); // fog override to 0.2
    live.handleMessage("mixer", MidiMessage::controlChange(0, 1, 127)); // bloom + 0.5
    live.handleMessage("mixer", MidiMessage::controlChange(0, 2, 0));   // speed x 0
    live.handleMessage("other", MidiMessage::controlChange(0, 0, 0));   // wrong device: ignored
    settle(live);

    IVF_CHECK_NEAR(live.apply("fog", glm::vec4(0.05f), 1).x, 0.2, 1e-5);
    IVF_CHECK_NEAR(live.apply("bloom", glm::vec4(1.0f), 1).x, 1.5, 1e-5);
    IVF_CHECK_NEAR(live.apply("speed", glm::vec4(3.0f), 1).x, 0.0, 1e-5);
    IVF_CHECK(live.active("fog") && live.active("bloom") && live.active("speed"));
    IVF_CHECK(live.activeParams().size() == 3);

    // One component of a vector parameter
    live.handleMessage("mixer", MidiMessage::controlChange(0, 3, 127));
    settle(live);
    const glm::vec4 color = live.apply("color", glm::vec4(0.1f, 0.2f, 0.3f, 1.0f), 3);
    IVF_CHECK_NEAR(color.x, 0.1, 1e-6);
    IVF_CHECK_NEAR(color.y, 1.0, 1e-5);
    IVF_CHECK_NEAR(color.z, 0.3, 1e-6);

    // Release hands one parameter, then all, back to the automation
    live.release("fog");
    IVF_CHECK(!live.active("fog"));
    IVF_CHECK_NEAR(live.apply("fog", glm::vec4(0.05f), 1).x, 0.05, 1e-6);
    live.release();
    IVF_CHECK(live.activeParams().empty());
    IVF_CHECK_NEAR(live.apply("bloom", glm::vec4(1.0f), 1).x, 1.0, 1e-6);

    // The scene's parameters are listed in the map (for the panel and MIDI learn)
    IVF_CHECK(live.map()->params().has("fog"));
    IVF_CHECK(live.map()->params().has("color[2]"));
}

IVF_TEST(live_controls_pickup_against_automation)
{
    QuietLive live;
    const auto path = writeFile("pickup.json", kControls);
    IVF_CHECK(live.loadFile(path.string()).has_value());
    std::filesystem::remove(path);

    // The automation says 0.5; the fader starts low and only takes over when it passes 0.5
    IVF_CHECK_NEAR(live.apply("level", glm::vec4(0.5f), 1).x, 0.5, 1e-6);
    live.handleMessage("mixer", MidiMessage::controlChange(0, 4, 10));
    settle(live);
    IVF_CHECK(!live.active("level"));
    IVF_CHECK_NEAR(live.apply("level", glm::vec4(0.5f), 1).x, 0.5, 1e-6);

    live.handleMessage("mixer", MidiMessage::controlChange(0, 4, 40));
    settle(live);
    IVF_CHECK(!live.active("level"));

    live.handleMessage("mixer", MidiMessage::controlChange(0, 4, 70)); // passed 0.5
    settle(live);
    IVF_CHECK(live.active("level"));
    IVF_CHECK_NEAR(live.apply("level", glm::vec4(0.5f), 1).x, 70.0 / 127.0, 1e-4);
}

IVF_TEST(live_controls_pads_toggles_and_events)
{
    QuietLive live;
    const auto path = writeFile("pads.json", kControls);
    IVF_CHECK(live.loadFile(path.string()).has_value());
    std::filesystem::remove(path);

    // A pad: max while held, min when released
    live.handleMessage("pads", MidiMessage::noteOn(9, 36, 100));
    settle(live);
    IVF_CHECK_NEAR(live.apply("blackout", glm::vec4(0.0f), 1).x, 1.0, 1e-5);
    live.handleMessage("pads", MidiMessage::noteOff(9, 36));
    settle(live);
    IVF_CHECK_NEAR(live.apply("blackout", glm::vec4(0.0f), 1).x, 0.0, 1e-5);

    // A toggle pad: on with one press, off with the next
    live.handleMessage("pads", MidiMessage::noteOn(9, 37, 100));
    live.handleMessage("pads", MidiMessage::noteOff(9, 37));
    settle(live);
    IVF_CHECK_NEAR(live.apply("strobe", glm::vec4(0.0f), 1).x, 1.0, 1e-5);
    live.handleMessage("pads", MidiMessage::noteOn(9, 37, 100));
    live.handleMessage("pads", MidiMessage::noteOff(9, 37));
    settle(live);
    IVF_CHECK_NEAR(live.apply("strobe", glm::vec4(0.0f), 1).x, 0.0, 1e-5);

    // Triggers with velocity, actions with press and release, toggled actions
    live.handleMessage("pads", MidiMessage::noteOn(9, 38, 127));
    live.handleMessage("mixer", MidiMessage::controlChange(0, 45, 127));
    live.handleMessage("mixer", MidiMessage::controlChange(0, 45, 0));
    live.handleMessage("mixer", MidiMessage::controlChange(0, 46, 127));
    const auto events = live.update(0.01);
    IVF_CHECK(events.size() == 4);
    IVF_CHECK(events[0].target == LiveBinding::Target::Trigger && events[0].name == "shockwave");
    IVF_CHECK_NEAR(events[0].value, 1.0, 1e-6);
    IVF_CHECK(events[1].target == LiveBinding::Target::Action && events[1].name == "record" && events[1].pressed);
    IVF_CHECK(events[2].name == "record" && !events[2].pressed);
    IVF_CHECK(events[3].name == "freeze" && events[3].toggle && events[3].pressed);
    IVF_CHECK(live.recentMessages().size() == 10);
}

IVF_TEST(live_controls_set_bindings_and_shared_map)
{
    // Bindings set in code, on a map shared with another owner (the music window's ControlSurface)
    auto map = ivfmidi::ControlMap::create();
    auto devices = ivfmidi::MidiDevices::create();
    devices->setEnabled(false);
    LiveControls live;
    live.attach(map, devices);
    IVF_CHECK(live.map() == map);

    LiveBinding fader;
    fader.cc = 7;
    fader.name = "volume";
    fader.min = 0.0f;
    fader.max = 10.0f;
    fader.smoothing = 0.0f;
    LiveBinding pad;
    pad.note = 40;
    pad.target = LiveBinding::Target::Trigger;
    pad.name = "hit";
    live.setBindings({fader, pad});
    IVF_CHECK(map->bindings().size() == 2);
    IVF_CHECK(live.bindings().size() == 2);
    IVF_CHECK(live.bindings()[0].name == "volume" && live.bindings()[0].cc == 7);

    // The owner updates the map; LiveControls turns its events into LiveEvents
    devices->inject("any", MidiMessage::controlChange(0, 7, 127));
    devices->inject("any", MidiMessage::noteOn(0, 40, 64));
    const auto events = LiveControls::events(map->update(0.01, *devices));
    IVF_CHECK(events.size() == 1 && events[0].name == "hit");
    IVF_CHECK(live.update(0.01).empty()); // attached: the owner updates
    IVF_CHECK_NEAR(live.apply("volume", glm::vec4(1.0f), 1).x, 10.0, 1e-4);

    // Bindings changed elsewhere (learn, the panel) show up in bindings()
    ivfmidi::Binding learned;
    learned.source.number = 8;
    learned.kind = ivfmidi::TargetKind::Param;
    learned.name = "pan";
    map->addBinding(learned);
    IVF_CHECK(live.bindings().size() == 3);
    IVF_CHECK(live.bindings()[2].name == "pan");
}

IVF_TEST_MAIN()
