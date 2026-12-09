#pragma once

/**
 * @file control.h
 * @brief What a MIDI control is (Source), how it responds (Response) and what it drives (Binding).
 */

#include <ivf/midi_controller.h>

#include <string>

namespace ivfmidi {

/** @brief The kind of MIDI message a control sends. */
enum class SourceType {
    ControlChange,   ///< A knob, fader or button sending a 7-bit controller (CC).
    ControlChange14, ///< A high-resolution control: controller n (0-31) and n + 32 as a 14-bit pair.
    Note,            ///< A pad or key: note on and off.
    PitchBend,       ///< The pitch bend wheel or a touch strip (14 bits).
    ChannelPressure, ///< Channel aftertouch.
    PolyPressure,    ///< Aftertouch of one note (pads).
    ProgramChange    ///< Program change (a value 0-127).
};

/** @brief How a controller value is read: an absolute position or the step of an endless encoder. */
enum class Encoding {
    Absolute,       ///< The value is the position (most knobs and faders).
    TwosComplement, ///< Relative: 1-63 up, 127-65 down (65 = -63).
    BinaryOffset,   ///< Relative: 65-127 up, 63-0 down, 64 = no change.
    SignMagnitude   ///< Relative: 1-63 up, 65-127 down (bit 6 is the sign).
};

/** @brief Shape of the mapping from the control's position to the target range. */
enum class Curve {
    Linear,
    Exponential, ///< Slow start, fast end (frequencies, sizes over decades).
    Logarithmic, ///< Fast start, slow end.
    Power        ///< position^exponent.
};

/** @brief How pads and buttons drive a value. */
enum class ButtonMode {
    Continuous, ///< Not a button: the control's position is the value (faders, knobs).
    Momentary,  ///< Max while held, min when released.
    Toggle      ///< Each press switches between min and max.
};

/** @brief What a binding drives. */
enum class TargetKind {
    Property, ///< A property of a registered target (ivf::PropertyInspectable or a ParameterSet).
    Param,    ///< A named parameter of the ControlMap (ControlMap::param()).
    Trigger,  ///< A one-shot event, fired when the control is pressed.
    Action    ///< A command, with press and release (or the toggle state).
};

/**
 * @brief How a parameter combines with a value from elsewhere (automation in ivfmusic).
 *
 * ControlMap itself sets values (Override); LiveControls in ivfmusic uses the other modes.
 */
enum class CombineMode {
    Override, ///< Replaces the other value.
    Offset,   ///< Added to the other value.
    Scale     ///< Multiplies the other value.
};

/**
 * @struct Source
 * @brief A control on a MIDI device.
 */
struct Source {
    SourceType type{SourceType::ControlChange};
    std::string device; ///< Device alias (see MidiDevices); empty matches any device.
    int channel{-1};    ///< MIDI channel 0-15; -1 matches any channel.
    int number{-1};     ///< Controller (the first of a 14-bit pair) or note; -1 matches any.
    Encoding encoding{Encoding::Absolute};

    /** @brief Whether @p message from @p device comes from this control. */
    [[nodiscard]] bool matches(const std::string &device, const ivf::MidiMessage &message) const;

    /** @brief Whether both describe the same physical control (type, device, channel, number). */
    [[nodiscard]] bool sameControl(const Source &other) const;

    /** @brief A short description, e.g. "CC 7, ch 1, mixer" or "note 36". */
    [[nodiscard]] std::string describe() const;
};

/**
 * @struct Response
 * @brief How a control's position becomes a value.
 */
struct Response {
    bool hasRange{false}; ///< false: use the target's range (a property's min and max).
    float min{0.0f};      ///< Value at the bottom of the control, or when a button is released.
    float max{1.0f};      ///< Value at the top of the control, or when a button is pressed.
    Curve curve{Curve::Linear};
    float exponent{2.0f};    ///< Power curve exponent; steepness of the exponential and logarithmic curves.
    bool invert{false};      ///< Top of the control gives min.
    float smoothing{0.08f};  ///< Time constant in seconds; 0 follows the control at once.
    bool pickup{false};      ///< Take over only when the control passes the current value (no jumps).
    ButtonMode button{ButtonMode::Continuous};
    bool velocity{false};    ///< Pads: the pressed value follows how hard the pad is hit.
    float step{0.0f};        ///< Quantise the value to multiples of step (from min); 0 = continuous.
    float sensitivity{1.0f / 128.0f}; ///< Relative encoders: part of the range per encoder step.

    /**
     * @brief The curve applied to a position in [0, 1] (with invert).
     * @return A value in [0, 1].
     */
    [[nodiscard]] float shape(float position) const;

    /** @brief Inverse of shape(), for pickup and feedback: the position that gives @p shaped. */
    [[nodiscard]] float unshape(float shaped) const;

    /** @brief @p value rounded to the step (when step > 0), counted from @p from. */
    [[nodiscard]] float quantise(float value, float from) const;
};

/**
 * @struct Feedback
 * @brief What a binding sends back to its control (LED rings, motorised faders, pad lights).
 */
struct Feedback {
    bool enabled{true}; ///< Send the value back (to devices with feedback, see MidiDevices::setFeedback()).
    int on{127};        ///< Pads and buttons: note velocity or CC value when on (a colour on many pads).
    int off{0};         ///< Pads and buttons: value when off (0 sends a note off for notes).
};

/**
 * @struct Binding
 * @brief A control and what it drives.
 */
struct Binding {
    Source source;
    Response response;
    Feedback feedback;
    TargetKind kind{TargetKind::Property};
    std::string target; ///< Property bindings: the id of the target (e.g. "effect:Bloom").
    std::string name;   ///< Property, parameter, trigger or action name.
    int component{-1};  ///< Component of a vector property (0-3); -1 for scalars.
    CombineMode mode{CombineMode::Override};

    /** @brief Whether both drive the same target component (or the same trigger or action). */
    [[nodiscard]] bool sameTarget(const Binding &other) const;

    /** @brief Whether the control acts as a button (pads, toggles, triggers and actions). */
    [[nodiscard]] bool isButton() const;

    /** @brief Readable target, e.g. "effect:Bloom / Intensity", "param speed", "trigger shockwave". */
    [[nodiscard]] std::string describeTarget() const;
};

/**
 * @brief The step of a relative encoder value, e.g. +1 or -3; 0 for Encoding::Absolute.
 */
[[nodiscard]] int relativeStep(Encoding encoding, int value);

/** @brief Name of an encoding as used in bindings files ("absolute", "twos-complement", ...). */
[[nodiscard]] const char *toString(Encoding encoding);
[[nodiscard]] const char *toString(Curve curve);
[[nodiscard]] const char *toString(SourceType type);

} // namespace ivfmidi
