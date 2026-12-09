#include <ivfmidi/control_map.h>

#include <ivf/logger.h>
#include <ivf/property_inspectable.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace ivfmidi {

using ivf::MidiMessage;

namespace {

constexpr const char *kContext = "ControlMap";
constexpr const char *kParamTarget = "param";

/** @brief Name of the slot a binding drives: parameters with a component are "name[c]". */
std::string slotName(const Binding &binding)
{
    if (binding.kind == TargetKind::Param && binding.component >= 0)
        return binding.name + "[" + std::to_string(binding.component) + "]";
    return binding.name;
}

int slotComponent(const Binding &binding)
{
    return binding.kind == TargetKind::Param ? -1 : binding.component;
}

bool isNoteOn(const MidiMessage &message)
{
    return message.type == MidiMessage::NoteOn && message.data2 > 0;
}

/** @brief The encoding of a controller from the values it sent while being turned. */
Encoding detectEncoding(const std::vector<int> &values)
{
    // An absolute knob sends a run of different values; an encoder repeats a few step values
    const std::set<int> distinct(values.begin(), values.end());
    if (values.size() < 3 || distinct.size() > 3 || values.size() <= distinct.size())
        return Encoding::Absolute;

    auto all = [&](auto predicate) { return std::all_of(distinct.begin(), distinct.end(), predicate); };
    auto small = [](int v) { return v >= 1 && v <= 15; };
    if (all([](int v) { return v >= 49 && v <= 79 && v != 64; }))
        return Encoding::BinaryOffset;
    if (all([&](int v) { return small(v) || (v >= 113 && v <= 127); }))
        return Encoding::TwosComplement;
    if (all([&](int v) { return small(v) || (v >= 65 && v <= 79); }))
        return Encoding::SignMagnitude;
    return Encoding::Absolute;
}

} // namespace

ControlMap::ControlMap() : m_params(std::make_shared<ParameterSet>())
{
    m_targets.push_back(TargetInfo{kParamTarget, "Parameters", m_params});
}

ControlMap::~ControlMap() = default;

std::shared_ptr<ControlMap> ControlMap::create()
{
    return std::make_shared<ControlMap>();
}

// --- Targets ---------------------------------------------------------------------------------

void ControlMap::addTarget(const std::string &id, const std::string &label, TargetPtr target)
{
    auto it = std::find_if(m_targets.begin(), m_targets.end(), [&](const TargetInfo &t) { return t.id == id; });
    if (it != m_targets.end())
        *it = TargetInfo{id, label, std::move(target)};
    else
        m_targets.push_back(TargetInfo{id, label, std::move(target)});
    for (State &state : m_states)
        state.kind = -1;
}

void ControlMap::addTarget(const std::string &id, const std::string &label,
                           const std::shared_ptr<ivf::PropertyInspectable> &object)
{
    addTarget(id, label, PropertyTarget::create(object));
}

void ControlMap::addTarget(const std::string &id, const std::string &label, ivf::PropertyInspectable *object)
{
    addTarget(id, label, PropertyTarget::create(object));
}

void ControlMap::removeTarget(const std::string &id)
{
    std::erase_if(m_targets, [&](const TargetInfo &t) { return t.id == id; });
    for (State &state : m_states)
        state.kind = -1;
}

TargetPtr ControlMap::target(const std::string &id) const
{
    for (const TargetInfo &t : m_targets)
        if (t.id == id)
            return t.target;
    return nullptr;
}

// --- Named parameters ------------------------------------------------------------------------

float &ControlMap::param(const std::string &name, float min, float max, float initial)
{
    return m_params->add(name, min, max, initial);
}

float ControlMap::value(const std::string &name, float fallback) const
{
    return m_params->value(name, fallback);
}

// --- Callbacks -------------------------------------------------------------------------------

void ControlMap::onTrigger(const std::string &name, std::function<void(float)> callback)
{
    m_triggerCallbacks[name] = std::move(callback);
}

void ControlMap::onAction(const std::string &name, std::function<void(bool)> callback)
{
    m_actionCallbacks[name] = std::move(callback);
}

