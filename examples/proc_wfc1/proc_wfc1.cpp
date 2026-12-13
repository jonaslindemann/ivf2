/**
 * @file proc_wfc1.cpp
 * @brief Wave Function Collapse with a 3D tile set: terraces, paths, stairs and walls.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's tiled Wave Function Collapse (phase 6 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - WfcTileSet: tiles with a socket per face, turned copies about +Y, connect() for sockets that
 *    fit each other (grass below air, a stair's high end onto a path)
 *  - Turning vertical sockets: a stair stands only on a foot block turned the same way, whose
 *    path leads to the stair's low end
 *  - WfcSolver: the grid filled step by step (the cell with the fewest options first),
 *    backtracking where a cell runs out of options; boundary sockets keep the ground at the
 *    bottom and air at the top
 *  - tileInstances(): the decided cells as placements of one instanced module per tile
 *
 * Space restarts with the next seed. IVF2_WFC_SEED=n chooses the seed at start.
 */

#include <imgui.h>
#include <ivf/environment_map.h>
#include <ivf/geometry_builders.h>
#include <ivf/gl.h>
#include <ivf/instanced_mesh_node.h>
#include <ivf/logger.h>
#include <ivf/nodes.h>
#include <ivf/pbr_material.h>
#include <ivf/skybox.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

#include <format>
#include <map>
#include <memory>

using namespace ivf;
using namespace ivfui;
using ivfproc::WfcSolver;
using ivfproc::WfcTile;

namespace {

// Lighter shadows in the browser (WebGL; CI renders it in software)
#if defined(__EMSCRIPTEN__)
constexpr bool Web = true;
#else
constexpr bool Web = false;
#endif

constexpr float CellSize = 2.0f;

// Colours of the modules
const glm::vec3 Dirt(0.42f, 0.31f, 0.21f), Grass(0.33f, 0.52f, 0.2f), Gravel(0.78f, 0.72f, 0.6f),
    Stone(0.62f, 0.6f, 0.57f), Cap(0.5f, 0.48f, 0.46f);

// A box from lo to hi with one colour, appended to mesh
void addBox(MeshData &mesh, glm::vec3 lo, glm::vec3 hi, glm::vec3 color)
{
    MeshData box = geometry::box(glm::dvec3(0.5f * (hi - lo)));
    ivfproc::transform(box, glm::translate(glm::mat4(1.0f), 0.5f * (lo + hi)));
    box.colors.assign(box.positions.size(), glm::vec4(color, 1.0f));
    ivfproc::append(mesh, box);
}

// Arms along +X, -X, +Z, -Z (the order of the sockets' sides)
enum Arm {
    ArmPosX = 1,
    ArmNegX = 2,
    ArmPosZ = 4,
    ArmNegZ = 8
};

// The modules: unit cells centred on the origin. A cell's floor (y = -0.5) is the grass of the
// block below.
MeshData block()
{
    MeshData m;
    addBox(m, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.42f, 0.5f}, Dirt);
    addBox(m, {-0.5f, 0.42f, -0.5f}, {0.5f, 0.5f, 0.5f}, Grass);
    return m;
}

MeshData pathBlock(int arms)
{
    MeshData m = block();
    const float w = 0.2f, top = 0.53f;
    addBox(m, {-w, 0.5f, -w}, {w, top, w}, Gravel);
    if (arms & ArmPosX)
        addBox(m, {w, 0.5f, -w}, {0.5f, top, w}, Gravel);
    if (arms & ArmNegX)
        addBox(m, {-0.5f, 0.5f, -w}, {-w, top, w}, Gravel);
    if (arms & ArmPosZ)
        addBox(m, {-w, 0.5f, w}, {w, top, 0.5f}, Gravel);
    if (arms & ArmNegZ)
        addBox(m, {-w, 0.5f, -0.5f}, {w, top, -w}, Gravel);
    return m;
}

