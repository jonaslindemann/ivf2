#include <ivfmidi/midi_devices.h>

#include <ivf/logger.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace ivfmidi {

namespace {

std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

bool contains(const std::string &text, const std::string &part)
{
    return lower(text).find(lower(part)) != std::string::npos;
}

bool envSet(const char *name)
{
    const char *value = std::getenv(name);
    return value != nullptr && value[0] != '\0';
}

} // namespace

MidiDevices::MidiDevices() : m_enabled(!disabledByEnvironment())
{}

MidiDevices::~MidiDevices() = default;

std::shared_ptr<MidiDevices> MidiDevices::create()
{
    return std::make_shared<MidiDevices>();
}

bool MidiDevices::disabledByEnvironment()
{
    if (const char *midi = std::getenv("IVF2_MIDI"); midi != nullptr && std::string(midi) == "0")
        return true;
    return envSet("IVF2_EXIT_AFTER_FRAMES") || envSet("IVF2_SCREENSHOT");
}

void MidiDevices::setDevices(std::map<std::string, std::string> devices)
{
    closeAll();
    m_devices.clear();
    m_matches = std::move(devices);
    for (const auto &[alias, match] : m_matches)
    {
        Device device;
        device.alias = alias;
        device.match = match;
        m_devices.push_back(std::move(device));
    }
    m_scanned = false;
}

void MidiDevices::setAutoOpen(AutoOpen policy)
{
    if (policy == m_autoOpen)
        return;
    m_autoOpen = policy;
    if (m_matches.empty())
    {
        closeAll();
        m_devices.clear();
    }
    m_scanned = false;
}

void MidiDevices::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    if (!enabled)
        closeAll();
    m_scanned = false;
}

void MidiDevices::setTimeout(std::chrono::milliseconds timeout)
{
    m_timeout = timeout;
}

void MidiDevices::setScanInterval(double seconds)
{
    m_scanInterval = std::max(seconds, 0.1);
}

void MidiDevices::setRecentLimit(size_t count)
{
    m_recentLimit = count;
    while (m_recent.size() > m_recentLimit)
        m_recent.pop_front();
}

void MidiDevices::update(double dt)
{
    m_scanTimer -= dt;
    if (!m_scanned || m_scanTimer <= 0.0)
    {
        scan();
        m_scanned = true;
        m_scanTimer = m_scanInterval;
    }
}

void MidiDevices::rescan()
{
    m_scanned = false;
}

void MidiDevices::closeAll()
{
    for (Device &device : m_devices)
    {
        device.controller.reset();
        device.portName.clear();
        device.output.reset();
        device.outputName.clear();
    }
    // Automatic devices have no alias of their own to keep
    if (m_matches.empty())
        m_devices.clear();
}

bool MidiDevices::openDevice(Device &device, unsigned int index)
{
    auto controller = ivf::MidiController::createGuarded(m_timeout);
    if (!controller)
    {
        m_subsystemDead = true;
        m_status = "MIDI subsystem is not responding; MIDI is off for this session.";
        ivf::logWarning(m_status, "MidiDevices");
        return false;
    }

    const std::string &portName = m_ports[index];
    switch (controller->openPortGuarded(index, m_timeout))
    {
    case ivf::MidiOpenResult::Opened:
        device.controller = std::move(controller);
        device.portName = portName;
        ivf::logInfo("Opened MIDI input '" + portName + "' as " + device.alias, "MidiDevices");
        return true;
    case ivf::MidiOpenResult::NotResponding:
        device.notResponding = true;
        m_status = "MIDI port '" + portName + "' is not responding; it is left closed.";
        ivf::logWarning(m_status, "MidiDevices");
        return false;
    case ivf::MidiOpenResult::Failed:
        m_status = "Could not open MIDI port '" + portName + "' (another program may be using it): " +
                   controller->lastError();
        ivf::logWarning(m_status, "MidiDevices");
        return false;
    }
    return false;
}

void MidiDevices::scan()
{
    scanInputs();
    if (m_enabled && !m_subsystemDead && m_scanner)
        openOutputs();
}

