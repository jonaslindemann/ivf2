#include <ivfui/panel_layout.h>

float ivfui::panelMargin()
{
    return 0.6f * ImGui::GetFontSize();
}

float ivfui::menuButtonReserve()
{
    // The menu button of GLFWSceneWindow is 1.25 font sizes high (glfw_scene_window.cpp)
    return 1.25f * ImGui::GetFontSize();
}

void ivfui::placeNextWindow(PanelPlacement placement, int index, ImGuiCond cond)
{
    if (placement == PanelPlacement::Free)
        return;

    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const ImVec2 min = viewport->WorkPos;
    const ImVec2 max(min.x + viewport->WorkSize.x, min.y + viewport->WorkSize.y);
    const float margin = panelMargin();
    const float step = ImGui::GetFrameHeight() + 0.3f * ImGui::GetFontSize(); // one title bar
    const float shift = static_cast<float>(index < 0 ? 0 : index) * step; // stacked, one title bar apart

    ImVec2 pos;
    ImVec2 pivot;
    switch (placement)
    {
    case PanelPlacement::TopLeft:
        pos = ImVec2(min.x + margin, min.y + menuButtonReserve() + margin + shift);
        pivot = ImVec2(0.0f, 0.0f);
        break;
    case PanelPlacement::TopRight:
        pos = ImVec2(max.x - margin, min.y + margin + shift);
        pivot = ImVec2(1.0f, 0.0f);
        break;
    case PanelPlacement::BottomLeft:
        pos = ImVec2(min.x + margin, max.y - margin - shift);
        pivot = ImVec2(0.0f, 1.0f);
        break;
    case PanelPlacement::BottomRight:
        pos = ImVec2(max.x - margin, max.y - margin - shift);
        pivot = ImVec2(1.0f, 1.0f);
        break;
    case PanelPlacement::Center:
    default:
        pos = ImVec2(0.5f * (min.x + max.x) + shift, 0.5f * (min.y + max.y) + shift);
        pivot = ImVec2(0.5f, 0.5f);
        break;
    }
    ImGui::SetNextWindowPos(pos, cond, pivot);
}
