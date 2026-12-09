// ivfmidi: MIDI messages, sources and responses, bindings files, the ControlMap (properties,
// parameters, buttons, smoothing, pickup, 14-bit and relative controls, MIDI learn) and injected
// messages through MidiDevices, feedback and snapshots. No MIDI hardware: everything is injected.

#include "test_main.h"

#include <ivf/property_inspectable.h>
#include <ivfmidi/ivfmidi.h>
#include <ivfui/property_menu.h>

#include <imgui.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace ivfmidi;
using ivf::MidiMessage;

namespace {

class Thing : public ivf::PropertyInspectable {
public:
    float intensity{0.25f};
    int count{3};
    bool enabled{false};
    glm::vec3 color{0.1f, 0.2f, 0.3f};
    std::string label{"x"};
    double readOnlyValue{1.0};
    int changes{0};

protected:
    void setupProperties() override
    {
        addProperty("Intensity", &intensity, 0.0, 2.0, "Look");
        addProperty("Count", &count, 0.0, 10.0);
        addProperty("Enabled", &enabled);
        addPropertyWithRange("Color", &color, 0.0, 1.0);
        addProperty("Label", &label);
        addReadOnlyProperty("Fixed", &readOnlyValue);
    }
    void onPropertyChanged(const std::string & /*name*/) override
    {
        ++changes;
    }
};

Binding ccBinding(int cc, TargetKind kind, const std::string &name, float smoothing = 0.0f)
{
    Binding b;
    b.source.type = SourceType::ControlChange;
    b.source.number = cc;
    b.kind = kind;
    b.name = name;
    b.response.smoothing = smoothing;
    return b;
}

Binding noteBinding(int note, TargetKind kind, const std::string &name)
{
    Binding b;
    b.source.type = SourceType::Note;
    b.source.number = note;
    b.kind = kind;
    b.name = name;
    b.response.smoothing = 0.0f;
    return b;
}

void send(ControlMap &map, const MidiMessage &message, const std::string &device = "dev")
{
    map.handleMessage(device, message);
}

std::filesystem::path tempFile(const std::string &name)
{
    return std::filesystem::temp_directory_path() / ("ivf2_test_ivfmidi_" + name);
}

} // namespace

// --- Messages, sources, responses ------------------------------------------------------------

IVF_TEST(midi_message_bytes_round_trip)
{
    for (const MidiMessage &m : {MidiMessage::noteOn(2, 60, 100), MidiMessage::controlChange(15, 7, 64),
                                 MidiMessage::pitchBend(0, 12345), MidiMessage::channelPressure(3, 90),
                                 MidiMessage::programChange(4, 12)})
    {
        const MidiMessage back = MidiMessage::fromBytes(m.bytes());
        IVF_CHECK(back.type == m.type);
        IVF_CHECK(back.channel == m.channel);
        IVF_CHECK(back.data1 == m.data1);
        IVF_CHECK(back.data2 == m.data2);
    }
    IVF_CHECK(MidiMessage::pitchBend(0, 12345).value14() == 12345);
    IVF_CHECK(MidiMessage::fromBytes({0x90, 60, 0}).type == MidiMessage::NoteOff);
    IVF_CHECK(MidiMessage::fromBytes({0xF8}).type == MidiMessage::Other);
}

IVF_TEST(relative_encodings)
{
    IVF_CHECK(relativeStep(Encoding::Absolute, 5) == 0);
    IVF_CHECK(relativeStep(Encoding::TwosComplement, 1) == 1);
    IVF_CHECK(relativeStep(Encoding::TwosComplement, 127) == -1);
    IVF_CHECK(relativeStep(Encoding::BinaryOffset, 65) == 1);
    IVF_CHECK(relativeStep(Encoding::BinaryOffset, 61) == -3);
    IVF_CHECK(relativeStep(Encoding::SignMagnitude, 3) == 3);
    IVF_CHECK(relativeStep(Encoding::SignMagnitude, 66) == -2);
}

IVF_TEST(response_curves_invert)
{
    for (Curve curve : {Curve::Linear, Curve::Exponential, Curve::Logarithmic, Curve::Power})
    {
        Response r;
        r.curve = curve;
        r.exponent = 3.0f;
        IVF_CHECK_NEAR(r.shape(0.0f), 0.0f, 1e-5);
        IVF_CHECK_NEAR(r.shape(1.0f), 1.0f, 1e-5);
        for (float t : {0.1f, 0.37f, 0.8f})
            IVF_CHECK_NEAR(r.unshape(r.shape(t)), t, 1e-4);
        r.invert = true;
        IVF_CHECK_NEAR(r.shape(0.0f), 1.0f, 1e-5);
        IVF_CHECK_NEAR(r.unshape(r.shape(0.3f)), 0.3f, 1e-4);
    }
    Response exp;
    exp.curve = Curve::Exponential;
    IVF_CHECK(exp.shape(0.5f) < 0.5f);
    Response q;
    q.step = 0.25f;
    IVF_CHECK_NEAR(q.quantise(0.6f, 0.0f), 0.5f, 1e-6);
}

IVF_TEST(source_matching)
{
    Source s;
    s.type = SourceType::ControlChange14;
    s.number = 2;
    s.channel = 0;
    IVF_CHECK(s.matches("a", MidiMessage::controlChange(0, 2, 1)));
    IVF_CHECK(s.matches("a", MidiMessage::controlChange(0, 34, 1)));
    IVF_CHECK(!s.matches("a", MidiMessage::controlChange(1, 2, 1)));
    s.device = "mixer";
    IVF_CHECK(!s.matches("pads", MidiMessage::controlChange(0, 2, 1)));

    Source cc;
    cc.type = SourceType::ControlChange;
    cc.number = 2;
    cc.channel = 0;
    cc.device = "mixer";
    IVF_CHECK(cc.sameControl(s)); // the 14-bit knob and its 7-bit controller
}

// --- Bindings files --------------------------------------------------------------------------

