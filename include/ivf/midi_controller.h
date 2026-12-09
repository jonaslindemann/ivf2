#pragma once

/**
 * @file midi_controller.h
 * @brief MIDI input and output ports using RtMidi.
 *
 * @section midi_requirements Requirements
 * Requires RtMidi (CMake option IVF2_WITH_MIDI, default ON; check IVF2_HAS_MIDI
 * in ivf/config.h). Without it every method is a safe no-op.
 *
 * MidiController uses a pimpl so this header has zero dependency on RtMidi types.
 * `midi_controller.cpp` is the only translation unit that includes RtMidi.
 *
 * @section midi_threading Threading
 * RtMidi delivers messages on its own thread. MidiController parses them into
 * MidiMessage values and pushes them onto an internal mutex-guarded queue. The
 * application drains the queue from its main/render thread via poll(), so all
 * downstream parameter writes happen on the main thread.
 *
 * @section midi_stuck Stuck drivers
 * Some MIDI drivers (RtMidi's WinMM backend with a wedged driver, or a loopback port
 * another program holds) block in RtMidi's constructor or in openPort(). createGuarded()
 * and openPortGuarded() run those calls on a worker thread and give up after a timeout,
 * so the application never freezes; a controller whose open timed out stops responding()
 * and is not used again.
 *
 * @section midi_usage Usage
 * @code
 * // In onSetup():
 * auto midi = MidiController::createGuarded();
 * if (midi) {
 *     auto ports = midi->listPorts();
 *     if (!ports.empty())
 *         midi->openPortGuarded(0);
 * }
 *
 * // In onUpdate():
 * for (const auto& msg : midi->poll())
 *     if (msg.type == MidiMessage::ControlChange)
 *         handleCC(msg.channel, msg.data1, msg.data2);
 * @endcode
 *
 * The ivfmidi library builds on this class: devices chosen by name, control mappings,
 * MIDI learn and a panel.
 */

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace ivf {

struct MidiControllerImpl;

/**
 * @struct MidiMessage
 * @brief A parsed MIDI channel-voice message.
 */
struct MidiMessage {
    enum Type {
        NoteOff,
        NoteOn,
        ControlChange,
        PitchBend,       ///< data1 = least significant 7 bits, data2 = most significant 7 bits.
        PolyPressure,    ///< Aftertouch of one note: data1 = note, data2 = pressure.
        ChannelPressure, ///< Aftertouch of the channel: data1 = pressure.
        ProgramChange,   ///< data1 = program.
        Other
    };

    Type type{Other};
    int channel{0}; ///< MIDI channel 0-15.
    int data1{0};   ///< First data byte (e.g. CC number, note number).
    int data2{0};   ///< Second data byte (e.g. CC value, velocity).
    int status{0};  ///< Raw status byte.

    /** @brief The 14-bit value of a pitch bend (0-16383, centre 8192). */
    [[nodiscard]] int value14() const
    {
        return (data2 << 7) | data1;
    }

    [[nodiscard]] static MidiMessage noteOn(int channel, int note, int velocity);
    [[nodiscard]] static MidiMessage noteOff(int channel, int note, int velocity = 0);
    [[nodiscard]] static MidiMessage controlChange(int channel, int controller, int value);
    [[nodiscard]] static MidiMessage pitchBend(int channel, int value14);
    [[nodiscard]] static MidiMessage channelPressure(int channel, int pressure);
    [[nodiscard]] static MidiMessage programChange(int channel, int program);

    /** @brief The message as MIDI bytes (status byte from type and channel). */
    [[nodiscard]] std::vector<unsigned char> bytes() const;

    /** @brief Parse MIDI bytes; system messages (status 0xF0 and above) give type Other. */
    [[nodiscard]] static MidiMessage fromBytes(const std::vector<unsigned char> &bytes);
};

/** @brief Outcome of openPortGuarded(). */
enum class MidiOpenResult {
    Opened,       ///< The port is open.
    Failed,       ///< The port could not be opened (see lastError()).
    NotResponding ///< The driver did not answer in time; the controller is no longer used.
};

class MidiController;
using MidiControllerPtr = std::shared_ptr<MidiController>;

/**
 * @class MidiController
 * @brief Receives MIDI input and exposes parsed messages for the main thread; sends MIDI output.
 *
 * One input port and one output port can be open at a time.
 */
class MidiController {
public:
    MidiController();
    ~MidiController();

    /**
     * @brief Create a MidiController instance.
     */
    [[nodiscard]] static MidiControllerPtr create();

    /**
     * @brief Create a MidiController, giving up if the MIDI subsystem does not answer in time.
     *
     * RtMidi probes the subsystem when it is created, which can block on a stuck driver.
     * @return The controller, or nullptr if creating it took longer than @p timeout.
     */
    [[nodiscard]] static MidiControllerPtr createGuarded(
        std::chrono::milliseconds timeout = std::chrono::milliseconds(2000));

    /**
     * @brief Whether @p portName looks like a virtual or loopback port (loopMIDI, MIDI Through,
     * IAC Driver, ...), which applications should not open automatically.
     */
    [[nodiscard]] static bool isVirtualPort(const std::string &portName);

    /**
     * @brief List the names of available MIDI input ports.
     * @return Port names indexed by port number.
     */
    std::vector<std::string> listPorts() const;

    /**
     * @brief Open a MIDI input port by index.
     * @param index Port index from listPorts().
     * @return true on success.
     */
    bool openPort(unsigned int index);

    /**
     * @brief Open an input port without blocking for longer than @p timeout.
     *
     * The port is opened on a worker thread. If it does not finish in time the controller
     * stops responding(): every later call is a no-op, because the late completion on the
     * worker would race with it. Create a new controller to try again.
     */
    MidiOpenResult openPortGuarded(unsigned int index,
                                   std::chrono::milliseconds timeout = std::chrono::milliseconds(2000));

    /**
     * @brief Close the currently open port (if any).
     */
    void closePort();

    /**
     * @brief Whether an input port is currently open.
     */
    bool isOpen() const;

    /**
     * @brief Index of the open port, or -1 if none.
     */
    int openPortIndex() const;

    /** @brief false after openPortGuarded() timed out; the controller then does nothing. */
    [[nodiscard]] bool responding() const;

    /**
     * @brief Drain and return all messages received since the previous call.
     *
     * Thread-safe: swaps the internal queue under a mutex. Call once per frame
     * from the main thread.
     */
    std::vector<MidiMessage> poll();

    /** @brief Names of the available MIDI output ports. */
    std::vector<std::string> listOutputPorts() const;

    /** @brief Open a MIDI output port by index (from listOutputPorts()). */
    bool openOutputPort(unsigned int index);

    /**
     * @brief Open an output port without blocking for longer than @p timeout (see openPortGuarded()).
     *
     * After a timeout the controller stops responding(), its input included: use a controller
     * of its own for the output.
     */
    MidiOpenResult openOutputPortGuarded(unsigned int index,
                                         std::chrono::milliseconds timeout = std::chrono::milliseconds(2000));

    /** @brief Close the output port (if any). */
    void closeOutputPort();

    [[nodiscard]] bool isOutputOpen() const;

    /** @brief Index of the open output port, or -1 if none. */
    [[nodiscard]] int openOutputPortIndex() const;

    /**
     * @brief Send a message to the open output port (e.g. to light a pad or move a motorised fader).
     * @return false without an open output port or on error.
     */
    bool send(const MidiMessage &message);

    /**
     * @brief Human-readable description of the last error, if any.
     */
    std::string lastError() const;

private:
    std::shared_ptr<MidiControllerImpl> m_impl;
};

} // namespace ivf