void MidiDevices::scanInputs()
{
    if (!m_enabled || m_subsystemDead)
        return;

    if (!m_scanner)
    {
        m_scanner = ivf::MidiController::createGuarded(m_timeout);
        if (!m_scanner)
        {
            m_subsystemDead = true;
            m_status = "MIDI subsystem is not responding; MIDI is off for this session.";
            ivf::logWarning(m_status, "MidiDevices");
            return;
        }
    }
    m_ports = m_scanner->listPorts();

    auto portIndex = [&](const std::string &name) -> int {
        auto it = std::find(m_ports.begin(), m_ports.end(), name);
        return it == m_ports.end() ? -1 : static_cast<int>(it - m_ports.begin());
    };
    auto inUse = [&](const std::string &name) {
        return std::any_of(m_devices.begin(), m_devices.end(),
                           [&](const Device &d) { return d.controller && d.portName == name; });
    };

    // Devices whose port has gone (unplugged) are closed, and opened again when it returns
    for (Device &device : m_devices)
    {
        if (device.controller && portIndex(device.portName) < 0)
        {
            ivf::logInfo("MIDI input '" + device.portName + "' (" + device.alias + ") disconnected", "MidiDevices");
            device.controller.reset();
            device.portName.clear();
            device.output.reset();
            device.outputName.clear();
        }
    }

    if (!m_matches.empty())
    {
        for (Device &device : m_devices)
        {
            if (device.controller || device.notResponding)
                continue;
            for (size_t i = 0; i < m_ports.size(); ++i)
            {
                if (!contains(m_ports[i], device.match) || inUse(m_ports[i]))
                    continue;
                openDevice(device, static_cast<unsigned int>(i));
                break;
            }
            if (m_subsystemDead)
                return;
        }
        return;
    }

    // Automatic devices: the port name is the alias
    m_devices.erase(std::remove_if(m_devices.begin(), m_devices.end(),
                                   [](const Device &d) { return !d.controller && !d.notResponding; }),
                    m_devices.end());
    if (m_autoOpen == AutoOpen::None)
        return;
    for (size_t i = 0; i < m_ports.size(); ++i)
    {
        const std::string &name = m_ports[i];
        if (ivf::MidiController::isVirtualPort(name) || inUse(name))
            continue;
        const bool triedBefore = std::any_of(m_devices.begin(), m_devices.end(),
                                             [&](const Device &d) { return d.alias == name && d.notResponding; });
        if (triedBefore)
            continue;
        if (m_autoOpen == AutoOpen::FirstHardware &&
            std::any_of(m_devices.begin(), m_devices.end(), [](const Device &d) { return d.controller != nullptr; }))
            return;

        Device device;
        device.alias = name;
        openDevice(device, static_cast<unsigned int>(i));
        if (device.controller || device.notResponding)
            m_devices.push_back(std::move(device));
        if (m_subsystemDead)
            return;
    }
}

// --- Feedback --------------------------------------------------------------------------------

void MidiDevices::setFeedback(std::map<std::string, std::string> outputs)
{
    if (outputs == m_feedback)
        return;
    m_feedback = std::move(outputs);
    for (Device &device : m_devices)
    {
        device.outputFailed = false;
        if (!feedbackWanted(device.alias))
        {
            device.output.reset();
            device.outputName.clear();
        }
    }
    m_scanned = false;
}

bool MidiDevices::feedbackWanted(const std::string &alias) const
{
    return m_feedback.count(alias) != 0 || m_feedback.count("*") != 0;
}

void MidiDevices::openOutputs()
{
    if (m_feedback.empty())
        return;
    m_outputPorts = m_scanner->listOutputPorts();
    for (Device &device : m_devices)
    {
        // An output whose port has gone is closed, and opened again when it returns
        if (device.output &&
            std::find(m_outputPorts.begin(), m_outputPorts.end(), device.outputName) == m_outputPorts.end())
        {
            device.output.reset();
            device.outputName.clear();
        }
        if (device.controller && !device.output && !device.outputNotResponding && !device.outputFailed &&
            feedbackWanted(device.alias))
            openOutput(device);
        if (m_subsystemDead)
            return;
    }
}

namespace {

/** @brief A port name without the number some systems append ("nanoKONTROL2 1") and in/out words. */
std::string portStem(const std::string &name)
{
    std::string stem = lower(name);
    const auto space = stem.find_last_of(' ');
    if (space != std::string::npos && space + 1 < stem.size() &&
        std::all_of(stem.begin() + static_cast<std::ptrdiff_t>(space) + 1, stem.end(),
                    [](unsigned char c) { return std::isdigit(c) != 0; }))
        stem.erase(space);
    for (const char *word : {"midiin", "midiout", " in", " out"})
        if (auto at = stem.find(word); at != std::string::npos)
            stem.erase(at, std::strlen(word));
    return stem;
}

} // namespace

