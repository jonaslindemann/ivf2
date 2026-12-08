#include <ivfmidi/midi_devices.h>

#include <ivf/logger.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>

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
        m_devices.push_back(Device{alias, match, {}, nullptr, false});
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

        Device device{name, {}, {}, nullptr, false};
        openDevice(device, static_cast<unsigned int>(i));
        if (device.controller || device.notResponding)
            m_devices.push_back(std::move(device));
        if (m_subsystemDead)
            return;
    }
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
                                      device.notResponding});
    return result;
}

} // namespace ivfmidi
