/**
 * @file midi_controller.cpp
 * @brief MidiController implementation using RtMidi.
 *
 * RtMidi is enabled with the IVF2_WITH_MIDI CMake option (default ON),
 * which also selects the "midi" vcpkg feature.
 *
 * Without it the library still compiles — all methods return safe
 * no-op/failure values so the rest of the application is unaffected.
 */

#include <ivf/config.h>

#if IVF2_HAS_MIDI
// The vcpkg layout installs the header as <rtmidi/RtMidi.h>; some other
// distributions place it at <RtMidi.h>. Support both.
    #define IVF_HAS_RTMIDI 1
    #ifndef NOMINMAX
    #define NOMINMAX
    #endif
    #ifdef _MSC_VER
    #pragma warning(push, 0)
    #endif
    #if __has_include(<rtmidi/RtMidi.h>)
        #include <rtmidi/RtMidi.h>
    #else
        #include <RtMidi.h>
    #endif
    #ifdef _MSC_VER
    #pragma warning(pop)
    #endif
#else
    #define IVF_HAS_RTMIDI 0
#endif

#include <ivf/midi_controller.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>
#include <thread>

namespace ivf {

namespace {

unsigned char dataByte(int value)
{
    return static_cast<unsigned char>(std::clamp(value, 0, 127));
}

MidiMessage message(MidiMessage::Type type, int channel, int data1, int data2)
{
    MidiMessage m;
    m.type = type;
    m.channel = std::clamp(channel, 0, 15);
    m.data1 = std::clamp(data1, 0, 127);
    m.data2 = std::clamp(data2, 0, 127);
    const auto bytes = m.bytes();
    m.status = bytes.empty() ? 0 : bytes[0];
    return m;
}

#if IVF_HAS_RTMIDI
// Waits for a worker started by a guarded call; false if it did not finish in time.
bool waitFor(const std::atomic<bool> &done, std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!done.load(std::memory_order_acquire))
    {
        if (std::chrono::steady_clock::now() >= deadline)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}
#endif

} // namespace

// ---------------------------------------------------------------------------------------------
// MidiMessage
// ---------------------------------------------------------------------------------------------

MidiMessage MidiMessage::noteOn(int channel, int note, int velocity)
{
    return message(NoteOn, channel, note, velocity);
}

MidiMessage MidiMessage::noteOff(int channel, int note, int velocity)
{
    return message(NoteOff, channel, note, velocity);
}

MidiMessage MidiMessage::controlChange(int channel, int controller, int value)
{
    return message(ControlChange, channel, controller, value);
}

MidiMessage MidiMessage::pitchBend(int channel, int value14)
{
    const int value = std::clamp(value14, 0, 16383);
    return message(PitchBend, channel, value & 0x7F, value >> 7);
}

MidiMessage MidiMessage::channelPressure(int channel, int pressure)
{
    return message(ChannelPressure, channel, pressure, 0);
}

MidiMessage MidiMessage::programChange(int channel, int program)
{
    return message(ProgramChange, channel, program, 0);
}

std::vector<unsigned char> MidiMessage::bytes() const
{
    const auto ch = static_cast<unsigned char>(channel & 0x0F);
    const unsigned char d1 = dataByte(data1);
    const unsigned char d2 = dataByte(data2);
    switch (type)
    {
    case NoteOff:
        return {static_cast<unsigned char>(0x80u | ch), d1, d2};
    case NoteOn:
        return {static_cast<unsigned char>(0x90u | ch), d1, d2};
    case PolyPressure:
        return {static_cast<unsigned char>(0xA0u | ch), d1, d2};
    case ControlChange:
        return {static_cast<unsigned char>(0xB0u | ch), d1, d2};
    case ProgramChange:
        return {static_cast<unsigned char>(0xC0u | ch), d1};
    case ChannelPressure:
        return {static_cast<unsigned char>(0xD0u | ch), d1};
    case PitchBend:
        return {static_cast<unsigned char>(0xE0u | ch), d1, d2};
    case Other:
        break;
    }
    if (status <= 0)
        return {};
    return {static_cast<unsigned char>(status & 0xFF), d1, d2};
}

MidiMessage MidiMessage::fromBytes(const std::vector<unsigned char> &bytes)
{
    MidiMessage msg;
    if (bytes.empty())
        return msg;

    const unsigned char status = bytes[0];
    const unsigned char high = status & 0xF0u;
    msg.status = static_cast<int>(status);
    if (high == 0xF0u)
        return msg; // system and real-time messages

    msg.channel = static_cast<int>(status & 0x0Fu);
    msg.data1 = bytes.size() > 1 ? static_cast<int>(bytes[1] & 0x7Fu) : 0;
    msg.data2 = bytes.size() > 2 ? static_cast<int>(bytes[2] & 0x7Fu) : 0;

    switch (high)
    {
    case 0x80u:
        msg.type = NoteOff;
        break;
    case 0x90u:
        // NoteOn with velocity 0 is conventionally a NoteOff.
        msg.type = msg.data2 == 0 ? NoteOff : NoteOn;
        break;
    case 0xA0u:
        msg.type = PolyPressure;
        break;
    case 0xB0u:
        msg.type = ControlChange;
        break;
    case 0xC0u:
        msg.type = ProgramChange;
        msg.data2 = 0;
        break;
    case 0xD0u:
        msg.type = ChannelPressure;
        msg.data2 = 0;
        break;
    case 0xE0u:
        msg.type = PitchBend;
        break;
    default:
        break;
    }
    return msg;
}

// ---------------------------------------------------------------------------------------------
// MidiController
// ---------------------------------------------------------------------------------------------

struct MidiControllerImpl {
#if IVF_HAS_RTMIDI
    std::unique_ptr<RtMidiIn> midiIn;
    std::unique_ptr<RtMidiOut> midiOut;
#endif
    std::mutex queueMutex;
    std::vector<MidiMessage> queue;
    std::atomic<int> openPort{-1};
    std::atomic<int> outputPort{-1};
    std::atomic<bool> responding{true};

