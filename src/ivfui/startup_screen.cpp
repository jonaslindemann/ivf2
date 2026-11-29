#include <ivfui/startup_screen.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <sstream>

using namespace ivfui;

namespace {

constexpr std::size_t kMaxLines = 200;

ImU32 rgb(int r, int g, int b)
{
    return IM_COL32(r, g, b, 255);
}

// Cut a line to the width with "..." (in the current font)
std::string fitText(const std::string &text, float width)
{
    if (ImGui::CalcTextSize(text.c_str()).x <= width)
        return text;
    std::string s = text;
    while (!s.empty() && ImGui::CalcTextSize((s + "...").c_str()).x > width)
        s.pop_back();
    return s + "...";
}

// A key or mouse button pressed this frame
bool anyInput()
{
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
        if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
            return true;
    return false;
}

} // namespace

std::unique_ptr<StartupScreen> StartupScreen::create()
{
    return std::make_unique<StartupScreen>();
}

void StartupScreen::add(Level level, const std::string &message)
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    std::istringstream stream(message);
    std::string line;
    while (std::getline(stream, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.find_first_not_of(" \t") == std::string::npos)
            continue;
        m_lines.push_back({level, line});
        if (m_lines.size() > kMaxLines)
            m_lines.pop_front();
    }
}

std::vector<StartupScreen::Line> StartupScreen::lines() const
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    return {m_lines.begin(), m_lines.end()};
}

void StartupScreen::setFailed(int errorCode)
{
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_failed = true;
        m_ready = false;
        const bool logged =
            std::any_of(m_lines.begin(), m_lines.end(), [](const Line &l) { return l.level == Level::Error; });
        if (logged)
            return;
    }
    add(Level::Error, "Setup failed with error code " + std::to_string(errorCode));
}

bool StartupScreen::failed() const
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    return m_failed;
}

void StartupScreen::setReady(double now, double duration)
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_ready = true;
    m_readyStart = now;
    m_readyDuration = std::max(duration, 0.0);
}

bool StartupScreen::ready() const
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    return m_ready;
}

bool StartupScreen::readyElapsed(double now) const
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    return m_ready && now - m_readyStart >= m_readyDuration;
}

void StartupScreen::setFooter(const std::string &footer)
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_footer = footer;
}

ImVec4 StartupScreen::backgroundColor()
{
    return ImVec4(27.0f / 255.0f, 27.0f / 255.0f, 27.0f / 255.0f, 1.0f);
}

