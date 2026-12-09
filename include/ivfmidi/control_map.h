#pragma once

/**
 * @file control_map.h
 * @brief Maps MIDI controls to properties, parameters, triggers and actions, with MIDI learn.
 */

#include <ivf/result.h>
#include <ivfmidi/bindings_file.h>
#include <ivfmidi/control.h>
#include <ivfmidi/midi_devices.h>
#include <ivfmidi/snapshots.h>
#include <ivfmidi/targets.h>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ivf {
class PropertyInspectable;
}

namespace ivfmidi {

/**
 * @struct ControlEvent
 * @brief Something that happened in a frame: a trigger, an action or a finished MIDI learn.
 */
struct ControlEvent {
    enum class Type { Trigger, Action, Learned, LearnTimedOut };

    Type type{Type::Trigger};
    std::string name;    ///< Trigger or action name (Learned, LearnTimedOut: the target as text).
    float value{1.0f};   ///< Velocity of a pad [0, 1], or 1 for a button.
    bool pressed{true};  ///< Actions: false when a held button is released, or a toggle is switched off.
    bool toggle{false};  ///< Actions: the binding is a toggle, so @p pressed is the new on/off state.
    std::string device;  ///< Device the control belongs to.
    size_t binding{0};   ///< Index of the binding that fired (Learned: of the new binding).
};

/**
 * @struct LearnRequest
 * @brief What the next control that moves should be bound to.
 */
struct LearnRequest {
    TargetKind kind{TargetKind::Property};
    std::string target; ///< Property: target id.
    std::string name;   ///< Property, parameter, trigger or action name.
    int component{-1};
};

/**
 * @class ControlMap
 * @brief The mapping engine: MIDI messages in, values written to targets and events out.
 *
 * Targets are registered with a stable id, e.g. `addTarget("effect:Bloom", "Bloom", bloom)`;
 * bindings refer to them by that id, so a bindings file works in the next run. Bindings to
 * targets that are not registered (yet) are kept and do nothing until the target appears.
 *
 * @code
 * auto map = ivfmidi::ControlMap::create();
 * auto devices = ivfmidi::MidiDevices::create();
 * map->addTarget("effect:Bloom", "Bloom", bloomEffect);  // any ivf::PropertyInspectable
 * float &speed = map->param("speed", 0.0f, 5.0f, 1.0f);  // a named parameter
 * map->onTrigger("burst", [&](float velocity) { burst(velocity); });
 * (void)map->loadFile("controls.json");
 *
 * // every frame (main thread):
 * map->update(dt, *devices);
 * @endcode
 *
 * A control has no effect before it is first moved, so a scene starts as it was set up.
 * Values are written in update(), on the main thread. MIDI learn: learn() arms a target; the
 * next control that moves is bound to it (CC, 14-bit pair, relative encoder, note, pitch bend,
 * pressure or program change are told apart from the messages it sends).
 *
 * Feedback: update() works out what each bound control should show (an LED ring's or motorised
 * fader's position, a pad's light) and queues a message when that changes: at the start, after
 * learn, after a snapshot recall and when the value changes from elsewhere (the UI, automation).
 * update(dt, devices) sends them through MidiDevices::send(); a control that was just moved
 * gets nothing back for a moment, so motorised faders do not fight the hand.
 *
 * Snapshots store the values of the bound targets under a name, recall them at once or blended
 * over a time, and morph between two (a control bound to the parameter "morph:a/b", or
 * morphSnapshots()). The action "snapshot:<name>" recalls one. They are saved in the bindings file.
 */
class ControlMap {
public:
    ControlMap();
    ~ControlMap();

    [[nodiscard]] static std::shared_ptr<ControlMap> create();

    // --- Targets ---

    /** @brief Register a target under a stable id (replacing one with the same id). */
    void addTarget(const std::string &id, const std::string &label, TargetPtr target);

    /** @brief Register the properties of an object; the target becomes invalid when the object is destroyed. */
    void addTarget(const std::string &id, const std::string &label,
                   const std::shared_ptr<ivf::PropertyInspectable> &object);

    /** @brief Register the properties of an object the map does not track; it must outlive the registration. */
    void addTarget(const std::string &id, const std::string &label, ivf::PropertyInspectable *object);

    void removeTarget(const std::string &id);
    [[nodiscard]] TargetPtr target(const std::string &id) const;

