#pragma once

/**
 * @file midi_devices.h
 * @brief MIDI input devices chosen by name, opened when they are plugged in, without blocking.
 */

#include <ivf/midi_controller.h>

#include <chrono>
#include <deque>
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

    /** @brief State of a device. */
    struct DeviceStatus {
        std::string alias;
        std::string match;    ///< Part of the port name searched for (empty for automatic devices).
        std::string portName; ///< Port in use; empty if not connected.
        bool connected{false};
        bool notResponding{false}; ///< The port did not open in time; it is not tried again.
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
    };

    void scan();
    bool openDevice(Device &device, unsigned int index);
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

    std::vector<DeviceMessage> m_injected;
    std::deque<DeviceMessage> m_recent;
    size_t m_recentLimit{64};
};

using MidiDevicesPtr = std::shared_ptr<MidiDevices>;

} // namespace ivfmidi
