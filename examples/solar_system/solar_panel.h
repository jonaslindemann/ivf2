#pragma once

#include <memory>
#include <string>

#include <ivfui/ui_window.h>

#include "solar_system.h"

namespace solar_ui {

/** What the panel changes in the window (applied by SolarWindow::onUpdate()). */
struct ViewSettings {
    float speed{1.0f};          ///< Simulation speed.
    bool trails{true};          ///< Show the orbit trails.
    int trailLength{80};        ///< Positions per trail.
    float bloom{0.8f};          ///< Bloom intensity.
    float exposure{1.0f};       ///< Exposure of the tone mapping.
    float stars{1.0f};          ///< Brightness of the stars.
    float sunLight{1.0f};       ///< Brightness of the suns' light.
    bool resetRequested{false}; ///< Rebuild the system with the initial settings.
};

class SolarPanel : public ivfui::UiWindow {
private:
    solar::SolarSystemPtr m_solarSystem;
    ViewSettings *m_settings{nullptr};

    int m_nPlanets{0};
    int m_nSuns{0};
    float m_planetRadiusMin{0.0f};
    float m_planetRadiusMax{0.0f};
    float m_planetSpeedMin{0.0f};
    float m_planetSpeedMax{0.0f};
    float m_planetMassMin{0.0f};
    float m_planetMassMax{0.0f};

public:
    explicit SolarPanel(const std::string &caption);

    static std::shared_ptr<SolarPanel> create(const std::string &caption);

    void setSolarSystem(solar::SolarSystemPtr solarSystem);
    void setSettings(ViewSettings *settings);

    /** Read the initial settings from the solar system. */
    void update();

    void doPreDraw() override;
    void doDraw() override;
};

using SolarPanelPtr = std::shared_ptr<SolarPanel>;

} // namespace solar_ui
