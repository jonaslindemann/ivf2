/**
 * @file midi_controls1.cpp
 * @brief Playing a scene with a MIDI controller (ivfmidi)
 * @example midi_controls1.cpp
 *
 * A twisted column with orbiting spheres and three effects, all controllable with a MIDI
 * controller, or with the on-screen controller (F6) when there is none:
 *
 * - effect properties (bloom, chromatic aberration, vignette) and deformer properties (twist,
 *   bend) are targets; so is the column node (its scale);
 * - named parameters (orbit speed, radius, colour, a flash) are read in onUpdate();
 * - a trigger (a burst of the orbs) and an action (freeze the orbit) are callbacks.
 *
 * The bindings are in assets/midi/midi_controls1_bindings.json. Open the MIDI panel (F5) to
 * learn new ones: press Learn next to a value and move a control; or right-click a property
 * in the effect inspector (E) or the scene inspector. Changes are saved to the file.
 * Unattended runs play assets/midi/midi_controls1_replay.json instead of reading ports.
 */

#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivfui/ui.h>

#include <ivf/bend_deformer.h>
#include <ivf/bloom_effect.h>
#include <ivf/chromatic_effect.h>
#include <ivf/deformable_primitive.h>
#include <ivf/twist_deformer.h>
#include <ivf/vignette_effect.h>

#include <ivfmidi/ivfmidi.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace ivf;
using namespace ivfui;

namespace {

glm::vec4 hsv(float h, float s, float v)
{
    const glm::vec3 k = glm::abs(glm::fract(glm::vec3(h) + glm::vec3(1.0f, 2.0f / 3.0f, 1.0f / 3.0f)) * 6.0f -
                                 glm::vec3(3.0f));
    return glm::vec4(v * glm::mix(glm::vec3(1.0f), glm::clamp(k - glm::vec3(1.0f), 0.0f, 1.0f), s), 1.0f);
}

} // namespace

class ExampleWindow : public GLFWSceneWindow {
private:
    ivfmidi::ControlSurfacePtr m_midi;

    std::shared_ptr<DeformablePrimitive<RoundedBox>> m_column;
    TwistDeformerPtr m_twist;
    BendDeformerPtr m_bend;
    MaterialPtr m_columnMaterial;
    MaterialPtr m_orbMaterial;
    std::vector<TransformPtr> m_orbs;

    // Named parameters, owned by the control map (references stay valid)
    float *m_speed{nullptr};
    float *m_radius{nullptr};
    float *m_hue{nullptr};
    float *m_flash{nullptr};

    double m_angle{0.0};
    float m_burst{0.0f};
    bool m_frozen{false};

public:
    ExampleWindow(int width, int height, const std::string &title) : GLFWSceneWindow(width, height, title)
    {}

    static std::shared_ptr<ExampleWindow> create(int width, int height, const std::string &title)
    {
        return std::make_shared<ExampleWindow>(width, height, title);
    }

