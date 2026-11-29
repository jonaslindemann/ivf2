#include <ivfui/shortcuts_window.h>

#include <imgui.h>

#include <algorithm>

using namespace ivfui;

ShortcutsWindow::ShortcutsWindow(const std::string &name) : UiWindow(name)
{
    setPlacement(PanelPlacement::Center, 0);
}

std::shared_ptr<ShortcutsWindow> ShortcutsWindow::create(const std::string &name)
{
    return std::make_shared<ShortcutsWindow>(name);
}

void ShortcutsWindow::addShortcut(const std::string &group, const std::string &keys, const std::string &description)
{
    for (auto &entry : m_entries)
        if (entry.group == group && entry.keys == keys)
        {
            entry.description = description;
            return;
        }
    m_entries.push_back({group, keys, description});
}

void ShortcutsWindow::removeShortcut(const std::string &group, const std::string &keys)
{
    std::erase_if(m_entries,
                  [&](const Entry &entry) { return entry.group == group && entry.keys == keys; });
}

void ShortcutsWindow::removeGroup(const std::string &group)
{
    std::erase_if(m_entries, [&group](const Entry &entry) { return entry.group == group; });
}

const std::vector<ShortcutsWindow::Entry> &ShortcutsWindow::entries() const
{
    return m_entries;
}

void ShortcutsWindow::doDraw()
{
    // Groups in the order they first appear
    std::vector<std::string> groups;
    for (const auto &entry : m_entries)
        if (std::find(groups.begin(), groups.end(), entry.group) == groups.end())
            groups.push_back(entry.group);

    // One key column for all groups, so the descriptions line up
    float keyWidth = 0.0f;
    for (const auto &entry : m_entries)
        keyWidth = std::max(keyWidth, ImGui::CalcTextSize(entry.keys.c_str()).x);
    keyWidth += 1.5f * ImGui::GetFontSize();

    for (const auto &group : groups)
    {
        ImGui::SeparatorText(group.c_str());
        for (const auto &entry : m_entries)
        {
            if (entry.group != group)
                continue;
            const float x = ImGui::GetCursorPosX();
            ImGui::TextColored(ImVec4(0.95f, 0.8f, 0.45f, 1.0f), "%s", entry.keys.c_str());
            ImGui::SameLine(x + keyWidth);
            ImGui::TextUnformatted(entry.description.c_str());
        }
    }
    ImGui::Spacing();
    ImGui::TextDisabled("Press ? again to close");
}
