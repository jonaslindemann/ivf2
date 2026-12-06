/**
 * @file proc_terrain1.cpp
 * @brief An eroded island: noise, hydraulic and thermal erosion, a terrain material and water.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's terrain tools (phase 3 of ROADMAP_PROCEDURAL.md):
 *  - HeightField shaped by noise (ridges, domain warping, an island falloff) and a crater stamp
 *  - erodeHydraulic(): raindrops carve valleys and leave a flow map (rivers, wet ground)
 *  - erodeThermal(): steep slopes crumble into screes
 *  - terrainMesh() and TerrainMaterial: sand, grass, rock and snow chosen per pixel from height,
 *    slope and noise, darker along the flow, lit with the sun's shadows
 *  - Water with WaterMaterial and a planar reflection, under a procedural sky
 * The whole pipeline runs as one ProceduralNode job on a worker thread.
 */

#include <imgui.h>
#include <ivf/environment_map.h>
#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivf/planar_reflection.h>
#include <ivf/skybox.h>
#include <ivf/water_material.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

using namespace ivf;
using namespace ivfui;

namespace {

struct TerrainSettings {
    int seed{7};
    float height{30.0f};
    float ridges{0.6f};
    float warp{0.5f};
    float island{0.85f};
    bool crater{true};
    int droplets{60000};
    int thermal{20};
    int size{257}; // points per side
};

} // namespace