    mutable std::mutex errorMutex;
    std::string lastError;

    void setError(std::string error)
    {
        std::lock_guard<std::mutex> lock(errorMutex);
        lastError = std::move(error);
    }

    std::string error() const
    {
        std::lock_guard<std::mutex> lock(errorMutex);
        return lastError;
    }

    void push(const std::vector<unsigned char> &bytes)
    {
        const MidiMessage msg = MidiMessage::fromBytes(bytes);
        if (msg.type == MidiMessage::Other)
            return; // system/real-time messages are filtered out
        std::lock_guard<std::mutex> lock(queueMutex);
        queue.push_back(msg);
    }

    void close();
    bool open(unsigned int index);
#if IVF_HAS_RTMIDI
    bool ensureOutput();
    bool openOutput(unsigned int index);
#endif
};

#if IVF_HAS_RTMIDI
static void rtMidiCallback(double /*timeStamp*/, std::vector<unsigned char> *message, void *userData)
{
    auto *impl = static_cast<MidiControllerImpl *>(userData);
    if (impl && message)
        impl->push(*message);
}
#endif

void MidiControllerImpl::close()
{
#if IVF_HAS_RTMIDI
    if (midiIn && openPort >= 0)
    {
        midiIn->cancelCallback();
        midiIn->closePort();
    }
#endif
    openPort = -1;
}

bool MidiControllerImpl::open(unsigned int index)
{
#if IVF_HAS_RTMIDI
    if (!midiIn)
        return false;
    try
    {
        close();
        midiIn->openPort(index);
        // Sysex, timing and active sensing are ignored; other system messages are filtered in push().
        midiIn->ignoreTypes(true, true, true);
        midiIn->setCallback(&rtMidiCallback, this);
        openPort = static_cast<int>(index);
        return true;
    }
    catch (RtMidiError &error)
    {
        setError(error.getMessage());
        openPort = -1;
        return false;
    }
#else
    (void)index;
    return false;
#endif
}

#if IVF_HAS_RTMIDI
bool MidiControllerImpl::openOutput(unsigned int index)
{
    if (!ensureOutput())
        return false;
    try
    {
        if (midiOut->isPortOpen())
            midiOut->closePort();
        midiOut->openPort(index);
        outputPort = static_cast<int>(index);
        return true;
    }
    catch (RtMidiError &error)
    {
        setError(error.getMessage());
        outputPort = -1;
        return false;
    }
}

bool MidiControllerImpl::ensureOutput()
{
    if (midiOut)
        return true;
    try
    {
        midiOut = std::make_unique<RtMidiOut>();
        return true;
    }
    catch (RtMidiError &error)
    {
        setError(error.getMessage());
        return false;
    }
}
#endif

MidiController::MidiController() : m_impl(std::make_shared<MidiControllerImpl>())
{
#if IVF_HAS_RTMIDI
    try
    {
        m_impl->midiIn = std::make_unique<RtMidiIn>();
    }
    catch (RtMidiError &error)
    {
        m_impl->setError(error.getMessage());
    }
#else
    m_impl->setError("RtMidi not available at build time");
#endif
}

MidiController::~MidiController()
{
    // After a timed-out open the worker may still be inside RtMidi: leave the ports to it.
    // It holds the implementation, which is destroyed when the worker finishes.
    if (m_impl->responding)
    {
        closeOutputPort();
        m_impl->close();
    }
}

MidiControllerPtr MidiController::create()
{
    return std::make_shared<MidiController>();
}

MidiControllerPtr MidiController::createGuarded(std::chrono::milliseconds timeout)
{
#if IVF_HAS_RTMIDI
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto holder = std::make_shared<MidiControllerPtr>();
    std::thread([done, holder] {
        *holder = create();
        done->store(true, std::memory_order_release);
    }).detach();
    if (!waitFor(*done, timeout))
        return nullptr; // the worker keeps holder alive and finishes on its own
    return *holder;
#else
    (void)timeout;
    return create();
#endif
}

bool MidiController::isVirtualPort(const std::string &portName)
{
    std::string name = portName;
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char *pattern : {"loopmidi", "loopbe", "midi through", "iac driver", "virtual"})
        if (name.find(pattern) != std::string::npos)
            return true;
    return false;
}