    struct TargetInfo {
        std::string id;
        std::string label;
        TargetPtr target;
    };
    [[nodiscard]] const std::vector<TargetInfo> &targets() const
    {
        return m_targets;
    }

    // --- Named parameters ---

    /**
     * @brief A named parameter owned by the map; the reference stays valid while the map exists.
     *
     * A binding to a parameter with a component (a colour from three faders) drives the
     * parameter "name[c]", e.g. "color[0]". Parameters only named in bindings appear when
     * their control is first moved.
     * @param initial Initial value; ignored if the parameter exists.
     */
    float &param(const std::string &name, float min = 0.0f, float max = 1.0f, float initial = 0.0f);

    /** @brief The value of a named parameter, or @p fallback if there is none. */
    [[nodiscard]] float value(const std::string &name, float fallback = 0.0f) const;

    [[nodiscard]] ParameterSet &params()
    {
        return *m_params;
    }

    // --- Callbacks ---

    /** @brief Called (from update()) when a trigger fires, with the velocity [0, 1]. */
    void onTrigger(const std::string &name, std::function<void(float velocity)> callback);

    /** @brief Called (from update()) when an action's button is pressed or released, or its toggle switched. */
    void onAction(const std::string &name, std::function<void(bool pressed)> callback);

    /**
     * @brief Names of the triggers or actions (@p kind): those with a callback and those used
     *        by bindings, sorted.
     */
    [[nodiscard]] std::vector<std::string> names(TargetKind kind) const;

    // --- Bindings ---

    /** @brief Replace all bindings, as given (several controls may drive one target). */
    void setBindings(std::vector<Binding> bindings);
    [[nodiscard]] const std::vector<Binding> &bindings() const
    {
        return m_bindings;
    }

    /**
     * @brief Add a binding, removing those of the same control and those of the same target.
     * @return Index of the new binding.
     */
    size_t addBinding(Binding binding);

    /** @brief A number that changes whenever the bindings change (to keep copies of them up to date). */
    [[nodiscard]] size_t revision() const
    {
        return m_revision;
    }

    /** @brief Change a binding (e.g. its response from the panel); its state is kept. */
    void updateBinding(size_t index, Binding binding);

    void removeBinding(size_t index);

    /** @brief Remove the bindings of a target component (or trigger or action). */
    void removeBindings(TargetKind kind, const std::string &target, const std::string &name, int component = -1);

    /** @brief Index of the first binding of a target component, if any. */
    [[nodiscard]] std::optional<size_t> findBinding(TargetKind kind, const std::string &target,
                                                    const std::string &name, int component = -1) const;

    /** @brief The range a binding maps to: its own, the target slot's, or [0, 1]. */
    [[nodiscard]] std::pair<float, float> range(const Binding &binding) const;

    /** @brief The value the binding's target has now, if it has one. */
    [[nodiscard]] std::optional<float> currentValue(const Binding &binding) const;

    /** @brief Whether the binding's target is registered (always true for triggers and actions). */
    [[nodiscard]] bool targetAvailable(const Binding &binding) const;

    // --- Files ---

    /**
     * @brief Load bindings (and the devices section) from a JSON file, replacing the bindings.
     *
     * On error the current bindings are kept. See bindings_file.h for the format.
     */
    [[nodiscard]] ivf::Result<void> loadFile(const std::filesystem::path &path);

    /** @brief Save the bindings and devices to @p path (or the loaded file's path if empty). */
    [[nodiscard]] ivf::Result<void> saveFile(const std::filesystem::path &path = {});

    /** @brief Reload the file loaded with loadFile() if it changed on disk; true if reloaded. */
    bool reloadIfChanged();

    /** @brief Why the last loadFile() (or reload) failed; empty after a successful one. */
    [[nodiscard]] const std::string &loadError() const
    {
        return m_loadError;
    }

    [[nodiscard]] const std::filesystem::path &path() const
    {
        return m_path;
    }

    /** @brief Set the file saveFile() writes to, without loading it. */
    void setPath(const std::filesystem::path &path)
    {
        m_path = path;
        m_fileTime = {};
    }

    /** @brief The feedback section of the loaded file (alias -> part of the output port name; see BindingsFile). */
    [[nodiscard]] const std::map<std::string, std::string> &fileFeedback() const
    {
        return m_fileFeedback;
    }
    /** @brief Set the devices that get feedback (passed to the devices by update(dt, devices), saved in the file). */
    void setFileFeedback(std::map<std::string, std::string> feedback);

