#include <ivfmidi/midi_panel.h>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <deque>
#include <set>

namespace ivfmidi {

using ivf::MidiMessage;

namespace {

const ImVec4 kWarn{1.0f, 0.8f, 0.4f, 1.0f};
const ImVec4 kGood{0.5f, 0.9f, 0.5f, 1.0f};
const ImVec4 kListen{1.0f, 0.55f, 0.2f, 1.0f};

std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string describeMessage(const MidiMessage &m)
{
    char text[64];
    switch (m.type)
    {
    case MidiMessage::NoteOn:
        std::snprintf(text, sizeof(text), "note on   %3d  vel %3d", m.data1, m.data2);
        break;
    case MidiMessage::NoteOff:
        std::snprintf(text, sizeof(text), "note off  %3d", m.data1);
        break;
    case MidiMessage::ControlChange:
        std::snprintf(text, sizeof(text), "CC        %3d  val %3d", m.data1, m.data2);
        break;
    case MidiMessage::PitchBend:
        std::snprintf(text, sizeof(text), "pitch bend     %5d", m.value14());
        break;
    case MidiMessage::PolyPressure:
        std::snprintf(text, sizeof(text), "note pres %3d  val %3d", m.data1, m.data2);
        break;
    case MidiMessage::ChannelPressure:
        std::snprintf(text, sizeof(text), "pressure       %3d", m.data1);
        break;
    case MidiMessage::ProgramChange:
        std::snprintf(text, sizeof(text), "program        %3d", m.data1);
        break;
    default:
        std::snprintf(text, sizeof(text), "status 0x%02X", m.status);
        break;
    }
    return text;
}

std::pair<std::string, int> splitParam(const std::string &name)
{
    const auto open = name.rfind('[');
    if (open == std::string::npos || name.size() < open + 3 || name.back() != ']')
        return {name, -1};
    const std::string digits = name.substr(open + 1, name.size() - open - 2);
    if (digits.size() != 1 || digits[0] < '0' || digits[0] > '3')
        return {name, -1};
    return {name.substr(0, open), digits[0] - '0'};
}

template <typename E, size_t N> bool enumCombo(const char *label, E &value, const std::array<const char *, N> &names)
{
    int current = static_cast<int>(value);
    bool changed = false;
    if (ImGui::BeginCombo(label, names[static_cast<size_t>(current)]))
    {
        for (size_t i = 0; i < N; ++i)
        {
            if (ImGui::Selectable(names[i], static_cast<int>(i) == current))
            {
                value = static_cast<E>(i);
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

} // namespace

MidiPanel::MidiPanel(std::shared_ptr<ControlMap> map, std::shared_ptr<MidiDevices> devices)
    : ivfui::UiWindow("MIDI"), m_map(std::move(map)), m_devices(std::move(devices))
{
    setPlacement(ivfui::PanelPlacement::TopRight, 4);
    setSize(430, 560);
}

std::shared_ptr<MidiPanel> MidiPanel::create(std::shared_ptr<ControlMap> map, std::shared_ptr<MidiDevices> devices)
{
    return std::make_shared<MidiPanel>(std::move(map), std::move(devices));
}

void MidiPanel::setRecorder(MidiRecorder *recorder, std::filesystem::path path)
{
    m_recorder = recorder;
    m_recordPath = std::move(path);
}

void MidiPanel::doDraw()
{
    if (!m_map)
        return;

    if (m_map->learning())
    {
        const LearnRequest &r = m_map->learnRequest();
        Binding probe;
        probe.kind = r.kind;
        probe.target = r.target;
        probe.name = r.name;
        probe.component = r.component;
        ImGui::TextColored(kListen, "Move a control for %s", probe.describeTarget().c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Cancel"))
            m_map->cancelLearn();
    }

    const float footer = ImGui::GetFrameHeightWithSpacing() * 2.0f + ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::BeginTabBar("##midiTabs"))
    {
        if (ImGui::BeginTabItem("Controls"))
        {
            ImGui::BeginChild("##controls", ImVec2(0, -footer));
            drawControls();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Devices"))
        {
            ImGui::BeginChild("##devices", ImVec2(0, -footer));
            drawDevices();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Monitor"))
        {
            ImGui::BeginChild("##monitor", ImVec2(0, -footer));
            drawMonitor();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    drawFooter();
}

void MidiPanel::drawSlotRow(TargetKind kind, const std::string &targetId, const std::string &name, int component,
                            const std::string &label, std::optional<float> value)
{
    ImGui::PushID((targetId + "/" + name + "/" + std::to_string(component)).c_str());
    const auto index = m_map->findBinding(kind, targetId, name, component);
    const LearnRequest &request = m_map->learnRequest();
    const bool listening = m_map->learning() && request.kind == kind &&
                           (kind != TargetKind::Property || request.target == targetId) && request.name == name &&
                           request.component == component;

    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(label.c_str());
    if (value)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%.3g", static_cast<double>(*value));
    }

    ImGui::TableNextColumn();
    if (listening)
        ImGui::TextColored(kListen, "listening...");
    else if (index)
    {
        const Binding &b = m_map->bindings()[*index];
        if (m_map->bindingActive(*index))
            ImGui::TextColored(kGood, "%s", b.source.describe().c_str());
        else
            ImGui::TextUnformatted(b.source.describe().c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(m_map->bindingActive(*index) ? "In effect" : "Not moved yet");
    }
    else
        ImGui::TextDisabled("-");

    ImGui::TableNextColumn();
    if (listening)
    {
        if (ImGui::SmallButton("Cancel"))
            m_map->cancelLearn();
    }
    else if (ImGui::SmallButton("Learn"))
    {
        m_map->learn(LearnRequest{kind, kind == TargetKind::Property ? targetId : std::string(), name, component});
    }
    if (index)
    {
        ImGui::SameLine();
        if (ImGui::SmallButton("Edit"))
            ImGui::OpenPopup("##edit");
        ImGui::SameLine();
        bool cleared = false;
        if (ImGui::SmallButton("x"))
        {
            m_map->removeBinding(*index);
            cleared = true;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Clear the binding");
        if (!cleared && ImGui::BeginPopup("##edit"))
        {
            drawBindingEditor(*index);
            ImGui::EndPopup();
        }
    }
    ImGui::PopID();
}

void MidiPanel::drawBindingEditor(size_t index)
{
    Binding b = m_map->bindings()[index];
    Response &r = b.response;
    bool changed = false;

    ImGui::TextDisabled("%s", b.describeTarget().c_str());
    ImGui::Text("Control: %s", b.source.describe().c_str());
    ImGui::Separator();
    ImGui::PushItemWidth(200.0f);

    // The control
    std::set<std::string> aliases{b.source.device};
    for (const auto &[alias, match] : m_map->fileDevices())
        aliases.insert(alias);
    if (m_devices)
        for (const auto &d : m_devices->devices())
            aliases.insert(d.alias);
    for (const auto &m : m_devices ? m_devices->recentMessages() : std::deque<DeviceMessage>{})
        aliases.insert(m.device);
    if (ImGui::BeginCombo("Device", b.source.device.empty() ? "any" : b.source.device.c_str()))
    {
        for (const std::string &alias : aliases)
        {
            if (ImGui::Selectable(alias.empty() ? "any" : alias.c_str(), alias == b.source.device))
            {
                b.source.device = alias;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    int channel = b.source.channel + 1;
    if (ImGui::SliderInt("Channel", &channel, 0, 16, channel == 0 ? "any" : "%d"))
    {
        b.source.channel = channel - 1;
        changed = true;
    }
    if (b.source.type == SourceType::ControlChange)
        changed |= enumCombo("Encoding", b.source.encoding,
                             std::array{"absolute", "relative (two's complement)", "relative (binary offset)",
                                        "relative (sign-magnitude)"});

    ImGui::Separator();
    // The response
    const auto [min, max] = m_map->range(b);
    if (ImGui::Checkbox("Own range", &r.hasRange))
    {
        r.min = min;
        r.max = max;
        changed = true;
    }
    if (r.hasRange)
    {
        float range[2] = {r.min, r.max};
        if (ImGui::DragFloat2("Range", range, 0.01f * std::max(std::abs(max - min), 0.01f)))
        {
            r.min = range[0];
            r.max = range[1];
            changed = true;
        }
    }
    else
        ImGui::TextDisabled("Range %.3g - %.3g (the target's)", static_cast<double>(min), static_cast<double>(max));

    changed |= enumCombo("Curve", r.curve, std::array{"linear", "exponential", "logarithmic", "power"});
    if (r.curve != Curve::Linear)
        changed |= ImGui::SliderFloat("Exponent", &r.exponent, 0.1f, 8.0f, "%.2f");
    changed |= ImGui::Checkbox("Invert", &r.invert);
    changed |= ImGui::SliderFloat("Smoothing", &r.smoothing, 0.0f, 1.0f, "%.2f s");
    changed |= ImGui::Checkbox("Pickup", &r.pickup);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Take over only when the control passes the current value");
    if (b.kind == TargetKind::Property || b.kind == TargetKind::Param || b.kind == TargetKind::Action)
        changed |= enumCombo("Button", r.button, std::array{"continuous", "momentary", "toggle"});
    changed |= ImGui::Checkbox("Velocity", &r.velocity);
    if (ImGui::DragFloat("Step", &r.step, 0.01f, 0.0f, 1000.0f, r.step > 0.0f ? "%.3g" : "off"))
        changed = true;
    if (b.source.encoding != Encoding::Absolute)
        changed |= ImGui::SliderFloat("Sensitivity", &r.sensitivity, 0.001f, 0.1f, "%.4f",
                                      ImGuiSliderFlags_Logarithmic);
    ImGui::PopItemWidth();

    if (changed)
        m_map->updateBinding(index, b);
}

void MidiPanel::drawControls()
{
    char filter[64];
    std::snprintf(filter, sizeof(filter), "%s", m_filter.c_str());
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputTextWithHint("##filter", "Filter", filter, sizeof(filter)))
        m_filter = filter;
    const std::string wanted = lower(m_filter);
    auto shown = [&](const std::string &text) { return wanted.empty() || lower(text).find(wanted) != std::string::npos; };

    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
    auto beginTable = [&](const char *id) {
        if (!ImGui::BeginTable(id, 3, flags))
            return false;
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("##buttons", ImGuiTableColumnFlags_WidthFixed, 110.0f);
        return true;
    };

    for (const ControlMap::TargetInfo &info : m_map->targets())
    {
        if (!info.target || !info.target->valid())
            continue;
        const auto slots = info.target->slots();
        const bool isParams = info.id == "param";
        if (isParams && slots.empty())
            continue;
        std::vector<const Slot *> visible;
        for (const Slot &s : slots)
            if (shown(info.label + " " + s.label))
                visible.push_back(&s);
        if (visible.empty())
            continue;

        const std::string header = info.label + "##" + info.id;
        if (!ImGui::CollapsingHeader(header.c_str(), wanted.empty() ? 0 : ImGuiTreeNodeFlags_DefaultOpen))
            continue;
        if (beginTable(("##t" + info.id).c_str()))
        {
            std::string category;
            for (const Slot *s : visible)
            {
                if (s->category != category && !isParams)
                {
                    category = s->category;
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%s", category.c_str());
                }
                if (isParams)
                {
                    // "color[1]" is the parameter "color" with component 1 (control_map.h)
                    auto [name, component] = splitParam(s->name);
                    drawSlotRow(TargetKind::Param, {}, name, component, s->label, info.target->read(s->name, -1));
                }
                else
                    drawSlotRow(TargetKind::Property, info.id, s->name, s->component, s->label,
                                info.target->read(s->name, s->component));
            }
            ImGui::EndTable();
        }
    }

    for (TargetKind kind : {TargetKind::Trigger, TargetKind::Action})
    {
        const auto names = m_map->names(kind);
        if (names.empty())
            continue;
        if (!ImGui::CollapsingHeader(kind == TargetKind::Trigger ? "Triggers" : "Actions",
                                     ImGuiTreeNodeFlags_DefaultOpen))
            continue;
        if (beginTable(kind == TargetKind::Trigger ? "##triggers" : "##actions"))
        {
            for (const std::string &name : names)
                if (shown(name))
                    drawSlotRow(kind, {}, name, -1, name, std::nullopt);
            ImGui::EndTable();
        }
    }

    // Bindings whose target is not registered (yet): kept, and shown so they can be cleared
    std::vector<size_t> missing;
    for (size_t i = 0; i < m_map->bindings().size(); ++i)
        if (!m_map->targetAvailable(m_map->bindings()[i]))
            missing.push_back(i);
    if (!missing.empty() && ImGui::CollapsingHeader("Missing targets"))
    {
        ImGui::TextWrapped("These bindings work again when their target is registered.");
        for (size_t k = missing.size(); k-- > 0;)
        {
            const size_t i = missing[k];
            const Binding &b = m_map->bindings()[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TextUnformatted((b.describeTarget() + "  <-  " + b.source.describe()).c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("x"))
                m_map->removeBinding(i);
            ImGui::PopID();
        }
    }
}

void MidiPanel::drawDevices()
{
    if (!m_devices)
    {
        ImGui::TextDisabled("No devices.");
        return;
    }
    if (!m_devices->status().empty())
        ImGui::TextColored(kWarn, "%s", m_devices->status().c_str());
    if (!m_devices->enabled())
        ImGui::TextColored(kWarn, "MIDI ports are off (unattended run, IVF2_MIDI=0 or disabled).");

    bool enabled = m_devices->enabled();
    if (ImGui::Checkbox("Open ports", &enabled))
        m_devices->setEnabled(enabled);
    ImGui::SameLine();
    if (ImGui::Button("Rescan"))
        m_devices->rescan();

    ImGui::SeparatorText("Devices");
    const auto devices = m_devices->devices();
    if (devices.empty())
        ImGui::TextDisabled("None open.");
    for (const auto &d : devices)
    {
        if (d.notResponding)
            ImGui::TextColored(kWarn, "%s: not responding", d.alias.c_str());
        else if (d.connected)
            ImGui::TextColored(kGood, "%s: %s", d.alias.c_str(), d.portName.c_str());
        else
            ImGui::TextDisabled("%s: waiting for \"%s\"", d.alias.c_str(), d.match.c_str());
    }
    if (m_devices->configuredDevices().empty())
    {
        int policy = static_cast<int>(m_devices->autoOpen());
        ImGui::SetNextItemWidth(200.0f);
        if (ImGui::Combo("Without configured devices", &policy, "open none\0open the first\0open all\0"))
            m_devices->setAutoOpen(static_cast<AutoOpen>(policy));
    }

    ImGui::SeparatorText("Ports");
    if (m_devices->ports().empty())
        ImGui::TextDisabled("No MIDI input ports.");
    for (const auto &port : m_devices->ports())
        ImGui::BulletText("%s%s", port.c_str(), ivf::MidiController::isVirtualPort(port) ? " (virtual)" : "");
    ImGui::TextWrapped("On Windows a port can be open in one program at a time; close other MIDI "
                       "software if a device does not connect.");
}

void MidiPanel::drawMonitor()
{
    if (!m_devices)
        return;
    const auto &recent = m_devices->recentMessages();
    if (recent.empty())
    {
        ImGui::TextDisabled("Move a control to see its messages.");
        return;
    }
    if (ImGui::BeginTable("##monitor", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("Device", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Ch", ImGuiTableColumnFlags_WidthFixed, 24.0f);
        ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableHeadersRow();
        for (auto it = recent.rbegin(); it != recent.rend(); ++it)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(it->device.c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%d", it->message.channel + 1);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(describeMessage(it->message).c_str());
        }
        ImGui::EndTable();
    }
}

void MidiPanel::drawFooter()
{
    ImGui::Separator();
    const std::string file = m_map->path().empty() ? std::string("(no file)") : m_map->path().filename().string();
    ImGui::Text("%s%s", file.c_str(), m_map->modified() ? " *" : "");
    if (!m_map->path().empty() && ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", m_map->path().string().c_str());

    ImGui::BeginDisabled(m_map->path().empty());
    if (ImGui::Button("Save"))
        m_message = m_map->saveFile() ? "Saved." : "Could not save (see the log).";
    ImGui::SameLine();
    if (ImGui::Button("Revert"))
        m_message = m_map->loadFile(m_map->path()) ? "Reloaded." : "Could not load (see the log).";
    ImGui::EndDisabled();

    if (m_recorder)
    {
        ImGui::SameLine();
        if (!m_recorder->recording())
        {
            if (ImGui::Button("Record replay"))
            {
                m_recorder->start();
                m_message = "Recording...";
            }
        }
        else if (ImGui::Button("Stop and save"))
        {
            m_recorder->stop();
            m_message = m_recorder->save(m_recordPath)
                            ? "Saved " + std::to_string(m_recorder->size()) + " messages to " +
                                  m_recordPath.filename().string()
                            : "Could not save the replay.";
        }
    }
    if (!m_message.empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", m_message.c_str());
    }
}

} // namespace ivfmidi
