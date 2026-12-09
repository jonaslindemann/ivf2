#include <ivfmusic/live_controls.h>

#include <ivf/logger.h>

#include <algorithm>

using ivf::MidiMessage;

namespace ivfmusic {

namespace {

constexpr size_t kRecentMessages = 32;

ivfmidi::Binding toMidi(const LiveBinding &live)
{
    ivfmidi::Binding b;
    b.source.type = live.cc >= 0 ? ivfmidi::SourceType::ControlChange : ivfmidi::SourceType::Note;
    b.source.number = live.cc >= 0 ? live.cc : live.note;
    b.source.device = live.device;
    b.source.channel = live.channel;

    switch (live.target)
    {
    case LiveBinding::Target::Param:
        b.kind = ivfmidi::TargetKind::Param;
        break;
    case LiveBinding::Target::Trigger:
        b.kind = ivfmidi::TargetKind::Trigger;
        break;
    case LiveBinding::Target::Action:
        b.kind = ivfmidi::TargetKind::Action;
        break;
    }
    b.name = live.name;
    b.component = live.component;
    switch (live.mode)
    {
    case LiveBinding::Mode::Override:
        b.mode = ivfmidi::CombineMode::Override;
        break;
    case LiveBinding::Mode::Offset:
        b.mode = ivfmidi::CombineMode::Offset;
        break;
    case LiveBinding::Mode::Scale:
        b.mode = ivfmidi::CombineMode::Scale;
        break;
    }

    ivfmidi::Response &r = b.response;
    r.hasRange = true;
    r.min = live.min;
    r.max = live.max;
    r.smoothing = live.smoothing;
    r.pickup = live.pickup;
    r.velocity = live.velocity;
    r.button = live.toggle ? ivfmidi::ButtonMode::Toggle : ivfmidi::ButtonMode::Continuous;
    return b;
}

LiveBinding fromMidi(const ivfmidi::Binding &b)
{
    LiveBinding live;
    live.device = b.source.device;
    live.channel = b.source.channel;
    if (b.source.type == ivfmidi::SourceType::Note)
        live.note = b.source.number;
    else
        live.cc = b.source.number;

    switch (b.kind)
    {
    case ivfmidi::TargetKind::Property:
        live.target = LiveBinding::Target::Param;
        live.name = b.target + "/" + b.name; // matches no parameter: not applied
        break;
    case ivfmidi::TargetKind::Param:
        live.target = LiveBinding::Target::Param;
        live.name = b.name;
        break;
    case ivfmidi::TargetKind::Trigger:
        live.target = LiveBinding::Target::Trigger;
        live.name = b.name;
        break;
    case ivfmidi::TargetKind::Action:
        live.target = LiveBinding::Target::Action;
        live.name = b.name;
        break;
    }
    switch (b.mode)
    {
    case ivfmidi::CombineMode::Override:
        live.mode = LiveBinding::Mode::Override;
        break;
    case ivfmidi::CombineMode::Offset:
        live.mode = LiveBinding::Mode::Offset;
        break;
    case ivfmidi::CombineMode::Scale:
        live.mode = LiveBinding::Mode::Scale;
        break;
    }
    live.min = b.response.hasRange ? b.response.min : 0.0f;
    live.max = b.response.hasRange ? b.response.max : 1.0f;
    live.component = b.component;
    live.smoothing = b.response.smoothing;
    live.pickup = b.response.pickup;
    live.toggle = b.response.button == ivfmidi::ButtonMode::Toggle;
    live.velocity = b.response.velocity;
    return live;
}

} // namespace

LiveControls::LiveControls() : m_map(ivfmidi::ControlMap::create()), m_midiDevices(ivfmidi::MidiDevices::create())
{
}

LiveControls::~LiveControls() = default;

void LiveControls::attach(ivfmidi::ControlMapPtr map, std::shared_ptr<ivfmidi::MidiDevices> devices)
{
    if (!map || !devices)
        return;
    m_map = std::move(map);
    m_midiDevices = std::move(devices);
    m_attached = true;
    m_revision = static_cast<size_t>(-1);
}

std::vector<LiveEvent> LiveControls::events(const std::vector<ivfmidi::ControlEvent> &events)
{
    std::vector<LiveEvent> result;
    for (const ivfmidi::ControlEvent &e : events)
    {
        if (e.type == ivfmidi::ControlEvent::Type::Trigger)
            result.push_back(LiveEvent{LiveBinding::Target::Trigger, e.name, e.value, true, false});
        else if (e.type == ivfmidi::ControlEvent::Type::Action)
            result.push_back(LiveEvent{LiveBinding::Target::Action, e.name, e.value, e.pressed, e.toggle});
    }
    return result;
}

bool LiveControls::loadFile(const std::string &path, std::string *error)
{
    auto loaded = m_map->loadFile(path);
    if (!loaded)
    {
        if (error)
            *error = loaded.error().message;
        return false;
    }
    return true;
}

bool LiveControls::reloadIfChanged(std::string * /*error*/)
{
    return m_map->reloadIfChanged(); // errors are logged by ivfmidi
}

const std::string &LiveControls::path() const
{
    m_pathText = m_map->path().string();
    return m_pathText;
}

void LiveControls::setBindings(std::vector<LiveBinding> bindings)
{
    std::vector<ivfmidi::Binding> converted;
    converted.reserve(bindings.size());
    for (const LiveBinding &b : bindings)
        converted.push_back(toMidi(b));
    m_map->setBindings(std::move(converted));
}

const std::vector<LiveBinding> &LiveControls::bindings() const
{
    syncBindings();
    return m_bindings;
}

void LiveControls::syncBindings() const
{
    if (m_revision == m_map->revision())
        return;
    m_revision = m_map->revision();
    m_bindings.clear();
    for (const ivfmidi::Binding &b : m_map->bindings())
        m_bindings.push_back(fromMidi(b));
}

void LiveControls::setDevices(std::map<std::string, std::string> devices)
{
    if (devices != m_map->fileDevices())
        m_map->setFileDevices(std::move(devices));
}

std::vector<LiveEvent> LiveControls::update(double dt)
{
    if (m_attached)
        return {};
    return events(m_map->update(dt, *m_midiDevices, [this](const ivfmidi::DeviceMessage &m) {
        m_recent.push_back(LiveMessage{m.device, m.message});
        while (m_recent.size() > kRecentMessages)
            m_recent.pop_front();
    }));
}

void LiveControls::handleMessage(const std::string &device, const MidiMessage &message)
{
    m_recent.push_back(LiveMessage{device, message});
    while (m_recent.size() > kRecentMessages)
        m_recent.pop_front();
    m_map->handleMessage(device, message);
}

std::string LiveControls::slotName(std::string_view name, int component, int components)
{
    if (component < 0 || components <= 1)
        return std::string(name);
    return std::string(name) + "[" + std::to_string(component) + "]";
}

glm::vec4 LiveControls::apply(std::string_view name, glm::vec4 base, int components) const
{
    components = std::clamp(components, 1, 4);
    const glm::vec4 automation = base;
    bool overridden[4] = {false, false, false, false};

    const auto &bindings = m_map->bindings();
    for (size_t i = 0; i < bindings.size(); ++i)
    {
        const ivfmidi::Binding &binding = bindings[i];
        if (binding.kind != ivfmidi::TargetKind::Param || binding.name != name || binding.component >= components ||
            !m_map->bindingActive(i))
            continue;

        const float value = m_map->bindingValue(i);
        const int first = binding.component >= 0 ? binding.component : 0;
        const int last = binding.component >= 0 ? binding.component : components - 1;
        for (int c = first; c <= last; ++c)
        {
            switch (binding.mode)
            {
            case ivfmidi::CombineMode::Override:
                base[c] = value;
                overridden[c] = true;
                break;
            case ivfmidi::CombineMode::Offset:
                base[c] += value;
                break;
            case ivfmidi::CombineMode::Scale:
                base[c] *= value;
                break;
            }
        }
    }

    // The scene's parameters in the map, with the automation's values: the panel lists them
    // (MIDI learn), and overrides with pickup take over from them. An active override owns its
    // parameter.
    ivfmidi::ParameterSet &params = m_map->params();
    for (int c = 0; c < components; ++c)
    {
        const std::string slot = slotName(name, c, components);
        if (!params.has(slot))
            params.add(slot, std::min(0.0f, automation[c]), std::max(1.0f, automation[c]), automation[c]);
        else if (!overridden[c])
            params.write(slot, -1, automation[c]);
    }
    return base;
}

bool LiveControls::active(std::string_view name) const
{
    const auto &bindings = m_map->bindings();
    for (size_t i = 0; i < bindings.size(); ++i)
        if (bindings[i].kind == ivfmidi::TargetKind::Param && bindings[i].name == name && m_map->bindingActive(i))
            return true;
    return false;
}

std::vector<std::string> LiveControls::activeParams() const
{
    std::vector<std::string> names;
    const auto &bindings = m_map->bindings();
    for (size_t i = 0; i < bindings.size(); ++i)
        if (bindings[i].kind == ivfmidi::TargetKind::Param && m_map->bindingActive(i) &&
            std::find(names.begin(), names.end(), bindings[i].name) == names.end())
            names.push_back(bindings[i].name);
    return names;
}

void LiveControls::release()
{
    const auto &bindings = m_map->bindings();
    for (size_t i = 0; i < bindings.size(); ++i)
        if (bindings[i].kind == ivfmidi::TargetKind::Param)
            m_map->release(i);
}

void LiveControls::release(std::string_view name)
{
    const auto &bindings = m_map->bindings();
    for (size_t i = 0; i < bindings.size(); ++i)
        if (bindings[i].kind == ivfmidi::TargetKind::Param && bindings[i].name == name)
            m_map->release(i);
}

void LiveControls::closeDevices()
{
    m_midiDevices->closeAll();
}

std::vector<LiveControls::DeviceStatus> LiveControls::devices() const
{
    std::vector<DeviceStatus> result;
    for (const auto &device : m_midiDevices->devices())
        result.push_back(DeviceStatus{device.alias, device.match, device.portName});
    return result;
}

std::vector<std::string> LiveControls::ports() const
{
    return m_midiDevices->ports();
}

float LiveControls::bindingValue(size_t index) const
{
    return m_map->bindingValue(index);
}

bool LiveControls::bindingActive(size_t index) const
{
    return m_map->bindingActive(index);
}

} // namespace ivfmusic