class TerrainWindow : public GLFWSceneWindow {
private:
    TerrainSettings m_settings;
    ivfproc::ProceduralNodePtr m_terrain;
    ivfproc::TerrainMaterialPtr m_material;
    WaterMaterialPtr m_water;
    PlanarReflectionPtr m_reflection;
    EnvironmentMapPtr m_environment;
    float m_snowLine{12.0f};
    float m_rockSlope{0.28f};
    bool m_wetness{true};

public:
    TerrainWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<TerrainWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<TerrainWindow>(w, h, title);
    }

    int onSetup() override
    {
        const glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.65f, 0.5f, 0.55f));
        m_environment = EnvironmentMap::create();
        SkySettings sky;
        sky.sunDirection = sunDirection;
        if (!m_environment->loadSky(sky))
            return -1; // logged
        add(Skybox::create(m_environment->cubemap()));

        auto lights = renderContext()->lights();
        lights->clearLights();
        lights->setUseShadows(true);
        auto sun = lights->addDirectionalLight();
        sun->setDirection(-sunDirection);
        sun->setDiffuseColor(glm::vec3(1.5f, 1.4f, 1.25f));
        sun->setSpecularColor(glm::vec3(0.0f));
        sun->setAmbientColor(glm::vec3(0.0f));
        sun->setCastShadows(true);
        sun->setShadowCascades(3);
        sun->setShadowDistance(140.0f);
        sun->setShadowMapSize(2048, 2048);
        sun->setShadowNormalBias(1.5f);
        sun->setEnabled(true);
        lights->apply();

        m_material = ivfproc::TerrainMaterial::create(3);
        if (!m_material)
            return -1; // logged
        m_material->setUseWetness(m_wetness);
        m_terrain = ivfproc::ProceduralNode::create();
        m_terrain->setMaterial(m_material);
        add(m_terrain);

        // Water at height 0, reflecting the island and the sky
        auto lake = Plane::create(3000.0, 3000.0, 4, 4); // to the horizon
        add(lake);
        m_reflection = PlanarReflection::create({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
        m_reflection->addHiddenNode(lake);
        addReflection(m_reflection);
        m_water = WaterMaterial::create(m_reflection);
        if (!m_water)
            return -1;
        m_water->setWaterColor({0.03f, 0.09f, 0.12f});
        m_water->setRippleStrength(0.25f);
        m_water->setRippleScale(0.08f); // long waves: the plane is large
        m_water->setDistortion(0.01f);
        m_water->setReflectivity(0.8f);
        lake->setMaterial(m_water);

        if (const char *v = std::getenv("IVF2_TERRAIN_SIZE"); v && v[0])
            m_settings.size = std::clamp(std::atoi(v), 65, 513);
        rebuild();

        cameraManipulator()->setCameraPosition({45.0f, 40.0f, 72.0f});
        cameraManipulator()->setCameraTarget({-10.0f, 3.0f, 0.0f});
        cameraManipulator()->setFarZ(6000.0);
        return 0;
    }

    void rebuild()
    {
        const TerrainSettings s = m_settings;
        m_terrain->generate([s] {
            // About 100 units across whatever the resolution
            const float cell = 100.0f / static_cast<float>(s.size - 1);
            ivfproc::HeightField terrain(s.size, s.size, cell);
            ivfproc::TerrainNoise shape;
            shape.height = s.height;
            shape.ridges = s.ridges;
            shape.warp = s.warp;
            shape.island = s.island;
            shape.fractal.frequency = 0.022f;
            ivfproc::addNoise(terrain, ivfproc::Noise(static_cast<std::uint32_t>(s.seed)), shape);
            if (s.crater)
                ivfproc::stampCrater(terrain, {14.0f, -10.0f}, 9.0f, 6.0f, 0.35f);

            std::vector<float> flow;
            if (s.droplets > 0)
            {
                ivfproc::HydraulicErosion erosion;
                // The same amount of rain per area at every resolution
                erosion.droplets = s.droplets * (s.size - 1) * (s.size - 1) / (256 * 256);
                erosion.seed = static_cast<std::uint32_t>(s.seed);
                ivfproc::erodeHydraulic(terrain, erosion, &flow);
            }
            if (s.thermal > 0)
                ivfproc::erodeThermal(terrain, s.thermal, 38.0f, 0.3f);
            return ivfproc::terrainMesh(terrain, {.wetness = flow});
        });
    }

    void onUpdate() override
    {
        ShaderMaterial::setGlobalUniform("time", static_cast<float>(elapsedTime()));
        m_material->setSnowLine(m_snowLine);
        m_material->setRockSlope(m_rockSlope);
        m_material->setUseWetness(m_wetness && m_settings.droplets > 0);
    }

    void onDrawUi() override
    {
        placeNextWindow(PanelPlacement::TopLeft);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 17.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Terrain");
        bool changed = false;
        changed |= ImGui::InputInt("Seed", &m_settings.seed);
        changed |= ImGui::SliderFloat("Height", &m_settings.height, 5.0f, 45.0f);
        changed |= ImGui::SliderFloat("Ridges", &m_settings.ridges, 0.0f, 1.0f);
        changed |= ImGui::SliderFloat("Warp", &m_settings.warp, 0.0f, 2.0f);
        changed |= ImGui::SliderFloat("Island", &m_settings.island, 0.0f, 1.0f);
        changed |= ImGui::Checkbox("Crater", &m_settings.crater);
        ImGui::SeparatorText("Erosion");
        changed |= ImGui::SliderInt("Raindrops", &m_settings.droplets, 0, 300000);
        changed |= ImGui::SliderInt("Thermal", &m_settings.thermal, 0, 100);
        changed |= ImGui::SliderInt("Resolution", &m_settings.size, 65, 513);
        if (changed)
            rebuild();
        ImGui::SeparatorText("Material");
        ImGui::SliderFloat("Snow line", &m_snowLine, 5.0f, 45.0f);
        ImGui::SliderFloat("Rock slope", &m_rockSlope, 0.05f, 0.6f);
        ImGui::Checkbox("Wet ground along the flow", &m_wetness);

        ImGui::Separator();
        const auto &stats = m_terrain->stats();
        ImGui::Text("%zu triangles, built in %.0f ms", stats.triangles, stats.milliseconds);
        if (m_terrain->building())
            ImGui::TextDisabled("Building...");
        ImGui::End();
    }
};

int main()
{
    auto app = GLFWApplication::create();
    app->hint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    app->hint(GLFW_CONTEXT_VERSION_MINOR, 3);
    app->hint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    app->hint(GLFW_SAMPLES, 4);

    auto win = TerrainWindow::create(1280, 720, "Procedural terrain");
    app->addWindow(win);
    return app->loop();
}
