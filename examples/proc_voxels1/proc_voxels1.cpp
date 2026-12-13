/**
 * @file proc_voxels1.cpp
 * @brief Voxels: an island with caves as merged blocks or a smooth surface, and a maze from a
 * sample by overlapping Wave Function Collapse.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's voxels and overlapping WFC (phase 6 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - voxelize(): a noise island with overhangs, materials by depth (grass, sand, dirt, stone)
 *  - greedyMesh(): the voxels' faces merged into large rectangles per material and direction
 *    (the panel compares the count with one quad per face); smoothVoxelMesh(): the same voxels
 *    as a smooth surface (blurred occupancy, marching cubes)
 *  - WfcOverlapModel: the 3 x 3 patterns of a small hand-drawn maze (turned and mirrored), grown
 *    into a large maze; voxelize() of the WFC grid raises its walls
 *
 * Both are built on a worker thread (synchronously in the browser and in unattended runs).
 */

#include <imgui.h>
#include <ivf/environment_map.h>
#include <ivf/geometry_builders.h>
#include <ivf/gl.h>
#include <ivf/logger.h>
#include <ivf/nodes.h>
#include <ivf/pbr_material.h>
#include <ivf/skybox.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <future>
#include <string_view>

using namespace ivf;
using namespace ivfui;

