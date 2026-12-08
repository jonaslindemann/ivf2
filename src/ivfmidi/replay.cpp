#include <ivfmidi/replay.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace ivfmidi {

namespace {

using nlohmann::json;
using ivf::MidiMessage;

constexpr const char *kContext = "MidiReplay";

bool parseEvent(const json &entry, MidiReplay::Event &event, std::string &error)
{
    if (!entry.is_object())
    {
        error = "a message must be an object";
        return false;
    }
    if (entry.contains("time") == entry.contains("frame"))
    {
        error = "give either \"time\" or \"frame\"";
        return false;
    }
    if (entry.contains("time"))
        event.time = std::max(entry["time"].get<double>(), 0.0);
    else
        event.frame = std::max(entry["frame"].get<int>(), 0);

    event.device = entry.value("device", std::string("replay"));
    const int channel = entry.value("channel", 1);
    if (channel < 1 || channel > 16)
    {
        error = "\"channel\" is 1-16";
        return false;
    }
    const int ch = channel - 1;
    auto data = [](int v) { return std::clamp(v, 0, 127); };

    if (entry.contains("bytes"))
    {
        std::vector<unsigned char> bytes;
        for (const auto &b : entry["bytes"])
            bytes.push_back(static_cast<unsigned char>(std::clamp(b.get<int>(), 0, 255)));
        event.message = MidiMessage::fromBytes(bytes);
    }
    else if (entry.contains("cc"))
        event.message = MidiMessage::controlChange(ch, data(entry["cc"].get<int>()), data(entry.value("value", 0)));
    else if (entry.contains("note"))
    {
        const int velocity = data(entry.value("velocity", 127));
        const int note = data(entry["note"].get<int>());
        event.message = velocity > 0 ? MidiMessage::noteOn(ch, note, velocity) : MidiMessage::noteOff(ch, note);
    }
    else if (entry.contains("pitchbend"))
        event.message = MidiMessage::pitchBend(ch, std::clamp(entry["pitchbend"].get<int>(), 0, 16383));
    else if (entry.contains("pressure"))
        event.message = MidiMessage::channelPressure(ch, data(entry["pressure"].get<int>()));
    else if (entry.contains("program"))
        event.message = MidiMessage::programChange(ch, data(entry["program"].get<int>()));
    else
    {
        error = "give \"cc\", \"note\", \"pitchbend\", \"pressure\", \"program\" or \"bytes\"";
        return false;
    }
    if (event.message.type == MidiMessage::Other)
    {
        error = "not a channel message";
        return false;
    }
    return true;
}

} // namespace

MidiReplay::MidiReplay(std::vector<Event> events) : m_events(std::move(events))
{}

ivf::Result<MidiReplay> MidiReplay::parse(std::string_view text, const std::string &origin)
{
    auto fail = [&](const std::string &message) {
        return ivf::makeError(ivf::ErrorCode::InvalidData, origin + ": " + message, kContext);
    };
    json root;
    try
    {
        root = json::parse(text.begin(), text.end(), nullptr, true, true);
    }
    catch (const json::parse_error &e)
    {
        return fail(e.what());
    }
    if (!root.is_object() || !root.contains("messages") || !root["messages"].is_array())
        return fail("expected an object with a \"messages\" list");

    std::vector<Event> events;
    size_t index = 0;
    for (const auto &entry : root["messages"])
    {
        ++index;
        Event event;
        std::string error;
        try
        {
            if (!parseEvent(entry, event, error))
                return fail("message " + std::to_string(index) + ": " + error);
        }
        catch (const json::exception &e)
        {
            return fail("message " + std::to_string(index) + ": " + e.what());
        }
        events.push_back(std::move(event));
    }
    return MidiReplay(std::move(events));
}

ivf::Result<MidiReplay> MidiReplay::load(const std::filesystem::path &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return ivf::makeError(ivf::ErrorCode::FileNotFound, path.string() + ": cannot open", kContext);
    std::ostringstream text;
    text << in.rdbuf();
    return parse(text.str(), path.string());
}

bool MidiReplay::due(const Event &event) const
{
    return event.time >= 0.0 ? event.time <= m_time + 1e-9 : event.frame <= m_frame;
}

void MidiReplay::update(double dt, MidiDevices &devices)
{
    while (m_next < m_events.size() && due(m_events[m_next]))
    {
        devices.inject(m_events[m_next].device, m_events[m_next].message);
        ++m_next;
    }
    if (m_loop && finished() && !m_events.empty())
    {
        restart();
        return;
    }
    m_time += dt;
    ++m_frame;
}

void MidiReplay::restart()
{
    m_next = 0;
    m_time = 0.0;
    m_frame = 0;
}

void MidiReplay::setLoop(bool loop)
{
    m_loop = loop;
}

bool MidiReplay::finished() const
{
    return m_next >= m_events.size();
}

// --- MidiRecorder ----------------------------------------------------------------------------

void MidiRecorder::start()
{
    m_events.clear();
    m_time = 0.0;
    m_recording = true;
}

void MidiRecorder::stop()
{
    m_recording = false;
}

void MidiRecorder::update(double dt)
{
    if (m_recording)
        m_time += dt;
}

void MidiRecorder::record(const DeviceMessage &message)
{
    if (!m_recording || message.message.type == MidiMessage::Other)
        return;
    MidiReplay::Event event;
    event.time = m_time;
    event.device = message.device;
    event.message = message.message;
    m_events.push_back(std::move(event));
}

std::string MidiRecorder::toJson() const
{
    std::string out = "{\n  \"messages\": [";
    for (size_t i = 0; i < m_events.size(); ++i)
    {
        const auto &e = m_events[i];
        json entry = json::object();
        entry["time"] = std::round(e.time * 1000.0) / 1000.0;
        entry["device"] = e.device;
        json bytes = json::array();
        for (unsigned char b : e.message.bytes())
            bytes.push_back(static_cast<int>(b));
        entry["bytes"] = bytes;
        out += std::string(i ? ",\n" : "\n") + "    " + entry.dump();
    }
    out += m_events.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return out;
}

ivf::Result<void> MidiRecorder::save(const std::filesystem::path &path) const
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return ivf::makeError(ivf::ErrorCode::WriteFailed, path.string() + ": cannot write", kContext);
    out << toJson();
    return {};
}

} // namespace ivfmidi
