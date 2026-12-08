#include <ivfmidi/control.h>

#include <algorithm>
#include <cmath>

namespace ivfmidi {

using ivf::MidiMessage;

bool Source::matches(const std::string &fromDevice, const MidiMessage &message) const
{
    if (!device.empty() && device != fromDevice)
        return false;
    if (channel >= 0 && channel != message.channel)
        return false;

    switch (type)
    {
    case SourceType::ControlChange:
        return message.type == MidiMessage::ControlChange && (number < 0 || message.data1 == number);
    case SourceType::ControlChange14:
        return message.type == MidiMessage::ControlChange && number >= 0 &&
               (message.data1 == number || message.data1 == number + 32);
    case SourceType::Note:
        return (message.type == MidiMessage::NoteOn || message.type == MidiMessage::NoteOff) &&
               (number < 0 || message.data1 == number);
    case SourceType::PitchBend:
        return message.type == MidiMessage::PitchBend;
    case SourceType::ChannelPressure:
        return message.type == MidiMessage::ChannelPressure;
    case SourceType::PolyPressure:
        return message.type == MidiMessage::PolyPressure && (number < 0 || message.data1 == number);
    case SourceType::ProgramChange:
        return message.type == MidiMessage::ProgramChange;
    }
    return false;
}

bool Source::sameControl(const Source &other) const
{
    auto family = [](SourceType t) {
        // A 14-bit control and its 7-bit controller are the same knob
        return t == SourceType::ControlChange14 ? SourceType::ControlChange : t;
    };
    return family(type) == family(other.type) && device == other.device && channel == other.channel &&
           number == other.number;
}

std::string Source::describe() const
{
    std::string text;
    switch (type)
    {
    case SourceType::ControlChange:
        text = "CC " + (number >= 0 ? std::to_string(number) : std::string("any"));
        break;
    case SourceType::ControlChange14:
        text = "CC " + std::to_string(number) + "/" + std::to_string(number + 32) + " (14-bit)";
        break;
    case SourceType::Note:
        text = "note " + (number >= 0 ? std::to_string(number) : std::string("any"));
        break;
    case SourceType::PitchBend:
        text = "pitch bend";
        break;
    case SourceType::ChannelPressure:
        text = "pressure";
        break;
    case SourceType::PolyPressure:
        text = "note pressure " + std::to_string(number);
        break;
    case SourceType::ProgramChange:
        text = "program";
        break;
    }
    if (encoding != Encoding::Absolute)
        text += std::string(" (") + toString(encoding) + ")";
    if (channel >= 0)
        text += ", ch " + std::to_string(channel + 1);
    if (!device.empty())
        text += ", " + device;
    return text;
}

float Response::shape(float position) const
{
    float t = std::clamp(position, 0.0f, 1.0f);
    if (invert)
        t = 1.0f - t;
    const float k = std::max(exponent, 1e-3f);
    switch (curve)
    {
    case Curve::Linear:
        return t;
    case Curve::Exponential:
        return (std::exp(k * t) - 1.0f) / (std::exp(k) - 1.0f);
    case Curve::Logarithmic:
        return std::log1p(t * (std::exp(k) - 1.0f)) / k;
    case Curve::Power:
        return std::pow(t, k);
    }
    return t;
}

float Response::unshape(float shaped) const
{
    const float s = std::clamp(shaped, 0.0f, 1.0f);
    const float k = std::max(exponent, 1e-3f);
    float t = s;
    switch (curve)
    {
    case Curve::Linear:
        break;
    case Curve::Exponential:
        t = std::log1p(s * (std::exp(k) - 1.0f)) / k;
        break;
    case Curve::Logarithmic:
        t = (std::exp(k * s) - 1.0f) / (std::exp(k) - 1.0f);
        break;
    case Curve::Power:
        t = std::pow(s, 1.0f / k);
        break;
    }
    return invert ? 1.0f - t : t;
}

float Response::quantise(float value, float from) const
{
    if (step <= 0.0f)
        return value;
    return from + std::round((value - from) / step) * step;
}

bool Binding::sameTarget(const Binding &other) const
{
    return kind == other.kind && target == other.target && name == other.name && component == other.component;
}

bool Binding::isButton() const
{
    return source.type == SourceType::Note || response.button != ButtonMode::Continuous ||
           kind == TargetKind::Trigger || kind == TargetKind::Action;
}

std::string Binding::describeTarget() const
{
    std::string text;
    switch (kind)
    {
    case TargetKind::Property:
        text = target + " / " + name;
        break;
    case TargetKind::Param:
        text = "param " + name;
        break;
    case TargetKind::Trigger:
        text = "trigger " + name;
        break;
    case TargetKind::Action:
        text = "action " + name;
        break;
    }
    if (component >= 0)
        text += " [" + std::to_string(component) + "]";
    return text;
}

int relativeStep(Encoding encoding, int value)
{
    value &= 0x7F;
    switch (encoding)
    {
    case Encoding::Absolute:
        return 0;
    case Encoding::TwosComplement:
        return value < 64 ? value : value - 128;
    case Encoding::BinaryOffset:
        return value - 64;
    case Encoding::SignMagnitude:
        return (value & 0x40) ? -(value & 0x3F) : (value & 0x3F);
    }
    return 0;
}

const char *toString(Encoding encoding)
{
    switch (encoding)
    {
    case Encoding::Absolute:
        return "absolute";
    case Encoding::TwosComplement:
        return "twos-complement";
    case Encoding::BinaryOffset:
        return "binary-offset";
    case Encoding::SignMagnitude:
        return "sign-magnitude";
    }
    return "absolute";
}

const char *toString(Curve curve)
{
    switch (curve)
    {
    case Curve::Linear:
        return "linear";
    case Curve::Exponential:
        return "exponential";
    case Curve::Logarithmic:
        return "logarithmic";
    case Curve::Power:
        return "power";
    }
    return "linear";
}

const char *toString(SourceType type)
{
    switch (type)
    {
    case SourceType::ControlChange:
        return "cc";
    case SourceType::ControlChange14:
        return "cc14";
    case SourceType::Note:
        return "note";
    case SourceType::PitchBend:
        return "pitchbend";
    case SourceType::ChannelPressure:
        return "pressure";
    case SourceType::PolyPressure:
        return "polypressure";
    case SourceType::ProgramChange:
        return "program";
    }
    return "cc";
}

} // namespace ivfmidi