IVF_TEST(music_scene_controls_file)
{
    const std::filesystem::path path =
        std::filesystem::path(IVF2_TEST_SOURCE_DIR) / "examples/music_scene1/assets/music_scene1_controls.json";
    auto file = readBindingsFile(path);
    IVF_CHECK(file.has_value());
    if (!file)
        return;
    IVF_CHECK(file->devices.size() == 2u);
    IVF_CHECK(file->devices.at("mixer") == "nanoKONTROL");
    IVF_CHECK(file->bindings.size() == 15u);
    const Binding &bloom = file->bindings[0];
    IVF_CHECK(bloom.kind == TargetKind::Param && bloom.name == "bloom");
    IVF_CHECK(bloom.response.hasRange && bloom.response.max == 2.0f && bloom.response.pickup);
    IVF_CHECK(file->bindings[2].component == 0);
    const Binding &strobe = file->bindings[7];
    IVF_CHECK(strobe.source.type == SourceType::Note && strobe.source.number == 37);
    IVF_CHECK(strobe.response.button == ButtonMode::Toggle && strobe.response.smoothing == 0.0f);
    IVF_CHECK(file->bindings[8].kind == TargetKind::Trigger);
    IVF_CHECK(file->bindings[14].kind == TargetKind::Action && file->bindings[14].source.number == 44);
}

IVF_TEST(bindings_file_errors)
{
    IVF_CHECK(!parseBindings("{ not json").has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"cc": 1, "note": 2, "param": "a"}]})").has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"cc": 1}]})").has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"cc": 1, "param": "a", "channel": 17}]})").has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"cc": 128, "param": "a"}]})").has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"cc14": 40, "param": "a"}]})").has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"cc": 1, "property": "Intensity"}]})").has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"note": 1, "param": "a", "encoding": "twos-complement"}]})")
                   .has_value());
    // A device missing from "devices" is a warning: the binding waits for it
    IVF_CHECK(parseBindings(R"({"devices": {"a": "x"}, "bindings": [{"device": "b", "cc": 1, "param": "a"}]})")
                  .has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"cc": 1, "param": "a", "curve": "wobbly"}]})").has_value());
}

IVF_TEST(bindings_file_round_trip)
{
    auto file = parseBindings(R"({
        // comments are allowed
        "devices": {"mixer": "nano"},
        "bindings": [
          {"device": "mixer", "channel": 2, "cc": 16, "target": "effect:Bloom", "property": "Intensity",
           "curve": "exponential", "exponent": 4, "invert": true, "pickup": true, "step": 0.5},
          {"cc14": 3, "param": "fine", "smoothing": 0, "range": [-1, 1]},
          {"cc": 20, "encoding": "binary-offset", "sensitivity": 0.01, "param": "angle"},
          {"note": 36, "trigger": "burst", "velocity": true},
          {"note": 37, "action": "freeze", "toggle": true},
          {"cc": 64, "param": "hold", "button": "momentary"},
          {"pitchbend": true, "param": "bend", "mode": "offset"},
          {"pressure": true, "param": "p"},
          {"polypressure": 40, "param": "pp"},
          {"program": true, "param": "prog"}
        ]})");
    IVF_CHECK(file.has_value());
    if (!file)
        return;
    IVF_CHECK(file->bindings.size() == 10u);
    const Binding &b0 = file->bindings[0];
    IVF_CHECK(b0.kind == TargetKind::Property && b0.target == "effect:Bloom" && b0.name == "Intensity");
    IVF_CHECK(b0.source.channel == 1 && b0.response.curve == Curve::Exponential && b0.response.invert);
    IVF_CHECK(file->bindings[1].source.type == SourceType::ControlChange14);
    IVF_CHECK(file->bindings[2].source.encoding == Encoding::BinaryOffset);
    IVF_CHECK(file->bindings[5].response.button == ButtonMode::Momentary);
    IVF_CHECK(file->bindings[6].mode == CombineMode::Offset);
    IVF_CHECK(file->bindings[8].source.type == SourceType::PolyPressure && file->bindings[8].source.number == 40);

    const std::string text = formatBindings(*file);
    auto again = parseBindings(text, "formatted");
    IVF_CHECK(again.has_value());
    if (!again)
        return;
    IVF_CHECK(formatBindings(*again) == text);
    IVF_CHECK(again->devices == file->devices);
    IVF_CHECK(again->bindings.size() == file->bindings.size());
    IVF_CHECK(again->bindings[0].response.exponent == 4.0f && again->bindings[0].response.step == 0.5f);
    IVF_CHECK(again->bindings[3].response.velocity);
}

// --- ControlMap: parameters ------------------------------------------------------------------

IVF_TEST(param_follows_control)
{
    ControlMap map;
    float &speed = map.param("speed", 0.0f, 10.0f, 1.0f);
    map.addBinding(ccBinding(7, TargetKind::Param, "speed"));

    map.update(0.016);
    IVF_CHECK(speed == 1.0f); // nothing happens before the control moves

    send(map, MidiMessage::controlChange(0, 7, 127));
    map.update(0.016);
    IVF_CHECK_NEAR(speed, 10.0f, 1e-5);
    send(map, MidiMessage::controlChange(0, 7, 0));
    map.update(0.016);
    IVF_CHECK_NEAR(speed, 0.0f, 1e-5);
    IVF_CHECK_NEAR(map.value("speed"), 0.0f, 1e-5);
    IVF_CHECK(map.value("missing", 7.0f) == 7.0f);
}

IVF_TEST(param_from_file_appears_when_moved)
{
    ControlMap map;
    auto file = parseBindings(R"({"bindings": [
        {"cc": 2, "param": "color", "component": 0, "smoothing": 0},
        {"cc": 3, "param": "color", "component": 1, "smoothing": 0, "range": [0, 4]}]})");
    IVF_CHECK(file.has_value());
    map.setBindings(file->bindings);
    IVF_CHECK(!map.params().has("color[0]"));
    send(map, MidiMessage::controlChange(0, 2, 127));
    send(map, MidiMessage::controlChange(0, 3, 127));
    map.update(0.016);
    IVF_CHECK_NEAR(map.value("color[0]"), 1.0f, 1e-5);
    IVF_CHECK_NEAR(map.value("color[1]"), 4.0f, 1e-5);
}

IVF_TEST(smoothing)
{
    ControlMap map;
    float &v = map.param("v", 0.0f, 1.0f, 0.0f);
    map.addBinding(ccBinding(1, TargetKind::Param, "v", 0.1f));
    send(map, MidiMessage::controlChange(0, 1, 127));
    map.update(0.1); // first update: starts at the control's value
    IVF_CHECK_NEAR(v, 1.0f, 1e-5);
    send(map, MidiMessage::controlChange(0, 1, 0));
    map.update(0.1); // one time constant: 1 - 1/e of the way
    IVF_CHECK_NEAR(v, std::exp(-1.0f), 1e-3);
    for (int i = 0; i < 100; ++i)
        map.update(0.1);
    IVF_CHECK(v < 1e-3f);
}

