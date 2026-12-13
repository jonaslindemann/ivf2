/**
 * @file proc_sdf2.cpp
 * @brief A sculpture from distance fields: noise displacement, twist, repetition, shells.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's Sdf operators (phase 2 of roadmap/ROADMAP_PROCEDURAL.md) on one shape:
 *  - A rock base: a rounded box displaced by fractal noise
 *  - A column twisted around its axis, with rings repeated along it (limited repetition)
 *  - A dome: a sphere's shell cut by a plane and pierced by a grid of repeated spheres
 *  - Everything joined with smooth unions, meshed on a worker thread (ProceduralNode); while a
 *    new mesh is built, the GPU preview (SdfPreview) shows the shape
 * Rendered with PBR materials, a procedural sky and the sun's shadows.
 */

#include <imgui.h>
#include <ivf/environment_map.h>
#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivf/pbr_material.h>
#include <ivf/skybox.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

using namespace ivf;
using namespace ivfui;
using ivfproc::Sdf;

namespace {

struct SculptureSettings {
    float twist{1.2f};
    float roughness{0.12f}; // noise amplitude of the rock
    int rings{5};
    float holes{0.2f};
    int resolution{96};
    int mesher{0};
    int seed{11};
};

const char *MesherNames[] = {"Marching cubes", "Dual contouring"};

Sdf buildSculpture(const SculptureSettings &s)
{
    const ivfproc::Noise noise(static_cast<std::uint32_t>(s.seed));
    const ivfproc::FractalSettings rock{ivfproc::NoiseType::Simplex, 5, 1.6f, 2.0f, 0.5f};
    const Sdf base =
        Sdf::roundedBox({1.5f, 0.3f, 1.5f}, 0.15f).displaced(noise, s.roughness, rock).translated({0.0f, 0.3f, 0.0f});

    const Sdf shaft = Sdf::box({0.26f, 1.3f, 0.26f}).twisted(s.twist);
    const Sdf rings = Sdf::torus(0.4f, 0.055f).repeated({0.0f, 0.5f, 0.0f}, {1, std::max(s.rings, 1), 1});
    const Sdf column = smoothUnion(shaft, rings, 0.08f).translated({0.0f, 1.9f, 0.0f});

    const Sdf shell = Sdf::sphere(0.9f).shell(0.08f) & Sdf::plane({0.0f, -1.0f, 0.0f}, 0.0f);
    const Sdf holes = Sdf::sphere(s.holes).repeated({0.42f, 0.42f, 0.42f}, {5, 4, 5}).translated({0.0f, 0.45f, 0.0f});
    const Sdf dome = (shell - holes).translated({0.0f, 3.15f, 0.0f});

    return smoothUnion(smoothUnion(base, column, 0.2f), dome, 0.12f);
}

} // namespace

class SculptureWindow : public GLFWSceneWindow {
private:
    SculptureSettings m_settings;
    ivfproc::ProceduralNodePtr m_mesh;
    ivfproc::SdfPreviewPtr m_preview;
    EnvironmentMapPtr m_environment;
    bool m_previewOnly{false}; // IVF2_SDF_PREVIEW=1: always the GPU preview (screenshots)

public:
    SculptureWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<SculptureWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<SculptureWindow>(w, h, title);
    }

    PBRMaterialPtr pbr(glm::vec3 albedo, float roughness, float metallic = 0.0f)
    {
        auto material = PBRMaterial::create();
        material->setAlbedo(glm::vec4(albedo, 1.0f));
        material->setRoughness(roughness);
        material->setMetallic(metallic);
        if (m_environment)
            material->setEnvironment(m_environment);
        return material;
    }

    int onSetup() override
    {
        // A sky for the background and the ambient light, and a sun with shadows
        const glm::vec3 sunDirection = glm::normalize(glm::vec3(0.6f, 0.7f, 0.4f));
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
        sun->setDiffuseColor(glm::vec3(3.0f, 2.85f, 2.6f));
        sun->setSpecularColor(glm::vec3(3.0f, 2.85f, 2.6f));
        sun->setAmbientColor(glm::vec3(0.0f));
        sun->setCastShadows(true);
        sun->setShadowCascades(2);
        sun->setShadowDistance(25.0f);
        sun->setShadowMapSize(2048, 2048);
        sun->setShadowNormalBias(1.0f);
        sun->setEnabled(true);
        lights->apply();

        m_mesh = ivfproc::ProceduralNode::create();
        m_mesh->setMaterial(pbr({0.72f, 0.68f, 0.62f}, 0.65f));
        add(m_mesh);

        m_preview = ivfproc::SdfPreview::create();
        m_preview->setColor({0.72f, 0.68f, 0.62f});
        m_preview->setLightDirection(sunDirection);
        m_preview->setStepScale(0.6f); // twist and displacement stretch the distances
        add(m_preview);

        auto ground = Plane::create(8.0, 8.0, 1, 1);
        ground->setMaterial(pbr({0.25f, 0.27f, 0.22f}, 0.9f));
        add(ground);

        if (const char *v = std::getenv("IVF2_SDF_PREVIEW"); v && v[0] == '1')
            m_previewOnly = true;
        if (const char *v = std::getenv("IVF2_SDF_MESHER"); v && v[0])
            m_settings.mesher = std::clamp(std::atoi(v), 0, 1);
        if (!rebuild())
            return -1;

        cameraManipulator()->setCameraPosition({3.2f, 3.4f, 7.2f});
        cameraManipulator()->setCameraTarget({0.0f, 1.9f, 0.0f});
        return 0;
    }

    bool rebuild()
    {
        const SculptureSettings s = m_settings;
        const Sdf shape = buildSculpture(s);
        if (auto ok = m_preview->setSdf(shape); !ok)
            return false; // logged
        m_mesh->generate([shape, s] {
            ivfproc::SdfMeshOptions options;
            options.resolution = s.resolution;
            options.method = s.mesher == 1 ? ivfproc::SdfMesher::DualContouring : ivfproc::SdfMesher::MarchingCubes;
            return ivfproc::meshSdf(shape, options);
        });
        return true;
    }

    void onUpdate() override
    {
        // The GPU preview stands in while a new mesh is built
        const bool building = m_previewOnly || m_mesh->building() || m_mesh->stats().builds == 0;
        m_preview->setVisible(building);
        m_mesh->setVisible(!building);
    }

    void onDrawUi() override
    {
        placeNextWindow(PanelPlacement::TopLeft);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 16.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Sculpture");
        bool changed = false;
        changed |= ImGui::SliderFloat("Twist", &m_settings.twist, -3.0f, 3.0f);
        changed |= ImGui::SliderInt("Rings", &m_settings.rings, 1, 5);
        changed |= ImGui::SliderFloat("Holes", &m_settings.holes, 0.0f, 0.24f);
        changed |= ImGui::SliderFloat("Rock", &m_settings.roughness, 0.0f, 0.3f);
        changed |= ImGui::InputInt("Seed", &m_settings.seed);
        changed |= ImGui::Combo("Mesher", &m_settings.mesher, MesherNames, 2);
        changed |= ImGui::SliderInt("Resolution", &m_settings.resolution, 32, 192);
        if (changed)
            static_cast<void>(rebuild()); // a failed compile is logged

        ImGui::Separator();
        const auto &stats = m_mesh->stats();
        ImGui::Text("Mesh: %zu triangles, %.0f ms", stats.triangles, stats.milliseconds);
        if (m_mesh->building())
            ImGui::TextDisabled("Building... (GPU preview)");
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

    auto win = SculptureWindow::create(1280, 720, "Distance field sculpture");
    app->addWindow(win);
    return app->loop();
}
