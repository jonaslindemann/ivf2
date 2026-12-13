/**
 * @file proc_scatter1.cpp
 * @brief Scattering: rocks, bushes and grass placed by rules on a procedural terrain.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's scattering (phase 4 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - scatter(): Poisson-disk placements filtered by height, slope and a noise density (meadows),
 *    aligned to the ground, turned, tilted, scaled and sunk at random
 *  - Procedural assets: rock() (four variants), bush() (three), grassTuft() (two)
 *  - One InstancedMeshNode per variant: thousands of instances, one draw call each
 *  - The terrain and all placements are built on a worker thread when a setting changes
 */

#include <imgui.h>
#include <ivf/environment_map.h>
#include <ivf/gl.h>
#include <ivf/instanced_mesh_node.h>
#include <ivf/nodes.h>
#include <ivf/pbr_material.h>
#include <ivf/skybox.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

#include <array>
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

struct ScatterSettings {
    int seed{4};
    float rockSpacing{2.4f};
    float bushSpacing{3.2f};
    float grassSpacing{Web ? 1.0f : 0.7f};
    float meadows{0.6f}; // how much of the flat ground grass covers
};

constexpr int RockKinds = 4, BushKinds = 3, GrassKinds = 2;

// What the worker builds: the terrain mesh and the placements per variant
struct World {
    MeshData terrain;
    std::array<std::vector<ivfproc::ScatterInstance>, RockKinds> rocks;
    std::array<std::vector<ivfproc::ScatterInstance>, BushKinds> bushes;
    std::array<std::vector<ivfproc::ScatterInstance>, GrassKinds> grass;
};

template <std::size_t N>
void split(const std::vector<ivfproc::ScatterInstance> &all, std::array<std::vector<ivfproc::ScatterInstance>, N> &out)
{
    for (const auto &instance : all)
        out[std::min(static_cast<std::size_t>(instance.random * N), N - 1)].push_back(instance);
}

World buildWorld(const ScatterSettings &s)
{
    World world;
    ivfproc::HeightField terrain(161, 161, 0.5f); // 80 x 80 units
    ivfproc::TerrainNoise shape;
    shape.height = 14.0f;
    shape.ridges = 0.35f;
    shape.warp = 0.4f;
    shape.fractal.frequency = 0.025f;
    ivfproc::addNoise(terrain, ivfproc::Noise(static_cast<std::uint32_t>(s.seed)), shape);
    ivfproc::HydraulicErosion erosion;
    erosion.droplets = 15000;
    erosion.seed = static_cast<std::uint32_t>(s.seed);
    ivfproc::erodeHydraulic(terrain, erosion);
    world.terrain = ivfproc::terrainMesh(terrain);
    const glm::vec2 heights = terrain.range();
    const float span = heights.y - heights.x;

    // Rocks on slopes, leaning with the ground, partly buried
    ivfproc::ScatterRules rocks;
    rocks.spacing = s.rockSpacing;
    rocks.slopeRange = {0.08f, 0.9f};
    rocks.alignToNormal = 0.6f;
    rocks.tilt = 15.0f;
    rocks.scaleRange = {0.25f, 1.1f};
    rocks.squash = 0.3f;
    rocks.sink = 0.2f;
    rocks.seed = static_cast<std::uint32_t>(s.seed) + 1;
    split(ivfproc::scatter(terrain, rocks), world.rocks);

    // Bushes in patches at middle heights on gentle slopes
    const ivfproc::Noise patches(static_cast<std::uint32_t>(s.seed) + 7);
    ivfproc::ScatterRules bushes;
    bushes.spacing = s.bushSpacing;
    bushes.heightRange = {heights.x + 0.15f * span, heights.x + 0.75f * span};
    bushes.slopeRange = {0.0f, 0.25f};
    bushes.density = [patches](glm::vec3 p, glm::vec3) {
        return std::clamp(patches.fbm(glm::vec2(p.x, p.z) * 0.06f) * 2.0f + 0.3f, 0.0f, 1.0f);
    };
    bushes.scaleRange = {0.6f, 1.4f};
    bushes.squash = 0.25f;
    bushes.sink = 0.1f;
    bushes.seed = static_cast<std::uint32_t>(s.seed) + 2;
    split(ivfproc::scatter(terrain, bushes), world.bushes);

    // Grass in meadows on the flatter ground
    const float meadows = s.meadows;
    ivfproc::ScatterRules grass;
    grass.spacing = s.grassSpacing;
    grass.heightRange = {heights.x + 0.05f * span, heights.x + 0.85f * span};
    grass.slopeRange = {0.0f, 0.3f};
    grass.density = [patches, meadows](glm::vec3 p, glm::vec3) {
        // Meadows where the noise is above a threshold that falls as "meadows" rises
        const float n = patches.fbm(glm::vec2(p.x, p.z) * 0.05f + glm::vec2(31.0f, 7.0f));
        const float threshold = 0.4f - 0.8f * meadows;
        return std::clamp((n - threshold) * 5.0f + 0.5f, 0.0f, 1.0f);
    };
    grass.alignToNormal = 0.5f;
    grass.tilt = 8.0f;
    grass.scaleRange = {0.7f, 1.3f};
    grass.squash = 0.3f;
    grass.seed = static_cast<std::uint32_t>(s.seed) + 3;
    split(ivfproc::scatter(terrain, grass), world.grass);
    return world;
}

} // namespace

