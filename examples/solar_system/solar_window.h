#pragma once

#include <memory>
#include <string>
#include <vector>

#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivf/glow_material.h>
#include <ivf/instanced_mesh_node.h>
#include <ivf/mip_bloom_effect.h>
#include <ivf/pbr_material.h>
#include <ivfui/ui.h>

#include "orbit_trails.h"
#include "solar_panel.h"
#include "solar_system.h"

namespace solar_ui {

/**
 * The solar system window: planets drawn as one InstancedMeshNode, suns as glowing spheres
 * with a point light each, orbit trails in one line mesh, an instanced starfield, bloom and
 * ACES tone mapping.
 */
class SolarWindow : public ivfui::GLFWSceneWindow {
private:
    solar::SolarSystemPtr m_solarSystem;
    ViewSettings m_settings;

    ivf::InstancedMeshNodePtr m_planets;
    ivf::PBRMaterialPtr m_planetMaterial;
    std::vector<glm::vec4> m_planetColors;
    std::vector<float> m_planetRadii;

    ivf::CompositeNodePtr m_suns;
    std::vector<ivf::TransformNodePtr> m_sunNodes;
    std::vector<ivf::GlowMaterialPtr> m_sunGlows;
    std::vector<ivf::PointLightPtr> m_sunLights;
    bool m_lightsDirty{true};
    float m_appliedSunLight{-1.0f};

    OrbitTrailsPtr m_trails;
    ivf::InstancedMeshNodePtr m_stars;
    ivf::MaterialPtr m_starMaterial;
    ivf::MipBloomEffectPtr m_bloom;

    SolarPanelPtr m_solarPanel;
    ivfui::FpsWindowPtr m_fpsWindow;

    solar::ClearSunsFunc m_clearSunsFunc;
    solar::ClearPlanetsFunc m_clearPlanetsFunc;
    solar::CreatePlanetFunc m_createPlanetFunc;
    solar::CreateSunFunc m_createSunFunc;
    solar::UpdatePlanetPosFunc m_updatePlanetPosFunc;

    void resetTrails();
    void updateSuns();

public:
    SolarWindow(int width, int height, const std::string &title);

    ~SolarWindow() override;

    static std::shared_ptr<SolarWindow> create(int width, int height, const std::string &title);

    int onSetup() override;
    void onUpdate() override;
    void onKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods) override;

    void onClearPlanets();
    void onClearSuns();
    void onCreatePlanet(size_t idx, double x, double y, double z, double m);
    void onCreateSun(size_t idx, double x, double y, double z, double m);
    void onUpdatePlanetPos(size_t idx, double x, double y, double z);
};

using SolarWindowPtr = std::shared_ptr<SolarWindow>;

} // namespace solar_ui
