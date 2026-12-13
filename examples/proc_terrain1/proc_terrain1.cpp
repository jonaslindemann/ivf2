/**
 * @file proc_terrain1.cpp
 * @brief An eroded island: noise, hydraulic and thermal erosion, a terrain material and water.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's terrain tools (phase 3 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - HeightField shaped by noise (ridges, domain warping, an island falloff) and a crater stamp
 *  - erodeHydraulic(): raindrops carve valleys and leave a flow map (rivers, wet ground)
 *  - erodeThermal(): steep slopes crumble into screes
 *  - terrainMesh() and TerrainMaterial: sand, grass, rock and snow chosen per pixel from height,
 *    slope and noise, darker along the flow, lit with the sun's shadows
 *  - riverMesh(): water surfaces along the flow map, where it carries enough water
 *  - Level of detail: terrainLodChunks() and TerrainLodNode draw distant chunks coarser
 *  - Water with WaterMaterial and a planar reflection, under a procedural sky
 * The whole pipeline runs on a worker thread (in the browser: when the settings change).
 */

#include <imgui.h>
#include <ivf/environment_map.h>
#include <ivf/gl.h>
#include <ivf/logger.h>
#include <ivf/nodes.h>
#include <ivf/pbr_material.h>
#include <ivf/planar_reflection.h>
#include <ivf/skybox.h>
#include <ivf/water_material.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

#include <chrono>
#include <format>
#include <future>

using namespace ivf;
using namespace ivfui;

namespace {

// Lighter defaults in the browser (WebGL; CI renders it in software)
#if defined(__EMSCRIPTEN__)
constexpr bool Web = true;
#else
constexpr bool Web = false;
#endif

struct TerrainSettings {
    int seed{7};
    float height{30.0f};
    float ridges{0.6f};
    float warp{0.5f};
    float island{0.85f};
    bool crater{true};
    int droplets{20000};
    int thermal{20};
    int size{Web ? 129 : 257}; // points per side
    bool rivers{true};
};

struct Terrain {
    std::vector<ivfproc::TerrainChunk> chunks;
    MeshData rivers;
    double milliseconds{0.0};
};

Terrain buildTerrain(const TerrainSettings &s)
{
    const auto started = std::chrono::steady_clock::now();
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
        erosion.droplets = static_cast<int>(static_cast<std::int64_t>(s.droplets) * (s.size - 1) * (s.size - 1) / (256 * 256));
        erosion.seed = static_cast<std::uint32_t>(s.seed);
        ivfproc::erodeHydraulic(terrain, erosion, &flow);
    }
    if (s.thermal > 0)
        ivfproc::erodeThermal(terrain, s.thermal, 38.0f, 0.3f);

    Terrain result;
    // Chunks of 32 cells at four levels (32, 16, 8 and 4 cells across)
    result.chunks = ivfproc::terrainLodChunks(terrain, 32, 4, 0.3f, flow);
    if (s.rivers)
    {
        // Rivers along the drainage network (connected channels down to the sea)
        const auto drainage = ivfproc::flowAccumulation(terrain, 0.0f);
        result.rivers = ivfproc::riverMesh(terrain, drainage,
                                           {.coverage = 0.012f, .depth = 0.25f, .seaLevel = 0.05f, .width = 2.0f});
    }
    result.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return result;
}

} // namespace

class TerrainWindow : public GLFWSceneWindow {
private:
    TerrainSettings m_settings;
    ivfproc::TerrainLodNodePtr m_terrain;
    MeshNodePtr m_rivers;
    std::future<Terrain> m_building;
    bool m_pending{false};
    bool m_unattended{false};
    double m_milliseconds{0.0};
    std::size_t m_riverTriangles{0};
    float m_lodDistance{30.0f};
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
        sun->setShadowCascades(Web ? 2 : 3);
        sun->setShadowDistance(140.0f);
        sun->setShadowMapSize(Web ? 1024 : 2048, Web ? 1024 : 2048);
        sun->setShadowNormalBias(1.5f);
        sun->setEnabled(true);
        lights->apply();

        m_material = ivfproc::TerrainMaterial::create(3);
        if (!m_material)
            return -1; // logged
        m_material->setUseWetness(m_wetness);
        m_terrain = ivfproc::TerrainLodNode::create();
        m_terrain->setMaterial(m_material);
        add(m_terrain);

        // Rivers: dark, glossy water reflecting the sky
        auto river = PBRMaterial::create();
        river->setAlbedo({0.04f, 0.1f, 0.12f, 1.0f});
        river->setRoughness(0.06f);
        river->setEnvironment(m_environment);
        m_rivers = MeshNode::create();
        m_rivers->setMaterial(river);
        m_rivers->setCastShadows(false);
        add(m_rivers);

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

        const char *exitAfter = std::getenv("IVF2_EXIT_AFTER_FRAMES");
        m_unattended = exitAfter != nullptr && exitAfter[0] != '\0';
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
        if (m_building.valid())
        {
            m_pending = true; // the newest settings are built when the running build is done
            return;
        }
#if defined(__EMSCRIPTEN__)
        const auto policy = std::launch::deferred; // no threads in the browser
#else
        const auto policy = m_unattended ? std::launch::deferred : std::launch::async;
#endif
        m_building = std::async(policy, buildTerrain, m_settings);
        if (policy == std::launch::deferred)
            apply(m_building.get());
    }

    void apply(Terrain terrain)
    {
        m_terrain->setChunks(std::move(terrain.chunks));
        m_rivers->createFromMeshData(terrain.rivers);
        m_rivers->setVisible(!terrain.rivers.indices.empty());
        m_milliseconds = terrain.milliseconds;
        m_riverTriangles = terrain.rivers.indices.size();
        ivf::logInfo(std::format("Built in {:.0f} ms: {} chunks, rivers of {} triangles", m_milliseconds,
                                 m_terrain->chunkCount(), m_riverTriangles),
                     "Terrain");
    }

    void onUpdate() override
    {
        if (m_building.valid() && m_building.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            apply(m_building.get());
            if (m_pending)
            {
                m_pending = false;
                rebuild();
            }
        }
        m_terrain->setLodDistance(m_lodDistance);
        m_terrain->update(cameraManipulator()->cameraPosition());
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
        changed |= ImGui::Checkbox("Rivers", &m_settings.rivers);
        if (changed)
            rebuild();
        ImGui::SliderFloat("Detail distance", &m_lodDistance, 5.0f, 200.0f);
        ImGui::SeparatorText("Material");
        ImGui::SliderFloat("Snow line", &m_snowLine, 5.0f, 45.0f);
        ImGui::SliderFloat("Rock slope", &m_rockSlope, 0.05f, 0.6f);
        ImGui::Checkbox("Wet ground along the flow", &m_wetness);

        ImGui::Separator();
        ImGui::Text("%zu triangles shown, built in %.0f ms", m_terrain->triangles(), m_milliseconds);
        ImGui::Text("Rivers: %zu triangles", m_riverTriangles);
        if (m_building.valid())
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
