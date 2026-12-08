#pragma once

/**
 * @file scene_window_extension.h
 * @brief Extensions every GLFWSceneWindow creates for itself (MIDI control, tools, ...).
 *
 * A library registers a factory once (usually from main() or a generated source); every
 * GLFWSceneWindow then creates an extension after its onSetup(), updates it each frame before
 * onUpdate() and offers it key events after its built-in shortcuts and before onKey(). ivfui
 * itself knows nothing about the extensions (ivfmidi uses this for
 * ivfmidi::enableForSceneWindows()).
 */

#include <ivf/input.h>

#include <functional>
#include <memory>
#include <vector>

namespace ivfui {

class GLFWSceneWindow;

/**
 * @class SceneWindowExtension
 * @brief Something a scene window runs next to the application's own code.
 */
class SceneWindowExtension {
public:
    virtual ~SceneWindowExtension() = default;

    /** @brief Called every frame before the window's onUpdate(), with the frame time. */
    virtual void update(double /*dt*/)
    {
    }

    /**
     * @brief A key event the window's built-in shortcuts did not use.
     * @return true if the extension used it (the window's onKey() is still called).
     * Keys the window reserved (GLFWSceneWindow::reserveKey()) are not offered.
     */
    virtual bool key(ivf::Key /*key*/, ivf::InputAction /*action*/, ivf::Modifiers /*mods*/)
    {
        return false;
    }
};

using SceneWindowExtensionPtr = std::shared_ptr<SceneWindowExtension>;

/** @brief Makes an extension for a window, or nullptr when the window should have none. */
using SceneWindowExtensionFactory = std::function<SceneWindowExtensionPtr(GLFWSceneWindow &window)>;

namespace SceneWindowExtensions {

/** @brief Register a factory for the windows set up from now on; returns an id for remove(). */
int add(SceneWindowExtensionFactory factory);

/** @brief Unregister a factory (windows keep the extensions they have). */
void remove(int id);

/** @brief Make the extensions for @p window (called by GLFWSceneWindow after onSetup()). */
[[nodiscard]] std::vector<SceneWindowExtensionPtr> create(GLFWSceneWindow &window);

} // namespace SceneWindowExtensions

} // namespace ivfui