std::vector<std::string> ControlMap::names(TargetKind kind) const
{
    std::set<std::string> result;
    if (kind == TargetKind::Trigger)
        for (const auto &[name, callback] : m_triggerCallbacks)
            result.insert(name);
    if (kind == TargetKind::Action)
        for (const auto &[name, callback] : m_actionCallbacks)
            result.insert(name);
    for (const Binding &b : m_bindings)
        if (b.kind == kind)
            result.insert(b.name);
    return {result.begin(), result.end()};
}

// --- Bindings --------------------------------------------------------------------------------

void ControlMap::setBindings(std::vector<Binding> bindings)
{
    m_bindings = std::move(bindings);
    m_states.assign(m_bindings.size(), State{});
    m_modified = true;
    ++m_revision;
}

size_t ControlMap::addBinding(Binding binding)
{
    // Interactive changes keep one control per target and one target per control
    for (size_t i = m_bindings.size(); i-- > 0;)
    {
        if (m_bindings[i].source.sameControl(binding.source) || m_bindings[i].sameTarget(binding))
        {
            m_bindings.erase(m_bindings.begin() + static_cast<std::ptrdiff_t>(i));
            m_states.erase(m_states.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    m_bindings.push_back(std::move(binding));
    m_states.push_back(State{});
    m_modified = true;
    ++m_revision;
    return m_bindings.size() - 1;
}

void ControlMap::updateBinding(size_t index, Binding binding)
{
    if (index >= m_bindings.size())
        return;
    const bool retarget = !m_bindings[index].sameTarget(binding);
    m_bindings[index] = std::move(binding);
    if (retarget)
        m_states[index] = State{};
    m_states[index].kind = -1;
    m_states[index].position = -1.0f;
    m_modified = true;
    ++m_revision;
}

void ControlMap::removeBinding(size_t index)
{
    if (index >= m_bindings.size())
        return;
    m_bindings.erase(m_bindings.begin() + static_cast<std::ptrdiff_t>(index));
    m_states.erase(m_states.begin() + static_cast<std::ptrdiff_t>(index));
    m_modified = true;
    ++m_revision;
}

void ControlMap::removeBindings(TargetKind kind, const std::string &target, const std::string &name, int component)
{
    Binding probe;
    probe.kind = kind;
    probe.target = target;
    probe.name = name;
    probe.component = component;
    for (size_t i = m_bindings.size(); i-- > 0;)
        if (m_bindings[i].sameTarget(probe))
            removeBinding(i);
}

std::optional<size_t> ControlMap::findBinding(TargetKind kind, const std::string &target, const std::string &name,
                                              int component) const
{
    Binding probe;
    probe.kind = kind;
    probe.target = target;
    probe.name = name;
    probe.component = component;
    for (size_t i = 0; i < m_bindings.size(); ++i)
        if (m_bindings[i].sameTarget(probe))
            return i;
    return std::nullopt;
}

Target *ControlMap::resolve(const Binding &binding) const
{
    switch (binding.kind)
    {
    case TargetKind::Param:
        return m_params.get();
    case TargetKind::Property:
        for (const TargetInfo &t : m_targets)
            if (t.id == binding.target)
                return t.target && t.target->valid() ? t.target.get() : nullptr;
        return nullptr;
    case TargetKind::Trigger:
    case TargetKind::Action:
        return nullptr;
    }
    return nullptr;
}

std::optional<Slot> ControlMap::slotOf(const Binding &binding) const
{
    const Target *target = resolve(binding);
    if (!target)
        return std::nullopt;
    return target->slot(slotName(binding), slotComponent(binding));
}

std::optional<float> ControlMap::currentValue(const Binding &binding) const
{
    const Target *target = resolve(binding);
    if (!target)
        return std::nullopt;
    return target->read(slotName(binding), slotComponent(binding));
}

std::pair<float, float> ControlMap::range(const Binding &binding) const
{
    if (binding.response.hasRange)
        return {binding.response.min, binding.response.max};
    if (auto slot = slotOf(binding))
        return {slot->min, slot->max};
    return {0.0f, 1.0f};
}

bool ControlMap::targetAvailable(const Binding &binding) const
{
    switch (binding.kind)
    {
    case TargetKind::Trigger:
    case TargetKind::Action:
    case TargetKind::Param: // created when first written
        return true;
    case TargetKind::Property:
        return slotOf(binding).has_value();
    }
    return false;
}

// --- Files -----------------------------------------------------------------------------------

ivf::Result<void> ControlMap::loadFile(const std::filesystem::path &path)
{
    auto file = readBindingsFile(path);
    if (!file)
    {
        m_loadError = file.error().message;
        return std::unexpected(file.error());
    }
    m_loadError.clear();

    m_devicesPending = !file->devices.empty() || !m_fileDevices.empty();
    m_fileDevices = std::move(file->devices);
    setBindings(std::move(file->bindings));
    m_path = path;
    touchFileTime();
    m_modified = false;
    ivf::logInfo("Loaded " + std::to_string(m_bindings.size()) + " MIDI bindings from " + path.string(), kContext);
    return {};
}

ivf::Result<void> ControlMap::saveFile(const std::filesystem::path &path)
{
    const std::filesystem::path target = path.empty() ? m_path : path;
    if (target.empty())
        return ivf::makeError(ivf::ErrorCode::InvalidArgument, "No file to save the MIDI bindings to", kContext);

    auto written = writeBindingsFile(target, BindingsFile{m_fileDevices, m_bindings});
    if (!written)
        return written;
    m_path = target;
    touchFileTime();
    m_modified = false;
    ivf::logInfo("Saved " + std::to_string(m_bindings.size()) + " MIDI bindings to " + target.string(), kContext);
    return {};
}

void ControlMap::touchFileTime()
{
    std::error_code ec;
    m_fileTime = std::filesystem::last_write_time(m_path, ec);
}

bool ControlMap::reloadIfChanged()
{
    if (m_path.empty())
        return false;
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(m_path, ec);
    if (ec || time == m_fileTime)
        return false;
    m_fileTime = time; // a broken file is reported once, not every frame
    return loadFile(m_path).has_value();
}

void ControlMap::setFileDevices(std::map<std::string, std::string> devices)
{
    m_fileDevices = std::move(devices);
    m_devicesPending = true;
    m_modified = true;
}

// --- MIDI learn ------------------------------------------------------------------------------

void ControlMap::learn(LearnRequest request)
{
    m_learnRequest = std::move(request);
    m_learning = true;
    m_learnMessages.clear();
    m_learnTimer = 0.0;
    m_learnWaited = 0.0;
    m_learnReady = false;
}

void ControlMap::cancelLearn()
{
    m_learning = false;
    m_learnMessages.clear();
}

void ControlMap::setLearnWindow(double seconds)
{
    m_learnWindow = std::max(seconds, 0.0);
}

void ControlMap::setLearnTimeout(double seconds)
{
    m_learnTimeout = std::max(seconds, 0.0);
}

void ControlMap::learnMessage(const std::string &device, const MidiMessage &message)
{
    if (message.type == MidiMessage::Other || message.type == MidiMessage::NoteOff ||
        (message.type == MidiMessage::NoteOn && message.data2 == 0))
        return;
    if (!m_learnMessages.empty())
    {
        // Only the control that moved first (same device and channel)
        const DeviceMessage &first = m_learnMessages.front();
        if (first.device != device || first.message.channel != message.channel)
            return;
    }
    m_learnMessages.push_back(DeviceMessage{device, message});

    // Pads, keys and program changes are known from their first message
    const MidiMessage &first = m_learnMessages.front().message;
    if (first.type == MidiMessage::NoteOn || first.type == MidiMessage::ProgramChange)
        m_learnReady = true;
}

void ControlMap::finishLearn()
{
    const DeviceMessage first = m_learnMessages.front();
    const bool buttonTarget =
        m_learnRequest.kind == TargetKind::Trigger || m_learnRequest.kind == TargetKind::Action;

    Source source;
    source.device = first.device;
    source.channel = first.message.channel;
    switch (first.message.type)
    {
    case MidiMessage::NoteOn:
        source.type = SourceType::Note;
        source.number = first.message.data1;
        break;
    case MidiMessage::PolyPressure:
        source.type = SourceType::PolyPressure;
        source.number = first.message.data1;
        break;
    case MidiMessage::PitchBend:
        source.type = SourceType::PitchBend;
        break;
    case MidiMessage::ChannelPressure:
        source.type = SourceType::ChannelPressure;
        break;
    case MidiMessage::ProgramChange:
        source.type = SourceType::ProgramChange;
        break;
    case MidiMessage::ControlChange: {
        const int cc = first.message.data1;
        std::set<int> controllers;
        std::vector<int> values;
        for (const DeviceMessage &m : m_learnMessages)
        {
            if (m.message.type != MidiMessage::ControlChange)
                continue;
            controllers.insert(m.message.data1);
            if (m.message.data1 == cc)
                values.push_back(m.message.data2);
        }
        const int msb = cc < 32 ? cc : cc - 32;
        if (cc < 64 && controllers.count(msb) && controllers.count(msb + 32))
        {
            source.type = SourceType::ControlChange14;
            source.number = msb;
        }
        else
        {
            source.type = SourceType::ControlChange;
            source.number = cc;
            if (!buttonTarget)
                source.encoding = detectEncoding(values);
        }
        break;
    }
    default:
        return;
    }

    Binding binding;
    binding.source = source;
    binding.kind = m_learnRequest.kind;
    binding.target = m_learnRequest.kind == TargetKind::Property ? m_learnRequest.target : std::string();
    binding.name = m_learnRequest.name;
    binding.component = m_learnRequest.component;

    // A pad on a switch toggles it
    if (source.type == SourceType::Note && !buttonTarget)
    {
        if (auto slot = slotOf(binding); slot && slot->kind == ValueKind::Bool)
            binding.response.button = ButtonMode::Toggle;
    }

    m_learning = false;
    m_learnMessages.clear();
    const std::string what = binding.describeTarget();
    const std::string control = binding.source.describe();
    const size_t index = addBinding(std::move(binding));
    ivf::logInfo("Learned " + control + " -> " + what, kContext);

    ControlEvent event;
    event.type = ControlEvent::Type::Learned;
    event.name = what;
    event.device = first.device;
    event.binding = index;
    m_events.push_back(std::move(event));
}

// --- Messages --------------------------------------------------------------------------------

void ControlMap::handleMessage(const std::string &device, const MidiMessage &message)
{
    if (m_learning)
    {
        learnMessage(device, message);
        return;
    }
    for (size_t i = 0; i < m_bindings.size(); ++i)
    {
        // A property that is not registered (yet) has no range to map to: the control waits
        if (m_bindings[i].source.matches(device, message) && targetAvailable(m_bindings[i]))
            apply(i, device, message);
    }
}

void ControlMap::apply(size_t index, const std::string &device, const MidiMessage &message)
{
    const Binding &binding = m_bindings[index];
    State &state = m_states[index];
    const Source &source = binding.source;

    if (source.type == SourceType::Note)
    {
        press(index, device, static_cast<float>(message.data2) / 127.0f, isNoteOn(message));
        return;
    }

    float position = 0.0f;
    switch (source.type)
    {
    case SourceType::ControlChange:
        if (source.encoding != Encoding::Absolute && !binding.isButton())
        {
            if (binding.kind != TargetKind::Property && binding.kind != TargetKind::Param)
                return;
            const auto [min, max] = range(binding);
            const float span = max - min;
            const auto current = currentValue(binding);
            const bool changedElsewhere =
                current && state.hasWritten && std::abs(*current - state.written) > 1e-6f * std::max(1.0f, std::abs(span));
            if (state.position < 0.0f || changedElsewhere)
                state.position = current && span != 0.0f ? binding.response.unshape((*current - min) / span) : 0.0f;
            const int steps = relativeStep(source.encoding, message.data2);
            state.position = std::clamp(state.position + static_cast<float>(steps) * binding.response.sensitivity,
                                        0.0f, 1.0f);
            const float value = binding.response.quantise(min + span * binding.response.shape(state.position), min);
            if (!state.active)
                state.value = current.value_or(value); // smooth in from where the target is
            state.active = true;
            state.armed = false;
            state.target = value;
            return;
        }
        position = static_cast<float>(message.data2) / 127.0f;
        break;
    case SourceType::ControlChange14:
        if (message.data1 == source.number)
        {
            state.msb = message.data2;
            state.lsb = 0; // a new high byte starts a new value
        }
        else
        {
            state.lsb = message.data2;
        }
        position = static_cast<float>((state.msb << 7) | state.lsb) / 16383.0f;
        break;
    case SourceType::PitchBend:
        position = static_cast<float>(message.value14()) / 16383.0f;
        break;
    case SourceType::ChannelPressure:
    case SourceType::ProgramChange:
        position = static_cast<float>(message.data1) / 127.0f;
        break;
    case SourceType::PolyPressure:
        position = static_cast<float>(message.data2) / 127.0f;
        break;
    case SourceType::Note:
        break;
    }

    if (binding.isButton())
    {
        // A button sending 127 when pressed and 0 when released
        const bool down = position >= 0.5f;
        if (down != state.buttonDown)
        {
            state.buttonDown = down;
            press(index, device, 1.0f, down);
        }
        return;
    }

    if (binding.kind != TargetKind::Property && binding.kind != TargetKind::Param)
        return;
    const auto [min, max] = range(binding);
    setTarget(index, binding.response.quantise(min + (max - min) * binding.response.shape(position), min));
}

void ControlMap::setTarget(size_t index, float value)
{
    const Binding &binding = m_bindings[index];
    State &state = m_states[index];
    state.target = value;
    if (state.active)
        return;

    const auto current = currentValue(binding);
    if (binding.response.pickup && current)
    {
        // Take over only once the control reaches the value in effect, so nothing jumps
        const auto [min, max] = range(binding);
        const float tolerance = 0.02f * std::abs(max - min);
        if (!state.armed)
        {
            state.armed = true;
            state.armedFrom = value;
        }
        const bool crossed = (state.armedFrom - *current) * (value - *current) <= 0.0f;
        if (!crossed && std::abs(value - *current) > tolerance)
            return;
    }

    state.active = true;
    state.armed = false;
    state.value = value;
}

void ControlMap::press(size_t index, const std::string &device, float velocity, bool down)
{
    const Binding &binding = m_bindings[index];
    State &state = m_states[index];

    ControlEvent event;
    event.name = binding.name;
    event.device = device;
    event.binding = index;

    switch (binding.kind)
    {
    case TargetKind::Property:
    case TargetKind::Param: {
        const auto [min, max] = range(binding);
        const auto current = currentValue(binding);
        if (!state.active && binding.response.button == ButtonMode::Toggle)
            state.on = current && *current >= 0.5f * (min + max); // start from the switch's position
        if (binding.response.button == ButtonMode::Toggle)
        {
            if (!down)
                return;
            state.on = !state.on;
        }
        else
        {
            state.on = down;
        }
        const float pressed = binding.response.velocity
                                  ? min + (max - min) * binding.response.shape(velocity)
                                  : max;
        if (!state.active)
        {
            state.active = true;
            state.armed = false;
            state.value = current.value_or(min); // smooth in from the value in effect
        }
        state.target = state.on ? pressed : min;
        return;
    }
    case TargetKind::Trigger:
        if (!down)
            return;
        event.type = ControlEvent::Type::Trigger;
        event.value = velocity;
        break;
    case TargetKind::Action:
        event.type = ControlEvent::Type::Action;
        if (binding.response.button == ButtonMode::Toggle)
        {
            if (!down)
                return;
            state.on = !state.on;
            event.pressed = state.on;
            event.toggle = true;
        }
        else
        {
            event.value = velocity;
            event.pressed = down;
        }
        break;
    }
    m_events.push_back(std::move(event));
}

std::vector<ControlEvent> ControlMap::update(double dt)
{
    if (m_learning && !m_learnMessages.empty())
    {
        m_learnTimer += dt;
        if (m_learnReady || m_learnTimer >= m_learnWindow)
            finishLearn();
    }
    else if (m_learning && m_learnTimeout > 0.0)
    {
        m_learnWaited += dt;
        if (m_learnWaited >= m_learnTimeout)
        {
            Binding probe;
            probe.kind = m_learnRequest.kind;
            probe.target = m_learnRequest.target;
            probe.name = m_learnRequest.name;
            probe.component = m_learnRequest.component;
            ControlEvent event;
            event.type = ControlEvent::Type::LearnTimedOut;
            event.name = probe.describeTarget();
            ivf::logInfo("MIDI learn for " + event.name + " timed out: no control moved", kContext);
            m_events.push_back(std::move(event));
            cancelLearn();
        }
    }

    for (size_t i = 0; i < m_bindings.size(); ++i)
    {
        const Binding &binding = m_bindings[i];
        State &state = m_states[i];
        if (!state.active || (binding.kind != TargetKind::Property && binding.kind != TargetKind::Param))
            continue;

        if (binding.kind == TargetKind::Param && !m_params->has(slotName(binding)))
        {
            // Parameters named only in a bindings file appear when first moved
            const auto [min, max] = range(binding);
            m_params->add(slotName(binding), min, max, state.value);
            state.kind = -1;
        }
        if (state.kind < 0)
        {
            const auto slot = slotOf(binding);
            if (!slot)
                continue; // the target is not (or no longer) registered
            state.kind = static_cast<int>(slot->kind);
        }

        const float smoothing = binding.response.smoothing;
        if (smoothing <= 0.0f || state.kind == static_cast<int>(ValueKind::Bool))
            state.value = state.target;
        else
            state.value += (state.target - state.value) * static_cast<float>(1.0 - std::exp(-dt / smoothing));

        const auto [min, max] = range(binding);
        const float epsilon = 1e-6f * std::max(1.0f, std::abs(max - min));
        if (state.hasWritten && std::abs(state.value - state.written) <= epsilon)
            continue;
        Target *target = resolve(binding);
        if (target && target->write(slotName(binding), slotComponent(binding), state.value))
        {
            state.written = state.value;
            state.hasWritten = true;
        }
    }

    std::vector<ControlEvent> events;
    events.swap(m_events);
    for (const ControlEvent &event : events)
    {
        if (event.type == ControlEvent::Type::Trigger)
        {
            if (auto it = m_triggerCallbacks.find(event.name); it != m_triggerCallbacks.end() && it->second)
                it->second(event.value);
        }
        else if (event.type == ControlEvent::Type::Action)
        {
            if (auto it = m_actionCallbacks.find(event.name); it != m_actionCallbacks.end() && it->second)
                it->second(event.pressed);
        }
    }
    return events;
}

std::vector<ControlEvent> ControlMap::update(double dt, MidiDevices &devices,
                                             const std::function<void(const DeviceMessage &)> &observer)
{
    if (m_devicesPending)
    {
        devices.setDevices(m_fileDevices);
        m_devicesPending = false;
    }
    devices.update(dt);
    for (const DeviceMessage &m : devices.poll())
    {
        if (observer)
            observer(m);
        handleMessage(m.device, m.message);
    }
    return update(dt);
}

float ControlMap::bindingValue(size_t index) const
{
    return index < m_states.size() ? m_states[index].value : 0.0f;
}

bool ControlMap::bindingActive(size_t index) const
{
    return index < m_states.size() && m_states[index].active;
}

void ControlMap::release()
{
    for (size_t i = 0; i < m_states.size(); ++i)
        release(i);
}

void ControlMap::release(size_t index)
{
    if (index >= m_states.size())
        return;
    State &state = m_states[index];
    state.active = false;
    state.armed = false;
    state.on = false;
    state.position = -1.0f;
}

} // namespace ivfmidi