// Steps up from -X (the cell's floor) to +X (its top), on a foot block
MeshData stair()
{
    MeshData m;
    constexpr int steps = 4;
    for (int i = 0; i < steps; ++i)
    {
        const float x0 = -0.5f + static_cast<float>(i) / steps;
        const float y1 = -0.5f + static_cast<float>(i + 1) / steps + 0.03f;
        addBox(m, {x0, -0.5f, -0.24f}, {0.5f, y1, 0.24f}, i % 2 == 0 ? Stone : Gravel);
    }
    return m;
}

// A low garden wall from the centre along the arms
MeshData wall(int arms)
{
    MeshData m;
    const float t = 0.1f, h = -0.05f;
    addBox(m, {-0.14f, -0.5f, -0.14f}, {0.14f, h + 0.08f, 0.14f}, Cap);
    if (arms & ArmPosX)
        addBox(m, {0.14f, -0.5f, -t}, {0.5f, h, t}, Stone);
    if (arms & ArmNegX)
        addBox(m, {-0.5f, -0.5f, -t}, {-0.14f, h, t}, Stone);
    if (arms & ArmPosZ)
        addBox(m, {-t, -0.5f, 0.14f}, {t, h, 0.5f}, Stone);
    return m;
}

struct Module {
    WfcTile tile;
    MeshData mesh;
};

// Sockets: sides a (air), b (block), p (path), sl / sh / sw (stair low end, high end, sides),
// w (wall); tops g+ (grass), p+ (path), f+ (a stair's foot), a+ (open); bottoms b- (blocks),
// a- (air), w- (walls), f- (stairs)
std::vector<Module> modules()
{
    auto pathSockets = [](int arms) {
        auto side = [&](int arm) { return std::string((arms & arm) ? "p" : "b"); };
        return std::array<std::string, 6>{side(ArmPosX), side(ArmNegX), "p+", "b-", side(ArmPosZ), side(ArmNegZ)};
    };
    auto wallSockets = [](int arms) {
        auto side = [&](int arm) { return std::string((arms & arm) ? "w" : "a"); };
        return std::array<std::string, 6>{side(ArmPosX), side(ArmNegX), "a+", "w-", side(ArmPosZ), side(ArmNegZ)};
    };
    std::vector<Module> list;
    list.push_back({{.name = "air", .sockets = {"a", "a", "a+", "a-", "a", "a"}, .weight = 10.0f}, {}});
    list.push_back({{.name = "block", .sockets = {"b", "b", "g+", "b-", "b", "b"}, .weight = 5.0f}, block()});
    list.push_back({{.name = "path", .sockets = pathSockets(ArmPosX | ArmNegX), .rotations = 2, .weight = 1.2f},
                    pathBlock(ArmPosX | ArmNegX)});
    list.push_back({{.name = "pathBend", .sockets = pathSockets(ArmPosX | ArmPosZ), .rotations = 4, .weight = 0.5f},
                    pathBlock(ArmPosX | ArmPosZ)});
    list.push_back({{.name = "pathTee", .sockets = pathSockets(ArmPosX | ArmNegX | ArmPosZ), .rotations = 4, .weight = 0.25f},
                    pathBlock(ArmPosX | ArmNegX | ArmPosZ)});
    list.push_back({{.name = "pathCross", .sockets = pathSockets(ArmPosX | ArmNegX | ArmPosZ | ArmNegZ), .weight = 0.15f},
                    pathBlock(ArmPosX | ArmNegX | ArmPosZ | ArmNegZ)});
    list.push_back({{.name = "pathEnd", .sockets = pathSockets(ArmPosX), .rotations = 4, .weight = 0.08f},
                    pathBlock(ArmPosX)});
    // A stair and the block under it: the foot's path comes in from -X, where the stair starts
    list.push_back({{.name = "foot",
                     .sockets = {"b", "p", "f+", "b-", "b", "b"},
                     .rotations = 4,
                     .weight = 0.6f,
                     .topTurns = true},
                    pathBlock(ArmNegX)});
    list.push_back({{.name = "stair",
                     .sockets = {"sh", "sl", "a+", "f-", "sw", "sw"},
                     .rotations = 4,
                     .weight = 0.6f,
                     .bottomTurns = true},
                    stair()});
    list.push_back({{.name = "wall", .sockets = wallSockets(ArmPosX | ArmNegX), .rotations = 2, .weight = 0.4f},
                    wall(ArmPosX | ArmNegX)});
    list.push_back({{.name = "wallCorner", .sockets = wallSockets(ArmPosX | ArmPosZ), .rotations = 4, .weight = 0.15f},
                    wall(ArmPosX | ArmPosZ)});
    list.push_back({{.name = "wallEnd", .sockets = wallSockets(ArmPosX), .rotations = 4, .weight = 0.06f},
                    wall(ArmPosX)});
    return list;
}

