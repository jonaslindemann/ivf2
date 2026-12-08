#pragma once

/**
 * @file replay.h
 * @brief Recorded MIDI messages played back through MidiDevices::inject(), and recording them.
 *
 * Replays make MIDI-driven scenes testable (visual tests run without ports) and reproduce
 * what a controller did. The file lists messages with a time in seconds or a frame number;
 * with IVF2_FIXED_TIMESTEP both give the same result on every run.
 *
 * @code{.json}
 * {
 *   "messages": [
 *     { "frame": 2, "cc": 16, "value": 100 },
 *     { "time": 0.5, "device": "virtual", "channel": 1, "note": 36, "velocity": 127 },
 *     { "time": 0.6, "note": 36, "velocity": 0 },
 *     { "time": 1.0, "pitchbend": 12000 },
 *     { "time": 1.2, "bytes": [176, 7, 64] }
 *   ]
 * }
 * @endcode
 *
 * "device" defaults to "replay" and "channel" (1-16) to 1. Messages are played in the order
 * they are listed, each when its time or frame has come (frames count from 0 at the first
 * update()), so list them in time order.
 */

#include <ivf/midi_controller.h>
#include <ivf/result.h>
#include <ivfmidi/midi_devices.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ivfmidi {

/**
 * @class MidiReplay
 * @brief Plays recorded messages into MidiDevices.
 */
class MidiReplay {
public:
    struct Event {
        double time{-1.0}; ///< Seconds from the start; < 0 when given as a frame.
        int frame{-1};     ///< Frame number; < 0 when given as a time.
        std::string device{"replay"};
        ivf::MidiMessage message;
    };

    MidiReplay() = default;
    explicit MidiReplay(std::vector<Event> events);

    [[nodiscard]] static ivf::Result<MidiReplay> parse(std::string_view json, const std::string &origin = "replay");
    [[nodiscard]] static ivf::Result<MidiReplay> load(const std::filesystem::path &path);

    /** @brief Advance by one frame of @p dt seconds and inject the messages that are due. */
    void update(double dt, MidiDevices &devices);

    /** @brief Start again from the beginning. */
    void restart();

    /** @brief Start again at the end (default false). */
    void setLoop(bool loop);

    [[nodiscard]] bool finished() const;
    [[nodiscard]] const std::vector<Event> &events() const
    {
        return m_events;
    }

private:
    [[nodiscard]] bool due(const Event &event) const;

    std::vector<Event> m_events;
    size_t m_next{0};
    double m_time{0.0};
    int m_frame{0};
    bool m_loop{false};
};

/**
 * @class MidiRecorder
 * @brief Records messages with their time, to save them as a replay.
 */
class MidiRecorder {
public:
    void start();
    void stop();
    [[nodiscard]] bool recording() const
    {
        return m_recording;
    }

    /** @brief Advance the recording clock. */
    void update(double dt);

    /** @brief Record a message (ignored when not recording). */
    void record(const DeviceMessage &message);

    [[nodiscard]] size_t size() const
    {
        return m_events.size();
    }

    /** @brief The recording as replay JSON. */
    [[nodiscard]] std::string toJson() const;

    [[nodiscard]] ivf::Result<void> save(const std::filesystem::path &path) const;

private:
    bool m_recording{false};
    double m_time{0.0};
    std::vector<MidiReplay::Event> m_events;
};

} // namespace ivfmidi
