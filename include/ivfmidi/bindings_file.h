#pragma once

/**
 * @file bindings_file.h
 * @brief Reading and writing MIDI bindings as JSON.
 *
 * The format is the one of ivfmusic's controls files, extended with property targets and the
 * new sources and response settings. Comments are allowed.
 *
 * @code{.json}
 * {
 *   "devices": { "mixer": "nanoKONTROL", "pads": "MPD" },
 *   "bindings": [
 *     { "device": "mixer", "cc": 0, "param": "speed", "range": [0.0, 5.0] },
 *     { "device": "mixer", "cc": 16, "target": "effect:Bloom", "property": "Intensity",
 *       "curve": "exponential", "pickup": true },
 *     { "device": "mixer", "cc": 1, "target": "node:Sphere", "property": "Color", "component": 1 },
 *     { "cc14": 2, "param": "fine", "smoothing": 0 },
 *     { "cc": 20, "encoding": "twos-complement", "param": "angle", "range": [0, 360], "sensitivity": 0.005 },
 *     { "device": "pads", "note": 36, "trigger": "burst", "velocity": true },
 *     { "device": "pads", "note": 37, "action": "freeze", "toggle": true },
 *     { "pitchbend": true, "channel": 1, "param": "bend", "range": [-1, 1] }
 *   ]
 * }
 * @endcode
 *
 * A binding has one source: "cc", "cc14" (controller 0-31 and the one 32 above as a 14-bit
 * pair), "note", "polypressure" (a note number), or "pitchbend", "pressure", "program" (true).
 * "channel" is 1-16 (any channel if left out), "device" an alias from "devices" (any device if
 * left out). It drives one of "param", "trigger", "action", or "property" of "target".
 *
 * Response: "range" [min, max] (default: the target's range), "curve" (linear, exponential,
 * logarithmic, power) with "exponent", "invert", "smoothing" (seconds, default 0.08), "pickup",
 * "toggle" or "button" (momentary, toggle), "velocity", "step", "encoding" (absolute,
 * twos-complement, binary-offset, sign-magnitude) with "sensitivity" (part of the range per
 * step), "component" (0-3) and "mode" (override, offset, scale; used by ivfmusic).
 * "feedback": false stops the binding from sending its value back to the control;
 * "feedback": [off, on] sets the values a pad or button gets (LED colours on many pads).
 *
 * Feedback and snapshots (phase 4):
 *
 * @code{.json}
 * {
 *   "devices": { "mixer": "X-Touch" },
 *   "feedback": { "mixer": "" },
 *   "snapshotBlend": 1.5,
 *   "snapshots": {
 *     "calm": [ { "param": "speed", "value": 0.4 },
 *               { "target": "effect:Bloom", "property": "intensity", "value": 0.3 } ],
 *     "wild": [ { "param": "speed", "value": 2.5 },
 *               { "target": "effect:Bloom", "property": "intensity", "value": 1.6 } ]
 *   },
 *   "bindings": [
 *     { "device": "mixer", "cc": 7, "morph": ["calm", "wild"] },
 *     { "device": "mixer", "note": 36, "action": "snapshot:calm" }
 *   ]
 * }
 * @endcode
 *
 * "feedback" names the devices whose controls get their values back (LED rings, motorised
 * faders, pad lights): alias -> part of the output port's name, "" for the output named like
 * the input; `"feedback": true` sends to every device. Snapshot values are "param" or
 * "target" + "property" (+ "component") with a "value". "morph": [a, b] binds a control to
 * the morph between two snapshots (the parameter "morph:a/b"); the action "snapshot:<name>"
 * recalls one, blended over "snapshotBlend" seconds.
 */

#include <ivf/result.h>
#include <ivfmidi/control.h>
#include <ivfmidi/snapshots.h>

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ivfmidi {

/**
 * @struct BindingsFile
 * @brief The contents of a bindings file.
 */
struct BindingsFile {
    std::map<std::string, std::string> devices; ///< Alias -> part of the port name.
    std::vector<Binding> bindings;
    /**
     * @brief Devices that get feedback: alias -> part of the output port's name ("" finds the
     *        output named like the input); the alias "*" stands for every device.
     */
    std::map<std::string, std::string> feedback;
    std::vector<Snapshot> snapshots; ///< Sorted by name.
    float snapshotBlend{0.0f};       ///< Seconds a recall blends over (0: at once).
};

/**
 * @brief Parse bindings from JSON text.
 * @param origin Name used in error messages (e.g. the file name).
 */
[[nodiscard]] ivf::Result<BindingsFile> parseBindings(std::string_view json, const std::string &origin = "bindings");

/** @brief Read a bindings file. */
[[nodiscard]] ivf::Result<BindingsFile> readBindingsFile(const std::filesystem::path &path);

/** @brief The bindings as JSON text (settings at their defaults are left out). */
[[nodiscard]] std::string formatBindings(const BindingsFile &file);

/** @brief Write a bindings file. */
[[nodiscard]] ivf::Result<void> writeBindingsFile(const std::filesystem::path &path, const BindingsFile &file);

} // namespace ivfmidi
