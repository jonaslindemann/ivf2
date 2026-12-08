#include <ivfmidi/scene_window_midi.h>

#include <ivfmidi/control_surface.h>

#include <ivf/logger.h>

#include <ivfui/glfw_scene_window.h>
#include <ivfui/scene_window_extension.h>

#include <cstdlib>
#include <cstring>
#include <memory>

namespace ivfmidi {

namespace {

class MidiExtension : public ivfui::SceneWindowExtension {
public:
    explicit MidiExtension(ControlSurfacePtr surface) : m_surface(std::move(surface))
    {
    }

    void update(double dt) override
    {
        static_cast<void>(m_surface->update(dt)); // callbacks are the application's; nothing to do with events
    }

    bool key(ivf::Key key, ivf::InputAction action, ivf::Modifiers mods) override
    {
        return m_surface->handleKey(key, action, mods);
    }

private:
    ControlSurfacePtr m_surface;
};

int g_factoryId = 0;
int g_windowCount = 0;

} // namespace

bool enableForSceneWindows(const SceneWindowMidiOptions &options)
{
    if (g_factoryId != 0)
        return true;
    g_factoryId = ivfui::SceneWindowExtensions::add([options](ivfui::GLFWSceneWindow &window) -> ivfui::SceneWindowExtensionPtr {
        const char *midi = std::getenv("IVF2_MIDI");
        if (midi != nullptr && std::strcmp(midi, "0") == 0)
            return nullptr;
        if (ControlSurface::hasSurface(window))
            return nullptr; // the window has its own

        const std::string name = options.name.empty() ? std::string("ivf2") : options.name;
        const int index = ++g_windowCount;
        const std::string file = name + "_midi" + (index > 1 ? "_" + std::to_string(index) : std::string()) + ".json";
        const std::filesystem::path path = options.directory.empty() ? std::filesystem::path(file) : options.directory / file;
        ivf::logInfo("MIDI control: F5 panel, F6 on-screen controller, bindings in " + path.string(), "ControlSurface");
        return std::make_shared<MidiExtension>(ControlSurface::create(window, path));
    });
    return true;
}

void disableForSceneWindows()
{
    if (g_factoryId == 0)
        return;
    ivfui::SceneWindowExtensions::remove(g_factoryId);
    g_factoryId = 0;
}

} // namespace ivfmidi
