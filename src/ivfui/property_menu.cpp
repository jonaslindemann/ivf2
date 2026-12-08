#include <ivfui/property_menu.h>

#include <imgui.h>

#include <algorithm>
#include <vector>

namespace ivfui {

namespace {

struct HookEntry {
    int id;
    ImGuiContext *context;
    PropertyMenuHook hook;
};

std::vector<HookEntry> &hooks()
{
    static std::vector<HookEntry> entries; // main thread only
    return entries;
}

int &nextId()
{
    static int id = 1;
    return id;
}

} // namespace

int PropertyMenu::addHook(PropertyMenuHook hook)
{
    const int id = nextId()++;
    hooks().push_back(HookEntry{id, ImGui::GetCurrentContext(), std::move(hook)});
    return id;
}

void PropertyMenu::removeHook(int id)
{
    std::erase_if(hooks(), [id](const HookEntry &e) { return e.id == id; });
}

bool PropertyMenu::active()
{
    ImGuiContext *context = ImGui::GetCurrentContext();
    return std::any_of(hooks().begin(), hooks().end(), [context](const HookEntry &e) { return e.context == context; });
}

void PropertyMenu::item(const PropertyMenuContext &context)
{
    if (!context.property || context.property->readOnly || !active())
        return;

    if (ImGui::BeginPopupContextItem())
    {
        ImGui::TextDisabled("%s", context.property->name.c_str());
        ImGui::Separator();
        ImGuiContext *current = ImGui::GetCurrentContext();
        // Copy: a hook may add or remove hooks
        const std::vector<HookEntry> entries = hooks();
        for (const HookEntry &e : entries)
            if (e.context == current && e.hook)
                e.hook(context);
        ImGui::EndPopup();
    }
}

} // namespace ivfui
