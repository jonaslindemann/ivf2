/**
 * @file solar_window.cpp
 * @brief A solar system simulation: planets orbiting several suns.
 * @author Jonas Lindemann
 * @example solar_window.cpp
 * @ingroup general_examples
 *
 *  - All planets are one InstancedMeshNode: one draw call, a transform and a colour per planet
 *  - Orbit trails of all planets in one line mesh (OrbitTrails), fading towards the tail
 *  - Suns are GlowMaterial spheres (a bright core and a soft halo) with a point light each
 *  - A starfield of 4000 small unlit spheres, a second InstancedMeshNode, with a denser band
 *  - PBR planets lit by the suns, MipBloomEffect and ACES tone mapping
 *  - The panel sets the initial conditions (applied on reset), the speed and the look
 *
 * Keys: P pause, R reset, L trails.
 */

#include "solar_window.h"

#include <ivf/glow_material.h>
#include <ivf/instanced_mesh_node.h>
#include <ivf/mip_bloom_effect.h>
#include <ivf/pbr_material.h>
#include <ivf/tone_mapping.h>
#include <ivf/utils.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>
#include <random>

using namespace solar_ui;
using namespace ivfui;
using namespace ivf;
using namespace solar;

namespace {

// Planet albedos (linear), varied per planet
constexpr std::array<glm::vec3, 8> PlanetPalette{
    glm::vec3(0.80f, 0.42f, 0.24f), glm::vec3(0.24f, 0.45f, 0.85f), glm::vec3(0.85f, 0.74f, 0.52f),
    glm::vec3(0.32f, 0.70f, 0.55f), glm::vec3(0.68f, 0.68f, 0.72f), glm::vec3(0.92f, 0.56f, 0.32f),
    glm::vec3(0.55f, 0.40f, 0.78f), glm::vec3(0.92f, 0.90f, 0.84f)};

// Sun colours: warm white, blue, orange, yellow, ...
constexpr std::array<glm::vec3, 8> SunPalette{
    glm::vec3(1.00f, 0.80f, 0.50f), glm::vec3(0.55f, 0.70f, 1.00f), glm::vec3(1.00f, 0.50f, 0.25f),
    glm::vec3(1.00f, 0.92f, 0.70f), glm::vec3(0.80f, 0.60f, 1.00f), glm::vec3(1.00f, 0.65f, 0.40f),
    glm::vec3(0.65f, 0.95f, 1.00f), glm::vec3(1.00f, 0.75f, 0.65f)};

/** Visible radius of a planet of mass @p m. */
float planetRadius(double m)
{
    return 0.45f + 0.6f * static_cast<float>(std::cbrt(std::max(m, 0.0)));
}

/** Visible radius of a sun of mass @p m. */
float sunRadius(double m)
{
    return 1.5f + 0.15f * static_cast<float>(std::max(m, 0.0));
}

/** Translation and uniform scale, without the Euler angle work of makeTransform(). */
glm::mat4 placeAt(const glm::vec3 &pos, float scale)
{
    glm::mat4 m(scale);
    m[3] = glm::vec4(pos, 1.0f);
    return m;
}

} // namespace

SolarWindow::SolarWindow(int width, int height, const std::string &title)
    : ivfui::GLFWSceneWindow(width, height, title)
{}

SolarWindow::~SolarWindow()
{
    // The simulation can outlive the window (the panel holds it too) and calls back on clear()
    if (m_solarSystem)
        m_solarSystem->removeCallbacks();
}

std::shared_ptr<SolarWindow> SolarWindow::create(int width, int height, const std::string &title)
{
    return std::make_shared<SolarWindow>(width, height, title);
}