    /** @brief The devices section of the loaded file (alias -> part of the port name). */
    [[nodiscard]] const std::map<std::string, std::string> &fileDevices() const
    {
        return m_fileDevices;
    }
    void setFileDevices(std::map<std::string, std::string> devices);

    /** @brief true when bindings were added, edited or removed since the last load or save. */
    [[nodiscard]] bool modified() const
    {
        return m_modified;
    }

    // --- MIDI learn ---

    /** @brief Bind the next control that moves to @p request. */
    void learn(LearnRequest request);
    void cancelLearn();
    [[nodiscard]] bool learning() const
    {
        return m_learning;
    }
    [[nodiscard]] const LearnRequest &learnRequest() const
    {
        return m_learnRequest;
    }

    /** @brief How long learn listens to a moving controller before deciding what it is (default 0.3 s). */
    void setLearnWindow(double seconds);

    /** @brief Seconds learn waits for a control to move before giving up (default 10; 0 waits forever). */
    void setLearnTimeout(double seconds);

    // --- Messages ---

    /** @brief Handle one message from @p device (normally called by update(dt, devices)). */
    void handleMessage(const std::string &device, const ivf::MidiMessage &message);

    /**
     * @brief Advance smoothing, write changed values to their targets, finish MIDI learn and
     *        call the callbacks.
     * @return The triggers, actions and learn results of this frame.
     */
    std::vector<ControlEvent> update(double dt);

    /**
     * @brief Update @p devices (MidiDevices::update()), handle their messages, then update(dt).
     *
     * A devices section loaded from a file (or set with setFileDevices()) is passed to
     * @p devices first. @p observer, if given, sees every message (e.g. to record them).
     */
    std::vector<ControlEvent> update(double dt, MidiDevices &devices,
                                     const std::function<void(const DeviceMessage &)> &observer = {});

    // --- Feedback ---

    /** @brief Work out feedback for the controls (default on; devices decide where it goes). */
    void setFeedbackEnabled(bool enabled);
    [[nodiscard]] bool feedbackEnabled() const
    {
        return m_feedbackEnabled;
    }

    /** @brief Least time between two feedback messages of a control (default 1/30 s). */
    void setFeedbackInterval(double seconds);

    /** @brief Send every control's feedback again at the next update (e.g. after a device was plugged in). */
    void refreshFeedback();

    /**
     * @brief The feedback messages of the last update(dt), for the device of each binding
     *        (empty device: every device); update(dt, devices) sends them itself.
     */
    [[nodiscard]] std::vector<DeviceMessage> takeFeedback();

    // --- Snapshots ---

    /**
     * @brief Store the current values of the bound targets (properties and parameters) as
     *        snapshot @p name, replacing one with that name.
     * @param group Only targets whose id starts with @p group ("effect:", "node:column", "param"
     *        for the named parameters); empty: all.
     * @return The number of values stored.
     */
    size_t storeSnapshot(const std::string &name, const std::string &group = {});

    /** @brief Add or replace a snapshot as given (values need no binding). */
    void setSnapshot(Snapshot snapshot);

    void removeSnapshot(const std::string &name);

    [[nodiscard]] const std::vector<Snapshot> &snapshots() const
    {
        return m_snapshots;
    }
    [[nodiscard]] const Snapshot *snapshot(const std::string &name) const;

    /**
     * @brief Set the values of snapshot @p name, blended over @p seconds (negative: the
     *        snapshot blend time). Bindings of those targets wait until their controls move
     *        again (with pickup they take over when they reach the new value).
     * @return false if there is no such snapshot.
     */
    bool recallSnapshot(const std::string &name, double seconds = -1.0);

    /** @brief Set the values between snapshots @p a (t = 0) and @p b (t = 1) at once. */
    bool morphSnapshots(const std::string &a, const std::string &b, float t);

    /** @brief The snapshot recalled last (its pads light up); empty after a morph. */
    [[nodiscard]] const std::string &currentSnapshot() const
    {
        return m_currentSnapshot;
    }

    /** @brief Seconds a recall blends over by default (0: at once); saved in the file. */
    void setSnapshotBlendTime(double seconds);
    [[nodiscard]] double snapshotBlendTime() const
    {
        return m_snapshotBlend;
    }