class ScatterWindow : public GLFWSceneWindow {
private:
    ScatterSettings m_settings;
    std::shared_ptr<MeshNode> m_terrain;
    std::array<InstancedMeshNodePtr, RockKinds> m_rocks;
    std::array<InstancedMeshNodePtr, BushKinds> m_bushes;
    std::array<InstancedMeshNodePtr, GrassKinds> m_grass;
    EnvironmentMapPtr m_environment;
    std::future<World> m_building;
    bool m_pending{false};
    bool m_unattended{false};
    std::size_t m_instances{0};
    std::array<std::size_t, 3> m_counts{}; // rocks, bushes, grass

public:
    ScatterWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<ScatterWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<ScatterWindow>(w, h, title);
    }

    PBRMaterialPtr pbr(glm::vec3 albedo, float roughness, bool vertexColors = false)
    {
        auto material = PBRMaterial::create();
        material->setAlbedo(glm::vec4(albedo, 1.0f));
        material->setRoughness(roughness);
        material->setUseVertexColors(vertexColors);
        material->setEnvironment(m_environment);
        return material;
    }

    template <std::size_t N>
    void makeKinds(std::array<InstancedMeshNodePtr, N> &nodes, auto meshOf, MaterialPtr material)
    {
        for (std::size_t k = 0; k < N; ++k)
        {
            auto source = MeshNode::create();
            source->createFromMeshData(meshOf(static_cast<std::uint32_t>(k)));
            nodes[k] = InstancedMeshNode::create(source);
            nodes[k]->setMaterial(material);
            add(nodes[k]);
        }
    }

    int onSetup() override
    {
        const char *exitAfter = std::getenv("IVF2_EXIT_AFTER_FRAMES");
        m_unattended = exitAfter != nullptr && exitAfter[0] != '\0';

        const glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.5f, 0.6f, 0.45f));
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
        sun->setDiffuseColor(glm::vec3(1.6f, 1.5f, 1.35f));
        sun->setSpecularColor(glm::vec3(1.6f, 1.5f, 1.35f));
        sun->setAmbientColor(glm::vec3(0.0f));
        sun->setCastShadows(true);
        sun->setShadowCascades(Web ? 2 : 3);
        sun->setShadowDistance(80.0f);
        sun->setShadowMapSize(Web ? 1024 : 2048, Web ? 1024 : 2048);
        sun->setShadowNormalBias(1.5f);
        sun->setEnabled(true);
        lights->apply();

        auto ground = ivfproc::TerrainMaterial::create(5);
        if (!ground)
            return -1;                  // logged
        ground->setWaterLevel(-100.0f); // no beaches
        ground->setSnowLine(100.0f);
        ground->setRockSlope(0.35f);
        m_terrain = MeshNode::create();
        m_terrain->setMaterial(ground);
        add(m_terrain);

        makeKinds(
            m_rocks,
            [](std::uint32_t k) { return ivfproc::rock(10 + k, {.size = 1.0f, .roughness = 0.5f, .flatness = 0.5f}); },
            pbr({0.55f, 0.52f, 0.48f}, 0.85f));
        makeKinds(
            m_bushes, [](std::uint32_t k) { return ivfproc::bush(20 + k, {.radius = 0.7f}); },
            pbr({0.24f, 0.36f, 0.12f}, 0.9f));
        makeKinds(
            m_grass, [](std::uint32_t k) { return ivfproc::grassTuft(30 + k, {.blades = 11, .height = 0.55f}); },
            pbr({1.0f, 1.0f, 1.0f}, 0.8f, true));
        for (auto &g : m_grass)
            g->setCastShadows(false); // thin blades: shadows would flicker

        rebuild();

        cameraManipulator()->setCameraPosition({30.0f, 16.0f, 34.0f});
        cameraManipulator()->setCameraTarget({0.0f, 4.0f, 0.0f});
        cameraManipulator()->setFarZ(1000.0);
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
        m_building = std::async(policy, buildWorld, m_settings);
        if (policy == std::launch::deferred)
            apply(m_building.get());
    }

    void apply(const World &world)
    {
        m_terrain->createFromMeshData(world.terrain);
        m_instances = 0;
        auto fill = [&](auto &nodes, const auto &kinds, float variation, std::size_t &count) {
            count = 0;
            for (std::size_t k = 0; k < nodes.size(); ++k)
            {
                nodes[k]->clearInstances();
                ivfproc::addInstances(*nodes[k], kinds[k], variation);
                count += kinds[k].size();
            }
            m_instances += count;
        };
        fill(m_rocks, world.rocks, 0.2f, m_counts[0]);
        fill(m_bushes, world.bushes, 0.25f, m_counts[1]);
        fill(m_grass, world.grass, 0.15f, m_counts[2]);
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
    }

    void onDrawUi() override
    {
        placeNextWindow(PanelPlacement::TopLeft);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 16.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Scattering");
        bool changed = false;
        changed |= ImGui::InputInt("Seed", &m_settings.seed);
        changed |= ImGui::SliderFloat("Rock spacing", &m_settings.rockSpacing, 1.0f, 8.0f);
        changed |= ImGui::SliderFloat("Bush spacing", &m_settings.bushSpacing, 1.5f, 10.0f);
        changed |= ImGui::SliderFloat("Grass spacing", &m_settings.grassSpacing, 0.35f, 2.0f);
        changed |= ImGui::SliderFloat("Meadows", &m_settings.meadows, 0.0f, 1.0f);
        if (changed)
            rebuild();
        ImGui::Separator();
        ImGui::Text("Rocks %zu, bushes %zu, grass %zu", m_counts[0], m_counts[1], m_counts[2]);
        ImGui::Text("%zu instances in %d draw calls", m_instances, RockKinds + BushKinds + GrassKinds);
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

    auto win = ScatterWindow::create(1280, 720, "Procedural scattering");
    app->addWindow(win);
    return app->loop();
}