std::vector<std::string> MidiController::listPorts() const
{
    std::vector<std::string> ports;
#if IVF_HAS_RTMIDI
    if (!m_impl->responding || !m_impl->midiIn)
        return ports;
    try
    {
        const unsigned int count = m_impl->midiIn->getPortCount();
        ports.reserve(count);
        for (unsigned int i = 0; i < count; ++i)
            ports.push_back(m_impl->midiIn->getPortName(i));
    }
    catch (RtMidiError &error)
    {
        m_impl->setError(error.getMessage());
    }
#endif
    return ports;
}

bool MidiController::openPort(unsigned int index)
{
    if (!m_impl->responding)
        return false;
    return m_impl->open(index);
}

MidiOpenResult MidiController::openPortGuarded(unsigned int index, std::chrono::milliseconds timeout)
{
    if (!m_impl->responding)
        return MidiOpenResult::NotResponding;
#if IVF_HAS_RTMIDI
    auto impl = m_impl;
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto ok = std::make_shared<std::atomic<bool>>(false);
    std::thread([impl, done, ok, index] {
        ok->store(impl->open(index), std::memory_order_release);
        done->store(true, std::memory_order_release);
    }).detach();
    if (!waitFor(*done, timeout))
    {
        m_impl->responding = false;
        m_impl->setError("MIDI port " + std::to_string(index) + " is not responding");
        return MidiOpenResult::NotResponding;
    }
    return ok->load(std::memory_order_acquire) ? MidiOpenResult::Opened : MidiOpenResult::Failed;
#else
    (void)timeout;
    return m_impl->open(index) ? MidiOpenResult::Opened : MidiOpenResult::Failed;
#endif
}