IVF_TEST(pickup)
{
    ControlMap map;
    float &v = map.param("v", 0.0f, 1.0f, 0.5f);
    Binding b = ccBinding(1, TargetKind::Param, "v");
    b.response.pickup = true;
    map.addBinding(b);

    send(map, MidiMessage::controlChange(0, 1, 0)); // the fader is far below the value
    map.update(0.016);
    IVF_CHECK(v == 0.5f);
    IVF_CHECK(!map.bindingActive(0));
    send(map, MidiMessage::controlChange(0, 1, 40));
    map.update(0.016);
    IVF_CHECK(v == 0.5f);
    send(map, MidiMessage::controlChange(0, 1, 80)); // passes 0.5: takes over
    map.update(0.016);
    IVF_CHECK(map.bindingActive(0));
    IVF_CHECK_NEAR(v, 80.0f / 127.0f, 1e-5);

    map.release(); // pickup again after a release
    v = 0.2f;
    send(map, MidiMessage::controlChange(0, 1, 100));
    map.update(0.016);
    IVF_CHECK(v == 0.2f);
}

IVF_TEST(cc14_and_pitch_bend)
{
    ControlMap map;
    float &fine = map.param("fine", 0.0f, 1.0f);
    float &bend = map.param("bend", -1.0f, 1.0f);
    Binding b14 = ccBinding(2, TargetKind::Param, "fine");
    b14.source.type = SourceType::ControlChange14;
    map.addBinding(b14);
    Binding pb = ccBinding(0, TargetKind::Param, "bend");
    pb.source.type = SourceType::PitchBend;
    pb.source.number = -1;
    map.addBinding(pb);

    send(map, MidiMessage::controlChange(0, 2, 64));
    send(map, MidiMessage::controlChange(0, 34, 1));
    send(map, MidiMessage::pitchBend(0, 16383));
    map.update(0.016);
    IVF_CHECK_NEAR(fine, float((64 << 7) | 1) / 16383.0f, 1e-6);
    IVF_CHECK_NEAR(bend, 1.0f, 1e-5);
}

IVF_TEST(relative_encoder)
{
    ControlMap map;
    float &angle = map.param("angle", 0.0f, 1.0f, 0.5f);
    Binding b = ccBinding(20, TargetKind::Param, "angle");
    b.source.encoding = Encoding::TwosComplement;
    b.response.sensitivity = 0.1f;
    map.addBinding(b);

    send(map, MidiMessage::controlChange(0, 20, 2));
    send(map, MidiMessage::controlChange(0, 20, 2));
    map.update(0.016);
    IVF_CHECK_NEAR(angle, 0.9f, 1e-5); // continues from the value in effect
    send(map, MidiMessage::controlChange(0, 20, 5));
    map.update(0.016);
    IVF_CHECK_NEAR(angle, 1.0f, 1e-5); // clamped
    angle = 0.2f;                      // changed elsewhere (the panel): continue from there
    send(map, MidiMessage::controlChange(0, 20, 127));
    map.update(0.016);
    IVF_CHECK_NEAR(angle, 0.1f, 1e-5);
}

// --- ControlMap: buttons, triggers, actions --------------------------------------------------

IVF_TEST(note_momentary_and_toggle)
{
    ControlMap map;
    float &blackout = map.param("blackout", 0.0f, 1.0f);
    float &strobe = map.param("strobe", 0.0f, 1.0f);
    map.addBinding(noteBinding(36, TargetKind::Param, "blackout"));
    Binding toggle = noteBinding(37, TargetKind::Param, "strobe");
    toggle.response.button = ButtonMode::Toggle;
    map.addBinding(toggle);

    send(map, MidiMessage::noteOn(0, 36, 100));
    map.update(0.016);
    IVF_CHECK(blackout == 1.0f);
    send(map, MidiMessage::noteOff(0, 36));
    map.update(0.016);
    IVF_CHECK(blackout == 0.0f);

    send(map, MidiMessage::noteOn(0, 37, 100));
    send(map, MidiMessage::noteOff(0, 37));
    map.update(0.016);
    IVF_CHECK(strobe == 1.0f);
    send(map, MidiMessage::noteOn(0, 37, 100));
    send(map, MidiMessage::noteOn(0, 37, 0)); // note on with velocity 0 is a release
    map.update(0.016);
    IVF_CHECK(strobe == 0.0f);
}

IVF_TEST(triggers_and_actions)
{
    ControlMap map;
    float burst = 0.0f;
    std::vector<bool> freeze;
    map.onTrigger("burst", [&](float velocity) { burst = velocity; });
    map.onAction("freeze", [&](bool pressed) { freeze.push_back(pressed); });

    map.addBinding(noteBinding(38, TargetKind::Trigger, "burst"));
    map.addBinding(noteBinding(39, TargetKind::Action, "freeze"));
    Binding play = ccBinding(41, TargetKind::Action, "play");
    play.response.button = ButtonMode::Toggle;
    map.addBinding(play);

    send(map, MidiMessage::noteOn(0, 38, 127));
    send(map, MidiMessage::noteOff(0, 38));
    send(map, MidiMessage::noteOn(0, 39, 64));
    send(map, MidiMessage::noteOff(0, 39));
    send(map, MidiMessage::controlChange(0, 41, 127));
    send(map, MidiMessage::controlChange(0, 41, 127)); // no edge: ignored
    send(map, MidiMessage::controlChange(0, 41, 0));
    auto events = map.update(0.016);

    IVF_CHECK_NEAR(burst, 1.0f, 1e-6);
    IVF_CHECK((freeze == std::vector<bool>{true, false}));
    IVF_CHECK(events.size() == 4u);
    if (events.size() == 4u)
    {
        IVF_CHECK(events[0].type == ControlEvent::Type::Trigger && events[0].device == "dev");
        IVF_CHECK(events[3].type == ControlEvent::Type::Action && events[3].name == "play");
        IVF_CHECK(events[3].toggle && events[3].pressed);
    }
    IVF_CHECK(map.update(0.016).empty());
}

// --- ControlMap: properties ------------------------------------------------------------------