int SolarWindow::onSetup()
{
    ivf::randomSeed(); // repeatable with IVF2_RANDOM_SEED

    // Simulation and its callbacks

    m_solarSystem = SolarSystem::create();
    m_solarSystem->setSize(800, 2);

    using namespace std::placeholders;
    m_clearPlanetsFunc = std::bind(&SolarWindow::onClearPlanets, this);
    m_solarSystem->assignClearPlanetsFunc(m_clearPlanetsFunc);
    m_clearSunsFunc = std::bind(&SolarWindow::onClearSuns, this);
    m_solarSystem->assignClearSunsFunc(m_clearSunsFunc);
    m_createPlanetFunc = std::bind(&SolarWindow::onCreatePlanet, this, _1, _2, _3, _4, _5);
    m_solarSystem->assignCreatePlanetFunc(m_createPlanetFunc);
    m_createSunFunc = std::bind(&SolarWindow::onCreateSun, this, _1, _2, _3, _4, _5);
    m_solarSystem->assignCreateSunFunc(m_createSunFunc);
    m_updatePlanetPosFunc = std::bind(&SolarWindow::onUpdatePlanetPos, this, _1, _2, _3, _4);
    m_solarSystem->assignUpdatePlanetPosFunc(m_updatePlanetPosFunc);

    // Lights: one point light per sun, created with the suns

    auto lights = renderContext()->lights();
    lights->clearLights();
    lights->enableLighting();

    // Stars: small unlit spheres far outside the system, one instanced draw call. Half of them
    // lie in a tilted band, like the disc of a galaxy. Their own generator keeps the planets
    // independent of the star count.

    m_starMaterial = Material::create();
    m_starMaterial->setUseLighting(false);
    m_stars = InstancedMeshNode::create(Sphere::create(1.0, 8, 4));
    m_stars->setMaterial(m_starMaterial);
    m_stars->setCastShadows(false);
    {
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
        std::normal_distribution<float> band(0.0f, 0.12f);
        const glm::vec3 bandNormal = glm::normalize(glm::vec3(0.35f, 1.0f, -0.25f));
        const glm::vec3 bandU = glm::normalize(glm::cross(bandNormal, glm::vec3(1.0f, 0.0f, 0.0f)));
        const glm::vec3 bandV = glm::cross(bandNormal, bandU);
        for (int i = 0; i < 4000; ++i)
        {
            glm::vec3 dir;
            if (i % 2 == 0) // anywhere on the sphere
            {
                const float z = 2.0f * uniform(rng) - 1.0f;
                const float phi = 2.0f * std::numbers::pi_v<float> * uniform(rng);
                const float r = std::sqrt(1.0f - z * z);
                dir = {r * std::cos(phi), z, r * std::sin(phi)};
            }
            else // near the band
            {
                const float phi = 2.0f * std::numbers::pi_v<float> * uniform(rng);
                dir = glm::normalize(std::cos(phi) * bandU + std::sin(phi) * bandV + band(rng) * bandNormal);
            }
            const float size = 0.8f + 2.2f * std::pow(uniform(rng), 4.0f); // mostly small
            const float temperature = uniform(rng);                     // bluish to warm
            const glm::vec3 tint = glm::mix(glm::vec3(0.7f, 0.8f, 1.0f), glm::vec3(1.0f, 0.85f, 0.7f), temperature);
            const float brightness = 0.25f + 0.75f * uniform(rng);
            m_stars->addInstance(placeAt(dir * 1800.0f, size), glm::vec4(tint * brightness, 1.0f));
        }
    }
    this->add(m_stars);

    // All planets in one instanced node: the sphere is only the geometry source

    m_planets = InstancedMeshNode::create(Sphere::create(1.0, 24, 12));
    m_planetMaterial = PBRMaterial::create();
    m_planetMaterial->setAlbedo({1.0f, 1.0f, 1.0f, 1.0f}); // times the instance colour
    m_planetMaterial->setRoughness(0.55f);
    m_planetMaterial->setMetallic(0.0f);
    m_planetMaterial->setToneMapping(false); // the window tone maps
    m_planets->setMaterial(m_planetMaterial);
    this->add(m_planets);

    m_trails = OrbitTrails::create();
    this->add(m_trails);

    m_suns = CompositeNode::create();
    this->add(m_suns);

    // HDR output: bloom around the suns, ACES tone mapping

    m_bloom = MipBloomEffect::create();
    m_bloom->load();
    m_bloom->setToneMapping(false);
    m_bloom->setIntensity(m_settings.bloom);
    this->addEffect(m_bloom);
    this->setRenderToTexture(true);
    this->setToneMapping(ToneMapping::Aces);
    this->setGamma(2.2f);
    this->setClearColor({0.0f, 0.0f, 0.01f, 1.0f});

    // Camera above the orbital plane

    cameraManipulator()->setCameraPosition(glm::vec3(0.0f, 125.0f, 265.0f));
    cameraManipulator()->setCameraTarget(glm::vec3(0.0f, -5.0f, 0.0f));
    cameraManipulator()->setFarZ(4000.0);
    cameraManipulator()->setFov(45.0);
    cameraManipulator()->setMouseScaling(0.1, 0.1);
    cameraManipulator()->saveState();

    // Listed under ? (keyboard shortcuts)
    addShortcutHelp("P", "Pause or run");
    addShortcutHelp("R", "Reset with the initial settings");
    addShortcutHelp("L", "Orbit trails");

    // User interface

    m_solarPanel = SolarPanel::create("Solar system");
    m_solarPanel->setSolarSystem(m_solarSystem);
    m_solarPanel->setSettings(&m_settings);
    m_fpsWindow = FpsWindow::create();
    this->addUiWindow(m_solarPanel);
    this->addUiWindow(m_fpsWindow);

    // Create planets and suns (through the callbacks)

    m_solarSystem->init();
    m_solarPanel->update();
    resetTrails();
    return 0;
}

