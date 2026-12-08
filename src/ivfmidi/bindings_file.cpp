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
        error = "a binding needs exactly one of \"param\", \"property\", \"trigger\" or \"action\"";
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
    return true;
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
    case TargetKind::Param:
        entry["param"] = b.name;
        break;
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