IVF_TEST(property_targets)
{
    auto thing = std::make_shared<Thing>();
    ControlMap map;
    map.addTarget("thing", "Thing", thing);

    auto target = map.target("thing");
    IVF_CHECK(target != nullptr);
    const auto slots = target->slots();
    IVF_CHECK(slots.size() == 6u); // Intensity, Count, Enabled, Color x3 (no string, no read-only)
    IVF_CHECK(target->slot("Color", 2).has_value());
    IVF_CHECK(!target->slot("Label", -1).has_value());

    Binding intensity = ccBinding(1, TargetKind::Property, "Intensity");
    intensity.target = "thing";
    map.addBinding(intensity);
    IVF_CHECK(map.range(intensity) == std::make_pair(0.0f, 2.0f));
    Binding green = ccBinding(2, TargetKind::Property, "Color");
    green.target = "thing";
    green.component = 1;
    map.addBinding(green);
    Binding count = ccBinding(3, TargetKind::Property, "Count");
    count.target = "thing";
    map.addBinding(count);
    Binding enabled = noteBinding(40, TargetKind::Property, "Enabled");
    enabled.target = "thing";
    enabled.response.button = ButtonMode::Toggle;
    map.addBinding(enabled);

    send(map, MidiMessage::controlChange(0, 1, 127));
    send(map, MidiMessage::controlChange(0, 2, 127));
    send(map, MidiMessage::controlChange(0, 3, 64));
    send(map, MidiMessage::noteOn(0, 40, 100));
    map.update(0.016);
    IVF_CHECK_NEAR(thing->intensity, 2.0f, 1e-5);
    IVF_CHECK_NEAR(thing->color.y, 1.0f, 1e-5);
    IVF_CHECK_NEAR(thing->color.x, 0.1f, 1e-6);
    IVF_CHECK(thing->count == 5);
    IVF_CHECK(thing->enabled);
    IVF_CHECK(thing->changes >= 4);

    // Unchanged values are not written again
    const int changes = thing->changes;
    map.update(0.016);
    IVF_CHECK(thing->changes == changes);

    // A destroyed object: bindings stay, nothing is written
    thing.reset();
    IVF_CHECK(!map.target("thing")->valid());
    send(map, MidiMessage::controlChange(0, 1, 0));
    map.update(0.016);
    IVF_CHECK(map.bindings().size() == 4u);
    IVF_CHECK(!map.targetAvailable(map.bindings()[0]));
}

IVF_TEST(bindings_wait_for_their_target)
{
    ControlMap map;
    Binding b = ccBinding(1, TargetKind::Property, "Intensity");
    b.target = "later";
    map.addBinding(b);
    IVF_CHECK(!map.targetAvailable(b));
    send(map, MidiMessage::controlChange(0, 1, 127));
    map.update(0.016); // no target: nothing happens
    IVF_CHECK(!map.bindingActive(0));

    Thing thing;
    map.addTarget("later", "Later", &thing);
    IVF_CHECK(map.targetAvailable(b));
    map.update(0.016);
    IVF_CHECK(thing.intensity == 0.25f); // still as set up until the control moves
    send(map, MidiMessage::controlChange(0, 1, 127));
    map.update(0.016);
    IVF_CHECK_NEAR(thing.intensity, 2.0f, 1e-5);
}

IVF_TEST(add_binding_collisions)
{
    ControlMap map;
    map.addBinding(ccBinding(1, TargetKind::Param, "a"));
    map.addBinding(ccBinding(2, TargetKind::Param, "b"));
    IVF_CHECK(map.bindings().size() == 2u);
    map.addBinding(ccBinding(1, TargetKind::Param, "c")); // same control: replaces "a"
    IVF_CHECK(map.bindings().size() == 2u);
    IVF_CHECK(!map.findBinding(TargetKind::Param, "", "a"));
    map.addBinding(ccBinding(5, TargetKind::Param, "b")); // same target: replaces CC 2
    IVF_CHECK(map.bindings().size() == 2u);
    IVF_CHECK(map.bindings()[*map.findBinding(TargetKind::Param, "", "b")].source.number == 5);
    IVF_CHECK(map.modified());

    // Several controls on one target are fine when set as a whole (from a file)
    map.setBindings({ccBinding(1, TargetKind::Param, "x"), ccBinding(2, TargetKind::Param, "x")});
    IVF_CHECK(map.bindings().size() == 2u);
    map.removeBindings(TargetKind::Param, "", "x");
    IVF_CHECK(map.bindings().empty());
}

// --- MIDI learn ------------------------------------------------------------------------------

IVF_TEST(learn_absolute_knob)
{
    ControlMap map;
    map.param("speed", 0.0f, 5.0f);
    map.learn({TargetKind::Param, "", "speed", -1});
    IVF_CHECK(map.learning());
    for (int v = 40; v < 50; ++v)
        send(map, MidiMessage::controlChange(3, 12, v), "mixer");
    map.update(0.1);
    IVF_CHECK(map.learning()); // still listening
    auto events = map.update(0.3);
    IVF_CHECK(!map.learning());
    IVF_CHECK(events.size() == 1u && events[0].type == ControlEvent::Type::Learned);
    IVF_CHECK(map.bindings().size() == 1u);
    const Source &s = map.bindings()[0].source;
    IVF_CHECK(s.type == SourceType::ControlChange && s.number == 12 && s.channel == 3 && s.device == "mixer");
    IVF_CHECK(s.encoding == Encoding::Absolute);
}

IVF_TEST(learn_detects_encoders_and_14_bit)
{
    struct Case {
        std::vector<int> values;
        Encoding expected;
    };
    for (const Case &c : {Case{{1, 1, 1, 2}, Encoding::TwosComplement}, Case{{127, 127, 126}, Encoding::TwosComplement},
                          Case{{65, 65, 66, 65}, Encoding::BinaryOffset}, Case{{63, 63, 63}, Encoding::BinaryOffset},
                          Case{{1, 1, 65, 65}, Encoding::SignMagnitude}})
    {
        ControlMap map;
        map.learn({TargetKind::Param, "", "angle", -1});
        for (int v : c.values)
            send(map, MidiMessage::controlChange(0, 20, v));
        map.update(1.0);
        IVF_CHECK(map.bindings().size() == 1u && map.bindings()[0].source.encoding == c.expected);
    }

    ControlMap map;
    map.learn({TargetKind::Param, "", "fine", -1});
    for (int v = 0; v < 4; ++v)
    {
        send(map, MidiMessage::controlChange(0, 5, 60 + v));
        send(map, MidiMessage::controlChange(0, 37, v * 20));
    }
    map.update(1.0);
    IVF_CHECK(map.bindings().size() == 1u && map.bindings()[0].source.type == SourceType::ControlChange14 &&
              map.bindings()[0].source.number == 5);
}

