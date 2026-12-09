#pragma once

/**
 * @file midi_panel.h
 * @brief The MIDI panel: devices, targets with their bindings and MIDI learn, a monitor.
 */

#include <ivfmidi/control_map.h>
#include <ivfmidi/midi_devices.h>
#include <ivfmidi/replay.h>
#include <ivfui/ui_window.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace ivfmidi {

/**
 * @class MidiPanel
 * @brief A window to bind controls to targets and tune how they respond.
 *
 * Tabs:
 * - **Controls**: every registered target with its values; each has a Learn button (move a
 *   control to bind it), the control it is bound to, Clear, and an editor for the binding
 *   (range, curve, smoothing, pickup, button mode, velocity, steps, encoder). Then triggers,
 *   actions, and bindings whose target is missing.
 * - **Snapshots**: store the bound values under a name, recall them (at once or blended), learn
 *   a pad for a snapshot, and morph between two snapshots with a slider or a learned control.
 * - **Devices**: the MIDI inputs, with a checkbox to choose the controllers to use (saved as
 *   the bindings file's "devices"), the state of each device, feedback to it, rescan.
 * - **Monitor**: the latest messages, to see what a control sends.
 *
 * At the bottom: the bindings file with Save and Revert, and recording of a replay when a
 * recorder is set. Opens at the top right with the built-in tools.
 */
class MidiPanel : public ivfui::UiWindow {
public:
    MidiPanel(std::shared_ptr<ControlMap> map, std::shared_ptr<MidiDevices> devices);

    [[nodiscard]] static std::shared_ptr<MidiPanel> create(std::shared_ptr<ControlMap> map,
                                                           std::shared_ptr<MidiDevices> devices);

    /** @brief Offer recording a replay to @p path (see replay.h). */
    void setRecorder(MidiRecorder *recorder, std::filesystem::path path);

    /** @brief Draw @p draw (ImGui calls) above the tabs, e.g. an application's own controls. */
    void setHeader(std::function<void()> draw);

    /**
     * @brief Show the combine mode (override, offset, scale) of parameter bindings in the
     *        binding editor; for applications that combine parameters with other values
     *        (ivfmusic's automation). Default off.
     */
    void setCombineModes(bool show);

protected:
    void doPreDraw() override;
    void doDraw() override;
    ImGuiWindowFlags doWindowFlags() const override;

private:
    void drawControls();
    void drawSlotRow(TargetKind kind, const std::string &targetId, const std::string &name, int component,
                     const std::string &label, std::optional<float> value);
    void drawBindingEditor(size_t index);
    void drawDevices();
    void drawSnapshots();
    void selectPort(const std::string &port, bool use);
    void drawMonitor();
    void drawFooter();

    std::shared_ptr<ControlMap> m_map;
    std::shared_ptr<MidiDevices> m_devices;
    MidiRecorder *m_recorder{nullptr};
    std::filesystem::path m_recordPath;
    std::string m_filter;
    std::string m_message; ///< Result of the last save, revert or recording.
    std::function<void()> m_header;
    bool m_combineModes{false};
    std::string m_snapshotName{"A"};
    std::string m_morphA;
    std::string m_morphB;
    float m_morph{0.0f};
};

using MidiPanelPtr = std::shared_ptr<MidiPanel>;

} // namespace ivfmidi
