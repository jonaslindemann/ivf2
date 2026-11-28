#include "solar_panel.h"

#include <imgui.h>
#include <ivf/uniform_blocks.h>

#include <format>

using namespace solar_ui;

SolarPanel::SolarPanel(const std::string &caption) : ivfui::UiWindow(caption)
{}

std::shared_ptr<SolarPanel> SolarPanel::create(const std::string &caption)
{
    return std::make_shared<SolarPanel>(caption);
}

void SolarPanel::setSolarSystem(solar::SolarSystemPtr solarSystem)
{
    m_solarSystem = std::move(solarSystem);
}

void SolarPanel::setSettings(ViewSettings *settings)
{
    m_settings = settings;
}

void SolarPanel::update()
{
    if (!m_solarSystem)
        return;

    m_nPlanets = m_solarSystem->planetCount();
    m_nSuns = m_solarSystem->sunCount();
    m_planetMassMax = static_cast<float>(m_solarSystem->planetMassMax());
    m_planetMassMin = static_cast<float>(m_solarSystem->planetMassMin());
    m_planetRadiusMax = static_cast<float>(m_solarSystem->planetRadiusMax());
    m_planetRadiusMin = static_cast<float>(m_solarSystem->planetRadiusMin());
    m_planetSpeedMin = static_cast<float>(m_solarSystem->planetSpeedMin());
    m_planetSpeedMax = static_cast<float>(m_solarSystem->planetSpeedMax());
}

void SolarPanel::doPreDraw()
{
    // Top right of the window at first (the FPS window takes the top left)
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 10.0f, viewport->WorkPos.y + 10.0f),
                            ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
}

void SolarPanel::doDraw()
{
    if (!m_solarSystem || !m_settings)
        return;

    ImGui::SeparatorText("Simulation");
    if (ImGui::Button(m_solarSystem->isRunning() ? "Pause (P)" : "Run (P)"))
    {
        if (m_solarSystem->isRunning())
            m_solarSystem->pause();
        else
            m_solarSystem->run();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset (R)"))
        m_settings->resetRequested = true;
    ImGui::SliderFloat("Speed", &m_settings->speed, 0.0f, 4.0f, "%.2f");

    ImGui::SeparatorText("Initial settings (applied on reset)");
    if (ImGui::SliderInt("Planets", &m_nPlanets, 2, 5000))
        m_solarSystem->setPlanetCount(m_nPlanets);
    if (ImGui::SliderInt("Suns", &m_nSuns, 1, ivf::MaxPointLights))
        m_solarSystem->setSunCount(m_nSuns);
    if (ImGui::DragFloatRange2("Orbit radius", &m_planetRadiusMin, &m_planetRadiusMax, 0.5f, 5.0f, 200.0f))
    {
        m_solarSystem->setPlanetRadiusMin(m_planetRadiusMin);
        m_solarSystem->setPlanetRadiusMax(m_planetRadiusMax);
    }
    if (ImGui::DragFloatRange2("Speed range", &m_planetSpeedMin, &m_planetSpeedMax, 0.1f, 0.0f, 100.0f))
    {
        m_solarSystem->setPlanetSpeedMin(m_planetSpeedMin);
        m_solarSystem->setPlanetSpeedMax(m_planetSpeedMax);
    }
    if (ImGui::DragFloatRange2("Planet mass", &m_planetMassMin, &m_planetMassMax, 0.05f, 0.05f, 20.0f))
    {
        m_solarSystem->setPlanetMassMin(m_planetMassMin);
        m_solarSystem->setPlanetMassMax(m_planetMassMax);
    }

    ImGui::SeparatorText("Sun masses");
    for (int i = 0; i < m_solarSystem->sunCount(); ++i)
    {
        auto sun = m_solarSystem->sunAt(i);
        const std::string label = std::format("Sun {}", i + 1);
        ImGui::DragScalar(label.c_str(), ImGuiDataType_Double, sun->massPtr(), 0.1f, nullptr, nullptr, "%.2f");
    }

    ImGui::SeparatorText("Look");
    ImGui::Checkbox("Trails (L)", &m_settings->trails);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
    ImGui::SliderInt("Length", &m_settings->trailLength, 0, 300);
    ImGui::SliderFloat("Sunlight", &m_settings->sunLight, 0.0f, 3.0f, "%.2f");
    ImGui::SliderFloat("Bloom", &m_settings->bloom, 0.0f, 2.0f, "%.2f");
    ImGui::SliderFloat("Exposure", &m_settings->exposure, 0.2f, 3.0f, "%.2f");
    ImGui::SliderFloat("Stars", &m_settings->stars, 0.0f, 2.0f, "%.2f");
    ImGui::Text("%d planets in one instanced draw call", m_solarSystem->planetCount());
}