IVF_TEST(learn_pad_and_cancel)
{
    Thing thing;
    ControlMap map;
    map.addTarget("thing", "Thing", &thing);
    map.learn({TargetKind::Property, "thing", "Enabled", -1});
    send(map, MidiMessage::noteOff(9, 30)); // releases are ignored
    send(map, MidiMessage::noteOn(9, 36, 90), "pads");
    map.update(0.016); // a pad is known at once
    IVF_CHECK(!map.learning());
    IVF_CHECK(map.bindings().size() == 1u);
    const Binding &b = map.bindings()[0];
    IVF_CHECK(b.source.type == SourceType::Note && b.source.number == 36 && b.target == "thing");
    IVF_CHECK(b.response.button == ButtonMode::Toggle); // a pad on a switch toggles it

    map.setLearnTimeout(2.0);
    map.learn({TargetKind::Trigger, "", "burst", -1});
    map.update(1.0);
    IVF_CHECK(map.learning());
    auto events = map.update(1.5);
    IVF_CHECK(!map.learning());
    IVF_CHECK(events.size() == 1u && events[0].type == ControlEvent::Type::LearnTimedOut);

    map.learn({TargetKind::Trigger, "", "burst", -1});
    map.cancelLearn();
    send(map, MidiMessage::noteOn(9, 37, 90), "pads");
    map.update(1.0);
    IVF_CHECK(map.bindings().size() == 1u);
}

// --- Files and devices -----------------------------------------------------------------------

IVF_TEST(save_load_reload)
{
    const auto path = tempFile("bindings.json");
    {
        ControlMap map;
        map.setFileDevices({{"mixer", "nano"}});
        Binding b = ccBinding(7, TargetKind::Param, "speed");
        b.source.device = "mixer";
        b.response.hasRange = true;
        b.response.max = 4.0f;
        map.addBinding(b);
        IVF_CHECK(map.saveFile(path).has_value());
        IVF_CHECK(!map.modified());
    }

    ControlMap map;
    IVF_CHECK(map.loadFile(path).has_value());
    IVF_CHECK(map.bindings().size() == 1u);
    IVF_CHECK(map.fileDevices().at("mixer") == "nano");
    IVF_CHECK(!map.reloadIfChanged());

    {
        std::ofstream out(path, std::ios::trunc);
        out << R"({"bindings": [{"cc": 1, "param": "a"}, {"cc": 2, "param": "b"}]})";
    }
    std::filesystem::last_write_time(path, std::filesystem::last_write_time(path) + std::chrono::seconds(2));
    IVF_CHECK(map.reloadIfChanged());
    IVF_CHECK(map.bindings().size() == 2u);

    // A broken file keeps the bindings
    {
        std::ofstream out(path, std::ios::trunc);
        out << "{ broken";
    }
    std::filesystem::last_write_time(path, std::filesystem::last_write_time(path) + std::chrono::seconds(4));
    IVF_CHECK(!map.reloadIfChanged());
    IVF_CHECK(map.bindings().size() == 2u);
    IVF_CHECK(!map.loadFile(tempFile("missing.json")).has_value());

    std::error_code ec;
    std::filesystem::remove(path, ec);
}

IVF_TEST(devices_inject)
{
    auto devices = MidiDevices::create();
    devices->setEnabled(false);
    ControlMap map;
    float &speed = map.param("speed", 0.0f, 1.0f);
    Binding b = ccBinding(7, TargetKind::Param, "speed");
    b.source.device = "mixer";
    map.addBinding(b);

    devices->inject("pads", MidiMessage::controlChange(0, 7, 127)); // other device
    map.update(0.016, *devices);
    IVF_CHECK(speed == 0.0f);
    devices->inject("mixer", MidiMessage::controlChange(0, 7, 127));
    map.update(0.016, *devices);
    IVF_CHECK_NEAR(speed, 1.0f, 1e-6);
    IVF_CHECK(devices->recentMessages().size() == 2u);
    IVF_CHECK(devices->poll().empty());
}

// --- Replays -----------------------------------------------------------------------------------

IVF_TEST(replay_frames_and_times)
{
    auto replay = MidiReplay::parse(R"({"messages": [
        {"frame": 0, "cc": 7, "value": 10},
        {"frame": 2, "cc": 7, "value": 20, "channel": 2},
        {"time": 0.1, "device": "pads", "note": 36, "velocity": 90},
        {"time": 0.15, "note": 36, "velocity": 0},
        {"time": 0.2, "pitchbend": 16383},
        {"time": 0.2, "bytes": [192, 5]}
    ]})");
    IVF_CHECK(replay.has_value());
    if (!replay)
        return;
    IVF_CHECK(replay->events().size() == 6u);

    MidiDevices devices;
    devices.setEnabled(false);
    std::vector<size_t> counts;
    for (int frame = 0; frame < 6; ++frame)
    {
        replay->update(0.05, devices); // frame f at time f * 0.05
        counts.push_back(devices.poll().size());
    }
    // frame 0: cc; frame 2 (0.1 s): cc + note on; frame 3 (0.15 s): note off; frame 4 (0.2 s): two
    IVF_CHECK((counts == std::vector<size_t>{1, 0, 2, 1, 2, 0}));
    IVF_CHECK(replay->finished());
    const auto &events = replay->events();
    IVF_CHECK(events[1].message.channel == 1);
    IVF_CHECK(events[2].device == "pads" && events[0].device == "replay");
    IVF_CHECK(events[3].message.type == MidiMessage::NoteOff);
    IVF_CHECK(events[5].message.type == MidiMessage::ProgramChange && events[5].message.data1 == 5);

    replay->restart();
    IVF_CHECK(!replay->finished());

    IVF_CHECK(!MidiReplay::parse(R"({"messages": [{"cc": 1}]})").has_value());
    IVF_CHECK(!MidiReplay::parse(R"({"messages": [{"time": 0, "frame": 1, "cc": 1}]})").has_value());
    IVF_CHECK(!MidiReplay::parse(R"({"messages": [{"time": 0}]})").has_value());
    IVF_CHECK(!MidiReplay::parse(R"({"messages": [{"time": 0, "bytes": [248]}]})").has_value());
}

IVF_TEST(recorder_round_trip)
{
    MidiRecorder recorder;
    recorder.record({"x", MidiMessage::controlChange(0, 1, 1)}); // not recording yet
    recorder.start();
    recorder.record({"mixer", MidiMessage::controlChange(3, 7, 64)});
    recorder.update(0.25);
    recorder.record({"pads", MidiMessage::noteOn(9, 36, 100)});
    recorder.stop();
    IVF_CHECK(recorder.size() == 2u);

    auto replay = MidiReplay::parse(recorder.toJson());
    IVF_CHECK(replay.has_value());
    if (!replay)
        return;
    IVF_CHECK(replay->events().size() == 2u);
    IVF_CHECK(replay->events()[1].device == "pads");
    IVF_CHECK_NEAR(replay->events()[1].time, 0.25, 1e-9);
    IVF_CHECK(replay->events()[0].message.channel == 3 && replay->events()[0].message.data2 == 64);
}

