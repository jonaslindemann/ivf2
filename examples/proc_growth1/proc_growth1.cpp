/**
 * @file proc_growth1.cpp
 * @brief Growth: a curve folding by differential growth, and a coral by diffusion-limited
 * aggregation.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's growth methods (phase 7 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - DifferentialGrowth: a closed curve whose points push each other away while springs hold
 *    neighbours together; long edges split, so it lengthens and folds without crossing itself.
 *    Held to a plane or a sphere (setConstraint()); curveMesh() draws it as a tube
 *  - Dla: particles walk at random from around the cluster and stick where they touch it,
 *    which grows a branching coral from three seeds on the floor. Shown as branches
 *    (dlaSkeleton(), pipe model radii, branchMesh()) or as particles coloured by age (instanced
 *    spheres)
 *
 * Both grow a little every frame; unattended runs grow them first (for screenshots).
 * IVF2_GROWTH_SPHERE=1 starts on the sphere, IVF2_GROWTH_PARTICLES=1 shows the coral's particles.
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
#include <cmath>
#include <memory>

using namespace ivf;
using namespace ivfui;

namespace {

#if defined(__EMSCRIPTEN__)
constexpr bool Web = true;
#else
constexpr bool Web = false;
#endif

const glm::vec3 CurveCenter(-6.0f, 0.0f, 0.0f);
const glm::vec3 SphereCenter(-6.0f, 3.6f, 0.0f);
constexpr float SphereRadius = 3.2f;
const glm::vec3 CoralCenter(6.0f, 0.0f, 0.0f);

} // namespace

class GrowthWindow : public GLFWSceneWindow {
private:
    EnvironmentMapPtr m_environment;

    // Differential growth
    std::unique_ptr<ivfproc::DifferentialGrowth> m_curve;
    MeshNodePtr m_curveNode;
    MeshNodePtr m_sphereNode;
    int m_surface{0}; // 0 plane, 1 sphere
    int m_curveSteps{2};
    int m_maxPoints{Web ? 1500 : 2500};
    float m_repulsion{0.5f};

    // DLA
    std::unique_ptr<ivfproc::Dla> m_dla;
    InstancedMeshNodePtr m_particles;
    MeshNodePtr m_branches;
    int m_display{1}; // 0 particles, 1 branches
    int m_particlesPerFrame{Web ? 10 : 20};
    int m_maxParticles{Web ? 1500 : 3000};
    float m_stickiness{1.0f};
    std::size_t m_shownParticles{0};
    bool m_branchesStale{true};

    bool m_running{true};
    int m_seed{1};

public:
    GrowthWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<GrowthWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<GrowthWindow>(w, h, title);
    }

    PbrMaterialPtr pbr(glm::vec3 albedo, float roughness, bool vertexColors = false)
    {
        auto material = PbrMaterial::create();
        material->setAlbedo(glm::vec4(albedo, 1.0f));
        material->setRoughness(roughness);
        material->setUseVertexColors(vertexColors);
        material->setEnvironment(m_environment);
        return material;
    }

    int onSetup() override
    {
        const char *exitAfter = std::getenv("IVF2_EXIT_AFTER_FRAMES");
        const bool unattended = exitAfter != nullptr && exitAfter[0] != '\0';
        auto flag = [](const char *name) {
            const char *value = std::getenv(name);
            return value != nullptr && value[0] == '1';
        };
        m_surface = flag("IVF2_GROWTH_SPHERE") ? 1 : 0;
        m_display = flag("IVF2_GROWTH_PARTICLES") ? 0 : 1;

        const glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.45f, 0.75f, 0.5f));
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
        sun->setShadowDistance(45.0f);
        sun->setShadowMapSize(Web ? 1024 : 2048, Web ? 1024 : 2048);
        sun->setShadowNormalBias(1.5f);
        sun->setEnabled(true);
        lights->apply();

        auto floor = MeshNode::create();
        floor->createFromMeshData(geometry::disk(200.0, 0.0, 96, 8));
        floor->setMaterial(pbr({0.55f, 0.52f, 0.47f}, 0.9f));
        add(floor);

        m_curveNode = MeshNode::create();
        m_curveNode->setMaterial(pbr({0.85f, 0.32f, 0.22f}, 0.45f));
        add(m_curveNode);
        m_sphereNode = MeshNode::create();
        m_sphereNode->createFromMeshData(geometry::icoSphere(SphereRadius - 0.12, 4));
        m_sphereNode->setMaterial(pbr({0.92f, 0.9f, 0.84f}, 0.6f));
        m_sphereNode->setPos(SphereCenter);
        add(m_sphereNode);

        auto source = MeshNode::create();
        MeshData ball = geometry::icoSphere(1.0, 1);
        ball.colors.assign(ball.positions.size(), glm::vec4(1.0f)); // instance colours multiply these
        source->createFromMeshData(ball);
        m_particles = InstancedMeshNode::create(source);
        m_particles->setMaterial(pbr({1.0f, 1.0f, 1.0f}, 0.5f, true));
        add(m_particles);
        m_branches = MeshNode::create();
        m_branches->setMaterial(pbr({0.95f, 0.55f, 0.45f}, 0.55f));
        add(m_branches);

        restartCurve();
        restartCoral();
        if (unattended)
        {
            m_curve->step(Web ? 250 : 350);
            m_dla->grow(Web ? 1000 : 2400);
        }
        updateCurve();
        updateCoral();

        cameraManipulator()->setCameraPosition({0.0f, 8.5f, 14.5f});
        cameraManipulator()->setCameraTarget({0.0f, 1.8f, 0.0f});
        cameraManipulator()->setFarZ(800.0);
        addShortcutHelp("Space", "Pause or run", "Growth");
        return 0;
    }

    void restartCurve()
    {
        ivfproc::DifferentialGrowthSettings settings;
        settings.splitLength = 0.16f;
        settings.repulsionRadius = 0.32f;
        settings.repulsion = m_repulsion;
        settings.maxMove = 0.03f;
        settings.jitter = 0.006f;
        settings.maxPoints = static_cast<std::size_t>(m_maxPoints);
        settings.seed = static_cast<std::uint32_t>(m_seed);

        std::vector<glm::vec3> circle;
        for (int i = 0; i < 40; ++i)
        {
            const float a = 6.2831853f * static_cast<float>(i) / 40.0f;
            circle.emplace_back(std::cos(a), 0.0f, std::sin(a));
        }
        if (m_surface == 0)
        {
            for (auto &p : circle)
                p = CurveCenter + glm::vec3(p.x * 0.6f, 0.06f, p.z * 0.6f);
            m_curve = std::make_unique<ivfproc::DifferentialGrowth>(circle, true, settings);
            m_curve->setConstraint([](glm::vec3 p) { return glm::vec3(p.x, CurveCenter.y + 0.06f, p.z); });
        }
        else
        {
            // A small circle at the top of the sphere
            for (auto &p : circle)
                p = SphereCenter + glm::normalize(glm::vec3(p.x * 0.2f, 1.0f, p.z * 0.2f)) * SphereRadius;
            m_curve = std::make_unique<ivfproc::DifferentialGrowth>(circle, true, settings);
            m_curve->setConstraint(
                [](glm::vec3 p) { return SphereCenter + glm::normalize(p - SphereCenter) * SphereRadius; });
        }
        m_sphereNode->setVisible(m_surface == 1);
    }

    void restartCoral()
    {
        ivfproc::DlaSettings settings;
        settings.radius = 0.09f;
        settings.stickiness = m_stickiness;
        settings.aboveGround = true;
        settings.drift = {0.0f, -0.08f, 0.0f}; // sinking walkers: corals grow up towards them
        settings.seed = static_cast<std::uint32_t>(m_seed);
        const std::array<glm::vec3, 3> seeds{CoralCenter + glm::vec3(-1.2f, 0.0f, 0.4f),
                                             CoralCenter + glm::vec3(1.0f, 0.0f, 0.7f),
                                             CoralCenter + glm::vec3(0.0f, 0.0f, -1.0f)};
        m_dla = std::make_unique<ivfproc::Dla>(seeds, settings);
        m_shownParticles = 0;
        m_particles->clearInstances();
        m_branchesStale = true;
    }

    void updateCurve()
    {
        m_curveNode->createFromMeshData(ivfproc::curveMesh(m_curve->points(), true, 0.045f, 6));
    }

    void updateCoral()
    {
        const auto &cluster = m_dla->cluster();
        if (m_display == 0)
        {
            // New particles only, coloured from deep red (old) to pale pink (young)
            const float radius = 0.09f;
            for (std::size_t i = m_shownParticles; i < cluster.points.size(); ++i)
            {
                const float age = static_cast<float>(i) / static_cast<float>(std::max(m_maxParticles, 1));
                const glm::vec3 color = glm::mix(glm::vec3(0.6f, 0.08f, 0.12f), glm::vec3(1.0f, 0.82f, 0.75f),
                                                 std::min(age, 1.0f));
                m_particles->addInstance(InstancedMeshNode::makeTransform(cluster.points[i], glm::vec3(0.0f),
                                                                          glm::vec3(radius * 1.15f)),
                                         glm::vec4(color, 1.0f));
            }
            m_shownParticles = cluster.points.size();
        }
        else if (m_branchesStale)
        {
            const ivfproc::PlantSkeleton skeleton = ivfproc::dlaSkeleton(cluster, 0.035f);
            m_branches->createFromMeshData(ivfproc::branchMesh(skeleton, {.sides = 6, .minSides = 3}));
            m_branchesStale = false;
        }
        m_particles->setVisible(m_display == 0);
        m_branches->setVisible(m_display == 1);
    }

    void onUpdate() override
    {
        if (!m_running)
            return;
        if (m_curve->points().size() < static_cast<std::size_t>(m_maxPoints))
        {
            m_curve->step(m_curveSteps);
            updateCurve();
        }
        if (static_cast<int>(m_dla->cluster().points.size()) < m_maxParticles)
        {
            m_dla->grow(m_particlesPerFrame);
            // Branch meshes are rebuilt now and then while growing
            m_branchesStale = m_branchesStale || m_display == 0 || (m_dla->cluster().points.size() % 200) < 20;
            updateCoral();
        }
    }

    void onKey(ivf::Key key, int /*scancode*/, ivf::InputAction action, ivf::Modifiers mods) override
    {
        if (action == ivf::InputAction::Press && key == ivf::Key::Space && !(mods.control() || mods.alt() || mods.super()))
            m_running = !m_running;
    }

    void onDrawUi() override
    {
        placeNextWindow(PanelPlacement::TopLeft);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 18.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Growth");
        ImGui::SeparatorText("Differential growth (left)");
        bool curveChanged = ImGui::Combo("Surface", &m_surface, "Plane\0Sphere\0");
        curveChanged |= ImGui::SliderFloat("Repulsion", &m_repulsion, 0.1f, 1.0f);
        curveChanged |= ImGui::SliderInt("Max points", &m_maxPoints, 200, 8000);
        ImGui::SliderInt("Steps per frame", &m_curveSteps, 1, 10);
        ImGui::Text("%zu points, length %.0f", m_curve->points().size(), m_curve->length());
        ImGui::SeparatorText("Aggregation (right)");
        bool coralChanged = ImGui::SliderFloat("Stickiness", &m_stickiness, 0.05f, 1.0f);
        coralChanged |= ImGui::SliderInt("Max particles", &m_maxParticles, 200, 8000);
        ImGui::SliderInt("Particles per frame", &m_particlesPerFrame, 1, 100);
        if (ImGui::Combo("Show", &m_display, "Particles\0Branches\0"))
        {
            m_branchesStale = true;
            m_shownParticles = 0;
            m_particles->clearInstances();
            updateCoral();
        }
        ImGui::Text("%zu particles, extent %.1f", m_dla->cluster().points.size(), m_dla->extent());
        ImGui::Separator();
        if (ImGui::InputInt("Seed", &m_seed))
            curveChanged = coralChanged = true;
        if (ImGui::Button("Restart") || curveChanged || coralChanged)
        {
            if (curveChanged || !coralChanged)
                restartCurve();
            if (coralChanged || !curveChanged)
                restartCoral();
            updateCurve();
            updateCoral();
        }
        ImGui::SameLine();
        if (ImGui::Button(m_running ? "Pause (Space)" : "Run (Space)"))
            m_running = !m_running;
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

    auto win = GrowthWindow::create(1280, 720, "Growth");
    app->addWindow(win);
    return app->loop();
}