void MidiController::closePort()
{
    if (m_impl->responding)
        m_impl->close();
}

bool MidiController::isOpen() const
{
    return m_impl->responding && m_impl->openPort >= 0;
}

int MidiController::openPortIndex() const
{
    return m_impl->responding ? m_impl->openPort.load() : -1;
}

bool MidiController::responding() const
{
    return m_impl->responding;
}

std::vector<MidiMessage> MidiController::poll()
{
    std::vector<MidiMessage> out;
    std::lock_guard<std::mutex> lock(m_impl->queueMutex);
    out.swap(m_impl->queue);
    return out;
}

std::vector<std::string> MidiController::listOutputPorts() const
{
    std::vector<std::string> ports;
#if IVF_HAS_RTMIDI
    if (!m_impl->responding || !m_impl->ensureOutput())
        return ports;
    try
    {
        const unsigned int count = m_impl->midiOut->getPortCount();
        ports.reserve(count);
        for (unsigned int i = 0; i < count; ++i)
            ports.push_back(m_impl->midiOut->getPortName(i));
    }
    catch (RtMidiError &error)
    {
        m_impl->setError(error.getMessage());
    }
#endif
    return ports;
}

bool MidiController::openOutputPort(unsigned int index)
{
#if IVF_HAS_RTMIDI
    if (!m_impl->responding)
        return false;
    return m_impl->openOutput(index);
#else
    (void)index;
    return false;
#endif
}

MidiOpenResult MidiController::openOutputPortGuarded(unsigned int index, std::chrono::milliseconds timeout)
{
    if (!m_impl->responding)
        return MidiOpenResult::NotResponding;
#if IVF_HAS_RTMIDI
    auto impl = m_impl;
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto ok = std::make_shared<std::atomic<bool>>(false);
    std::thread([impl, done, ok, index] {
        ok->store(impl->openOutput(index), std::memory_order_release);
        done->store(true, std::memory_order_release);
    }).detach();
    if (!waitFor(*done, timeout))
    {
        m_impl->responding = false;
        m_impl->setError("MIDI output port " + std::to_string(index) + " is not responding");
        return MidiOpenResult::NotResponding;
    }
    return ok->load(std::memory_order_acquire) ? MidiOpenResult::Opened : MidiOpenResult::Failed;
#else
    (void)index;
    (void)timeout;
    return MidiOpenResult::Failed;
#endif
}

void MidiController::closeOutputPort()
{
#if IVF_HAS_RTMIDI
    if (m_impl->responding && m_impl->midiOut && m_impl->outputPort >= 0)
        m_impl->midiOut->closePort();
#endif
    m_impl->outputPort = -1;
}

bool MidiController::isOutputOpen() const
{
    return m_impl->responding && m_impl->outputPort >= 0;
}

int MidiController::openOutputPortIndex() const
{
    return m_impl->responding ? m_impl->outputPort.load() : -1;
}

bool MidiController::send(const MidiMessage &message)
{
#if IVF_HAS_RTMIDI
    if (!isOutputOpen() || !m_impl->midiOut)
        return false;
    const std::vector<unsigned char> bytes = message.bytes();
    if (bytes.empty())
        return false;
    try
    {
        m_impl->midiOut->sendMessage(&bytes);
        return true;
    }
    catch (RtMidiError &error)
    {
        m_impl->setError(error.getMessage());
        return false;
    }
#else
    (void)message;
    return false;
#endif
}

std::string MidiController::lastError() const
{
    return m_impl->error();
}

} // namespace ivf