IVF_TEST(trigger_and_action_names)
{
    ControlMap map;
    map.onTrigger("burst", [](float) {});
    map.onAction("freeze", [](bool) {});
    map.addBinding(noteBinding(40, TargetKind::Trigger, "flash"));
    IVF_CHECK((map.names(TargetKind::Trigger) == std::vector<std::string>{"burst", "flash"}));
    IVF_CHECK((map.names(TargetKind::Action) == std::vector<std::string>{"freeze"}));
}

IVF_TEST(property_menu_hooks_per_context)
{
    // Hooks belong to the ImGui context they were added in (no GL needed)
    ImGuiContext *previous = ImGui::GetCurrentContext();
    ImGuiContext *a = ImGui::CreateContext();
    ImGuiContext *b = ImGui::CreateContext();

    ImGui::SetCurrentContext(a);
    const int id = ivfui::PropertyMenu::addHook([](const ivfui::PropertyMenuContext &) {});
    IVF_CHECK(ivfui::PropertyMenu::active());
    ImGui::SetCurrentContext(b);
    IVF_CHECK(!ivfui::PropertyMenu::active());
    ivfui::PropertyMenu::removeHook(id);
    ImGui::SetCurrentContext(a);
    IVF_CHECK(!ivfui::PropertyMenu::active());

    ImGui::DestroyContext(b);
    ImGui::DestroyContext(a);
    ImGui::SetCurrentContext(previous);
}

// --- Feedback ----------------------------------------------------------------------------------

namespace {

/** The feedback of one update as (type, number, value) for easy checks. */
struct Sent {
    MidiMessage::Type type;
    int number;
    int value;
    std::string device;
};

std::vector<Sent> feedbackOf(ControlMap &map, double dt = 0.05)
{
    map.update(dt);
    std::vector<Sent> out;
    for (const DeviceMessage &m : map.takeFeedback())
        out.push_back(Sent{m.message.type, m.message.data1,
                           m.message.type == MidiMessage::PitchBend ? m.message.value14() : m.message.data2, m.device});
    return out;
}

} // namespace

IVF_TEST(feedback_follows_values)
{
    ControlMap map;
    float &speed = map.param("speed", 0.0f, 10.0f, 5.0f);
    map.addBinding(ccBinding(7, TargetKind::Param, "speed"));

    // At the start every control gets its value
    auto sent = feedbackOf(map);
    IVF_CHECK(sent.size() == 1u);
    IVF_CHECK(sent[0].type == MidiMessage::ControlChange && sent[0].number == 7 && sent[0].value == 64);
    IVF_CHECK(feedbackOf(map).empty()); // nothing changed

    // Changed elsewhere (UI, automation)
    speed = 10.0f;
    sent = feedbackOf(map);
    IVF_CHECK(sent.size() == 1u && sent[0].value == 127);

    // Moved by hand: nothing is echoed, also after the hold-off
    send(map, MidiMessage::controlChange(0, 7, 30));
    IVF_CHECK(feedbackOf(map).empty());
    IVF_CHECK(feedbackOf(map, 0.3).empty());
    IVF_CHECK_NEAR(speed, 30.0f / 127.0f * 10.0f, 1e-4);

    // A change from elsewhere right after the control moved waits for the hold-off
    send(map, MidiMessage::controlChange(0, 7, 40));
    map.update(0.05);
    static_cast<void>(map.takeFeedback());
    speed = 0.0f;
    IVF_CHECK(feedbackOf(map, 0.05).empty());
    sent = feedbackOf(map, 0.3);
    IVF_CHECK(sent.size() == 1u && sent[0].value == 0);

    // Refresh sends everything again; disabled sends nothing
    map.refreshFeedback();
    IVF_CHECK(feedbackOf(map).size() == 1u);
    map.setFeedbackEnabled(false);
    speed = 5.0f;
    IVF_CHECK(feedbackOf(map).empty());
}

IVF_TEST(feedback_rate_limit_and_pickup)
{
    ControlMap map;
    float &speed = map.param("speed", 0.0f, 1.0f, 0.5f);
    Binding b = ccBinding(7, TargetKind::Param, "speed");
    b.response.pickup = true;
    map.addBinding(b);
    IVF_CHECK(feedbackOf(map, 0.02).size() == 1u);
    speed = 0.6f;
    IVF_CHECK(feedbackOf(map, 0.02).empty()); // too soon after the last one (1/30 s)
    IVF_CHECK(feedbackOf(map, 0.02).size() == 1u);

    // A control waiting to pick up the value gets no feedback
    send(map, MidiMessage::controlChange(0, 7, 0));
    map.update(0.5);
    IVF_CHECK(!map.bindingActive(0));
    speed = 0.9f;
    IVF_CHECK(feedbackOf(map, 0.5).empty());
}

IVF_TEST(feedback_buttons_and_lights)
{
    ControlMap map;
    auto thing = std::make_shared<Thing>();
    map.addTarget("thing", "Thing", std::static_pointer_cast<ivf::PropertyInspectable>(thing));

    Binding freeze = noteBinding(37, TargetKind::Action, "freeze");
    freeze.response.button = ButtonMode::Toggle;
    map.addBinding(freeze);
    Binding enabled = noteBinding(39, TargetKind::Property, "Enabled");
    enabled.target = "thing";
    enabled.response.button = ButtonMode::Toggle;
    enabled.feedback.off = 5;
    enabled.feedback.on = 60;
    map.addBinding(enabled);
    map.addBinding(noteBinding(36, TargetKind::Trigger, "burst"));   // no state to show
    map.addBinding(noteBinding(40, TargetKind::Action, "momentary")); // neither
    Binding quiet = ccBinding(8, TargetKind::Property, "Intensity");
    quiet.target = "thing";
    quiet.feedback.enabled = false;
    map.addBinding(quiet);
    Binding offset = ccBinding(9, TargetKind::Param, "level");
    offset.mode = CombineMode::Offset; // combined with automation: its value is not the control's
    map.addBinding(offset);

    auto sent = feedbackOf(map);
    IVF_CHECK(sent.size() == 2u);
    IVF_CHECK(sent[0].type == MidiMessage::NoteOff && sent[0].number == 37);
    IVF_CHECK(sent[1].type == MidiMessage::NoteOn && sent[1].number == 39 && sent[1].value == 5);

    send(map, MidiMessage::noteOn(0, 37, 100));
    send(map, MidiMessage::noteOff(0, 37));
    sent = feedbackOf(map);
    IVF_CHECK(sent.size() == 1u && sent[0].type == MidiMessage::NoteOn && sent[0].number == 37 && sent[0].value == 127);

    thing->enabled = true; // switched elsewhere
    sent = feedbackOf(map);
    IVF_CHECK(sent.size() == 1u && sent[0].number == 39 && sent[0].value == 60);
}