namespace {

#if defined(__EMSCRIPTEN__)
constexpr bool Web = true;
#else
constexpr bool Web = false;
#endif

// Materials: 1 stone, 2 dirt, 3 grass, 4 sand, 5 maze wall, 6 maze floor
const std::array<glm::vec4, 7> Palette{glm::vec4(0.0f),
                                       glm::vec4(0.5f, 0.5f, 0.52f, 1.0f),
                                       glm::vec4(0.45f, 0.32f, 0.2f, 1.0f),
                                       glm::vec4(0.34f, 0.55f, 0.2f, 1.0f),
                                       glm::vec4(0.86f, 0.78f, 0.56f, 1.0f),
                                       glm::vec4(0.72f, 0.66f, 0.58f, 1.0f),
                                       glm::vec4(0.38f, 0.42f, 0.32f, 1.0f)};

// The sample of the maze: walls (#) and floor (.)
constexpr std::array<std::string_view, 14> MazeSample{
    "##############", //
    "#.....#......#", //
    "#.....#......#", //
    "#.##..#..###.#", //
    "#.#.......#..#", //
    "#.#.###...#..#", //
    "#...#.....####", //
    "#####..#.....#", //
    "#......#.....#", //
    "#..#####..##.#", //
    "#..#......#..#", //
    "#..#..##..#..#", //
    "#.....#......#", //
    "##############"};

struct Settings {
    int seed{4};
    float voxelSize{Web ? 0.6f : 0.4f};
    bool smooth{false};
    int smoothing{1};
    int mazeSeed{3};
    int mazeSize{Web ? 32 : 44};
};

struct Built {
    MeshData island;
    MeshData maze;
    std::size_t voxels{0}, faces{0}, mazeCells{0};
    int mazeSeed{0};
    double milliseconds{0.0};
};

// Height of the island at (x, z): fBm hills inside a round coast
float islandHeight(const ivfproc::Noise &noise, glm::vec2 p)
{
    const float r = glm::length(p) / 20.0f;
    const float hills = 0.5f + 0.5f * noise.fbm(p * 0.045f, {.octaves = 5});
    const float peaks = noise.ridged(p * 0.06f, {.octaves = 4});
    return (9.0f * hills + 7.0f * peaks * peaks) * (1.0f - r * r) - 1.5f;
}

ivfproc::VoxelGrid islandVoxels(const Settings &s)
{
    const ivfproc::Noise noise(static_cast<std::uint32_t>(s.seed));
    auto field = [&](glm::vec3 p) {
        // A height field bent by 3D noise above the sea: overhangs and arches, which a height
        // field alone cannot have
        const float ground = p.y - islandHeight(noise, {p.x, p.z});
        const float bend = glm::clamp(p.y / 3.0f, 0.0f, 1.0f) * 2.5f * noise.simplex(p * 0.11f);
        return ground + bend;
    };
    auto material = [&](glm::vec3 p) {
        const float h = islandHeight(noise, {p.x, p.z});
        if (p.y > h - 1.5f * s.voxelSize)
            return std::uint8_t(h < 1.0f ? 4 : 3);
        return std::uint8_t(p.y > h - 2.0f ? 2 : 1);
    };
    return ivfproc::voxelize(field, {{-22.0f, -3.0f, -22.0f}, {22.0f, 10.0f, 22.0f}}, s.voxelSize, material);
}

// A maze from the sample's patterns; the next seeds if one fails
ivf::Result<ivfproc::WfcGrid> maze(const Settings &s, int &seed)
{
    std::vector<int> sample;
    for (std::string_view row : MazeSample)
        for (char c : row)
            sample.push_back(c == '#' ? 1 : 0);
    const glm::ivec3 sampleSize(static_cast<int>(MazeSample[0].size()), 1, static_cast<int>(MazeSample.size()));
    auto model = ivfproc::WfcOverlapModel::fromSample(sample, sampleSize, {.n = 3});
    if (!model)
        return std::unexpected(model.error());
    for (seed = s.mazeSeed; seed < s.mazeSeed + 10; ++seed)
    {
        ivfproc::WfcSettings settings;
        settings.size = {s.mazeSize, 1, s.mazeSize};
        settings.seed = static_cast<std::uint32_t>(seed);
        auto solver = model->solver(settings);
        if (solver.run() == ivfproc::WfcSolver::Status::Done)
            return model->values(solver);
    }
    return ivf::makeError(ivf::ErrorCode::InvalidData, "no maze found in 10 seeds", "Voxels");
}

Built build(const Settings &s)
{
    const auto started = std::chrono::steady_clock::now();
    Built built;
    const ivfproc::VoxelGrid island = islandVoxels(s);
    built.voxels = island.filled();
    built.faces = ivfproc::voxelFaceCount(island);
    built.island = s.smooth ? ivfproc::smoothVoxelMesh(island, s.smoothing, Palette) : ivfproc::greedyMesh(island, Palette);

    if (auto grid = maze(s, built.mazeSeed))
    {
        // Walls three voxels high on a floor
        ivfproc::VoxelGrid walls({grid->size.x, 4, grid->size.z}, 0.5f,
                                 {4.0f, 0.0f, -0.25f * static_cast<float>(grid->size.z)});
        for (int z = 0; z < grid->size.z; ++z)
            for (int x = 0; x < grid->size.x; ++x)
            {
                walls.set({x, 0, z}, 6);
                if (grid->at({x, 0, z}) == 1)
                    for (int y = 1; y < 4; ++y)
                        walls.set({x, y, z}, 5);
            }
        built.mazeCells = static_cast<std::size_t>(grid->size.x * grid->size.z);
        built.maze = ivfproc::greedyMesh(walls, Palette);
    }
    built.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return built;
}

} // namespace

