#include <ivfmidi/control_surface.h>

#include <ivf/effect.h>
#include <ivf/logger.h>
#include <ivf/node.h>
#include <ivfui/glfw_scene_window.h>
#include <ivfui/property_menu.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <unordered_set>

namespace ivfmidi {

namespace {

constexpr const char *kContext = "ControlSurface";

bool envSet(const char *name)
{
    const char *value = std::getenv(name);
    return value != nullptr && value[0] != '\0';
}

std::string keyName(ivf::Key key)
{
    const int code = static_cast<int>(key);
    if (code >= static_cast<int>(ivf::Key::F1) && code <= static_cast<int>(ivf::Key::F25))
        return "F" + std::to_string(code - static_cast<int>(ivf::Key::F1) + 1);
    if (code >= 32 && code < 127)
        return std::string(1, static_cast<char>(code));
    return "Key " + std::to_string(code);
}

// Windows that have a ControlSurface (enableForSceneWindows() gives the others one)
std::unordered_set<const ivfui::GLFWSceneWindow *> &surfaceWindows()
{
    static std::unordered_set<const ivfui::GLFWSceneWindow *> windows;
    return windows;
}

ivf::NodePtr findNode(const ivf::CompositeNodePtr &group, const std::string &name)
{
    if (!group)
        return nullptr;
    for (size_t i = 0; i < group->count(); ++i)
    {
        auto node = group->at(i);
        if (!node)
            continue;
        if (node->name() == name)
            return node;
        if (auto found = findNode(std::dynamic_pointer_cast<ivf::CompositeNode>(node), name))
            return found;
    }
    return nullptr;
}

} // namespace

/**
 * The window's HDR output settings as a target ("window"): exposure, gamma, tone mapping and
 * FXAA. The values are read from the window before each update, so pickup and the
 * on-screen controller see the current ones.
 */
class WindowSettingsTarget : public ivf::PropertyInspectable {
public:
    explicit WindowSettingsTarget(ivfui::GLFWSceneWindow &window) : m_window(&window)
    {
        read();
    }

    void read()
    {
        m_exposure = m_window->exposure();
        m_gamma = m_window->gamma();
        m_toneMapping = static_cast<int>(m_window->toneMapping());
        m_fxaa = m_window->fxaa();
    }

protected:
    void setupProperties() override
    {
        addProperty("Exposure", &m_exposure, 0.0, 4.0, "Output");
        addProperty("Gamma", &m_gamma, 1.0, 3.0, "Output");
        addProperty("Tone mapping", &m_toneMapping, 0.0, static_cast<double>(ivf::ToneMappingCount - 1), "Output");
        addProperty("FXAA", &m_fxaa, "Output");
    }

