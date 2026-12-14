/**
 * @file proc_reaction1.cpp
 * @brief Reaction-diffusion (Gray-Scott) as a live texture and as a displacement.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's ReactionDiffusion (phase 7 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - The Gray-Scott model on a grid that wraps around, advanced a number of steps per frame;
 *    presets (coral, mitosis, spots, maze, worms, holes, waves) and free feed and kill rates
 *  - toRgba(): the pattern as a texture (PbrMaterial albedo map), updated every frame
 *  - sample(): the same pattern displacing a torus, whose two directions wrap like the grid
 *  - setVariation(): feed and kill changing across the grid, so one pattern turns into another
 *
 * IVF2_REACTION_PRESET=n (0-6) chooses the preset at start (for screenshots).
 */

#include <imgui.h>
#include <ivf/environment_map.h>
#include <ivf/geometry_builders.h>
#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivf/pbr_material.h>
#include <ivf/skybox.h>
#include <ivf/texture.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

#include <algorithm>
#include <memory>

using namespace ivf;
using namespace ivfui;
using ivfproc::GrayScottPreset;

namespace {

#if defined(__EMSCRIPTEN__)
constexpr bool Web = true;
#else
constexpr bool Web = false;
#endif

// The grid: twice as wide as high (the torus goes around its long way along x)
constexpr int GridWidth = Web ? 192 : 256;
constexpr int GridHeight = Web ? 96 : 128;

const glm::vec4 Low(0.04f, 0.07f, 0.18f, 1.0f), High(1.0f, 0.74f, 0.42f, 1.0f);

} // namespace

