#include <ivfmidi/bindings_file.h>

#include <ivf/logger.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace ivfmidi {

namespace {

using nlohmann::json;

constexpr const char *kContext = "MidiBindings";

std::string lowercase(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

template <typename E, size_t N>
bool parseEnum(const std::string &text, const std::pair<const char *, E> (&names)[N], E &value)
{
    const std::string wanted = lowercase(text);
    for (const auto &[name, e] : names)
    {
        if (wanted == name)
        {
            value = e;
            return true;
        }
    }
    return false;
}

constexpr std::pair<const char *, Encoding> kEncodings[] = {{"absolute", Encoding::Absolute},
                                                            {"twos-complement", Encoding::TwosComplement},
                                                            {"binary-offset", Encoding::BinaryOffset},
                                                            {"sign-magnitude", Encoding::SignMagnitude}};

constexpr std::pair<const char *, Curve> kCurves[] = {{"linear", Curve::Linear},
                                                      {"exponential", Curve::Exponential},
                                                      {"logarithmic", Curve::Logarithmic},
                                                      {"power", Curve::Power}};

constexpr std::pair<const char *, CombineMode> kModes[] = {
    {"override", CombineMode::Override}, {"offset", CombineMode::Offset}, {"scale", CombineMode::Scale}};

constexpr std::pair<const char *, ButtonMode> kButtons[] = {{"continuous", ButtonMode::Continuous},
                                                            {"momentary", ButtonMode::Momentary},
                                                            {"toggle", ButtonMode::Toggle}};

bool parseSource(const json &entry, Source &source, std::string &error)
{
    struct Numbered {
        const char *key;
        SourceType type;
        int max;
    };
    struct Flag {
        const char *key;
        SourceType type;
    };
    constexpr Numbered numbered[] = {{"cc", SourceType::ControlChange, 127},
                                     {"cc14", SourceType::ControlChange14, 31},
                                     {"note", SourceType::Note, 127},
                                     {"polypressure", SourceType::PolyPressure, 127}};
    constexpr Flag flags[] = {{"pitchbend", SourceType::PitchBend},
                              {"pressure", SourceType::ChannelPressure},
                              {"program", SourceType::ProgramChange}};

    int found = 0;
    for (const auto &n : numbered)
    {
        if (!entry.contains(n.key))
            continue;
        ++found;
        const auto &v = entry[n.key];
        if (!v.is_number_integer() || v.get<int>() < 0 || v.get<int>() > n.max)
        {
            error = std::string("\"") + n.key + "\" is a number 0-" + std::to_string(n.max);
            return false;
        }
        source.type = n.type;
        source.number = v.get<int>();
    }
    for (const auto &f : flags)
    {
        if (!entry.contains(f.key))
            continue;
        if (!entry[f.key].is_boolean())
        {
            error = std::string("\"") + f.key + "\" is true or false";
            return false;
        }
        if (entry[f.key].get<bool>())
        {
            ++found;
            source.type = f.type;
            source.number = -1;
        }
    }
    if (found != 1)
    {
        error = "give one source: \"cc\", \"cc14\", \"note\", \"polypressure\", \"pitchbend\", \"pressure\" "
                "or \"program\"";
        return false;
    }

    source.device = entry.value("device", std::string());
    if (entry.contains("channel"))
    {
        const int channel = entry["channel"].get<int>();
        if (channel < 1 || channel > 16)
        {
            error = "\"channel\" is 1-16";
            return false;
        }
        source.channel = channel - 1;
    }
    if (entry.contains("encoding"))
    {
        if (!parseEnum(entry["encoding"].get<std::string>(), kEncodings, source.encoding))
        {
            error = "\"encoding\" is absolute, twos-complement, binary-offset or sign-magnitude";
            return false;
        }
        if (source.encoding != Encoding::Absolute && source.type != SourceType::ControlChange)
        {
            error = "only \"cc\" controls can be relative encoders";
            return false;
        }
    }
    return true;
}

bool parseTarget(const json &entry, Binding &binding, std::string &error)
{
    int found = 0;
    if (entry.contains("morph"))
    {
        ++found;
        const auto &morph = entry["morph"];
        if (!morph.is_array() || morph.size() != 2 || !morph[0].is_string() || !morph[1].is_string())
        {
            error = "\"morph\" is [\"snapshot a\", \"snapshot b\"]";
            return false;
        }
        binding.kind = TargetKind::Param;
        binding.name = morphParamName(morph[0].get<std::string>(), morph[1].get<std::string>());
    }
    for (const auto &[key, kind] : {std::pair{"param", TargetKind::Param}, std::pair{"trigger", TargetKind::Trigger},
                                    std::pair{"action", TargetKind::Action},
                                    std::pair{"property", TargetKind::Property}})
    {
        if (!entry.contains(key))
            continue;
        ++found;
        if (!entry[key].is_string())
        {
            error = std::string("\"") + key + "\" must be a name";
            return false;
        }
        binding.kind = kind;
        binding.name = entry[key].get<std::string>();
    }
    if (found != 1)
    {
        error = "a binding needs exactly one of \"param\", \"property\", \"trigger\", \"action\" or \"morph\"";
        return false;
    }
    if (binding.kind == TargetKind::Property)
    {
        if (!entry.contains("target") || !entry["target"].is_string())
        {
            error = "\"property\" needs a \"target\"";
            return false;
        }
        binding.target = entry["target"].get<std::string>();
    }
    else if (entry.contains("target"))
    {
        error = "\"target\" goes with \"property\"";
        return false;
    }
    return true;
}

bool parseResponse(const json &entry, Binding &binding, std::string &error)
{
    Response &r = binding.response;
    if (entry.contains("range"))
    {
        const auto &range = entry["range"];
        if (!range.is_array() || range.size() != 2 || !range[0].is_number() || !range[1].is_number())
        {
            error = "\"range\" is [min, max]";
            return false;
        }
        r.hasRange = true;
        r.min = range[0].get<float>();
        r.max = range[1].get<float>();
    }
    if (entry.contains("curve") && !parseEnum(entry["curve"].get<std::string>(), kCurves, r.curve))
    {
        error = "\"curve\" is linear, exponential, logarithmic or power";
        return false;
    }
    if (entry.contains("mode") && !parseEnum(entry["mode"].get<std::string>(), kModes, binding.mode))
    {
        error = "\"mode\" is override, offset or scale";
        return false;
    }
    if (entry.contains("button") && !parseEnum(entry["button"].get<std::string>(), kButtons, r.button))
    {
        error = "\"button\" is momentary or toggle";
        return false;
    }
    if (entry.value("toggle", false))
        r.button = ButtonMode::Toggle;

    r.exponent = entry.value("exponent", r.exponent);
    r.invert = entry.value("invert", r.invert);
    r.smoothing = std::max(entry.value("smoothing", r.smoothing), 0.0f);
    r.pickup = entry.value("pickup", r.pickup);
    r.velocity = entry.value("velocity", r.velocity);
    r.step = std::max(entry.value("step", r.step), 0.0f);
    r.sensitivity = entry.value("sensitivity", r.sensitivity);

    binding.component = entry.value("component", -1);
    if (binding.component < -1 || binding.component > 3)
    {
        error = "\"component\" is 0-3";
        return false;
    }

    if (entry.contains("feedback"))
    {
        const auto &feedback = entry["feedback"];
        if (feedback.is_boolean())
            binding.feedback.enabled = feedback.get<bool>();
        else if (feedback.is_array() && feedback.size() == 2 && feedback[0].is_number_integer() &&
                 feedback[1].is_number_integer())
        {
            binding.feedback.off = std::clamp(feedback[0].get<int>(), 0, 127);
            binding.feedback.on = std::clamp(feedback[1].get<int>(), 0, 127);
        }
        else
        {
            error = "\"feedback\" is true, false or [off, on] (0-127)";
            return false;
        }
    }
    return true;
}

bool parseSnapshotValue(const json &entry, SnapshotValue &value, std::string &error)
{
    if (!entry.is_object() || !entry.contains("value") || !entry["value"].is_number())
    {
        error = "a snapshot value is an object with a \"value\"";
        return false;
    }
    value.value = entry["value"].get<float>();
    if (entry.contains("param") && entry["param"].is_string())
    {
        value.kind = TargetKind::Param;
        value.name = entry["param"].get<std::string>();
    }
    else if (entry.contains("property") && entry["property"].is_string() && entry.contains("target") &&
             entry["target"].is_string())
    {
        value.kind = TargetKind::Property;
        value.target = entry["target"].get<std::string>();
        value.name = entry["property"].get<std::string>();
    }
    else
    {
        error = "a snapshot value has a \"param\", or a \"target\" and a \"property\"";
        return false;
    }
    value.component = entry.value("component", -1);
    if (value.component < -1 || value.component > 3)
    {
        error = "\"component\" is 0-3";
        return false;
    }
    return true;
}

json toJson(const SnapshotValue &v)
{
    json entry = json::object();
    if (v.kind == TargetKind::Param)
        entry["param"] = v.name;
    else
    {
        entry["target"] = v.target;
        entry["property"] = v.name;
    }
    if (v.component >= 0)
        entry["component"] = v.component;
    entry["value"] = v.value;
    return entry;
}

json toJson(const Binding &b)
{
    json entry = json::object();
    const Source &s = b.source;
    if (!s.device.empty())
        entry["device"] = s.device;
    if (s.channel >= 0)
        entry["channel"] = s.channel + 1;
    switch (s.type)
    {
    case SourceType::ControlChange:
        entry["cc"] = s.number;
        break;
    case SourceType::ControlChange14:
        entry["cc14"] = s.number;
        break;
    case SourceType::Note:
        entry["note"] = s.number;
        break;
    case SourceType::PolyPressure:
        entry["polypressure"] = s.number;
        break;
    case SourceType::PitchBend:
        entry["pitchbend"] = true;
        break;
    case SourceType::ChannelPressure:
        entry["pressure"] = true;
        break;
    case SourceType::ProgramChange:
        entry["program"] = true;
        break;
    }
    if (s.encoding != Encoding::Absolute)
        entry["encoding"] = toString(s.encoding);

    switch (b.kind)
    {
    case TargetKind::Property:
        entry["target"] = b.target;
        entry["property"] = b.name;
        break;
    case TargetKind::Param: {
        std::string a, bName;
        if (parseMorphParam(b.name, a, bName))
            entry["morph"] = {a, bName};
        else
            entry["param"] = b.name;
        break;
    }
    case TargetKind::Trigger:
        entry["trigger"] = b.name;
        break;
    case TargetKind::Action:
        entry["action"] = b.name;
        break;
    }
    if (b.component >= 0)
        entry["component"] = b.component;

    const Response &r = b.response;
    const Response defaults;
    if (r.hasRange)
        entry["range"] = {r.min, r.max};
    if (r.curve != defaults.curve)
        entry["curve"] = toString(r.curve);
    if (r.exponent != defaults.exponent)
        entry["exponent"] = r.exponent;
    if (r.invert)
        entry["invert"] = true;
    if (r.smoothing != defaults.smoothing)
        entry["smoothing"] = r.smoothing;
    if (r.pickup)
        entry["pickup"] = true;
    if (r.button == ButtonMode::Toggle)
        entry["toggle"] = true;
    else if (r.button == ButtonMode::Momentary)
        entry["button"] = "momentary";
    if (r.velocity)
        entry["velocity"] = true;
    if (r.step > 0.0f)
        entry["step"] = r.step;
    if (s.encoding != Encoding::Absolute && r.sensitivity != defaults.sensitivity)
        entry["sensitivity"] = r.sensitivity;
    if (b.mode == CombineMode::Offset)
        entry["mode"] = "offset";
    else if (b.mode == CombineMode::Scale)
        entry["mode"] = "scale";
    const Feedback feedbackDefaults;
    if (!b.feedback.enabled)
        entry["feedback"] = false;
    else if (b.feedback.on != feedbackDefaults.on || b.feedback.off != feedbackDefaults.off)
        entry["feedback"] = {b.feedback.off, b.feedback.on};
    return entry;
}

} // namespace

ivf::Result<BindingsFile> parseBindings(std::string_view text, const std::string &origin)
{
    auto fail = [&](const std::string &message) {
        return ivf::makeError(ivf::ErrorCode::InvalidData, origin + ": " + message, kContext);
    };

    json root;
    try
    {
        root = json::parse(text.begin(), text.end(), nullptr, true, true); // allow comments
    }
    catch (const json::parse_error &e)
    {
        return fail(e.what());
    }
    if (!root.is_object())
        return fail("expected an object with \"devices\" and \"bindings\"");

    BindingsFile file;
    if (root.contains("devices"))
    {
        if (!root["devices"].is_object())
            return fail("\"devices\" maps an alias to part of a port name");
        for (const auto &[alias, match] : root["devices"].items())
        {
            if (!match.is_string())
                return fail("device \"" + alias + "\" must be part of a port name");
            file.devices[alias] = match.get<std::string>();
        }
    }

    if (root.contains("feedback"))
    {
        const auto &feedback = root["feedback"];
        if (feedback.is_boolean())
        {
            if (feedback.get<bool>())
                file.feedback["*"] = "";
        }
        else if (feedback.is_object())
        {
            for (const auto &[alias, match] : feedback.items())
            {
                if (!match.is_string())
                    return fail("feedback device \"" + alias + "\" must be part of an output port name (or \"\")");
                file.feedback[alias] = match.get<std::string>();
            }
        }
        else
            return fail("\"feedback\" is true, false or maps a device alias to part of an output port name");
    }

    if (root.contains("snapshotBlend"))
    {
        if (!root["snapshotBlend"].is_number())
            return fail("\"snapshotBlend\" is a time in seconds");
        file.snapshotBlend = std::max(root["snapshotBlend"].get<float>(), 0.0f);
    }

    if (root.contains("snapshots"))
    {
        if (!root["snapshots"].is_object())
            return fail("\"snapshots\" maps a name to a list of values");
        for (const auto &[name, values] : root["snapshots"].items())
        {
            if (!values.is_array())
                return fail("snapshot \"" + name + "\" must be a list of values");
            if (name.empty() || name.find('/') != std::string::npos)
                return fail("snapshot names are not empty and have no \"/\": \"" + name + "\"");
            Snapshot snapshot;
            snapshot.name = name;
            for (const auto &entry : values)
            {
                SnapshotValue value;
                std::string error;
                if (!parseSnapshotValue(entry, value, error))
                    return fail("snapshot \"" + name + "\": " + error);
                snapshot.values.push_back(std::move(value));
            }
            file.snapshots.push_back(std::move(snapshot));
        }
    }

    if (root.contains("bindings"))
    {
        if (!root["bindings"].is_array())
            return fail("\"bindings\" must be a list");
        size_t index = 0;
        for (const auto &entry : root["bindings"])
        {
            ++index;
            const std::string label = "binding " + std::to_string(index) + ": ";
            if (!entry.is_object())
                return fail(label + "a binding must be an object");

            Binding binding;
            std::string error;
            try
            {
                if (!parseTarget(entry, binding, error) || !parseSource(entry, binding.source, error) ||
                    !parseResponse(entry, binding, error))
                    return fail(label + error);
            }
            catch (const json::exception &e)
            {
                return fail(label + e.what());
            }
            // Kept: the device may have been unselected in the panel and come back later
            if (!binding.source.device.empty() && !file.devices.empty() &&
                !file.devices.count(binding.source.device))
                ivf::logWarning(origin + ": " + label + "device \"" + binding.source.device +
                                    "\" is not in \"devices\"; the binding waits for it",
                                kContext);
            file.bindings.push_back(std::move(binding));
        }
    }
    return file;
}

ivf::Result<BindingsFile> readBindingsFile(const std::filesystem::path &path)
{
    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
        return ivf::makeError(ivf::ErrorCode::FileNotFound, path.string() + ": file not found", kContext);
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return ivf::makeError(ivf::ErrorCode::ReadFailed, path.string() + ": cannot open", kContext);
    std::ostringstream text;
    text << in.rdbuf();
    return parseBindings(text.str(), path.string());
}

std::string formatBindings(const BindingsFile &file)
{
    json root = json::object();
    if (!file.devices.empty())
    {
        json devices = json::object();
        for (const auto &[alias, match] : file.devices)
            devices[alias] = match;
        root["devices"] = devices;
    }
    // One binding per line keeps the file readable and diffable
    std::string out = "{\n";
    if (root.contains("devices"))
        out += "  \"devices\": " + root["devices"].dump() + ",\n";
    if (file.feedback.size() == 1 && file.feedback.count("*") && file.feedback.at("*").empty())
        out += "  \"feedback\": true,\n";
    else if (!file.feedback.empty())
    {
        json feedback = json::object();
        for (const auto &[alias, match] : file.feedback)
            feedback[alias] = match;
        out += "  \"feedback\": " + feedback.dump() + ",\n";
    }
    if (file.snapshotBlend > 0.0f)
        out += "  \"snapshotBlend\": " + json(file.snapshotBlend).dump() + ",\n";
    if (!file.snapshots.empty())
    {
        // One snapshot per line, its values on it
        out += "  \"snapshots\": {";
        for (size_t i = 0; i < file.snapshots.size(); ++i)
        {
            json values = json::array();
            for (const SnapshotValue &v : file.snapshots[i].values)
                values.push_back(toJson(v));
            out += std::string(i ? ",\n" : "\n") + "    " + json(file.snapshots[i].name).dump() + ": " + values.dump();
        }
        out += "\n  },\n";
    }
    out += "  \"bindings\": [";
    for (size_t i = 0; i < file.bindings.size(); ++i)
        out += std::string(i ? ",\n" : "\n") + "    " + toJson(file.bindings[i]).dump();
    out += file.bindings.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return out;
}

ivf::Result<void> writeBindingsFile(const std::filesystem::path &path, const BindingsFile &file)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return ivf::makeError(ivf::ErrorCode::WriteFailed, path.string() + ": cannot write", kContext);
    out << formatBindings(file);
    out.close();
    if (!out)
        return ivf::makeError(ivf::ErrorCode::WriteFailed, path.string() + ": write failed", kContext);
    return {};
}

} // namespace ivfmidi
