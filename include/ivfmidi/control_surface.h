#pragma once

/**
 * @file control_surface.h
 * @brief MIDI control for a GLFWSceneWindow in a few lines: devices, bindings, panel, learn.
 */

#include <ivf/input.h>
#include <ivfmidi/control_map.h>
#include <ivfmidi/midi_devices.h>
#include <ivfmidi/midi_panel.h>
#include <ivfmidi/replay.h>
#include <ivfmidi/virtual_controller.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ivf {
class Node;
class Effect;
} // namespace ivf

namespace ivfui {
class GLFWSceneWindow;
}

namespace ivfmidi {

class WindowSettingsTarget;

/**
 * @struct ControlSurfaceKeys
 * @brief The keys of the MIDI panel and the on-screen controller (ivf::Key::Unknown: none).
 */
struct ControlSurfaceKeys {
    ivf::Key panel{ivf::Key::F5};
    ivf::Key controller{ivf::Key::F6};
};

/**
 * @class ControlSurface
 * @brief Everything a scene window needs to be played with a MIDI controller.
 *
 * @code
 * // In the window class:
 * ivfmidi::ControlSurfacePtr m_midi;
 *
 * int onSetup() override {
 *     ... // scene and effects (give effects names: they are the targets' ids)
 *     m_midi = ivfmidi::ControlSurface::create(*this, "assets/my_bindings.json");
 *     m_midi->addNode(sphere);                     // its properties, as "node:<name>"
 *     float &speed = m_midi->map()->param("speed", 0.0f, 5.0f, 1.0f);
 *     m_midi->map()->onTrigger("burst", [this](float v) { burst(v); });
 *     return 0;
 * }
 * void onUpdate() override { m_midi->update(frameTime()); }
 * void onKey(ivf::Key key, int, ivf::InputAction action, ivf::Modifiers mods) override {
 *     if (m_midi->handleKey(key, action, mods)) return;
 * }
 * @endcode
 *
 * What it sets up:
 * - MidiDevices opening the devices of the bindings file (or every hardware input);
 * - a ControlMap with the window's effects registered as "effect:<name>" (kept in step when
 *   effects are added or removed);
 * - the MIDI panel (F5) and the on-screen controller (F6), listed in the shortcuts window;
 * - "MIDI learn" and "Clear MIDI binding" in the right-click menu of the inspectors'
 *   properties (effect inspector, scene inspector, object inspectors);
 * - the window's output settings (exposure, gamma, tone mapping, FXAA) as the target "window";
 * - bindings to "node:<name>" find the node in the window's scene by name (also nodes added
 *   later), so learned node bindings work again after a restart;
 * - feedback: the on-screen controller and devices named in the file's "feedback" show the
 *   bound values (LED rings, motorised faders, pad lights);
 * - snapshots of the bound values (the panel's Snapshots tab, the actions "snapshot:<name>");
 * - the bindings file: loaded, reloaded when edited, saved after changes (autosave);
 * - replays: `IVF2_MIDI_REPLAY=<file>` plays a recording; setDemoReplay() gives one for
 *   unattended runs (visual tests), so the mapping is exercised without ports.
 */
class ControlSurface {
public:
    ControlSurface(ivfui::GLFWSceneWindow &window, const std::filesystem::path &bindingsFile,
                   const ControlSurfaceKeys &keys = {});
    ~ControlSurface();

    ControlSurface(const ControlSurface &) = delete;
    ControlSurface &operator=(const ControlSurface &) = delete;

    /**
     * @brief Set up MIDI control for @p window; call in onSetup(), after the effects are added.
     * @param bindingsFile JSON bindings (bindings_file.h); loaded if it exists, saved there.
     *        Empty: nothing is saved.
     * @param keys Keys of the panel and the on-screen controller (listed in the shortcuts window).
     */
    [[nodiscard]] static std::shared_ptr<ControlSurface> create(ivfui::GLFWSceneWindow &window,
                                                                const std::filesystem::path &bindingsFile = {},
                                                                const ControlSurfaceKeys &keys = {});