class ReactionWindow : public GLFWSceneWindow {
private:
    std::unique_ptr<ivfproc::ReactionDiffusion> m_rd;
    int m_preset{0};
    ivfproc::GrayScottSettings m_settings;
    int m_seed{1};
    int m_stepsPerFrame{Web ? 8 : 16};
    bool m_running{true};
    bool m_variation{false};
    float m_displacement{0.18f};
    std::shared_ptr<Texture> m_texture;
    MeshData m_torus;
    MeshNodePtr m_torusNode;
    EnvironmentMapPtr m_environment;
    int m_frame{0};

public:
    ReactionWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<ReactionWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<ReactionWindow>(w, h, title);
    }

    int onSetup() override
    {
        const char *exitAfter = std::getenv("IVF2_EXIT_AFTER_FRAMES");
        const bool unattended = exitAfter != nullptr && exitAfter[0] != '\0';
        if (const char *preset = std::getenv("IVF2_REACTION_PRESET"); preset != nullptr && preset[0] != '\0')
            m_preset = std::clamp(std::atoi(preset), 0, ivfproc::GrayScottPresetCount - 1);
        m_settings = ivfproc::grayScottPreset(static_cast<GrayScottPreset>(m_preset));

        const glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.4f, 0.8f, 0.6f));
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
        sun->setDiffuseColor(glm::vec3(1.5f, 1.45f, 1.35f));
        sun->setSpecularColor(glm::vec3(1.5f, 1.45f, 1.35f));
        sun->setAmbientColor(glm::vec3(0.0f));
        sun->setCastShadows(true);
        sun->setShadowCascades(2);
        sun->setShadowDistance(40.0f);
        sun->setShadowMapSize(Web ? 1024 : 2048, Web ? 1024 : 2048);
        sun->setShadowNormalBias(1.5f);
        sun->setEnabled(true);
        lights->apply();

        auto floor = MeshNode::create();
        floor->createFromMeshData(geometry::disk(200.0, 0.0, 96, 8));
        auto floorMaterial = PbrMaterial::create();
        floorMaterial->setAlbedo(glm::vec4(0.3f, 0.3f, 0.32f, 1.0f));
        floorMaterial->setRoughness(0.9f);
        floorMaterial->setEnvironment(m_environment);
        floor->setMaterial(floorMaterial);
        add(floor);

        m_texture = Texture::create();
        auto material = PbrMaterial::create();
        material->setAlbedo(glm::vec4(1.0f));
        material->setRoughness(0.45f);
        material->setAlbedoMap(m_texture);
        material->setEnvironment(m_environment);

        // The pattern flat on a panel, and on a torus
        auto panel = MeshNode::create();
        panel->createFromMeshData(geometry::plane(4.0, 2.0, 1, 1));
        panel->setMaterial(material);
        panel->setRotation(glm::angleAxis(glm::radians(70.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
        panel->setPos({-5.2f, 2.4f, -1.0f});
        add(panel);

        m_torus = geometry::torus(1.1, 3.0, 64, 192);
        m_torusNode = MeshNode::create();
        m_torusNode->setMaterial(material);
        m_torusNode->setPos({4.0f, 1.3f, 0.5f});
        add(m_torusNode);

        restart();
        if (unattended)
            m_rd->step(Web ? 2000 : 4000); // a settled pattern for the screenshot
        updateViews();

        cameraManipulator()->setCameraPosition({0.0f, 9.0f, 15.0f});
        cameraManipulator()->setCameraTarget({0.0f, 1.2f, 0.0f});
        cameraManipulator()->setFarZ(800.0);
        addShortcutHelp("Space", "Pause or run", "Reaction");
        return 0;
    }

    void restart()
    {
        m_rd = std::make_unique<ivfproc::ReactionDiffusion>(GridWidth, GridHeight, m_settings);
        m_rd->seedRandom(Web ? 16 : 28, 5.0f, static_cast<std::uint32_t>(m_seed));
        applyVariation();
    }

    void applyVariation()
    {
        if (m_variation) // Pearson's map: feed changes along x, kill along y
            m_rd->setVariation([](glm::vec2 uv) {
                const float wave = 0.5f - 0.5f * std::cos(uv.x * 6.2831853f);
                return glm::vec2(0.018f + 0.05f * wave, 0.05f + 0.015f * uv.y);
            });
        else
            m_rd->setVariation({});
    }

    // Texture and displaced torus from the current pattern
    void updateViews()
    {
        const auto pixels = m_rd->toRgba(Low, High);
        m_texture->setImage(m_rd->width(), m_rd->height(), 4, pixels.data(), "reaction");

        MeshData torus = m_torus;
        for (std::size_t i = 0; i < torus.positions.size(); ++i)
            torus.positions[i] += torus.normals[i] * (m_displacement * m_rd->sample(torus.texCoords[i]));
        ivfproc::computeNormals(torus);
        m_torusNode->createFromMeshData(torus);
    }

    void onUpdate() override
    {
        if (!m_running)
            return;
        m_rd->step(m_stepsPerFrame);
        ++m_frame;
        updateViews();
    }

    void onKey(ivf::Key key, int /*scancode*/, ivf::InputAction action, ivf::Modifiers mods) override
    {
        if (action == ivf::InputAction::Press && key == ivf::Key::Space && !(mods.control() || mods.alt() || mods.super()))
            m_running = !m_running;
    }

    void onDrawUi() override
    {
        placeNextWindow(PanelPlacement::TopLeft);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 17.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Reaction-diffusion");
        if (ImGui::BeginCombo("Preset", ivfproc::grayScottPresetName(static_cast<GrayScottPreset>(m_preset))))
        {
            for (int i = 0; i < ivfproc::GrayScottPresetCount; ++i)
                if (ImGui::Selectable(ivfproc::grayScottPresetName(static_cast<GrayScottPreset>(i)), i == m_preset))
                {
                    m_preset = i;
                    m_settings = ivfproc::grayScottPreset(static_cast<GrayScottPreset>(i));
                    m_rd->setSettings(m_settings);
                }
            ImGui::EndCombo();
        }
        bool changed = ImGui::SliderFloat("Feed", &m_settings.feed, 0.01f, 0.1f, "%.4f");
        changed |= ImGui::SliderFloat("Kill", &m_settings.kill, 0.04f, 0.075f, "%.4f");
        if (changed)
            m_rd->setSettings(m_settings);
        if (ImGui::Checkbox("Vary across the grid", &m_variation))
            applyVariation();
        ImGui::SliderInt("Steps per frame", &m_stepsPerFrame, 1, 64);
        if (ImGui::SliderFloat("Displacement", &m_displacement, 0.0f, 0.5f))
            updateViews();
        ImGui::InputInt("Seed", &m_seed);
        if (ImGui::Button("Restart"))
        {
            restart();
            updateViews();
        }
        ImGui::SameLine();
        if (ImGui::Button(m_running ? "Pause (Space)" : "Run (Space)"))
            m_running = !m_running;
        ImGui::Separator();
        ImGui::Text("%d x %d cells, %lld steps", m_rd->width(), m_rd->height(), m_rd->iterations());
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

    auto win = ReactionWindow::create(1280, 720, "Reaction-diffusion");
    app->addWindow(win);
    return app->loop();
}
