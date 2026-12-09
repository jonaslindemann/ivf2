#include <ivfmidi/virtual_controller.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

namespace ivfmidi {

using ivf::MidiMessage;

namespace {
constexpr float kWidth = 40.0f; ///< Width of a knob, fader or pad: they line up in columns
}

VirtualController::VirtualController(std::shared_ptr<MidiDevices> devices, ControllerLayout layout)
    : ivfui::UiWindow("MIDI controller"), m_devices(std::move(devices))
{
    setPlacement(ivfui::PanelPlacement::BottomLeft);
    setLayout(layout);
}

std::shared_ptr<VirtualController> VirtualController::create(std::shared_ptr<MidiDevices> devices,
                                                             ControllerLayout layout)
{
    return std::make_shared<VirtualController>(std::move(devices), layout);
}

void VirtualController::setLayout(ControllerLayout layout)
{
    layout.knobs = std::clamp(layout.knobs, 0, 32);
    layout.faders = std::clamp(layout.faders, 0, 32);
    layout.pads = std::clamp(layout.pads, 0, 32);
    layout.channel = std::clamp(layout.channel, 0, 15);
    m_layout = layout;
    m_knobs.assign(static_cast<size_t>(layout.knobs), 0);
    m_knobDrag.assign(static_cast<size_t>(layout.knobs), 0.0f);
    m_faders.assign(static_cast<size_t>(layout.faders), 0);
    m_pads.assign(static_cast<size_t>(layout.pads), false);
    m_padLights.assign(static_cast<size_t>(layout.pads), false);
}

void VirtualController::setDevice(const std::string &device)
{
    m_device = device;
}

void VirtualController::setKnob(int index, int value, bool send)
{
    if (index < 0 || index >= m_layout.knobs)
        return;
    m_knobs[static_cast<size_t>(index)] = std::clamp(value, 0, 127);
    if (auto devices = m_devices.lock(); devices && send)
        devices->inject(m_device, MidiMessage::controlChange(m_layout.channel, (m_layout.firstKnobCc + index) & 0x7F,
                                                             m_knobs[static_cast<size_t>(index)]));
}

void VirtualController::setFader(int index, int value, bool send)
{
    if (index < 0 || index >= m_layout.faders)
        return;
    m_faders[static_cast<size_t>(index)] = std::clamp(value, 0, 127);
    if (auto devices = m_devices.lock(); devices && send)
        devices->inject(m_device, MidiMessage::controlChange(m_layout.channel, (m_layout.firstFaderCc + index) & 0x7F,
                                                             m_faders[static_cast<size_t>(index)]));
}

int VirtualController::knob(int index) const
{
    return index >= 0 && index < m_layout.knobs ? m_knobs[static_cast<size_t>(index)] : 0;
}

int VirtualController::fader(int index) const
{
    return index >= 0 && index < m_layout.faders ? m_faders[static_cast<size_t>(index)] : 0;
}

void VirtualController::setPad(int index, bool down, int velocity)
{
    if (index < 0 || index >= m_layout.pads)
        return;
    m_pads[static_cast<size_t>(index)] = down;
    const int note = (m_layout.firstPadNote + index) & 0x7F;
    if (auto devices = m_devices.lock())
        devices->inject(m_device, down ? MidiMessage::noteOn(m_layout.channel, note, std::clamp(velocity, 1, 127))
                                       : MidiMessage::noteOff(m_layout.channel, note));
}

bool VirtualController::padLight(int index) const
{
    return index >= 0 && index < m_layout.pads && m_padLights[static_cast<size_t>(index)];
}

void VirtualController::receive(const MidiMessage &message)
{
    if (message.channel != m_layout.channel)
        return;
    switch (message.type)
    {
    case MidiMessage::ControlChange: {
        const int cc = message.data1;
        if (cc >= m_layout.firstKnobCc && cc < m_layout.firstKnobCc + m_layout.knobs)
            m_knobs[static_cast<size_t>(cc - m_layout.firstKnobCc)] = std::clamp(message.data2, 0, 127);
        else if (cc >= m_layout.firstFaderCc && cc < m_layout.firstFaderCc + m_layout.faders)
            m_faders[static_cast<size_t>(cc - m_layout.firstFaderCc)] = std::clamp(message.data2, 0, 127);
        break;
    }
    case MidiMessage::NoteOn:
    case MidiMessage::NoteOff: {
        const int pad = message.data1 - m_layout.firstPadNote;
        if (pad >= 0 && pad < m_layout.pads)
            m_padLights[static_cast<size_t>(pad)] = message.type == MidiMessage::NoteOn && message.data2 > 0;
        break;
    }
    default:
        break;
    }
}

void VirtualController::mirror(const MidiMessage &message)
{
    if (message.channel != m_layout.channel)
        return;
    if (message.type == MidiMessage::ControlChange)
        receive(message);
    else if (message.type == MidiMessage::NoteOn || message.type == MidiMessage::NoteOff)
    {
        const int pad = message.data1 - m_layout.firstPadNote;
        if (pad >= 0 && pad < m_layout.pads)
            m_pads[static_cast<size_t>(pad)] = message.type == MidiMessage::NoteOn && message.data2 > 0;
    }
}

ImGuiWindowFlags VirtualController::doWindowFlags() const
{
    return ImGuiWindowFlags_AlwaysAutoResize;
}

bool VirtualController::drawKnob(int index)
{
    const float radius = 16.0f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size(kWidth, radius * 2.0f + 6.0f);
    ImGui::InvisibleButton("##knob", size);

    bool changed = false;
    size_t i = static_cast<size_t>(index);
    if (ImGui::IsItemActive())
    {
        const float dy = -ImGui::GetIO().MouseDelta.y;
        const float speed = ImGui::GetIO().KeyShift ? 0.1f : 0.6f;
        m_knobDrag[i] += dy * speed;
        const int steps = static_cast<int>(m_knobDrag[i]);
        if (steps != 0)
        {
            m_knobDrag[i] -= static_cast<float>(steps);
            const int value = std::clamp(m_knobs[i] + steps, 0, 127);
            if (value != m_knobs[i])
            {
                setKnob(index, value);
                changed = true;
            }
        }
    }
    else
    {
        m_knobDrag[i] = 0.0f;
    }
    if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f)
    {
        setKnob(index, m_knobs[i] + (ImGui::GetIO().MouseWheel > 0.0f ? 1 : -1));
        changed = true;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("CC %d: %d", (m_layout.firstKnobCc + index) & 0x7F, m_knobs[i]);

    // Arc from 7 to 5 o'clock
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 centre(pos.x + size.x * 0.5f, pos.y + radius + 2.0f);
    const float start = std::numbers::pi_v<float> * 0.75f;
    const float sweep = std::numbers::pi_v<float> * 1.5f;
    const float t = static_cast<float>(m_knobs[i]) / 127.0f;
    const ImU32 track = ImGui::GetColorU32(ImGuiCol_FrameBg);
    const ImU32 fill = ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_SliderGrabActive : ImGuiCol_SliderGrab);
    draw->PathArcTo(centre, radius - 2.0f, start, start + sweep, 24);
    draw->PathStroke(track, 0, 4.0f);
    if (t > 0.0f)
    {
        draw->PathArcTo(centre, radius - 2.0f, start, start + sweep * t, 24);
        draw->PathStroke(fill, 0, 4.0f);
    }
    const float angle = start + sweep * t;
    draw->AddLine(centre, ImVec2(centre.x + std::cos(angle) * (radius - 5.0f), centre.y + std::sin(angle) * (radius - 5.0f)),
                  ImGui::GetColorU32(ImGuiCol_Text), 2.0f);
    return changed;
}