    void onPropertyChanged(const std::string &name) override
    {
        if (name == "Exposure" && m_exposure != m_window->exposure())
            m_window->setExposure(m_exposure);
        else if (name == "Gamma" && m_gamma != m_window->gamma())
            m_window->setGamma(m_gamma);
        else if (name == "Tone mapping" && m_toneMapping != static_cast<int>(m_window->toneMapping()))
            m_window->setToneMapping(
                static_cast<ivf::ToneMapping>(std::clamp(m_toneMapping, 0, ivf::ToneMappingCount - 1)));
        else if (name == "FXAA" && m_fxaa != m_window->fxaa())
            m_window->setFxaa(m_fxaa);
    }

private:
    ivfui::GLFWSceneWindow *m_window;
    float m_exposure{1.0f};
    float m_gamma{1.0f};
    int m_toneMapping{0};
    bool m_fxaa{false};
};

ControlSurface::ControlSurface(ivfui::GLFWSceneWindow &window, const std::filesystem::path &bindingsFile,
                               const ControlSurfaceKeys &keys)
    : m_window(&window), m_map(ControlMap::create()), m_devices(MidiDevices::create()), m_keys(keys)
{
    m_unattended = envSet("IVF2_EXIT_AFTER_FRAMES") || envSet("IVF2_SCREENSHOT");
    surfaceWindows().insert(&window);

    if (!bindingsFile.empty())
    {
        std::error_code ec;
        if (std::filesystem::exists(bindingsFile, ec))
            static_cast<void>(m_map->loadFile(bindingsFile)); // logged, and kept in loadError(); start without bindings
        else
            m_map->setPath(bindingsFile); // created when the first binding is saved
    }
    else
        m_autoSave = false;

    m_panel = MidiPanel::create(m_map, m_devices);
    m_panel->hide();
    m_controller = VirtualController::create(m_devices);
    m_controller->hide();
    const std::filesystem::path recording =
        bindingsFile.empty() ? std::filesystem::path("midi_replay.json")
                             : bindingsFile.parent_path() / (bindingsFile.stem().string() + ".replay.json");
    m_panel->setRecorder(&m_recorder, recording);
    window.addUiWindow(m_panel);
    window.addUiWindow(m_controller);

    if (keys.panel != ivf::Key::Unknown)
        window.addShortcutHelp(keyName(keys.panel), "MIDI panel: bindings, learn, devices", "MIDI");
    if (keys.controller != ivf::Key::Unknown)
        window.addShortcutHelp(keyName(keys.controller), "On-screen MIDI controller", "MIDI");
    window.addShortcutHelp("Right click a property", "MIDI learn (in the inspectors)", "MIDI");

    // "MIDI learn" in the inspectors' property menus of this window's ImGui context
    m_menuHook = ivfui::PropertyMenu::addHook([this](const ivfui::PropertyMenuContext &ctx) {
        if (!ctx.object || !ctx.property)
            return;
        std::string id;
        bool unnamedEffect = false;
        switch (ctx.source)
        {
        case ivfui::PropertySource::Effect:
            for (int i = 0; i < m_window->effectCount(); ++i)
                if (m_window->effect(i).get() == ctx.object.get())
                {
                    id = effectId(m_window->effect(i).get(), i);
                    unnamedEffect = m_window->effect(i)->name().empty();
                }
            break;
        case ivfui::PropertySource::Node:
            if (!ctx.objectName.empty())
                id = "node:" + ctx.objectName;
            break;
        case ivfui::PropertySource::Object:
            if (!ctx.objectName.empty())
                id = "object:" + ctx.objectName;
            break;
        }
        if (id.empty())
        {
            ImGui::BeginDisabled();
            ImGui::MenuItem("MIDI learn");
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("Give the object a name: bindings refer to it by name");
            return;
        }

        const auto existing = m_map->findBinding(TargetKind::Property, id, ctx.property->name, ctx.component);
        if (existing)
            ImGui::TextDisabled("MIDI: %s", m_map->bindings()[*existing].source.describe().c_str());
        if (ImGui::MenuItem(existing ? "MIDI learn again" : "MIDI learn"))
        {
            if (unnamedEffect)
                ivf::logWarning("The effect has no name; its MIDI binding uses \"" + id +
                                    "\", which changes when effects are reordered (Effect::setName())",
                                kContext);
            if (!m_map->target(id))
                m_map->addTarget(id, ctx.objectName.empty() ? id : ctx.objectName, ctx.object);
            m_map->learn(LearnRequest{TargetKind::Property, id, ctx.property->name, ctx.component});
            m_panel->show();
        }
        if (existing && ImGui::MenuItem("Clear MIDI binding"))
            m_map->removeBindings(TargetKind::Property, id, ctx.property->name, ctx.component);
    });

    m_windowSettings = std::make_shared<WindowSettingsTarget>(window);
    m_map->addTarget("window", "Window output", std::static_pointer_cast<ivf::PropertyInspectable>(m_windowSettings));

    syncEffects();
    resolveNodes();

    if (const char *replay = std::getenv("IVF2_MIDI_REPLAY"); replay != nullptr && replay[0] != '\0')
    {
        m_replayFromEnvironment = true;
        startReplay(replay);
    }
}

ControlSurface::~ControlSurface()
{
    ivfui::PropertyMenu::removeHook(m_menuHook);
    surfaceWindows().erase(m_window);
}

bool ControlSurface::hasSurface(const ivfui::GLFWSceneWindow &window)
{
    return surfaceWindows().count(&window) != 0;
}

void ControlSurface::resolveNodes()
{
    for (const Binding &b : m_map->bindings())
    {
        if (b.kind != TargetKind::Property || b.target.rfind("node:", 0) != 0 ||
            m_map->target(b.target))
            continue;
        const std::string name = b.target.substr(5);
        if (auto node = findNode(m_window->scene(), name))
            m_map->addTarget(b.target, "Node: " + name, std::static_pointer_cast<ivf::PropertyInspectable>(node));
    }
}

std::shared_ptr<ControlSurface> ControlSurface::create(ivfui::GLFWSceneWindow &window,
                                                       const std::filesystem::path &bindingsFile,
                                                       const ControlSurfaceKeys &keys)
{
    return std::make_shared<ControlSurface>(window, bindingsFile, keys);
}

std::string ControlSurface::effectId(const ivf::Effect *effect, int index) const
{
    const std::string name = effect ? effect->name() : std::string();
    return "effect:" + (name.empty() ? std::to_string(index) : name);
}

void ControlSurface::syncEffects()
{
    const int count = m_window->effectCount();
    bool same = static_cast<int>(m_effects.size()) == count;
    for (int i = 0; same && i < count; ++i)
        same = m_window->effect(i).get() == m_effects[static_cast<size_t>(i)];
    if (same)
        return;

    for (const std::string &id : m_effectIds)
        m_map->removeTarget(id);
    m_effects.clear();
    m_effectIds.clear();
    for (int i = 0; i < count; ++i)
    {
        auto effect = m_window->effect(i);
        const std::string id = effectId(effect.get(), i);
        m_map->addTarget(id, "Effect: " + (effect && !effect->name().empty() ? effect->name() : id),
                         std::static_pointer_cast<ivf::PropertyInspectable>(effect));
        m_effects.push_back(effect.get());
        m_effectIds.push_back(id);
    }
}

void ControlSurface::addNode(const std::shared_ptr<ivf::Node> &node)
{
    if (!node)
        return;
    if (node->name().empty())
    {
        ivf::logWarning("A node without a name cannot be a MIDI target (Node::setName())", kContext);
        return;
    }
    m_map->addTarget("node:" + node->name(), "Node: " + node->name(),
                     std::static_pointer_cast<ivf::PropertyInspectable>(node));
}

void ControlSurface::addTarget(const std::string &id, const std::string &label,
                               const std::shared_ptr<ivf::PropertyInspectable> &object)
{
    m_map->addTarget(id, label, object);
}

void ControlSurface::setDemoReplay(const std::filesystem::path &path)
{
    if (m_unattended && !m_replayFromEnvironment)
        startReplay(path);
}

void ControlSurface::startReplay(const std::filesystem::path &path)
{
    auto replay = MidiReplay::load(path);
    if (!replay)
        return; // logged
    m_replay = std::move(*replay);
    ivf::logInfo("Playing MIDI replay " + path.string() + " (" + std::to_string(m_replay->events().size()) +
                     " messages)",
                 kContext);
}

void ControlSurface::setAutoSave(bool autoSave)
{
    m_autoSave = autoSave;
}

void ControlSurface::setRecordingPath(const std::filesystem::path &path)
{
    m_panel->setRecorder(&m_recorder, path);
}

std::vector<ControlEvent> ControlSurface::update(double dt)
{
    syncEffects();
    m_windowSettings->read();

    // Edits of the file on disk (unless there are unsaved changes here), and nodes that
    // bindings name but that were not in the scene yet
    m_reloadTimer += dt;
    if (m_reloadTimer >= 1.0)
    {
        m_reloadTimer = 0.0;
        if (!m_map->modified())
            m_map->reloadIfChanged();
        resolveNodes();
    }

    if (m_replay)
        m_replay->update(dt, *m_devices);

    m_recorder.update(dt);
    auto events = m_map->update(dt, *m_devices, [this](const DeviceMessage &m) {
        m_recorder.record(m);
        if (m.device != m_controller->device())
            m_syncDelay = 0.5; // follow once the values have settled
    });
    if (m_syncDelay >= 0.0)
    {
        m_syncDelay -= dt;
        if (m_syncDelay < 0.0)
            m_controllerSynced = false;
    }
    for (const ControlEvent &e : events)
        if (e.type == ControlEvent::Type::Learned)
            m_controllerSynced = false;
    if (!m_controllerSynced)
    {
        m_controllerSynced = true;
        syncControllerPositions();
    }

    // Save a moment after the last change, so dragging a value in the editor saves once
    if (m_autoSave && m_map->modified() && !m_map->path().empty() && !m_unattended)
    {
        m_saveTimer += dt;
        if (m_saveTimer >= 1.0)
        {
            m_saveTimer = 0.0;
            static_cast<void>(m_map->saveFile()); // errors are logged
        }
    }
    else
        m_saveTimer = 0.0;
    return events;
}

void ControlSurface::syncControllerPositions()
{
    const ControllerLayout &layout = m_controller->layout();
    for (const Binding &b : m_map->bindings())
    {
        const Source &s = b.source;
        if (s.type != SourceType::ControlChange || s.encoding != Encoding::Absolute || b.isButton() ||
            (!s.device.empty() && s.device != m_controller->device()) || (s.channel >= 0 && s.channel != layout.channel))
            continue;
        const auto current = m_map->currentValue(b);
        if (!current)
            continue;
        const auto [min, max] = m_map->range(b);
        if (max == min)
            continue;
        const float position = b.response.unshape((*current - min) / (max - min));
        const int value = static_cast<int>(std::lround(std::clamp(position, 0.0f, 1.0f) * 127.0f));
        if (s.number >= layout.firstKnobCc && s.number < layout.firstKnobCc + layout.knobs)
            m_controller->setKnob(s.number - layout.firstKnobCc, value, false);
        else if (s.number >= layout.firstFaderCc && s.number < layout.firstFaderCc + layout.faders)
            m_controller->setFader(s.number - layout.firstFaderCc, value, false);
    }
}

bool ControlSurface::handleKey(ivf::Key key, ivf::InputAction action, ivf::Modifiers mods)
{
    if (action != ivf::InputAction::Press || !mods.none())
        return false;
    if (key == ivf::Key::Unknown)
        return false;
    if (key == m_keys.panel)
    {
        m_panel->toggleVisibility();
        return true;
    }
    if (key == m_keys.controller)
    {
        m_controller->toggleVisibility();
        return true;
    }
    return false;
}

} // namespace ivfmidi
