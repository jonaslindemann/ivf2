#include <ivfui/ui_window.h>

#include <imgui.h>

using namespace ivfui;

UiWindow::UiWindow(const std::string &name) : m_name(name), m_visible(true)
{}

UiWindow::~UiWindow()
{}

std::shared_ptr<UiWindow> ivfui::UiWindow::create(const std::string &name)
{
    return std::make_shared<UiWindow>(name);
}

void ivfui::UiWindow::draw()
{
    if (m_visible)
    {
        doPreDraw();
        ImGui::Begin(m_name.c_str(), &m_visible, doWindowFlags()); //, nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        doDraw();
        ImGui::End();
        doPostDraw();
    }
}

void ivfui::UiWindow::setVisible(bool flag)
{
    m_visible = flag;
}

bool ivfui::UiWindow::visible() const
{
    return m_visible;
}

void ivfui::UiWindow::toggleVisibility()
{
    m_visible = !m_visible;
}

void ivfui::UiWindow::show()
{
    m_visible = true;
}

void ivfui::UiWindow::hide()
{
    m_visible = false;
}

void ivfui::UiWindow::update()
{
    doUpdate();
}

void ivfui::UiWindow::setSize(int width, int height)
{
    // Applied in doPreDraw(), just before the window begins (an ImGui call here would size
    // whichever window happens to begin next)
    m_width = width;
    m_height = height;
}

int ivfui::UiWindow::width() const
{
    return m_width;
}

int ivfui::UiWindow::height() const
{
    return m_height;
}

void ivfui::UiWindow::setPosition(int x, int y)
{
    // Applied in doPreDraw(), just before the window begins
    m_x = x;
    m_y = y;
}

void ivfui::UiWindow::setPlacement(PanelPlacement placement, int index)
{
    m_placement = placement;
    m_placementIndex = index;
}

ivfui::PanelPlacement ivfui::UiWindow::placement() const
{
    return m_placement;
}

int ivfui::UiWindow::placementIndex() const
{
    return m_placementIndex;
}

void ivfui::UiWindow::setStartCollapsed(bool collapsed)
{
    m_startCollapsed = collapsed;
}

bool ivfui::UiWindow::startCollapsed() const
{
    return m_startCollapsed;
}

int ivfui::UiWindow::x() const
{
    return m_x;
}

int ivfui::UiWindow::y() const
{
    return m_y;
}

void ivfui::UiWindow::setName(const std::string &name)
{
    m_name = name;
}

const std::string &ivfui::UiWindow::name() const
{
    return m_name;
}

void ivfui::UiWindow::doDraw()
{}

void ivfui::UiWindow::doPreDraw()
{
    // Set initial size and position for the window
    if (m_width > 0 && m_height > 0)
    {
        ImGui::SetNextWindowSize(ImVec2(static_cast<float>(m_width), static_cast<float>(m_height)), ImGuiCond_FirstUseEver);
    }

    if (m_x >= 0 && m_y >= 0)
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(m_x), static_cast<float>(m_y)), ImGuiCond_FirstUseEver);
    else
        placeNextWindow(m_placement, m_placementIndex);
    if (m_startCollapsed)
        ImGui::SetNextWindowCollapsed(true, ImGuiCond_FirstUseEver);
}

void ivfui::UiWindow::doPostDraw()
{}

void ivfui::UiWindow::doUpdate()
{}

ImGuiWindowFlags ivfui::UiWindow::doWindowFlags() const
{
    return ImGuiWindowFlags_AlwaysAutoResize;
}
