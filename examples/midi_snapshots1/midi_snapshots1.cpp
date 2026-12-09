/**
 * @file midi_snapshots1.cpp
 * @brief MIDI snapshots and feedback (ivfmidi)
 * @example midi_snapshots1.cpp
 *
 * A field of columns moved by a wave, played with a MIDI controller or the on-screen one (F6):
 *
 * - knobs set the wave (height, frequency, speed), the colours and two effects;
 * - snapshots store all of them under a name: the pads recall "calm", "storm" and "neon"
 *   (blended over 1.5 s), and the first two faders morph from "calm" to "storm" and "neon";
 * - feedback: the knobs of the on-screen controller follow recalls and morphs, and the pad
 *   of the current snapshot (and the freeze toggle) lights up, as on a controller with LED
 *   rings and pad lights. Hardware controllers get the same feedback when the bindings file
 *   names them under "feedback".
 *
 * Store your own snapshots in the MIDI panel (F5, tab Snapshots); they are saved in
 * assets/midi/midi_snapshots1_bindings.json. Unattended runs play
 * assets/midi/midi_snapshots1_replay.json (a morph) instead of reading ports.
 */

#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivfui/ui.h>

#include <ivf/bloom_effect.h>
#include <ivf/chromatic_effect.h>
#include <ivf/vignette_effect.h>

#include <ivfmidi/ivfmidi.h>

#include <cmath>
#include <vector>

using namespace ivf;
using namespace ivfui;

namespace {

constexpr int kGrid = 14;
constexpr float kSpacing = 1.1f;
constexpr int kBands = 8; ///< Colour bands from the centre out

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

    struct Column {
        TransformPtr node;
        float distance;
    };
    std::vector<Column> m_columns;
    std::vector<MaterialPtr> m_bands;

    // Named parameters, owned by the control map (references stay valid)
    float *m_height{nullptr};
    float *m_frequency{nullptr};
    float *m_speed{nullptr};
    float *m_hue{nullptr};
    float *m_spread{nullptr};

    double m_time{0.0};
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

        // Materials by distance from the centre, coloured in onUpdate()
        for (int b = 0; b < kBands; ++b)
        {
            auto material = Material::create();
            material->setSpecularColor(glm::vec4(0.6f));
            material->setShininess(40.0f);
            m_bands.push_back(material);
        }

        // One box (sizes are half extents: 0.8 x 2 x 0.8) shared by all columns
        auto box = Box::create(glm::vec3(0.4f, 1.0f, 0.4f));
        const float centre = 0.5f * static_cast<float>(kGrid - 1);
        const float maxDistance = std::sqrt(2.0f) * centre;
        for (int i = 0; i < kGrid; ++i)
        {
            for (int j = 0; j < kGrid; ++j)
            {
                const float x = (static_cast<float>(i) - centre) * kSpacing;
                const float z = (static_cast<float>(j) - centre) * kSpacing;
                const float distance = std::sqrt(x * x + z * z);
                auto column = Transform::create();
                column->add(box);
                const int band = std::min(static_cast<int>(distance / (maxDistance * kSpacing) * kBands), kBands - 1);
                column->setMaterial(m_bands[static_cast<size_t>(band)]);
                column->setPos(glm::vec3(x, 0.0f, z));
                m_columns.push_back(Column{column, distance});
                add(column);
            }
        }

        // Effects: their names are the ids bindings and snapshots refer to ("effect:Bloom", ...)
        auto bloom = BloomEffect::create();
        bloom->setName("Bloom");
        bloom->setThreshold(0.6f);
        bloom->setIntensity(0.3f);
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

        cameraManipulator()->setCameraPosition(glm::vec3(0.0f, 15.0f, 25.0f));
        cameraManipulator()->setCameraTarget(glm::vec3(0.0f, 1.5f, 0.0f));

        // MIDI: the parameters first, so the snapshots in the file find them
        m_midi = ivfmidi::ControlSurface::create(*this, "assets/midi/midi_snapshots1_bindings.json");
        m_midi->setDemoReplay("assets/midi/midi_snapshots1_replay.json");

        auto &map = *m_midi->map();
        m_height = &map.param("height", 0.0f, 3.0f, 0.8f);
        m_frequency = &map.param("frequency", 0.1f, 1.5f, 0.5f);
        m_speed = &map.param("speed", 0.0f, 4.0f, 1.0f);
        m_hue = &map.param("hue", 0.0f, 1.0f, 0.55f);
        m_spread = &map.param("spread", 0.0f, 0.5f, 0.1f);
        map.onAction("freeze", [this](bool on) { m_frozen = on; });

        ivfmidi::ControllerLayout layout;
        layout.knobs = 7;
        layout.faders = 3;
        layout.pads = 4;
        m_midi->controller()->setLayout(layout);
        m_midi->controller()->show();

        addShortcutHelp("F5", "MIDI panel: snapshots, learn, devices", "Example");
        addShortcutHelp("F6", "On-screen controller", "Example");
        return 0;
    }

    void onUpdate() override
    {
        const double dt = frameTime();
        m_midi->update(dt);
        if (!m_frozen)
            m_time += dt * static_cast<double>(*m_speed);

        for (int b = 0; b < kBands; ++b)
        {
            const float t = static_cast<float>(b) / static_cast<float>(kBands - 1);
            const glm::vec4 color = hsv(std::fmod(*m_hue + *m_spread * t + 1.0f, 1.0f), 0.75f, 0.9f);
            m_bands[static_cast<size_t>(b)]->setDiffuseColor(color);
            m_bands[static_cast<size_t>(b)]->setAmbientColor(color * 0.25f);
        }

        // A ripple from the centre: column heights between 0.1 and 0.1 + 2 * height
        for (const Column &c : m_columns)
        {
            const float wave = static_cast<float>(std::sin(static_cast<double>(c.distance * *m_frequency) * 2.0 - m_time * 3.0));
            const float h = 0.1f + *m_height * (1.0f + wave);
            c.node->setScale(glm::vec3(1.0f, h, 1.0f));
            c.node->setPos(glm::vec3(c.node->pos().x, h, c.node->pos().z)); // bottom on the ground
        }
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

    auto window = ExampleWindow::create(1280, 800, "MIDI snapshots");
    window->maximize();
    app->addWindow(window);
    return app->loop();
}