    /** @brief Whether a recall is still blending. */
    [[nodiscard]] bool blending() const
    {
        return !m_blends.empty();
    }

    /** @brief Current output of binding @p index (after smoothing). */
    [[nodiscard]] float bindingValue(size_t index) const;

    /** @brief Whether binding @p index is in effect (its control has been moved). */
    [[nodiscard]] bool bindingActive(size_t index) const;

    /** @brief Stop all bindings until their controls move again (values stay as they are). */
    void release();

    /** @brief Stop binding @p index until its control moves again (a toggle starts off). */
    void release(size_t index);

private:
    struct State {
        float target{0.0f};     ///< Value the control is set to.
        float value{0.0f};      ///< Smoothed value.
        float written{0.0f};    ///< Last value written to the target.
        bool hasWritten{false};
        bool active{false};     ///< In effect (moved since start or the last release).
        bool armed{false};      ///< Pickup: moved but not yet past the current value.
        float armedFrom{0.0f};  ///< Pickup: control value when first moved.
        bool on{false};         ///< Buttons: currently on.
        bool buttonDown{false}; ///< CC buttons: last value was >= 64.
        int msb{0};             ///< 14-bit pairs: the controller's high 7 bits.
        int lsb{0};
        float position{-1.0f};  ///< Relative encoders: position in [0, 1]; < 0 until known.
        int kind{-1};           ///< Cached ValueKind of the target slot; -1 until looked up.
        int sent{-1};           ///< Feedback: last value sent (or received from the control); -1: none.
        double sinceInput{1e9}; ///< Feedback: seconds since the control last sent a message.
        double sinceSent{1e9};  ///< Feedback: seconds since feedback was last sent.
    };

    struct Blend {
        SnapshotValue slot;
        float from{0.0f};
        float to{0.0f};
    };

    Target *resolve(const Binding &binding) const;
    std::optional<Slot> slotOf(const Binding &binding) const;
    void apply(size_t index, const std::string &device, const ivf::MidiMessage &message);
    void setTarget(size_t index, float value);
    void press(size_t index, const std::string &device, float velocity, bool down);
    void learnMessage(const std::string &device, const ivf::MidiMessage &message);
    void finishLearn();
    void touchFileTime();
    std::optional<int> feedbackValue(size_t index) const;
    void collectFeedback(double dt);
    Binding bindingFor(const SnapshotValue &value) const;
    std::optional<float> readSnapshotValue(const SnapshotValue &value) const;
    void writeSnapshotValue(const SnapshotValue &value, float v);
    void releaseBindingsOf(const SnapshotValue &value);
    void updateSnapshots(double dt);

    std::vector<TargetInfo> m_targets;
    std::shared_ptr<ParameterSet> m_params;
    std::map<std::string, std::function<void(float)>> m_triggerCallbacks;
    std::map<std::string, std::function<void(bool)>> m_actionCallbacks;

    std::vector<Binding> m_bindings;
    std::vector<State> m_states;
    std::vector<ControlEvent> m_events;

    // MIDI learn
    bool m_learning{false};
    LearnRequest m_learnRequest;
    std::vector<DeviceMessage> m_learnMessages;
    double m_learnTimer{0.0};
    double m_learnWindow{0.3};
    double m_learnTimeout{10.0};
    double m_learnWaited{0.0};
    bool m_learnReady{false};

    std::filesystem::path m_path;
    std::filesystem::file_time_type m_fileTime{};
    std::map<std::string, std::string> m_fileDevices;
    bool m_devicesPending{false}; ///< update(dt, devices) passes m_fileDevices on.
    bool m_modified{false};
    size_t m_revision{0};
    std::string m_loadError;

    // Feedback
    bool m_feedbackEnabled{true};
    double m_feedbackInterval{1.0 / 30.0};
    std::vector<DeviceMessage> m_feedback;
    std::map<std::string, std::string> m_fileFeedback;
    bool m_feedbackPending{false};
    size_t m_outputRevision{0};

    // Snapshots
    std::vector<Snapshot> m_snapshots;
    std::string m_currentSnapshot;
    double m_snapshotBlend{0.0};
    std::vector<Blend> m_blends;
    double m_blendTime{0.0};
    double m_blendDuration{0.0};
    std::map<std::string, float> m_morphValues; ///< Morph parameter -> value last applied.
};

using ControlMapPtr = std::shared_ptr<ControlMap>;

} // namespace ivfmidi
