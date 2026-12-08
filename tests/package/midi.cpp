// Package consumer test for ivfmidi: a named parameter driven by an injected controller message,
// and bindings parsed from JSON (nlohmann-json is a private dependency).

#include <ivfmidi/ivfmidi.h>

int main()
{
    auto map = ivfmidi::ControlMap::create();
    float &speed = map->param("speed", 0.0f, 10.0f, 1.0f);

    auto file = ivfmidi::parseBindings(R"json({"bindings": [{"cc": 7, "param": "speed", "smoothing": 0}]})json");
    if (!file)
        return 1;
    map->setBindings(file->bindings);

    auto devices = ivfmidi::MidiDevices::create();
    devices->setEnabled(false); // no ports in a test
    devices->inject("test", ivf::MidiMessage::controlChange(0, 7, 127));
    map->update(0.016, *devices);

    return speed == 10.0f ? 0 : 1;
}
