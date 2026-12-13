/**
 * @file proc_lsystem1.cpp
 * @brief Plants from L-systems and space colonisation.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's plants (phase 5 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - LSystem: parametric, stochastic and context-sensitive rules written as text, edited live
 *    (five presets; the flowering plant draws its petals as { } polygons)
 *  - interpret(): the modules read by a 3D turtle into a branch skeleton, with tropism
 *  - colonize(): a tree grown towards attraction points in a crown, radii by pipeModel()
 *  - branchMesh(): branches as tubes; leaf() instanced along the thin branches
 *
 * IVF2_LSYSTEM_PRESET=n (0-4) chooses the preset at start (for screenshots).
 */

#include <imgui.h>
#include <ivf/environment_map.h>
#include <ivf/geometry_builders.h>
#include <ivf/gl.h>
#include <ivf/instanced_mesh_node.h>
#include <ivf/nodes.h>
#include <ivf/pbr_material.h>
#include <ivf/skybox.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

#include <array>
#include <chrono>
#include <cstring>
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

struct Preset {
    const char *name;
    const char *rules;
};

// Constants the example reads: iterations, angle, step, radius, radiusFactor, leafSize,
// gravity (tropism downwards), pipe (1: radii from the pipe model), tip (its twig radius)
const std::array<Preset, 5> presets = {{
    {"Stochastic tree", R"(# Each branch chooses one of two rules; angles vary per branch
iterations = 8
gravity = 0.08
pipe = 0
axiom: !(0.24) F(1.2) A(1, 0.2)
A(l, w) : l > 0.22 ~2 -> !(w) F(l) [&(rand(35, 55)) A(l*0.78, w*0.68)] /(rand(100, 160)) [&(rand(35, 55)) A(l*0.74, w*0.65)] /(rand(100, 160)) A(l*0.82, w*0.75)
A(l, w) : l > 0.22 ~1 -> !(w) F(l) [&(rand(30, 45)) A(l*0.8, w*0.7)] /(137.5) A(l*0.85, w*0.75)
A(l, w) : l <= 0.22 -> !(w) F(l) L(0.42) [&(50) L(0.38)] /(137.5) [&(50) L(0.38)]
)"},
    {"Monopodial tree", R"(# "The Algorithmic Beauty of Plants", fig. 2.6
iterations = 10
r1 = 0.9       # contraction of the trunk
r2 = 0.6       # contraction of the branches
a0 = 45        # branching angle from the trunk
a2 = 45        # branching angle of the side branches
d = 137.5      # divergence angle
wr = 0.707     # width decrease
pipe = 0
axiom: A(1, 0.16)
A(l, w) -> !(w) F(l) [&(a0) B(l*r2, w*wr)] /(d) A(l*r1, w*wr)
B(l, w) : l > 0.08 -> !(w) F(l) [-(a2) $ C(l*r2, w*wr)] C(l*r1, w*wr)
C(l, w) : l > 0.08 -> !(w) F(l) [+(a2) $ B(l*r2, w*wr)] B(l*r1, w*wr)
B(l, w) : l <= 0.08 -> L(0.45)
C(l, w) : l <= 0.08 -> L(0.45)
)"},
    {"Bush", R"(# A bush, after "The Algorithmic Beauty of Plants", fig. 1.25
iterations = 6
angle = 22.5
radius = 0.12
radiusFactor = 0.72
leafSize = 0.5
axiom: A
A -> [&FL!A]/////[&FL!A]///////[&FL!A]
F -> S/////F
S -> FL
)"},
    {"Fractal plant", R"(# An axial plant, after "The Algorithmic Beauty of Plants", fig. 1.24f
iterations = 5
angle = 22.5
gravity = 0.03
tip = 0.06
leafSize = 3
axiom: X
X -> F-[[X]+X]+F[+FXL]/(90)-XL
F -> FF
)"},
    {"Flowering plant", R"(# A signal D climbs the stems (context-sensitive rules): each I it passes grows a leaf,
# each apex A it reaches opens a flower whose petals are { } polygons
iterations = 9
angle = 30
radius = 0.05
radiusFactor = 0.85
leafSize = 1.2
gravity = 0.02
pipe = 0
ignore: F+-&^/!
axiom: D F I F I [+(35) F I F I A] /(120) F I [+(40) F I F A] /(120) F I F I A
D < I -> D [&(55) L]
D < A -> K
K -> !(0.02) F(0.15) P /(72) P /(72) P /(72) P /(72) P
P -> [&(65) { -(30) f(0.5) +(60) f(0.5) +(120) f(0.5) +(60) f(0.5) }]
)"},
}};

struct Settings {
    std::string rules;
    int seed{1};
    int crownPoints{800};
    float influence{2.2f};
    float kill{0.45f};
    float segment{0.2f};
    int treeSeed{3};
};

struct Plant {
    MeshData wood;
    MeshData petals;
    std::vector<ivfproc::ScatterInstance> leaves;
};

