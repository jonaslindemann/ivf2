#pragma once

/**
 * @file property_menu.h
 * @brief A right-click menu on the property widgets of the inspectors, filled by other libraries.
 *
 * EffectInspector, ObjectInspector and SceneInspector call PropertyMenu::item() after each
 * editable property widget. When hooks are registered for the current ImGui context, a right
 * click on the widget opens a menu and each hook adds its entries (ivfmidi adds "MIDI learn"
 * and "Clear MIDI binding"). ivfui itself knows nothing of the entries.
 *
 * @code
 * int id = ivfui::PropertyMenu::addHook([](const ivfui::PropertyMenuContext &ctx) {
 *     if (ImGui::MenuItem("Print"))
 *         ivf::logInfo(ctx.objectName + " / " + ctx.property->name);
 * });
 * ...
 * ivfui::PropertyMenu::removeHook(id);
 * @endcode
 */

#include <ivf/property_inspectable.h>

#include <functional>
#include <memory>
#include <string>

namespace ivfui {

/** @brief What kind of object an inspector shows. */
enum class PropertySource {
    Effect, ///< A post-processing effect (EffectInspector).
    Node,   ///< A scene node (SceneInspector).
    Object  ///< Any object (ObjectInspector).
};

/**
 * @struct PropertyMenuContext
 * @brief The property widget a menu was opened on.
 */
struct PropertyMenuContext {
    std::shared_ptr<ivf::PropertyInspectable> object; ///< The inspected object.
    PropertySource source{PropertySource::Object};
    std::string objectName;                ///< Name shown by the inspector (effect or node name).
    const ivf::Property *property{nullptr}; ///< Valid during the call only.
    int component{-1};                     ///< Vector component 0-3, or -1 for scalars.
};

using PropertyMenuHook = std::function<void(const PropertyMenuContext &)>;

/**
 * @brief Hooks that add entries to the property menu.
 *
 * Hooks belong to the ImGui context that is current when they are added, so the hooks of
 * one window do not appear in another. Call from the main thread.
 */
namespace PropertyMenu {

/** @brief Add a hook for the current ImGui context; returns an id for removeHook(). */
int addHook(PropertyMenuHook hook);

/** @brief Remove a hook. */
void removeHook(int id);

/** @brief Whether the current ImGui context has hooks. */
[[nodiscard]] bool active();

/**
 * @brief Call right after a property widget: opens the menu on a right click on it.
 *
 * Does nothing without hooks or for read-only properties.
 */
void item(const PropertyMenuContext &context);

} // namespace PropertyMenu

} // namespace ivfui
