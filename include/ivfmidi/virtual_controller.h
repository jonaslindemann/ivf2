#pragma once

/**
 * @file virtual_controller.h
 * @brief An on-screen MIDI controller: knobs, faders and pads that send through MidiDevices.
 */

#include <ivfmidi/midi_devices.h>
#include <ivfui/ui_window.h>

#include <memory>
#include <string>
#include <vector>

namespace ivfmidi {

/**
 * @struct ControllerLayout
 * @brief The controls of a VirtualController and the messages they send.
 *
 * The defaults resemble a small hardware controller: knobs on CC 16-23, faders on CC 0-7,
 * pads on notes 36-43, all on MIDI channel 1.
 */
struct ControllerLayout {
    int knobs{8};
    int faders{8};
    int pads{8};
    int firstKnobCc{16};
    int firstFaderCc{0};
    int firstPadNote{36};
    int channel{0}; ///< MIDI channel 0-15.
};

/**
 * @class VirtualController
 * @brief A window of knobs, faders and pads that inject messages as device "virtual".
 *
 * Learn and bindings work the same as with hardware, so scenes can be set up and played
 * without a controller, and in the browser. Drag a knob up or down (Shift for fine steps);
 * click and hold a pad.
 *
 * It is also an output (MidiDevices::setVirtualOutput(), done by ControlSurface): feedback sent
 * to its device moves its knobs and faders and lights its pads, as on a controller with LED
 * rings, motorised faders and pad lights.
 */
class VirtualController : public ivfui::UiWindow {
public:
    VirtualController(std::shared_ptr<MidiDevices> devices, ControllerLayout layout = {});

    [[nodiscard]] static std::shared_ptr<VirtualController> create(std::shared_ptr<MidiDevices> devices,
                                                                   ControllerLayout layout = {});

    void setLayout(ControllerLayout layout);
    [[nodiscard]] const ControllerLayout &layout() const
    {
        return m_layout;
    }

    /** @brief Device alias the messages are sent as (default "virtual"). */
    void setDevice(const std::string &device);
    [[nodiscard]] const std::string &device() const
    {
        return m_device;
    }

    /** @brief Move a knob or fader (0-127) as if by hand; with @p send false only the position changes. */
    void setKnob(int index, int value, bool send = true);
    void setFader(int index, int value, bool send = true);

    [[nodiscard]] int knob(int index) const;
    [[nodiscard]] int fader(int index) const;

    /** @brief Press or release a pad as if by hand. */
    void setPad(int index, bool down, int velocity = 127);

    /** @brief Whether a pad's light is on (from feedback). */
    [[nodiscard]] bool padLight(int index) const;

    /** @brief Show a message sent to the controller: a CC moves a knob or fader, a note lights a pad. */
    void receive(const ivf::MidiMessage &message);

    /**
     * @brief Show input sent as this controller from elsewhere (a replay): a CC moves a knob or
     *        fader, a note holds a pad down; nothing is sent.
     */
    void mirror(const ivf::MidiMessage &message);

protected:
    void doDraw() override;
    ImGuiWindowFlags doWindowFlags() const override;

private:
    bool drawKnob(int index);

    std::weak_ptr<MidiDevices> m_devices;
    ControllerLayout m_layout;
    std::string m_device{"virtual"};
    std::vector<int> m_knobs;
    std::vector<int> m_faders;
    std::vector<float> m_knobDrag; ///< Fractional knob movement while dragging.
    std::vector<bool> m_pads;
    std::vector<bool> m_padLights;
};

using VirtualControllerPtr = std::shared_ptr<VirtualController>;

} // namespace ivfmidi