    /**
     * @brief Call once per frame (onUpdate()) with the frame time.
     * @return The triggers, actions and learn results of the frame (callbacks are called too).
     */
    std::vector<ControlEvent> update(double dt);

    /** @brief The panel's key (F5) toggles the panel, the controller's (F6) the on-screen controller; true if used. */
    bool handleKey(ivf::Key key, ivf::InputAction action, ivf::Modifiers mods);

    /** @brief Register the properties of a node as "node:<name>" (the node needs a name). */
    void addNode(const std::shared_ptr<ivf::Node> &node);

    /** @brief Register any object's properties under @p id (see ControlMap::addTarget()). */
    void addTarget(const std::string &id, const std::string &label,
                   const std::shared_ptr<ivf::PropertyInspectable> &object);

    /** @brief A replay played in unattended runs (IVF2_EXIT_AFTER_FRAMES, IVF2_SCREENSHOT) when IVF2_MIDI_REPLAY is not set. */
    void setDemoReplay(const std::filesystem::path &path);

    /** @brief Save the bindings file after changes (default true when there is a file). */
    void setAutoSave(bool autoSave);

    /**
     * @brief Send every control its value again: the on-screen controller's knobs, faders and
     *        pad lights, and controllers with feedback (ControlMap::refreshFeedback()).
     *
     * Not needed normally: feedback follows the values by itself (at the start, after learn,
     * after a snapshot recall and when values change from elsewhere).
     */
    void syncControllerPositions();

    /** @brief Where "Record replay" in the panel saves (default: next to the bindings file). */
    void setRecordingPath(const std::filesystem::path &path);

    /** @brief Why the bindings file did not load or reload (empty when it did, or does not exist). */
    [[nodiscard]] const std::string &loadError() const
    {
        return m_map->loadError();
    }

    /** @brief Whether @p window has a ControlSurface (enableForSceneWindows() skips those). */
    [[nodiscard]] static bool hasSurface(const ivfui::GLFWSceneWindow &window);

    [[nodiscard]] const std::shared_ptr<ControlMap> &map() const
    {
        return m_map;
    }
    [[nodiscard]] const std::shared_ptr<MidiDevices> &devices() const
    {
        return m_devices;
    }
    [[nodiscard]] const std::shared_ptr<MidiPanel> &panel() const
    {
        return m_panel;
    }
    [[nodiscard]] const std::shared_ptr<VirtualController> &controller() const
    {
        return m_controller;
    }
    [[nodiscard]] MidiRecorder &recorder()
    {
        return m_recorder;
    }
    /** @brief The replay being played, if any. */
    [[nodiscard]] const std::optional<MidiReplay> &replay() const
    {
        return m_replay;
    }

private:
    void syncEffects();
    std::string effectId(const ivf::Effect *effect, int index) const;
    void startReplay(const std::filesystem::path &path);
    void resolveNodes(); ///< Register the scene's nodes that bindings name ("node:<name>").

    ivfui::GLFWSceneWindow *m_window{nullptr};
    std::shared_ptr<ControlMap> m_map;
    std::shared_ptr<MidiDevices> m_devices;
    std::shared_ptr<MidiPanel> m_panel;
    std::shared_ptr<VirtualController> m_controller;
    std::shared_ptr<WindowSettingsTarget> m_windowSettings;
    MidiRecorder m_recorder;
    std::optional<MidiReplay> m_replay;

    std::vector<const ivf::Effect *> m_effects; ///< Effects registered as targets, in window order.
    std::vector<std::string> m_effectIds;
    int m_menuHook{0};
    ControlSurfaceKeys m_keys;
    bool m_autoSave{true};
    double m_reloadTimer{0.0};
    double m_saveTimer{0.0};
    bool m_unattended{false};
    bool m_replayFromEnvironment{false};
};

using ControlSurfacePtr = std::shared_ptr<ControlSurface>;

} // namespace ivfmidi
