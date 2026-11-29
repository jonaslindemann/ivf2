#pragma once

/**
 * @file shortcuts_window.h
 * @brief A window listing keyboard and mouse shortcuts, grouped.
 */

#include <ivfui/ui_window.h>

#include <memory>
#include <string>
#include <vector>

namespace ivfui {

/**
 * @class ShortcutsWindow
 * @brief Lists keyboard and mouse shortcuts in groups ("View", "Camera", your application's).
 *
 * `GLFWSceneWindow` owns one, filled with its built-in shortcuts and opened with **?** or
 * Help > Keyboard shortcuts. Applications add their own with
 * `GLFWSceneWindow::addShortcutHelp()`. Groups are shown in the order they first appear.
 */
class ShortcutsWindow : public UiWindow {
public:
    /** @brief One line: the keys and what they do. */
    struct Entry {
        std::string group;
        std::string keys;
        std::string description;
    };

private:
    std::vector<Entry> m_entries;

public:
    explicit ShortcutsWindow(const std::string &name = "Keyboard shortcuts");

    [[nodiscard]] static std::shared_ptr<ShortcutsWindow> create(const std::string &name = "Keyboard shortcuts");

    /** @brief Add a line to @p group; an entry with the same group and keys is replaced. */
    void addShortcut(const std::string &group, const std::string &keys, const std::string &description);

    /** @brief Remove the line of @p group with @p keys, if there is one. */
    void removeShortcut(const std::string &group, const std::string &keys);

    /** @brief Remove all lines of @p group. */
    void removeGroup(const std::string &group);

    /** @brief All lines, in the order they were added. */
    [[nodiscard]] const std::vector<Entry> &entries() const;

protected:
    void doDraw() override;
};

using ShortcutsWindowPtr = std::shared_ptr<ShortcutsWindow>;

} // namespace ivfui