ivfproc::WfcTileSet tileSet(const std::vector<Module> &list)
{
    ivfproc::WfcTileSet tiles;
    for (const auto &m : list)
        tiles.add(m.tile);
    // Sides (both ways)
    tiles.connect("a", "b");  // cliffs
    tiles.connect("sl", "a"); // a stair starts from open ground
    tiles.connect("sw", "a");
    tiles.connect("sw", "b");
    tiles.connect("sh", "p"); // and ends on a path
    // Vertical: what lies on what (the lower cell's top, the upper cell's bottom)
    tiles.connect("g+", "b-", false);
    tiles.connect("g+", "a-", false);
    tiles.connect("g+", "w-", false);
    tiles.connect("p+", "a-", false);
    tiles.connect("f+", "f-", false);
    tiles.connect("a+", "a-", false);
    return tiles;
}

} // namespace

class WfcWindow : public GLFWSceneWindow {
private:
    std::vector<Module> m_modules;
    ivfproc::WfcTileSet m_tiles;
    std::unique_ptr<WfcSolver> m_solver;
    std::map<std::string, InstancedMeshNodePtr> m_nodes;
    EnvironmentMapPtr m_environment;
    int m_seed{1};
    int m_width{14};
    int m_height{5};
    int m_stepsPerFrame{6};
    bool m_animate{true};
    bool m_unattended{false};
    int m_retries{0};
    std::size_t m_shown{0};

public:
    WfcWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<WfcWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<WfcWindow>(w, h, title);
    }

    int onSetup() override
    {
        const char *exitAfter = std::getenv("IVF2_EXIT_AFTER_FRAMES");
        m_unattended = exitAfter != nullptr && exitAfter[0] != '\0';
        if (const char *seed = std::getenv("IVF2_WFC_SEED"); seed != nullptr && seed[0] != '\0')
            m_seed = std::atoi(seed);

        const glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.5f, 0.75f, 0.4f));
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
        sun->setShadowDistance(90.0f);
        sun->setShadowMapSize(Web ? 1024 : 2048, Web ? 1024 : 2048);
        sun->setShadowNormalBias(1.5f);
        sun->setEnabled(true);
        lights->apply();

        auto ground = MeshNode::create();
        ground->createFromMeshData(geometry::disk(300.0, 0.0, 96, 8));
        auto groundMaterial = PBRMaterial::create();
        groundMaterial->setAlbedo(glm::vec4(0.25f, 0.33f, 0.18f, 1.0f));
        groundMaterial->setRoughness(0.95f);
        groundMaterial->setEnvironment(m_environment);
        ground->setMaterial(groundMaterial);
        add(ground);

        auto material = PBRMaterial::create();
        material->setAlbedo(glm::vec4(1.0f));
        material->setRoughness(0.85f);
        material->setUseVertexColors(true);
        material->setEnvironment(m_environment);

        m_modules = modules();
        m_tiles = tileSet(m_modules);
        for (const auto &m : m_modules)
        {
            if (m.mesh.positions.empty())
                continue; // air
            auto source = MeshNode::create();
            source->createFromMeshData(m.mesh);
            auto node = InstancedMeshNode::create(source);
            node->setMaterial(material);
            add(node);
            m_nodes[m.tile.name] = node;
        }
        restart();
        if (m_unattended || !m_animate)
            solveAll();

        cameraManipulator()->setCameraPosition({30.0f, 26.0f, 34.0f});
        cameraManipulator()->setCameraTarget({0.0f, 2.0f, 0.0f});
        cameraManipulator()->setFarZ(1000.0);

        addShortcutHelp("Space", "Restart with the next seed", "WFC");
        return 0;
    }

    void restart()
    {
        ivfproc::WfcSettings settings;
        settings.size = {m_width, m_height, m_width};
        settings.seed = static_cast<std::uint32_t>(m_seed);
        settings.boundary = {"", "", "a+", "b-", "", ""}; // ground below, open sky above
        m_solver = std::make_unique<WfcSolver>(m_tiles, settings);
        m_shown = static_cast<std::size_t>(-1);
        updateInstances();
    }

    // Run to the end; a failed grid restarts with the next seed (a few times)
    void solveAll()
    {
        while (m_solver->run() == WfcSolver::Status::Failed && m_retries < 8)
            nextAfterFailure();
        updateInstances();
    }

    void nextAfterFailure()
    {
        ivf::logInfo(std::format("Seed {} failed after {} backtracks; trying {}", m_seed, m_solver->backtracks(), m_seed + 1),
                     "WFC");
        ++m_seed;
        ++m_retries;
        restart();
    }

    void updateInstances()
    {
        if (m_solver->decidedCount() == m_shown)
            return;
        m_shown = m_solver->decidedCount();
        const glm::vec3 origin(-0.5f * CellSize * static_cast<float>(m_width), 0.0f,
                               -0.5f * CellSize * static_cast<float>(m_width));
        const auto placed = ivfproc::tileInstances(m_solver->grid(), m_tiles, origin, CellSize);
        for (auto &[name, node] : m_nodes)
        {
            node->clearInstances();
            if (const auto it = placed.find(name); it != placed.end())
                ivfproc::addInstances(*node, it->second, 0.12f);
        }
    }

    void onUpdate() override
    {
        if (!m_animate || m_solver->status() == WfcSolver::Status::Done)
            return;
        if (m_solver->status() == WfcSolver::Status::Failed)
        {
            if (m_retries < 8)
                nextAfterFailure();
            return;
        }
        m_solver->run(m_stepsPerFrame);
        updateInstances();
    }

    void onKey(ivf::Key key, int /*scancode*/, ivf::InputAction action, ivf::Modifiers mods) override
    {
        if (action != ivf::InputAction::Press || mods.control() || mods.alt() || mods.super())
            return;
        if (key == ivf::Key::Space)
        {
            ++m_seed;
            m_retries = 0;
            restart();
            if (!m_animate)
                solveAll();
        }
    }

    void onDrawUi() override
    {
        placeNextWindow(PanelPlacement::TopLeft);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 17.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Wave Function Collapse");
        bool changed = false;
        changed |= ImGui::InputInt("Seed", &m_seed);
        changed |= ImGui::SliderInt("Width", &m_width, 4, 32);
        changed |= ImGui::SliderInt("Height", &m_height, 2, 8);
        ImGui::Checkbox("Animate", &m_animate);
        if (m_animate)
            ImGui::SliderInt("Steps per frame", &m_stepsPerFrame, 1, 100);
        if (ImGui::Button("Restart") || changed)
        {
            m_retries = 0;
            restart();
            if (!m_animate)
                solveAll();
        }
        ImGui::SameLine();
        if (ImGui::Button("Next seed (Space)"))
        {
            ++m_seed;
            m_retries = 0;
            restart();
            if (!m_animate)
                solveAll();
        }
        ImGui::Separator();
        const auto status = m_solver->status();
        ImGui::Text("%zu of %zu cells decided", m_solver->decidedCount(), m_solver->cellCount());
        ImGui::Text("%d backtracks, %zu tiles (%zu turned)", m_solver->backtracks(), m_tiles.tiles().size(),
                    m_tiles.variants().size());
        if (status == WfcSolver::Status::Done)
            ImGui::TextDisabled("Done");
        else if (status == WfcSolver::Status::Failed)
            ImGui::TextColored({1.0f, 0.45f, 0.4f, 1.0f}, "No solution: try another seed");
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

    auto win = WfcWindow::create(1280, 720, "Wave Function Collapse");
    app->addWindow(win);
    return app->loop();
}