IVF_TEST(feedback_14_bit_and_devices)
{
    auto devices = MidiDevices::create();
    devices->setEnabled(false);
    std::vector<MidiMessage> received;
    devices->setVirtualOutput("mixer", [&](const MidiMessage &m) { received.push_back(m); });

    ControlMap map;
    map.param("fine", 0.0f, 1.0f, 1.0f);
    map.param("bend", -1.0f, 1.0f, 0.0f);
    Binding fine = ccBinding(2, TargetKind::Param, "fine");
    fine.source.type = SourceType::ControlChange14;
    fine.source.device = "mixer";
    fine.source.channel = 3;
    map.addBinding(fine);
    Binding bend;
    bend.source.type = SourceType::PitchBend;
    bend.source.device = "other";
    bend.kind = TargetKind::Param;
    bend.name = "bend";
    map.addBinding(bend);

    map.update(0.05, *devices);
    IVF_CHECK(received.size() == 2u); // the pitch bend goes to "other", which has no output
    IVF_CHECK(received[0].data1 == 2 && received[0].data2 == 127 && received[0].channel == 3);
    IVF_CHECK(received[1].data1 == 34 && received[1].data2 == 127);
    IVF_CHECK(map.takeFeedback().empty()); // sent and cleared

    // A new output gets every value
    received.clear();
    std::vector<MidiMessage> other;
    devices->setVirtualOutput("other", [&](const MidiMessage &m) { other.push_back(m); });
    map.update(0.05, *devices);
    IVF_CHECK(received.size() == 2u);
    IVF_CHECK(other.size() == 1u && other[0].type == MidiMessage::PitchBend && other[0].value14() == 8192);
    devices->removeVirtualOutput("other");

    // Feedback configuration from the file reaches the devices
    map.setFileFeedback({{"mixer", ""}});
    map.update(0.05, *devices);
    IVF_CHECK(devices->feedbackWanted("mixer"));
    IVF_CHECK(!devices->feedbackWanted("other"));
    map.setFileFeedback({{"*", ""}});
    map.update(0.05, *devices);
    IVF_CHECK(devices->feedbackWanted("other"));
}

IVF_TEST(virtual_controller_shows_feedback)
{
    auto devices = MidiDevices::create();
    devices->setEnabled(false);
    auto controller = VirtualController::create(devices);
    controller->receive(MidiMessage::controlChange(0, 16, 40));
    controller->receive(MidiMessage::controlChange(0, 1, 99));
    controller->receive(MidiMessage::controlChange(5, 17, 99)); // another channel
    controller->receive(MidiMessage::noteOn(0, 37, 127));
    IVF_CHECK(controller->knob(0) == 40);
    IVF_CHECK(controller->fader(1) == 99);
    IVF_CHECK(controller->knob(1) == 0);
    IVF_CHECK(controller->padLight(1));
    controller->receive(MidiMessage::noteOff(0, 37));
    IVF_CHECK(!controller->padLight(1));
    IVF_CHECK(devices->poll().empty()); // feedback is not sent on as input
}

// --- Snapshots ---------------------------------------------------------------------------------

IVF_TEST(snapshots_store_recall_blend)
{
    ControlMap map;
    auto thing = std::make_shared<Thing>();
    map.addTarget("thing", "Thing", std::static_pointer_cast<ivf::PropertyInspectable>(thing));
    float &speed = map.param("speed", 0.0f, 10.0f, 1.0f);
    Binding intensity = ccBinding(1, TargetKind::Property, "Intensity");
    intensity.target = "thing";
    map.addBinding(intensity);
    map.addBinding(ccBinding(2, TargetKind::Param, "speed"));
    map.addBinding(ccBinding(3, TargetKind::Trigger, "burst")); // not a value

    IVF_CHECK(map.storeSnapshot("a") == 2u);
    thing->intensity = 1.5f;
    speed = 5.0f;
    IVF_CHECK(map.storeSnapshot("b") == 2u);
    IVF_CHECK(map.storeSnapshot("p", "param") == 1u);
    IVF_CHECK(map.snapshots().size() == 3u && map.snapshots()[0].name == "a");
    IVF_CHECK(map.currentSnapshot() == "p");
    const auto actions = map.names(TargetKind::Action);
    IVF_CHECK(std::find(actions.begin(), actions.end(), "snapshot:b") != actions.end());

    // At once
    IVF_CHECK(map.recallSnapshot("a", 0.0));
    IVF_CHECK_NEAR(thing->intensity, 0.25f, 1e-6);
    IVF_CHECK_NEAR(speed, 1.0f, 1e-6);
    IVF_CHECK(!map.recallSnapshot("missing"));

    // Blended (smoothstep: half way at half the time)
    IVF_CHECK(map.recallSnapshot("b", 1.0));
    IVF_CHECK(map.blending());
    map.update(0.5);
    IVF_CHECK_NEAR(thing->intensity, 0.875f, 1e-4);
    IVF_CHECK_NEAR(speed, 3.0f, 1e-4);
    map.update(0.6);
    IVF_CHECK(!map.blending());
    IVF_CHECK_NEAR(thing->intensity, 1.5f, 1e-5);

    // A control that moves takes its target out of the blend
    map.setSnapshotBlendTime(1.0);
    IVF_CHECK(map.recallSnapshot("a"));
    send(map, MidiMessage::controlChange(0, 1, 127));
    map.update(0.5);
    IVF_CHECK_NEAR(thing->intensity, 2.0f, 1e-5);
    IVF_CHECK_NEAR(speed, 3.0f, 1e-4);
    map.update(0.6);
    IVF_CHECK_NEAR(thing->intensity, 2.0f, 1e-5);
    IVF_CHECK_NEAR(speed, 1.0f, 1e-5);

    // Recall stops the bindings of its targets until their controls move again
    IVF_CHECK(map.bindingActive(0));
    map.recallSnapshot("b", 0.0);
    IVF_CHECK(!map.bindingActive(0));
    map.update(0.1);
    IVF_CHECK_NEAR(thing->intensity, 1.5f, 1e-5);

    map.removeSnapshot("b");
    IVF_CHECK(map.snapshot("b") == nullptr);
    IVF_CHECK(map.currentSnapshot().empty());
}