void VirtualController::doDraw()
{
    if (m_layout.knobs > 0)
    {
        for (int k = 0; k < m_layout.knobs; ++k)
        {
            ImGui::PushID(k);
            if (k > 0)
                ImGui::SameLine();
            ImGui::BeginGroup();
            drawKnob(k);
            ImGui::EndGroup();
            ImGui::PopID();
        }
    }

    if (m_layout.faders > 0)
    {
        for (int f = 0; f < m_layout.faders; ++f)
        {
            ImGui::PushID(100 + f);
            if (f > 0)
                ImGui::SameLine();
            int value = m_faders[static_cast<size_t>(f)];
            if (ImGui::VSliderInt("##fader", ImVec2(kWidth, 110.0f), &value, 0, 127))
                setFader(f, value);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("CC %d: %d", (m_layout.firstFaderCc + f) & 0x7F, value);
            ImGui::PopID();
        }
    }

    if (m_layout.pads > 0)
    {
        for (int p = 0; p < m_layout.pads; ++p)
        {
            ImGui::PushID(200 + p);
            if (p > 0)
                ImGui::SameLine();
            const bool held = m_pads[static_cast<size_t>(p)];
            const bool light = m_padLights[static_cast<size_t>(p)];
            const bool lit = held || light;
            if (held)
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetColorU32(ImGuiCol_ButtonActive));
            else if (light)
                ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(220, 140, 40, 255)); // a lit pad
            ImGui::Button(std::to_string((m_layout.firstPadNote + p) & 0x7F).c_str(), ImVec2(kWidth, kWidth));
            if (lit)
                ImGui::PopStyleColor();
            if (ImGui::IsItemActivated())
                setPad(p, true);
            else if (ImGui::IsItemDeactivated())
                setPad(p, false);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(light ? "Note %d (lit)" : "Note %d", (m_layout.firstPadNote + p) & 0x7F);
            ImGui::PopID();
        }
    }
    ImGui::TextDisabled("Sends as \"%s\", channel %d", m_device.c_str(), m_layout.channel + 1);
}

} // namespace ivfmidi