class VoxelWindow : public GLFWSceneWindow {
private:
    Settings m_settings;
    EnvironmentMapPtr m_environment;
    MeshNodePtr m_island, m_maze;
    std::future<Built> m_building;
    bool m_pending{false};
    bool m_unattended{false};
    std::size_t m_voxels{0}, m_faces{0}, m_triangles{0}, m_mazeTriangles{0};
    int m_mazeSeed{0};
    double m_milliseconds{0.0};

public:
    VoxelWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<VoxelWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<VoxelWindow>(w, h, title);
    }

    PBRMaterialPtr pbr(glm::vec3 albedo, float roughness, bool vertexColors)
    {
        auto material = PBRMaterial::create();
        material->setAlbedo(glm::vec4(albedo, 1.0f));
        material->setRoughness(roughness);
        material->setUseVertexColors(vertexColors);
        material->setEnvironment(m_environment);
        return material;
    }

    int onSetup() override
    {
        const char *exitAfter = std::getenv("IVF2_EXIT_AFTER_FRAMES");
        m_unattended = exitAfter != nullptr && exitAfter[0] != '\0';
        if (const char *mode = std::getenv("IVF2_VOXELS_SMOOTH"); mode != nullptr && mode[0] == '1')
            m_settings.smooth = true;

        const glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.5f, 0.7f, 0.5f));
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
        sun->setShadowCascades(2);
        sun->setShadowDistance(110.0f);
        sun->setShadowMapSize(Web ? 1024 : 2048, Web ? 1024 : 2048);
        sun->setShadowNormalBias(1.5f);
        sun->setEnabled(true);
        lights->apply();

        auto sea = MeshNode::create();
        sea->createFromMeshData(geometry::disk(400.0, 0.0, 96, 8));
        sea->setMaterial(pbr({0.08f, 0.2f, 0.32f}, 0.15f, false));
        sea->setPos({0.0f, -0.6f, 0.0f});
        add(sea);

        m_island = MeshNode::create();
        m_island->setMaterial(pbr({1.0f, 1.0f, 1.0f}, 0.9f, true));
        add(m_island);
        m_maze = MeshNode::create();
        m_maze->setMaterial(pbr({1.0f, 1.0f, 1.0f}, 0.85f, true));
        add(m_maze);

        rebuild();
        ivf::logInfo(std::format("{} voxels: {} faces merged into {} triangles; maze of {} triangles", m_voxels,
                                 m_faces, m_triangles, m_mazeTriangles),
                     "Voxels");

        cameraManipulator()->setCameraPosition({-6.0f, 34.0f, 50.0f});
        cameraManipulator()->setCameraTarget({-6.0f, 0.0f, 0.0f});
        cameraManipulator()->setFarZ(1500.0);
        return 0;
    }

    void rebuild()
    {
        if (m_building.valid())
        {
            m_pending = true;
            return;
        }
#if defined(__EMSCRIPTEN__)
        const auto policy = std::launch::deferred;
#else
        const auto policy = m_unattended ? std::launch::deferred : std::launch::async;
#endif
        m_building = std::async(policy, build, m_settings);
        if (policy == std::launch::deferred)
            apply(m_building.get());
    }

    void apply(const Built &built)
    {
        // The island stands on the left, the maze on the right
        MeshData island = built.island;
        ivfproc::transform(island, glm::translate(glm::mat4(1.0f), {-20.0f, 0.0f, 0.0f}));
        m_island->createFromMeshData(island);
        m_maze->createFromMeshData(built.maze);
        m_voxels = built.voxels;
        m_faces = built.faces;
        m_triangles = built.island.indices.size();
        m_mazeTriangles = built.maze.indices.size();
        m_mazeSeed = built.mazeSeed;
        m_milliseconds = built.milliseconds;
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
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 18.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Voxels");
        bool changed = false;
        ImGui::SeparatorText("Island (left)");
        changed |= ImGui::InputInt("Seed", &m_settings.seed);
        changed |= ImGui::SliderFloat("Voxel size", &m_settings.voxelSize, 0.25f, 1.0f);
        int mode = m_settings.smooth ? 1 : 0;
        if (ImGui::Combo("Mesh", &mode, "Blocks (greedy)\0Smooth\0"))
        {
            m_settings.smooth = mode == 1;
            changed = true;
        }
        if (m_settings.smooth)
            changed |= ImGui::SliderInt("Smoothing", &m_settings.smoothing, 0, 4);
        ImGui::Text("%zu voxels, %zu faces", m_voxels, m_faces);
        ImGui::Text("%zu triangles (%.0f%% of one quad per face)", m_triangles,
                    m_faces > 0 ? 100.0 * static_cast<double>(m_triangles) / (2.0 * static_cast<double>(m_faces)) : 0.0);
        ImGui::SeparatorText("Maze (right)");
        changed |= ImGui::InputInt("Maze seed", &m_settings.mazeSeed);
        changed |= ImGui::SliderInt("Maze size", &m_settings.mazeSize, 16, 64);
        ImGui::Text("Seed %d, %zu triangles", m_mazeSeed, m_mazeTriangles);
        if (changed)
            rebuild();
        ImGui::Separator();
        ImGui::Text("Built in %.0f ms", m_milliseconds);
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

    auto win = VoxelWindow::create(1280, 720, "Voxels and overlapping WFC");
    app->addWindow(win);
    return app->loop();
}