struct Built {
    Plant lsystem;
    Plant tree;
    std::string error;
    std::size_t modules{0};
    double milliseconds{0.0};
};

// Scale and move a plant so that it is @p height tall, standing at @p base
void fit(ivfproc::PlantSkeleton &plant, float height, glm::vec3 base)
{
    const auto [lo, hi] = plant.bounds();
    if (hi.y - lo.y <= 0.0f || plant.branches.empty())
        return;
    const float scale = height / (hi.y - lo.y);
    const glm::vec3 root = plant.branches.front().points.front();
    const glm::vec3 origin(root.x, lo.y, root.z);
    for (auto &b : plant.branches)
    {
        for (auto &p : b.points)
            p = (p - origin) * scale + base;
        for (auto &r : b.radii)
            r *= scale;
    }
    for (auto &leaf : plant.leaves)
    {
        leaf.position = (leaf.position - origin) * scale + base;
        leaf.scale *= scale;
    }
    for (auto &polygon : plant.polygons)
        for (auto &p : polygon)
            p = (p - origin) * scale + base;
}

Built build(const Settings &s)
{
    const auto started = std::chrono::steady_clock::now();
    Built built;

    // The L-system plant
    auto system = ivfproc::LSystem::parse(s.rules);
    if (!system)
        built.error = system.error().message;
    else
    {
        const int iterations = static_cast<int>(system->constant("iterations", 5.0f));
        auto modules = system->derive(iterations, static_cast<std::uint32_t>(s.seed), 2'000'000);
        if (!modules)
            built.error = modules.error().message;
        else
        {
            built.modules = modules->size();
            ivfproc::TurtleSettings turtle;
            turtle.angle = system->constant("angle", 25.0f);
            turtle.step = system->constant("step", 1.0f);
            turtle.radius = system->constant("radius", 0.05f);
            turtle.radiusFactor = system->constant("radiusFactor", 0.7f);
            turtle.leafSize = system->constant("leafSize", 0.3f);
            turtle.tropism = {0.0f, -1.0f, 0.0f};
            turtle.tropismStrength = system->constant("gravity", 0.0f);
            turtle.seed = static_cast<std::uint32_t>(s.seed);
            auto plant = ivfproc::interpret(*modules, turtle);
            if (system->constant("pipe", 1.0f) != 0.0f)
                ivfproc::pipeModel(plant, system->constant("tip", 0.03f) * turtle.step);
            fit(plant, 7.0f, {-4.5f, 0.0f, 0.0f});
            built.lsystem.wood = ivfproc::branchMesh(plant, {.sides = 10, .minSides = 4, .smoothing = 1});
            built.lsystem.petals = ivfproc::polygonMesh(plant);
            built.lsystem.leaves = std::move(plant.leaves);
        }
    }

    // The space colonisation tree
    const auto crown = ivfproc::ellipsoidPoints({4.5f, 5.2f, 0.0f}, {2.6f, 2.1f, 2.6f},
                                                static_cast<std::size_t>(s.crownPoints),
                                                static_cast<std::uint32_t>(s.treeSeed));
    ivfproc::ColonizationSettings growth;
    growth.root = {4.5f, 0.0f, 0.0f};
    growth.influenceRadius = s.influence;
    growth.killRadius = s.kill;
    growth.segmentLength = s.segment;
    growth.tropism = {0.0f, 0.15f, 0.0f};
    growth.tipRadius = 0.012f;
    auto tree = ivfproc::colonize(crown, growth);
    ivfproc::addLeaves(tree, {.maxRadius = 0.035f,
                              .spacing = 0.11f,
                              .sizeRange = {0.24f, 0.38f},
                              .spread = 60.0f,
                              .droop = 0.3f,
                              .seed = static_cast<std::uint32_t>(s.treeSeed)});
    built.tree.wood = ivfproc::branchMesh(tree, {.sides = 10, .minSides = 4, .smoothing = 1});
    built.tree.leaves = std::move(tree.leaves);

    built.milliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return built;
}

} // namespace

class LSystemWindow : public GLFWSceneWindow {
private:
    Settings m_settings;
    int m_preset{0};
    std::array<char, 8192> m_text{};
    std::shared_ptr<MeshNode> m_wood, m_treeWood, m_petals;
    InstancedMeshNodePtr m_leaves, m_treeLeaves;
    EnvironmentMapPtr m_environment;
    std::future<Built> m_building;
    bool m_pending{false};
    bool m_unattended{false};
    std::string m_error;
    std::size_t m_modules{0};
    double m_milliseconds{0.0};

public:
    LSystemWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<LSystemWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<LSystemWindow>(w, h, title);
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

    InstancedMeshNodePtr leaves(std::uint32_t seed, MaterialPtr material)
    {
        auto source = MeshNode::create();
        source->createFromMeshData(ivfproc::leaf(seed));
        auto node = InstancedMeshNode::create(source);
        node->setMaterial(material);
        add(node);
        return node;
    }