void SolarWindow::resetTrails()
{
    std::vector<glm::vec3> positions;
    std::vector<glm::vec4> colors;
    positions.reserve(m_planetColors.size());
    colors.reserve(m_planetColors.size());
    for (int i = 0; i < m_solarSystem->planetCount(); ++i)
    {
        auto loc = m_solarSystem->planetAt(i)->location();
        positions.emplace_back(static_cast<float>(loc.x()), static_cast<float>(loc.y()), static_cast<float>(loc.z()));
        colors.push_back(glm::vec4(glm::vec3(m_planetColors[static_cast<size_t>(i)]) * 0.4f, 1.0f));
    }
    m_trails->reset(positions, colors, m_settings.trailLength);
}

void SolarWindow::updateSuns()
{
    // Sun sizes follow their masses (editable in the panel)
    for (int i = 0; i < m_solarSystem->sunCount() && static_cast<size_t>(i) < m_sunNodes.size(); ++i)
        m_sunNodes[static_cast<size_t>(i)]->setScale(glm::vec3(sunRadius(m_solarSystem->sunAt(i)->mass())));

    // The lights follow the brightness slider; uploaded only when it (or the suns) changed
    if (!m_lightsDirty && m_appliedSunLight == m_settings.sunLight)
        return;
    m_lightsDirty = false;
    m_appliedSunLight = m_settings.sunLight;
    for (size_t i = 0; i < m_sunLights.size(); ++i)
    {
        const glm::vec3 c = SunPalette[i % SunPalette.size()];
        m_sunLights[i]->setDiffuseColor(c * 3.0f * m_settings.sunLight);
        m_sunLights[i]->setSpecularColor(c * m_settings.sunLight);
    }
    renderContext()->lights()->apply();
}

void SolarWindow::onUpdate()
{
    if (m_settings.resetRequested)
    {
        m_settings.resetRequested = false;
        m_solarSystem->init();
        m_solarPanel->update();
        resetTrails();
    }

    // Frame-rate independent: a few substeps per frame for stable close passes
    if (m_solarSystem->isRunning() && m_settings.speed > 0.0f)
    {
        constexpr int substeps = 4;
        const double dt = std::min(frameTime(), 1.0 / 20.0) * m_settings.speed;
        for (int i = 0; i < substeps; ++i)
            m_solarSystem->update(dt / substeps);

        if (m_trails->length() > 1)
        {
            std::vector<glm::vec3> positions(static_cast<size_t>(m_solarSystem->planetCount()));
            for (size_t i = 0; i < positions.size(); ++i)
            {
                auto loc = m_solarSystem->planetAt(static_cast<int>(i))->location();
                positions[i] = {static_cast<float>(loc.x()), static_cast<float>(loc.y()), static_cast<float>(loc.z())};
            }
            m_trails->record(positions);
        }
    }

    if (m_settings.trailLength != m_trails->length() && m_settings.trailLength >= 0)
        resetTrails();
    m_trails->setVisible(m_settings.trails);

    // Look
    m_bloom->setIntensity(m_settings.bloom);
    this->setExposure(m_settings.exposure);
    m_starMaterial->setDiffuseColor(glm::vec4(glm::vec3(m_settings.stars), 1.0f));

    updateSuns();
}

