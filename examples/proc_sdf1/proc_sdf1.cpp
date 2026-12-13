/**
 * @file proc_sdf1.cpp
 * @brief Signed distance fields: smooth blends, metaballs and hard CSG, meshed and ray marched.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's Sdf (phase 2 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - Shapes built from primitives with union, subtraction and their smooth versions
 *  - Metaballs that merge as they come closer
 *  - meshSdf() with marching cubes (rounded) or dual contouring (sharp edges and corners;
 *    "Adaptive" merges cells where the surface is flat: fewer triangles),
 *    built on a worker thread by a ProceduralNode
 *  - SdfPreview: the same shape ray marched on the GPU, updated instantly
 * Left: the mesh; right: the ray-marched preview.
 */

#include <imgui.h>
#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

#include <cstdlib>

using namespace ivf;
using namespace ivfui;
using ivfproc::Sdf;

namespace {

struct ShapeSettings {
    int shape{0}; // 0 blend, 1 metaballs, 2 machined part
    float smoothness{0.3f};
    float spread{0.9f};
    int resolution{64};
    int mesher{0}; // 0 marching cubes, 1 dual contouring
    float tolerance{0.0f}; // dual contouring: > 0 merges cells (adaptive)
};

const char *ShapeNames[] = {"Smooth blend", "Metaballs", "Machined part"};
const char *MesherNames[] = {"Marching cubes", "Dual contouring"};

Sdf buildShape(const ShapeSettings &s)
{
    const float k = s.smoothness;
    switch (s.shape)
    {
    case 1: {
        // Five balls around a centre one; closer together they merge
        std::vector<ivfproc::Metaball> balls{{glm::vec3(0.0f), 0.9f}};
        for (int i = 0; i < 5; ++i)
        {
            const float a = static_cast<float>(i) * 2.0f * glm::pi<float>() / 5.0f;
            balls.push_back({glm::vec3(std::cos(a), 0.35f * std::sin(2.0f * a), std::sin(a)) * s.spread, 0.7f});
        }
        return Sdf::metaballs(balls, 0.35f);
    }
    case 2: {
        // A machined block: holes, a slot and a boss; smoothness rounds the inner edges
        const Sdf block = Sdf::roundedBox({1.1f, 0.4f, 0.7f}, 0.02f);
        const Sdf boss = Sdf::cylinder(0.35f, 0.25f).translated({0.0f, 0.55f, 0.0f});
        const Sdf hole = Sdf::cylinder(0.18f, 1.0f);
        const Sdf holes = hole.translated({-0.75f, 0.0f, 0.0f}) | hole.translated({0.75f, 0.0f, 0.0f}) |
                          Sdf::cylinder(0.15f, 1.5f).translated({0.0f, 0.2f, 0.0f});
        const Sdf slot = Sdf::box({0.6f, 0.12f, 1.0f}).translated({0.0f, -0.4f, 0.0f});
        return smoothSubtract(smoothUnion(block, boss, 0.5f * k), holes | slot, 0.2f * k);
    }
    default: {
        // A body with a ring, arms and a hole, all blended
        const Sdf body = Sdf::sphere(0.8f);
        const Sdf block = Sdf::box({0.55f, 0.55f, 0.55f})
                              .rotated(glm::angleAxis(0.6f, glm::normalize(glm::vec3(1, 1, 0))))
                              .translated({0.0f, 0.75f, 0.0f});
        const Sdf ring = Sdf::torus(1.0f, 0.15f).rotated(glm::angleAxis(0.3f, glm::vec3(1, 0, 0)));
        const Sdf arms = Sdf::capsule({-1.4f, -0.3f, 0.0f}, {1.4f, -0.3f, 0.0f}, 0.18f);
        const Sdf hole = Sdf::cylinder(0.3f, 2.0f).rotated(glm::angleAxis(glm::half_pi<float>(), glm::vec3(1, 0, 0)));
        return smoothSubtract(smoothUnion(smoothUnion(smoothUnion(body, block, k), ring, k), arms, k), hole, 0.5f * k);
    }
    }
}

} // namespace