    int onSetup() override
    {
        enableHeadlight();
        setRenderToTexture(true);

        mmDefaultMeshUsage(GL_DYNAMIC_DRAW); // the column's vertices change every frame

        // A tall rounded box (sizes are half extents), twisted from the bottom up and bent
        m_columnMaterial = Material::create();
        m_columnMaterial->setSpecularColor(glm::vec4(1.0f));
        m_columnMaterial->setShininess(60.0f);

        m_column = DeformablePrimitive<RoundedBox>::create();
        m_column->primitive()->setSize(glm::vec3(0.6f, 3.0f, 0.6f));
        m_column->primitive()->setSegments(glm::uvec3(8, 60, 8));
        m_column->refresh();
        m_column->setMaterial(m_columnMaterial);
        m_column->setName("column");

        m_twist = TwistDeformer::create(glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, -3.0f, 0.0f));
        m_twist->setDistanceRange(0.0f, 6.0f);
        m_bend = BendDeformer::create(glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f));
        m_bend->setDistanceRange(-3.0f, 3.0f);
        m_bend->setCurvature(0.0f);
        m_column->addDeformer(m_twist);
        m_column->addDeformer(m_bend);
        m_column->applyDeformers();
        add(m_column);

        // Orbs on a ring around it
        m_orbMaterial = Material::create();
        m_orbMaterial->setSpecularColor(glm::vec4(1.0f));
        auto orb = Sphere::create(0.3);
        for (int i = 0; i < 12; ++i)
        {
            auto copy = Transform::create();
            copy->add(orb);
            copy->setMaterial(m_orbMaterial);
            m_orbs.push_back(copy);
            add(copy);
        }

        // Effects: their names are the ids bindings refer to ("effect:Bloom", ...)
        auto bloom = BloomEffect::create();
        bloom->setName("Bloom");
        bloom->setThreshold(0.6f);
        bloom->setIntensity(0.4f);
        bloom->load();
        addEffect(bloom);

        auto chromatic = ChromaticEffect::create();
        chromatic->setName("Chromatic");
        chromatic->setOffset(0.0f);
        chromatic->load();
        addEffect(chromatic);

        auto vignette = VignetteEffect::create();
        vignette->setName("Vignette");
        vignette->load();
        addEffect(vignette);

        cameraManipulator()->setCameraPosition(glm::vec3(0.0f, 3.0f, 14.0f));
        cameraManipulator()->setCameraTarget(glm::vec3(0.0f, 0.0f, 0.0f));

        // MIDI: devices, bindings file, panel (F5), on-screen controller (F6), learn
        m_midi = ivfmidi::ControlSurface::create(*this, "assets/midi/midi_controls1_bindings.json");
        m_midi->setDemoReplay("assets/midi/midi_controls1_replay.json");
        m_midi->addNode(m_column);
        m_midi->addTarget("deformer:twist", "Twist", m_twist);
        m_midi->addTarget("deformer:bend", "Bend", m_bend);

        auto &map = *m_midi->map();
        m_speed = &map.param("speed", 0.0f, 3.0f, 0.6f);
        m_radius = &map.param("radius", 2.0f, 6.0f, 3.5f);
        m_hue = &map.param("hue", 0.0f, 1.0f, 0.58f);
        m_flash = &map.param("flash", 0.0f, 1.0f, 0.0f);
        map.onTrigger("burst", [this](float velocity) { m_burst = 0.5f + velocity; });
        map.onAction("freeze", [this](bool on) { m_frozen = on; });

        ivfmidi::ControllerLayout layout;
        layout.knobs = 6;
        layout.faders = 4;
        layout.pads = 4;
        m_midi->controller()->setLayout(layout);
        m_midi->controller()->show();

        addShortcutHelp("F5", "MIDI panel: learn, edit, devices", "Example");
        addShortcutHelp("F6", "On-screen controller", "Example");
        return 0;
    }

    void onUpdate() override
    {
        const double dt = frameTime();
        m_midi->update(dt);

        if (!m_frozen)
            m_angle += dt * static_cast<double>(*m_speed);
        m_burst *= static_cast<float>(std::exp(-3.0 * dt));

        const float flash = *m_flash;
        const glm::vec4 base = hsv(*m_hue, 0.7f, 0.75f);
        m_columnMaterial->setDiffuseColor(glm::mix(base, glm::vec4(1.0f), flash));
        m_columnMaterial->setAmbientColor(base * 0.2f);
        const glm::vec4 orbColor = hsv(std::fmod(*m_hue + 0.5f, 1.0f), 0.7f, 1.0f);
        m_orbMaterial->setDiffuseColor(glm::mix(orbColor, glm::vec4(1.0f), flash));
        m_orbMaterial->setAmbientColor(orbColor * 0.3f);

        const float radius = *m_radius * (1.0f + 0.4f * m_burst);
        for (size_t i = 0; i < m_orbs.size(); ++i)
        {
            const double a = m_angle + 2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(m_orbs.size());
            const float y = 1.5f * static_cast<float>(std::sin(2.0 * a + static_cast<double>(i)));
            m_orbs[i]->setPos(glm::vec3(radius * static_cast<float>(std::cos(a)), y, radius * static_cast<float>(std::sin(a))));
            m_orbs[i]->setScale(glm::vec3(1.0f + m_burst));
        }

        m_column->applyDeformers();
    }

    void onKey(ivf::Key key, int /*scancode*/, ivf::InputAction action, ivf::Modifiers mods) override
    {
        if (m_midi && m_midi->handleKey(key, action, mods))
            return;
        if (key == ivf::Key::Escape && action == ivf::InputAction::Press)
            close();
    }
};

int main()
{
    auto app = GLFWApplication::create();
    app->hint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    app->hint(GLFW_CONTEXT_VERSION_MINOR, 3);
    app->hint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    app->hint(GLFW_SAMPLES, 4);

    auto window = ExampleWindow::create(1280, 800, "MIDI controls");
    window->maximize();
    app->addWindow(window);
    return app->loop();
}