IVF_TEST(snapshots_morph_and_actions)
{
    ControlMap map;
    float &speed = map.param("speed", 0.0f, 10.0f, 1.0f);
    float &hue = map.param("hue", 0.0f, 1.0f, 0.0f);
    map.setSnapshot(Snapshot{"calm", {SnapshotValue{TargetKind::Param, {}, "speed", -1, 2.0f},
                                      SnapshotValue{TargetKind::Param, {}, "hue", -1, 0.2f}}});
    map.setSnapshot(Snapshot{"wild", {SnapshotValue{TargetKind::Param, {}, "speed", -1, 8.0f}}});

    IVF_CHECK(map.morphSnapshots("calm", "wild", 0.5f));
    IVF_CHECK_NEAR(speed, 5.0f, 1e-5);
    IVF_CHECK_NEAR(hue, 0.2f, 1e-5); // only in calm: kept
    IVF_CHECK(!map.morphSnapshots("calm", "missing", 0.5f));

    // A control bound to the morph
    map.addBinding(ccBinding(7, TargetKind::Param, morphParamName("calm", "wild")));
    send(map, MidiMessage::controlChange(0, 7, 127));
    map.update(0.016);
    IVF_CHECK_NEAR(speed, 8.0f, 1e-5);
    send(map, MidiMessage::controlChange(0, 7, 0));
    map.update(0.016);
    IVF_CHECK_NEAR(speed, 2.0f, 1e-5);
    speed = 4.0f; // nothing moves: the morph is not applied again
    map.update(0.016);
    IVF_CHECK(speed == 4.0f);

    // A pad recalls a snapshot and lights up while it is the current one
    map.addBinding(noteBinding(36, TargetKind::Action, "snapshot:wild"));
    map.addBinding(noteBinding(37, TargetKind::Action, "snapshot:calm"));
    static_cast<void>(feedbackOf(map));
    send(map, MidiMessage::noteOn(0, 36, 100));
    map.update(0.016);
    IVF_CHECK_NEAR(speed, 8.0f, 1e-5);
    IVF_CHECK(map.currentSnapshot() == "wild");
    auto sent = feedbackOf(map);
    IVF_CHECK(sent.size() == 1u && sent[0].type == MidiMessage::NoteOn && sent[0].number == 36);

    std::string a, b;
    IVF_CHECK(parseMorphParam("morph:x/y", a, b) && a == "x" && b == "y");
    IVF_CHECK(!parseMorphParam("speed", a, b));
    IVF_CHECK(!parseMorphParam("morph:x", a, b));
}

IVF_TEST(bindings_file_feedback_and_snapshots)
{
    const char *json = R"({
        // comments are fine
        "devices": { "mixer": "X-Touch" },
        "feedback": true,
        "snapshotBlend": 1.5,
        "snapshots": {
            "wild": [ { "param": "speed", "value": 8 } ],
            "calm": [ { "param": "speed", "value": 2 },
                      { "target": "node:column", "property": "Scale", "component": 1, "value": 1.2 } ]
        },
        "bindings": [
            { "cc": 7, "morph": ["calm", "wild"] },
            { "note": 36, "action": "snapshot:calm", "feedback": [3, 90] },
            { "cc": 8, "param": "speed", "feedback": false }
        ]
    })";
    auto file = parseBindings(json, "test");
    IVF_CHECK(file.has_value());
    if (!file)
        return;
    IVF_CHECK(file->feedback.size() == 1u && file->feedback.count("*"));
    IVF_CHECK_NEAR(file->snapshotBlend, 1.5f, 1e-6);
    IVF_CHECK(file->snapshots.size() == 2u && file->snapshots[0].name == "calm");
    IVF_CHECK(file->snapshots[0].values.size() == 2u);
    IVF_CHECK(file->snapshots[0].values[1].kind == TargetKind::Property);
    IVF_CHECK(file->snapshots[0].values[1].component == 1);
    IVF_CHECK(file->bindings[0].kind == TargetKind::Param && file->bindings[0].name == "morph:calm/wild");
    IVF_CHECK(file->bindings[1].feedback.off == 3 && file->bindings[1].feedback.on == 90);
    IVF_CHECK(!file->bindings[2].feedback.enabled);

    // Round trip
    const std::string text = formatBindings(*file);
    IVF_CHECK(text.find("\"morph\":[\"calm\",\"wild\"]") != std::string::npos);
    IVF_CHECK(text.find("\"feedback\": true") != std::string::npos);
    auto again = parseBindings(text, "again");
    IVF_CHECK(again.has_value());
    if (!again)
        return;
    IVF_CHECK(formatBindings(*again) == text);
    BindingsFile perDevice = *again;
    perDevice.feedback = {{"mixer", "X-Touch Out"}};
    auto third = parseBindings(formatBindings(perDevice), "third");
    IVF_CHECK(third && third->feedback.at("mixer") == "X-Touch Out");

    // Errors
    IVF_CHECK(!parseBindings(R"({"snapshots": {"a/b": []}})").has_value());
    IVF_CHECK(!parseBindings(R"({"snapshots": {"a": [{"param": "x"}]}})").has_value());
    IVF_CHECK(!parseBindings(R"({"feedback": 3})").has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"cc": 1, "morph": ["a"]}]})").has_value());
    IVF_CHECK(!parseBindings(R"({"bindings": [{"cc": 1, "param": "x", "feedback": "yes"}]})").has_value());

    // Saved with the map
    const auto path = tempFile("snapshots.json");
    {
        ControlMap map;
        IVF_CHECK(map.loadFile(path).has_value() == false); // not there yet
        std::ofstream out(path, std::ios::trunc);
        out << json;
    }
    ControlMap map;
    IVF_CHECK(map.loadFile(path).has_value());
    IVF_CHECK(map.snapshots().size() == 2u);
    IVF_CHECK_NEAR(map.snapshotBlendTime(), 1.5, 1e-6);
    IVF_CHECK(map.fileFeedback().count("*"));
    map.param("speed", 0.0f, 10.0f, 4.0f);
    map.storeSnapshot("mid");
    IVF_CHECK(map.saveFile().has_value());
    ControlMap reloaded;
    IVF_CHECK(reloaded.loadFile(path).has_value());
    IVF_CHECK(reloaded.snapshots().size() == 3u);
    IVF_CHECK(reloaded.snapshot("mid") && reloaded.snapshot("mid")->values.size() == 1u);
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

IVF_TEST_MAIN()