class SdfWindow : public GLFWSceneWindow {
private:
    ShapeSettings m_settings;
    ivfproc::ProceduralNodePtr m_mesh;
    ivfproc::SdfPreviewPtr m_preview;
    bool m_showPreview{true};

public:
    SdfWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<SdfWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<SdfWindow>(w, h, title);
    }

    int onSetup() override
    {
        // IVF2_SDF_SHAPE=0..2 and IVF2_SDF_MESHER=0..1 choose the start (screenshots)
        if (const char *v = std::getenv("IVF2_SDF_SHAPE"); v && v[0])
            m_settings.shape = std::clamp(std::atoi(v), 0, 2);
        if (const char *v = std::getenv("IVF2_SDF_MESHER"); v && v[0])
            m_settings.mesher = std::clamp(std::atoi(v), 0, 1);

        auto lights = renderContext()->lights();
        lights->clearLights();
        auto key = lights->addDirectionalLight();
        key->setDirection({-0.5f, -0.8f, -0.4f});
        key->setDiffuseColor(glm::vec3(0.85f, 0.82f, 0.78f));
        key->setAmbientColor(glm::vec3(0.18f));
        key->setSpecularColor(glm::vec3(0.35f));
        key->setEnabled(true);
        auto fill = lights->addDirectionalLight();
        fill->setDirection({0.5f, -0.3f, 0.4f});
        fill->setDiffuseColor(glm::vec3(0.22f, 0.24f, 0.3f));
        fill->setAmbientColor(glm::vec3(0.0f));
        fill->setSpecularColor(glm::vec3(0.0f));
        fill->setEnabled(true);
        lights->apply();

        auto material = Material::create();
        material->setDiffuseColor({0.8f, 0.6f, 0.45f, 1.0f});
        material->setSpecularColor({0.4f, 0.4f, 0.4f, 1.0f});
        material->setShininess(48.0f);
        m_mesh = ivfproc::ProceduralNode::create();
        m_mesh->setMaterial(material);
        m_mesh->setPos({-1.9f, 1.2f, 0.0f});
        add(m_mesh);

        m_preview = ivfproc::SdfPreview::create();
        m_preview->setPos({1.9f, 1.2f, 0.0f});
        m_preview->setColor({0.8f, 0.6f, 0.45f});
        m_preview->setLightDirection({0.5f, 0.8f, 0.4f});
        add(m_preview);

        auto floor = Plane::create(6.0, 4.0, 1, 1);
        auto floorMaterial = Material::create();
        floorMaterial->setDiffuseColor({0.3f, 0.32f, 0.36f, 1.0f});
        floor->setMaterial(floorMaterial);
        add(floor);

        if (!rebuild())
            return -1;

        setClearColor({0.09f, 0.1f, 0.12f, 1.0f});
        cameraManipulator()->setCameraPosition({-0.8f, 3.2f, 7.5f});
        cameraManipulator()->setCameraTarget({-0.8f, 1.0f, 0.0f});
        return 0;
    }

    bool rebuild()
    {
        const ShapeSettings s = m_settings;
        const Sdf shape = buildShape(s);
        if (auto ok = m_preview->setSdf(shape); !ok)
            return false;                                    // logged
        m_preview->setStepScale(s.shape == 1 ? 0.5f : 0.9f); // metaballs are not exact distances
        m_mesh->generate([shape, s] {
            ivfproc::SdfMeshOptions options;
            options.resolution = s.resolution;
            options.method = s.mesher == 1 ? ivfproc::SdfMesher::DualContouring : ivfproc::SdfMesher::MarchingCubes;
            options.tolerance = s.tolerance;
            return ivfproc::meshSdf(shape, options);
        });
        return true;
    }

    void onUpdate() override
    {
        m_preview->setVisible(m_showPreview);
    }

    void onDrawUi() override
    {
        placeNextWindow(PanelPlacement::TopLeft);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 16.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Distance fields");
        bool changed = false;
        changed |= ImGui::Combo("Shape", &m_settings.shape, ShapeNames, 3);
        if (m_settings.shape != 1)
            changed |= ImGui::SliderFloat("Smoothness", &m_settings.smoothness, 0.0f, 0.8f);
        else
            changed |= ImGui::SliderFloat("Spread", &m_settings.spread, 0.3f, 1.6f);
        changed |= ImGui::Combo("Mesher", &m_settings.mesher, MesherNames, 2);
        changed |= ImGui::SliderInt("Resolution", &m_settings.resolution, 16, 160);
        if (m_settings.mesher == 1)
            changed |= ImGui::SliderFloat("Adaptive", &m_settings.tolerance, 0.0f, 0.02f, "%.4f");
        ImGui::Checkbox("Show GPU preview", &m_showPreview);
        if (changed)
            static_cast<void>(rebuild()); // a failed compile is logged

        ImGui::Separator();
        const auto &stats = m_mesh->stats();
        ImGui::Text("Mesh: %zu triangles, %.0f ms", stats.triangles, stats.milliseconds);
        if (m_mesh->building())
            ImGui::TextDisabled("Building...");
        ImGui::TextWrapped("Left: the mesh. Right: the same field ray marched on the GPU.");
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

    auto win = SdfWindow::create(1280, 720, "Signed distance fields");
    app->addWindow(win);
    return app->loop();
}
