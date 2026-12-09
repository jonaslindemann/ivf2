#pragma once

/**
 * @file midi_devices.h
 * @brief MIDI input devices chosen by name, opened when they are plugged in, without blocking.
 */

#include <ivf/midi_controller.h>

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ivfmidi {

/**
 * @struct DeviceMessage
 * @brief A received message with the alias of the device it came from.
 */
struct DeviceMessage {
    std::string device;
    ivf::MidiMessage message;
};

/** @brief Which ports MidiDevices opens when no devices are configured. */
enum class AutoOpen {
    None,          ///< Only configured devices.
    FirstHardware, ///< The first port that is not a virtual or loopback port.
    AllHardware    ///< Every port that is not a virtual or loopback port.
};

/**
 * @class MidiDevices
 * @brief The MIDI inputs of an application.
 *
 * Devices are configured as alias -> part of the port name (case-insensitive), e.g.
 * `{"mixer", "nanoKONTROL"}`. Each is opened when a matching port appears, also when it is
 * plugged in later, and opened again after it was unplugged. Without configured devices the
 * AutoOpen policy decides (default: every hardware port, with the port name as alias).
 *
 * Ports are opened with ivf::MidiController::openPortGuarded(), so a stuck driver costs at
 * most the timeout and never freezes the application. Nothing is opened while disabled:
 * MIDI is disabled in unattended runs (IVF2_EXIT_AFTER_FRAMES, IVF2_SCREENSHOT) and with
 * IVF2_MIDI=0. inject() works in any case, for tests, on-screen controllers and replays.
 *
 * Call update() once per frame (it scans for new ports every couple of seconds) and drain the
 * messages with poll(), both on the main thread.
 *
 * Feedback (LED rings, motorised faders, pad lights): send() passes messages to the output of a
 * device. Outputs are opened only for the devices named with setFeedback(), since a keyboard or
 * synthesizer would play what it is sent. Virtual outputs (setVirtualOutput(), e.g. the
 * on-screen controller) always receive what is sent to their alias.
 */
class MidiDevices {
public:
    MidiDevices();
    ~MidiDevices();

    [[nodiscard]] static std::shared_ptr<MidiDevices> create();

    /** @brief Devices to open: alias -> part of the port name. An empty map uses the AutoOpen policy. */
    void setDevices(std::map<std::string, std::string> devices);
    [[nodiscard]] const std::map<std::string, std::string> &configuredDevices() const
    {
        return m_matches;
    }

    void setAutoOpen(AutoOpen policy);
    [[nodiscard]] AutoOpen autoOpen() const
    {
        return m_autoOpen;
    }

    /** @brief Allow or forbid opening ports (closing open ones when forbidden). */
    void setEnabled(bool enabled);
    [[nodiscard]] bool enabled() const
    {
        return m_enabled;
    }

    /** @brief Timeout for creating controllers and opening ports. */
    void setTimeout(std::chrono::milliseconds timeout);

    /** @brief Seconds between scans for new ports. */
    void setScanInterval(double seconds);

    /**
     * @brief Open configured devices that have appeared and notice ports that have gone.
     * @param dt Frame time in seconds.
     */
    void update(double dt);

    /** @brief Scan now instead of waiting for the next interval. */
    void rescan();

    /** @brief All messages received (and injected) since the last call, oldest first. */
    std::vector<DeviceMessage> poll();

    /** @brief Queue a message as if it came from @p device. */
    void inject(const std::string &device, const ivf::MidiMessage &message);

    /** @brief Close all devices; they are opened again by the next scan (if enabled). */
    void closeAll();

    // --- Feedback (output) ---

    /**
     * @brief Devices that get feedback: alias -> part of an output port name; "" finds the
     *        output named like the device's input. The alias "*" stands for every device.
     *
     * Outputs are opened by the next scan, guarded like the inputs.
     */
    void setFeedback(std::map<std::string, std::string> outputs);
    [[nodiscard]] const std::map<std::string, std::string> &feedback() const
    {
        return m_feedback;
    }

    /** @brief Whether @p alias is set to get feedback (setFeedback()). */
    [[nodiscard]] bool feedbackWanted(const std::string &alias) const;

    /**
     * @brief Send @p message to the output of device @p alias (or of every device with an
     *        output when @p alias is empty), and to virtual outputs of that alias.
     * @return true if it went anywhere.
     */
    bool send(const std::string &alias, const ivf::MidiMessage &message);

    /**
     * @brief Receive what is sent to @p alias (an on-screen controller standing in for a
     *        device); also messages sent to all devices.
     */
    void setVirtualOutput(const std::string &alias, std::function<void(const ivf::MidiMessage &)> receiver);
    void removeVirtualOutput(const std::string &alias);

    /** @brief Changes when an output opens or a virtual output is added (feedback is then sent again). */
    [[nodiscard]] size_t outputRevision() const
    {
        return m_outputRevision;
    }

    /** @brief Names of all MIDI output ports (from the last scan; listed only when feedback is wanted). */
    [[nodiscard]] const std::vector<std::string> &outputPorts() const
    {
        return m_outputPorts;
    }

    /** @brief State of a device. */
    struct DeviceStatus {
        std::string alias;
        std::string match;    ///< Part of the port name searched for (empty for automatic devices).
        std::string portName; ///< Port in use; empty if not connected.
        bool connected{false};
        bool notResponding{false}; ///< The port did not open in time; it is not tried again.
        std::string outputPort;    ///< Output port for feedback; empty if none is open.
        bool feedback{false};      ///< The device is set to get feedback.
    };
    [[nodiscard]] std::vector<DeviceStatus> devices() const;

    /** @brief Names of all MIDI input ports (from the last scan). */
    [[nodiscard]] const std::vector<std::string> &ports() const
    {
        return m_ports;
    }

    /** @brief false if the MIDI subsystem did not answer; MIDI is then off for this session. */
    [[nodiscard]] bool available() const
    {
        return !m_subsystemDead;
    }

    /** @brief Readable state for the panel, e.g. "MIDI subsystem not responding". */
    [[nodiscard]] const std::string &status() const
    {
        return m_status;
    }

    /** @brief The most recent messages, newest last (for a MIDI monitor). */
    [[nodiscard]] const std::deque<DeviceMessage> &recentMessages() const
    {
        return m_recent;
    }

    /** @brief Number of recent messages kept (default 64). */
    void setRecentLimit(size_t count);

    /** @brief Whether this run is unattended (IVF2_EXIT_AFTER_FRAMES or IVF2_SCREENSHOT set) or IVF2_MIDI=0. */
    [[nodiscard]] static bool disabledByEnvironment();

private:
    struct Device {
        std::string alias;
        std::string match;
        std::string portName;
        ivf::MidiControllerPtr controller;
        bool notResponding{false};
        ivf::MidiControllerPtr output; ///< Controller with the feedback output open.
        std::string outputName;
        bool outputNotResponding{false};
        bool outputFailed{false}; ///< Opening failed (port busy); tried again when setFeedback() changes.
    };

    void scan();
    void scanInputs();
    bool openDevice(Device &device, unsigned int index);
    void openOutputs();
    void openOutput(Device &device);
    void remember(const DeviceMessage &message);

    std::map<std::string, std::string> m_matches;
    std::vector<Device> m_devices;
    AutoOpen m_autoOpen{AutoOpen::AllHardware};
    bool m_enabled{true};
    std::chrono::milliseconds m_timeout{2000};
    double m_scanInterval{2.0};
    double m_scanTimer{0.0};
    bool m_scanned{false};

    ivf::MidiControllerPtr m_scanner; ///< Lists ports without opening one.
    bool m_subsystemDead{false};
    std::vector<std::string> m_ports;
    std::string m_status;

    std::map<std::string, std::string> m_feedback;
    std::vector<std::string> m_outputPorts;
    std::map<std::string, std::function<void(const ivf::MidiMessage &)>> m_virtualOutputs;
    size_t m_outputRevision{0};

    std::vector<DeviceMessage> m_injected;
    std::deque<DeviceMessage> m_recent;
    size_t m_recentLimit{64};
};

using MidiDevicesPtr = std::shared_ptr<MidiDevices>;

} // namespace ivfmidi