    void choosePreset(int preset)
    {
        m_preset = std::clamp(preset, 0, static_cast<int>(presets.size()) - 1);
        const char *rules = presets[static_cast<std::size_t>(m_preset)].rules;
        std::strncpy(m_text.data(), rules, m_text.size() - 1);
        m_settings.rules = rules;
    }

    int onSetup() override
    {
        const char *exitAfter = std::getenv("IVF2_EXIT_AFTER_FRAMES");
        m_unattended = exitAfter != nullptr && exitAfter[0] != '\0';
        const char *preset = std::getenv("IVF2_LSYSTEM_PRESET");
        choosePreset(preset != nullptr ? std::atoi(preset) : 0);

        const glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.6f, 0.7f, 0.5f));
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
        sun->setShadowDistance(40.0f);
        sun->setShadowMapSize(Web ? 1024 : 2048, Web ? 1024 : 2048);
        sun->setShadowNormalBias(1.5f);
        sun->setEnabled(true);
        lights->apply();

        auto ground = MeshNode::create();
        ground->createFromMeshData(geometry::disk(150.0, 0.0, 96, 8));
        ground->setMaterial(pbr({0.32f, 0.38f, 0.2f}, 0.95f));
        add(ground);

        auto bark = pbr({0.3f, 0.22f, 0.15f}, 0.9f);
        m_wood = MeshNode::create();
        m_wood->setMaterial(bark);
        add(m_wood);
        m_treeWood = MeshNode::create();
        m_treeWood->setMaterial(bark);
        add(m_treeWood);
        m_petals = MeshNode::create();
        m_petals->setMaterial(pbr({0.95f, 0.45f, 0.65f}, 0.6f));
        m_petals->setVisible(false);
        add(m_petals);
        auto foliage = pbr({1.0f, 1.0f, 1.0f}, 0.85f, true);
        m_leaves = leaves(1, foliage);
        m_treeLeaves = leaves(2, foliage);

        rebuild();

        cameraManipulator()->setCameraPosition({1.0f, 5.5f, 17.0f});
        cameraManipulator()->setCameraTarget({0.0f, 3.6f, 0.0f});
        cameraManipulator()->setFarZ(500.0);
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
        m_building = std::async(policy, build, m_settings);
        if (policy == std::launch::deferred)
            apply(m_building.get());
    }

    void apply(const Built &built)
    {
        m_error = built.error;
        m_milliseconds = built.milliseconds;
        if (built.error.empty())
        {
            m_modules = built.modules;
            m_wood->createFromMeshData(built.lsystem.wood);
            const bool petals = !built.lsystem.petals.positions.empty();
            if (petals)
                m_petals->createFromMeshData(built.lsystem.petals);
            m_petals->setVisible(petals);
            m_leaves->clearInstances();
            ivfproc::addInstances(*m_leaves, built.lsystem.leaves, 0.2f);
        }
        m_treeWood->createFromMeshData(built.tree.wood);
        m_treeLeaves->clearInstances();
        ivfproc::addInstances(*m_treeLeaves, built.tree.leaves, 0.2f);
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
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 26.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Plants");
        bool changed = false;
        ImGui::SeparatorText("L-system (left)");
        if (ImGui::BeginCombo("Preset", presets[static_cast<std::size_t>(m_preset)].name))
        {
            for (int i = 0; i < static_cast<int>(presets.size()); ++i)
                if (ImGui::Selectable(presets[static_cast<std::size_t>(i)].name, i == m_preset))
                {
                    choosePreset(i);
                    changed = true;
                }
            ImGui::EndCombo();
        }
        if (ImGui::InputTextMultiline("##rules", m_text.data(), m_text.size(),
                                      {-1.0f, ImGui::GetTextLineHeight() * 14.0f}))
        {
            m_settings.rules = m_text.data();
            changed = true;
        }
        changed |= ImGui::InputInt("Seed", &m_settings.seed);
        if (!m_error.empty())
            ImGui::TextColored({1.0f, 0.45f, 0.4f, 1.0f}, "%s", m_error.c_str());
        else
            ImGui::Text("%zu modules", m_modules);

        ImGui::SeparatorText("Space colonisation (right)");
        changed |= ImGui::SliderInt("Crown points", &m_settings.crownPoints, 50, 3000);
        changed |= ImGui::SliderFloat("Influence", &m_settings.influence, 0.5f, 5.0f);
        changed |= ImGui::SliderFloat("Kill distance", &m_settings.kill, 0.1f, 1.5f);
        changed |= ImGui::SliderFloat("Segment", &m_settings.segment, 0.08f, 0.5f);
        changed |= ImGui::InputInt("Tree seed", &m_settings.treeSeed);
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

    auto win = LSystemWindow::create(1280, 720, "L-systems and space colonisation");
    app->addWindow(win);
    return app->loop();
}