void MidiDevices::openOutput(Device &device)
{
    std::string match = m_feedback.count(device.alias) ? m_feedback.at(device.alias) : std::string();
    int index = -1;
    for (size_t i = 0; i < m_outputPorts.size() && index < 0; ++i)
    {
        const std::string &port = m_outputPorts[i];
        if (!match.empty() ? contains(port, match)
                           : (port == device.portName || portStem(port) == portStem(device.portName) ||
                              (!device.match.empty() && contains(port, device.match))))
            index = static_cast<int>(i);
    }
    if (index < 0)
        return; // tried again at the next scan

    auto controller = ivf::MidiController::createGuarded(m_timeout);
    if (!controller)
    {
        m_subsystemDead = true;
        m_status = "MIDI subsystem is not responding; MIDI is off for this session.";
        ivf::logWarning(m_status, "MidiDevices");
        return;
    }
    const std::string &portName = m_outputPorts[static_cast<size_t>(index)];
    switch (controller->openOutputPortGuarded(static_cast<unsigned int>(index), m_timeout))
    {
    case ivf::MidiOpenResult::Opened:
        device.output = std::move(controller);
        device.outputName = portName;
        ++m_outputRevision;
        ivf::logInfo("Opened MIDI output '" + portName + "' for feedback to " + device.alias, "MidiDevices");
        return;
    case ivf::MidiOpenResult::NotResponding:
        device.outputNotResponding = true;
        m_status = "MIDI output '" + portName + "' is not responding; it is left closed.";
        ivf::logWarning(m_status, "MidiDevices");
        return;
    case ivf::MidiOpenResult::Failed:
        device.outputFailed = true; // not tried every scan
        m_status = "Could not open MIDI output '" + portName + "': " + controller->lastError();
        ivf::logWarning(m_status, "MidiDevices");
        return;
    }
}

bool MidiDevices::send(const std::string &alias, const ivf::MidiMessage &message)
{
    bool sent = false;
    for (Device &device : m_devices)
        if (device.output && (alias.empty() || device.alias == alias))
            sent |= device.output->send(message);
    for (const auto &[name, receiver] : m_virtualOutputs)
    {
        if (receiver && (alias.empty() || name == alias))
        {
            receiver(message);
            sent = true;
        }
    }
    return sent;
}

void MidiDevices::setVirtualOutput(const std::string &alias, std::function<void(const ivf::MidiMessage &)> receiver)
{
    m_virtualOutputs[alias] = std::move(receiver);
    ++m_outputRevision;
}

void MidiDevices::removeVirtualOutput(const std::string &alias)
{
    m_virtualOutputs.erase(alias);
}

std::vector<DeviceMessage> MidiDevices::poll()
{
    std::vector<DeviceMessage> out;
    for (Device &device : m_devices)
    {
        if (!device.controller)
            continue;
        for (const ivf::MidiMessage &message : device.controller->poll())
            out.push_back(DeviceMessage{device.alias, message});
    }
    for (DeviceMessage &message : m_injected)
        out.push_back(std::move(message));
    m_injected.clear();

    for (const DeviceMessage &message : out)
        remember(message);
    return out;
}

void MidiDevices::inject(const std::string &device, const ivf::MidiMessage &message)
{
    m_injected.push_back(DeviceMessage{device, message});
}

void MidiDevices::remember(const DeviceMessage &message)
{
    if (m_recentLimit == 0)
        return;
    m_recent.push_back(message);
    while (m_recent.size() > m_recentLimit)
        m_recent.pop_front();
}

std::vector<MidiDevices::DeviceStatus> MidiDevices::devices() const
{
    std::vector<DeviceStatus> result;
    result.reserve(m_devices.size());
    for (const Device &device : m_devices)
        result.push_back(DeviceStatus{device.alias, device.match, device.portName, device.controller != nullptr,
                                      device.notResponding, device.outputName, feedbackWanted(device.alias)});
    return result;
}

} // namespace ivfmidi