StartupScreen::Action StartupScreen::draw(double time, ImFont *mono)
{
    std::vector<Line> all;
    std::string footer;
    bool failed = false;
    bool ready = false;
    float remaining = 0.0f; // ready: fraction of the delay left
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        all.assign(m_lines.begin(), m_lines.end());
        footer = m_footer;
        failed = m_failed;
        ready = m_ready;
        if (ready && m_readyDuration > 0.0)
            remaining = static_cast<float>(std::clamp(1.0 - (time - m_readyStart) / m_readyDuration, 0.0, 1.0));
    }
    const bool expanded = failed || ready; // after setup: show the messages that fit

    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImDrawList *dl = ImGui::GetBackgroundDrawList(const_cast<ImGuiViewport *>(viewport));
    const float F = ImGui::GetFontSize();
    const ImVec2 min = viewport->Pos;
    const ImVec2 size = viewport->Size;
    const ImVec2 centre(min.x + 0.5f * size.x, min.y + 0.5f * size.y);
    const float lineH = 1.5f * F;
    const float monoSize = 0.82f * F;
    const ImU32 yellow = rgb(255, 212, 59);

    dl->AddRectFilled(min, ImVec2(min.x + size.x, min.y + size.y), rgb(27, 27, 27));

    // Heights of the parts: spinner, gap, title, gap, log box, (button or hint)
    const float spinR = 0.95f * F;
    const float titleH = 1.3f * F;
    const float boxPad = 1.0f * F;
    const float belowH = failed ? 3.0f * F : ready ? 2.6f * F : 0.0f;
    const float fixedH = 2.0f * spinR + 1.5f * F + titleH + 1.6f * F + belowH + 2.0f * boxPad - 0.5f * F;

    // Loading: the last three messages; after setup: as many as fit (at most 12)
    std::size_t shown = 3;
    if (expanded)
    {
        const float room = size.y - 4.0f * F - fixedH;
        shown = static_cast<std::size_t>(std::clamp(static_cast<int>(room / lineH), 3, 12));
    }
    const std::size_t first = all.size() > shown ? all.size() - shown : 0;
    const std::vector<Line> lines(all.begin() + static_cast<std::ptrdiff_t>(first), all.end());
    const std::size_t rows = std::max<std::size_t>(lines.size(), 1);

    const float boxW = std::min(30.0f * F, size.x - 2.0f * F);
    const float boxH = 2.0f * boxPad + static_cast<float>(rows) * lineH - 0.5f * F;
    const float total = fixedH - 2.0f * boxPad + 0.5f * F + boxH;
    float y = std::max(min.y + F, centre.y - 0.5f * total - 0.06f * size.y);

    // Spinner: an ivf yellow arc turning on a dim ring; a yellow ring with a check mark when
    // ready, a red ring with a cross on failure
    const ImVec2 sc(centre.x, y + spinR);
    const float stroke = 0.12f * F;
    if (failed)
    {
        const ImU32 red = rgb(214, 96, 96);
        const float k = 0.32f * spinR;
        dl->AddCircle(sc, spinR, red, 64, stroke);
        dl->AddLine(ImVec2(sc.x - k, sc.y - k), ImVec2(sc.x + k, sc.y + k), red, stroke);
        dl->AddLine(ImVec2(sc.x + k, sc.y - k), ImVec2(sc.x - k, sc.y + k), red, stroke);
    }
    else if (ready)
    {
        const float k = 0.36f * spinR;
        dl->AddCircle(sc, spinR, yellow, 64, stroke);
        const ImVec2 check[] = {ImVec2(sc.x - k, sc.y + 0.05f * spinR), ImVec2(sc.x - 0.25f * k, sc.y + 0.75f * k),
                                ImVec2(sc.x + k, sc.y - 0.6f * k)};
        dl->AddPolyline(check, 3, yellow, ImDrawFlags_None, stroke);
    }
    else
    {
        dl->AddCircle(sc, spinR, rgb(52, 52, 52), 64, stroke);
        const float a0 = static_cast<float>(std::fmod(time * 4.2, 6.283185307179586));
        dl->PathArcTo(sc, spinR, a0, a0 + 1.5708f, 32);
        dl->PathStroke(yellow, ImDrawFlags_None, stroke);
    }
    y += 2.0f * spinR + 1.5f * F;

    // Title
    const char *title = failed ? "Could not load the scene" : ready ? "Scene loaded" : "Loading scene";
    ImFont *font = ImGui::GetFont();
    const ImVec2 ts = font->CalcTextSizeA(titleH, FLT_MAX, 0.0f, title);
    dl->AddText(font, titleH, ImVec2(centre.x - 0.5f * ts.x, y), rgb(236, 236, 236), title);
    y += titleH + 1.6f * F;

    // Log box
    const ImVec2 b0(centre.x - 0.5f * boxW, y);
    const ImVec2 b1(centre.x + 0.5f * boxW, y + boxH);
    dl->AddRectFilled(b0, b1, rgb(36, 36, 36), 0.3f * F);
    dl->AddRect(b0, b1, failed ? rgb(90, 52, 52) : rgb(51, 51, 51), 0.3f * F, 0, 1.0f);

    ImGui::PushFont(mono, monoSize);
    const float textW = boxW - 2.0f * boxPad;
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        const Line &line = lines[i];
        ImU32 color;
        if (line.level == Level::Error)
            color = rgb(232, 112, 112);
        else if (line.level == Level::Warning)
            color = rgb(230, 184, 92);
        else if (expanded)
            color = rgb(170, 170, 170);
        else
        {
            // Fade with age: the newest brightest
            constexpr int grey[] = {236, 168, 112};
            const int g = grey[std::min<std::size_t>(lines.size() - 1 - i, 2)];
            color = rgb(g, g, g);
        }
        const std::string text = fitText(line.text, textW);
        dl->AddText(ImVec2(b0.x + boxPad, b0.y + boxPad + static_cast<float>(i) * lineH), color, text.c_str());
    }
    ImGui::PopFont();
    y += boxH;

    Action action = Action::None;

    // Ready: a bar counting down the delay and a hint; any click or key continues
    if (ready)
    {
        const float barY = y + 0.9f * F;
        const float barH = 0.15f * F;
        dl->AddRectFilled(ImVec2(b0.x, barY), ImVec2(b1.x, barY + barH), rgb(44, 44, 44), barH);
        dl->AddRectFilled(ImVec2(b0.x, barY), ImVec2(b0.x + remaining * boxW, barY + barH), yellow, barH);

        const char *hint = "Click or press a key to continue";
        const ImVec2 hs = ImGui::CalcTextSize(hint);
        dl->AddText(ImVec2(centre.x - 0.5f * hs.x, barY + barH + 0.7f * F), rgb(120, 120, 120), hint);

        if (anyInput())
            action = Action::Continue;
    }

    // Failed: Quit button (a window, so it takes input), Esc does the same
    if (failed)
    {
        const ImVec2 bs(7.0f * F, 1.8f * F);
        ImGui::SetNextWindowPos(ImVec2(centre.x - 0.5f * bs.x, y + 1.2f * F));
        ImGui::SetNextWindowBgAlpha(0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::Begin("##ivf_startup_quit", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.3f * F);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.2f, 0.2f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.28f, 0.28f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.34f, 0.34f, 0.34f, 1.0f));
        const bool quit = ImGui::Button("Quit", bs);
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
        ImGui::End();
        ImGui::PopStyleVar(2);
        if (quit || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            action = Action::Quit;
    }

    // Footer
    if (!footer.empty())
    {
        ImGui::PushFont(mono, 0.7f * F);
        const ImVec2 fs = ImGui::CalcTextSize(footer.c_str());
        dl->AddText(ImVec2(min.x + size.x - fs.x - F, min.y + size.y - fs.y - 0.9f * F), rgb(95, 95, 95),
                    footer.c_str());
        ImGui::PopFont();
    }

    return action;
}