void SolarWindow::onKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods)
{
    if (action == ivf::InputAction::Press)
    {
        if (key == ivf::Key::P)
        {
            if (m_solarSystem->isRunning())
                m_solarSystem->pause();
            else
                m_solarSystem->run();
        }
        else if (key == ivf::Key::R && !mods.control())
            m_settings.resetRequested = true;
        else if (key == ivf::Key::L)
            m_settings.trails = !m_settings.trails;
    }
    GLFWSceneWindow::onKey(key, scancode, action, mods);
}

void SolarWindow::onClearPlanets()
{
    m_planets->clearInstances();
    m_planetColors.clear();
    m_planetRadii.clear();
}

void SolarWindow::onClearSuns()
{
    m_suns->clear();
    m_sunNodes.clear();
    m_sunGlows.clear();
    m_sunLights.clear();
    renderContext()->lights()->clearLights();
    m_lightsDirty = true;
}

void SolarWindow::onCreatePlanet(size_t /*idx*/, double x, double y, double z, double m)
{
    const auto pick = static_cast<size_t>(ivf::random(0.0, static_cast<double>(PlanetPalette.size()) - 1e-6));
    const glm::vec3 color = PlanetPalette[pick] * static_cast<float>(ivf::random(0.75, 1.1));
    const float radius = planetRadius(m);

    m_planets->addInstance(placeAt(glm::vec3(x, y, z), radius), glm::vec4(color, 1.0f));
    m_planetColors.emplace_back(color, 1.0f);
    m_planetRadii.push_back(radius);
}

void SolarWindow::onCreateSun(size_t idx, double x, double y, double z, double m)
{
    const glm::vec3 color = SunPalette[idx % SunPalette.size()];

    // A bright core and a wide, soft halo; both add up and feed the bloom
    auto sun = CompositeNode::create();
    auto core = Sphere::create(1.0, 32, 16);
    auto coreGlow = GlowMaterial::create(color, 6.0f);
    coreGlow->setFalloff(0.35f);
    core->setMaterial(coreGlow);
    sun->add(core);

    auto halo = Sphere::create(3.2, 32, 16);
    auto haloGlow = GlowMaterial::create(color, 0.5f);
    haloGlow->setFalloff(3.0f);
    halo->setMaterial(haloGlow);
    sun->add(halo);

    sun->setPos(glm::vec3(x, y, z));
    sun->setScale(glm::vec3(sunRadius(m)));
    m_suns->add(sun);
    m_sunNodes.push_back(sun);
    m_sunGlows.push_back(coreGlow);
    m_sunGlows.push_back(haloGlow);

    // Its light; the planets are far apart, so the falloff is gentle
    if (m_sunLights.size() < static_cast<size_t>(ivf::MaxPointLights))
    {
        auto light = renderContext()->lights()->addPointLight();
        light->setPosition(glm::vec3(x, y, z));
        light->setAmbientColor(glm::vec3(0.0f));
        light->setAttenuation(1.0f, 0.0f, 0.0001f);
        light->setEnabled(true);
        m_sunLights.push_back(light);
    }
    m_lightsDirty = true;
}

void SolarWindow::onUpdatePlanetPos(size_t idx, double x, double y, double z)
{
    if (idx < m_planetRadii.size())
        m_planets->setInstanceTransform(idx, placeAt(glm::vec3(x, y, z), m_planetRadii[idx]));
}
