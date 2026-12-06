#include "launcher_window.h"

#include <imgui.h>
#include <ivf/config.h>
#include <ivf/dir_light.h>
#include <ivf/light_manager.h>
#include <ivf/logger.h>
#include <ivf/picking.h>
#include <ivf/render_context.h>
#include <ivf/version.h>
#include <ivfui/panel_layout.h>
#include <ivfui/ui_manager.h>

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <numbers>
#include <optional>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

namespace launcher {

namespace {

constexpr float Pi = std::numbers::pi_v<float>;
constexpr double AttractAfter = 60.0; // seconds without input
constexpr double AttractDwell = 7.0;  // seconds at each picture in attract mode
constexpr float WalkSpeed = 3.5f;     // m/s, Shift doubles it
constexpr float BodyRadius = 0.35f;
constexpr float ProximityDistance = 3.8f;

double wallSeconds()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// Shortest signed difference b - a between two angles.
float angleDiff(float a, float b)
{
    float d = std::fmod(b - a + Pi, 2.0f * Pi);
    if (d < 0.0f)
        d += 2.0f * Pi;
    return d - Pi;
}

bool envSet(const char *name)
{
    const char *value = std::getenv(name);
    return value != nullptr && value[0] != '\0';
}

std::string lower(std::string s)
{
    for (auto &c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

ImVec4 toImVec4(glm::vec3 c, float a = 1.0f)
{
    return {c.r, c.g, c.b, a};
}

ImTextureID textureId(const ivf::TexturePtr &texture)
{
    return static_cast<ImTextureID>(static_cast<intptr_t>(texture->id()));
}

} // namespace

LauncherWindow::LauncherWindow(int width, int height, const std::string &title, Catalog catalog)
    : GLFWSceneWindow(width, height, title), m_catalog(std::move(catalog))
{}

std::shared_ptr<LauncherWindow> LauncherWindow::create(int width, int height, const std::string &title, Catalog catalog)
{
    return std::make_shared<LauncherWindow>(width, height, title, std::move(catalog));
}

int LauncherWindow::onSetup()
{
    // Screenshot and test runs (visual tests, thumbnails) get the same view every time
    m_scripted = envSet("IVF2_SCREENSHOT") || envSet("IVF2_EXIT_AFTER_FRAMES");

    setSelectionEnabled(false);
    disableHeadlight();
    disableAxis();
    disableGrid();
    setClearColor({0.55f, 0.62f, 0.72f, 1.0f});

    // Lighting: the sun (cascaded soft shadows) and a cool fill from the sky; the sky itself
    // lights the PBR materials (CorridorBuilder's environment map)
    auto lights = renderContext()->lights();
    lights->clearLights();
    lights->enableLighting();
    lights->setUseShadows(true);
    auto sun = lights->addDirectionalLight();
    sun->setDirection(-sunDirection());
    sun->setDiffuseColor(glm::vec3(3.2f, 3.0f, 2.7f));
    sun->setSpecularColor(glm::vec3(3.2f, 3.0f, 2.7f));
    sun->setAmbientColor(glm::vec3(0.0f));
    sun->setCastShadows(true);
    sun->setShadowCascades(3);
    sun->setShadowDistance(45.0f);
    sun->setShadowMapSize(2048, 2048);
    sun->setShadowFilter(ivf::ShadowFilter::Pcss);
    sun->setShadowSoftness(0.03f);
    sun->setShadowNormalBias(1.0f);
    sun->setEnabled(true);
    auto fill = lights->addDirectionalLight();
    fill->setDirection({-0.5f, -0.6f, -0.7f});
    fill->setDiffuseColor(glm::vec3(0.25f, 0.28f, 0.36f));
    fill->setSpecularColor(glm::vec3(0.0f));
    fill->setAmbientColor(glm::vec3(0.0f));
    fill->setEnabled(true);

    // Gallery spot lights for the pictures near the viewer (updateSpotLights()); the first three
    // cast shadows (with the sun, the four shadow maps there are)
    for (int i = 0; i < 6; ++i)
    {
        SpotSlot slot;
        slot.light = lights->addSpotLight();
        slot.light->setCutoff(22.0f, 30.0f);
        slot.light->setAttenuation(1.0f, 0.09f, 0.032f);
        slot.light->setAmbientColor(glm::vec3(0.0f));
        slot.light->setDiffuseColor(glm::vec3(0.0f));
        slot.light->setSpecularColor(glm::vec3(0.0f));
        slot.light->setEnabled(false);
        if (i < 3)
        {
            slot.light->setCastShadows(true);
            slot.light->setShadowMapSize(1024, 1024);
            slot.light->setShadowFilter(ivf::ShadowFilter::Pcf);
            slot.light->setShadowFilterRadius(2);
        }
        m_spotSlots.push_back(slot);
    }
    lights->apply();

    // Offscreen rendering: 4x MSAA and ambient occlusion in corners and under the frames
    setRenderToTexture(true);
    setMsaaSamples(4);
    m_ssao = ivf::SsaoEffect::create();
    m_ssao->load();
    addEffect(m_ssao);

    m_builder = std::make_unique<CorridorBuilder>(m_catalog);
    m_plan = m_builder->build(scene());

    auto camera = cameraManipulator();
    camera->setManipulationBlocked(true); // the launcher moves the camera itself
    camera->setNearZ(0.05);
    camera->setFarZ(250.0);
    camera->setFov(55.0);

    m_eye = m_plan.start;
    m_yaw = m_plan.startYaw;
    if (!m_scripted)
        loadSettings();
    if (m_current < 0)
        select(m_catalog.find("hello_ivf") >= 0 ? m_catalog.find("hello_ivf") : 0);

    // IVF2_LAUNCHER_EXHIBIT=<name> starts in front of an example, IVF2_LAUNCHER_HALL=<n> at the
    // entrance of hall n, IVF2_LAUNCHER_CODE=1 with the source shown (screenshots, testing)
    if (const char *name = std::getenv("IVF2_LAUNCHER_EXHIBIT"); name && name[0] != '\0')
    {
        if (const ExhibitSpot *spot = m_plan.spotOf(m_catalog.find(name)))
        {
            select(spot->exhibit);
            m_eye = spot->standPoint;
            m_yaw = spot->yaw;
        }
        else
            ivf::logWarning(std::string("IVF2_LAUNCHER_EXHIBIT: no example ") + name, "Launcher");
    }
    if (const char *hall = std::getenv("IVF2_LAUNCHER_HALL"); hall && hall[0] != 0)
    {
        const int h = std::atoi(hall) - 1;
        if (h >= 0 && h < static_cast<int>(m_plan.halls.size()))
        {
            m_eye = m_plan.halls[h].entrance;
            m_yaw = m_plan.halls[h].yaw;
        }
    }
    if (envSet("IVF2_LAUNCHER_CODE"))
        m_showCode = std::string(std::getenv("IVF2_LAUNCHER_CODE")) != "0";
    applyCamera();

    addShortcutHelp("W A S D", "Walk (Shift: faster)", "Launcher");
    addShortcutHelp("Left or right drag", "Look around", "Launcher");
    addShortcutHelp("Left click", "Go to a picture", "Launcher");
    addShortcutHelp("Double click", "Run the picture's example", "Launcher");
    addShortcutHelp("Left / Right", "Previous / next example", "Launcher");
    addShortcutHelp("1 - 9", "Go to a hall", "Launcher");
    addShortcutHelp("0", "Back to the lobby", "Launcher");
    addShortcutHelp("Enter", "Run the current example", "Launcher");
    addShortcutHelp("Tab", "Show or hide the source code", "Launcher");
    addShortcutHelp("M", "Show or hide the map", "Launcher");
    addShortcutHelp("Escape", "Stop the running example", "Launcher");

    ivf::logInfo("Launcher: " + std::to_string(m_catalog.exhibits.size()) + " examples in " +
                     std::to_string(m_catalog.halls.size()) + " halls",
                 "Launcher");
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Navigation

LauncherWindow::Place LauncherWindow::placeOf(glm::vec3 p) const
{
    const glm::vec2 q{p.x, p.z};
    for (const auto &hall : m_plan.halls)
        if (hall.area.contains(q))
            return {Area::Wing, hall.hall};
    return {p.z > 0.0f ? Area::Lobby : Area::Spine, -1};
}

void LauncherWindow::travelTo(glm::vec3 eye, float yaw, float pitch)
{
    // Through the doors: out of the current wing or lobby, along the spine, into the target
    const Place from = placeOf(m_eye);
    const Place to = placeOf(eye);
    auto door = [this](const Place &place) -> std::optional<glm::vec3> {
        if (place.area == Area::Lobby)
            return glm::vec3(0.0f, EyeHeight, 1.0f);
        if (place.area == Area::Wing)
            return m_plan.halls[place.hall].entrance;
        return std::nullopt;
    };

    m_path = {m_eye};
    const bool samePlace = from.area == to.area && from.hall == to.hall;
    if (!samePlace)
    {
        if (auto d = door(from))
            m_path.push_back(*d);
        if (auto d = door(to))
            m_path.push_back(*d);
    }
    m_path.push_back(eye);

    // Drop points that coincide
    std::vector<glm::vec3> path{m_path.front()};
    for (std::size_t i = 1; i < m_path.size(); ++i)
        if (glm::distance(m_path[i], path.back()) > 0.05f)
            path.push_back(m_path[i]);
    m_path = path;

    m_pathLength = 0.0f;
    for (std::size_t i = 1; i < m_path.size(); ++i)
        m_pathLength += glm::distance(m_path[i - 1], m_path[i]);
    m_pathPos = 0.0f;
    m_finalYaw = yaw;
    m_finalPitch = pitch;
    // Long trips go faster, so no trip takes much more than three seconds
    m_travelSpeed = std::clamp(m_pathLength / 2.5f, 4.0f, 30.0f);
    m_traveling = true;
}

void LauncherWindow::travelToExhibit(int exhibit)
{
    if (const ExhibitSpot *spot = m_plan.spotOf(exhibit))
    {
        select(exhibit);
        travelTo(spot->standPoint, spot->yaw);
    }
}

void LauncherWindow::travelToHall(int hall)
{
    if (hall >= 0 && hall < static_cast<int>(m_plan.halls.size()))
        travelTo(m_plan.halls[hall].entrance, m_plan.halls[hall].yaw);
}

void LauncherWindow::step(int direction)
{
    const int count = static_cast<int>(m_catalog.exhibits.size());
    if (count == 0)
        return;
    const int next = m_current < 0 ? 0 : ((m_current + direction) % count + count) % count;
    travelToExhibit(next);
}

bool LauncherWindow::collides(glm::vec2 p) const
{
    for (const auto &wall : m_plan.walls)
        if (p.x > wall.min.x - BodyRadius && p.x < wall.max.x + BodyRadius && p.y > wall.min.y - BodyRadius &&
            p.y < wall.max.y + BodyRadius)
            return true;
    return false;
}

void LauncherWindow::updateWalking(float dt)
{
    if (ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput)
        return;
    GLFWwindow *window = ref();
    glm::vec2 move{0.0f};
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS)
        move.y += 1.0f;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS)
        move.y -= 1.0f;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
        move.x += 1.0f;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
        move.x -= 1.0f;
    if (move == glm::vec2(0.0f))
        return;

    m_idleTime = 0.0;
    m_attract = false;
    const bool fast =
        glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
    const glm::vec2 forward{std::sin(m_yaw), -std::cos(m_yaw)};
    const glm::vec2 right{std::cos(m_yaw), std::sin(m_yaw)};
    const glm::vec2 delta = glm::normalize(forward * move.y + right * move.x) * WalkSpeed * (fast ? 2.0f : 1.0f) * dt;

    // Slide along walls: try each axis on its own
    glm::vec2 p{m_eye.x, m_eye.z};
    if (!collides({p.x + delta.x, p.y}))
        p.x += delta.x;
    if (!collides({p.x, p.y + delta.y}))
        p.y += delta.y;
    m_eye = {p.x, EyeHeight, p.y};
}

void LauncherWindow::updateTravel(float dt)
{
    m_pathPos = std::min(m_pathLength, m_pathPos + m_travelSpeed * dt);

    // Ease in and out over the whole path
    const float t = m_pathLength > 0.0f ? m_pathPos / m_pathLength : 1.0f;
    const float eased = t * t * (3.0f - 2.0f * t);
    float s = eased * m_pathLength;

    std::size_t segment = 0;
    glm::vec3 pos = m_path.back();
    for (std::size_t i = 1; i < m_path.size(); ++i)
    {
        const float len = glm::distance(m_path[i - 1], m_path[i]);
        if (s <= len || i + 1 == m_path.size())
        {
            const float f = len > 0.0f ? std::clamp(s / len, 0.0f, 1.0f) : 1.0f;
            pos = glm::mix(m_path[i - 1], m_path[i], f);
            segment = i;
            break;
        }
        s -= len;
    }
    m_eye = pos;

    // Look where we are going; on the last stretch turn to the final view
    float targetYaw = m_finalYaw;
    float targetPitch = m_finalPitch;
    if (segment + 1 < m_path.size())
    {
        const glm::vec3 dir = m_path[segment] - m_path[segment - 1];
        if (glm::length(glm::vec2(dir.x, dir.z)) > 0.01f)
            targetYaw = yawOf(dir);
        targetPitch = 0.0f;
    }
    const float rate = 1.0f - std::exp(-6.0f * dt);
    m_yaw += angleDiff(m_yaw, targetYaw) * rate;
    m_pitch += (targetPitch - m_pitch) * rate;

    if (m_pathPos >= m_pathLength && std::abs(angleDiff(m_yaw, m_finalYaw)) < 0.01f &&
        std::abs(m_pitch - m_finalPitch) < 0.01f)
    {
        m_yaw = m_finalYaw;
        m_pitch = m_finalPitch;
        m_traveling = false;
    }
}

void LauncherWindow::updateProximity()
{
    // The picture you stand in front of and look at becomes the current one
    const glm::vec3 dir = viewDirection(m_yaw, m_pitch);
    int best = -1;
    float bestDistance = ProximityDistance;
    for (const auto &spot : m_plan.spots)
    {
        const glm::vec3 toEye = m_eye - spot.canvasCenter;
        const float distance = glm::length(toEye) / std::max(1.0f, spot.width / 2.2f);
        if (distance > bestDistance || glm::dot(toEye, spot.normal) <= 0.0f)
            continue;
        if (glm::dot(glm::normalize(spot.canvasCenter - m_eye), dir) < 0.8f)
            continue;
        best = spot.exhibit;
        bestDistance = distance;
    }
    if (best >= 0 && best != m_current)
        select(best);
}

void LauncherWindow::updateHover()
{
    int hover = -1;
    const bool overUi = ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse;
    if (!overUi && !m_looking)
    {
        const ivf::RayHit hit = pick(mouseX(), mouseY());
        if (hit)
            for (int i = 0; i < static_cast<int>(m_plan.spots.size()); ++i)
                if (m_plan.spots[i].canvas.get() == hit.node)
                    hover = i;
    }
    m_hoverSpot = hover;

    // Frames: walnut, gold for the current exhibit, glowing in the hall colour under the mouse
    for (int i = 0; i < static_cast<int>(m_plan.spots.size()); ++i)
    {
        const auto &spot = m_plan.spots[i];
        const bool current = spot.exhibit == m_current;
        spot.frameMaterial->setAlbedo(current ? glm::vec4(1.0f, 0.78f, 0.34f, 1.0f) : glm::vec4(FrameColor, 1.0f));
        spot.frameMaterial->setMetallic(current ? 1.0f : 0.0f);
        spot.frameMaterial->setRoughness(current ? 0.25f : 0.45f);
        spot.frameMaterial->setEmissive(i == hover ? hallColor(m_catalog.exhibits[spot.exhibit].hallIndex) * 1.5f
                                                   : glm::vec3(0.0f));
    }
}

void LauncherWindow::updateSpotLights(float dt)
{
    // The pictures nearest to the eye (in front of their wall) get a spot light each; lights
    // fade out before they move to another picture
    std::vector<std::pair<float, int>> nearest;
    for (int i = 0; i < static_cast<int>(m_plan.spots.size()); ++i)
    {
        const auto &spot = m_plan.spots[i];
        if (glm::dot(m_eye - spot.canvasCenter, spot.normal) <= 0.0f)
            continue; // behind the wall
        nearest.emplace_back(glm::distance(m_eye, spot.canvasCenter), i);
    }
    const std::size_t count = std::min(nearest.size(), m_spotSlots.size());
    std::partial_sort(nearest.begin(), nearest.begin() + static_cast<std::ptrdiff_t>(count), nearest.end());
    std::vector<int> wanted;
    for (std::size_t i = 0; i < count; ++i)
        wanted.push_back(nearest[i].second);

    const float step = dt * 4.0f;
    for (auto &slot : m_spotSlots)
        if (slot.spot >= 0)
        {
            const bool keep = std::find(wanted.begin(), wanted.end(), slot.spot) != wanted.end();
            slot.level = std::clamp(slot.level + (keep ? step : -step), 0.0f, 1.0f);
            if (!keep && slot.level <= 0.0f)
                slot.spot = -1;
        }
    for (int spot : wanted)
    {
        bool lit = false;
        for (const auto &slot : m_spotSlots)
            lit = lit || slot.spot == spot;
        if (lit)
            continue;
        for (auto &slot : m_spotSlots)
            if (slot.spot < 0)
            {
                const auto &s = m_plan.spots[spot];
                slot.spot = spot;
                slot.level = 0.0f;
                slot.light->setPosition(s.lightPosition);
                slot.light->setDirection(glm::normalize(s.lightTarget - s.lightPosition));
                slot.light->setCutoff(s.lobby ? 32.0f : 22.0f, s.lobby ? 40.0f : 30.0f);
                break;
            }
    }
    for (auto &slot : m_spotSlots)
    {
        const glm::vec3 color = glm::vec3(9.0f, 7.8f, 6.2f) * slot.level;
        slot.light->setDiffuseColor(color);
        slot.light->setSpecularColor(color);
        slot.light->setEnabled(slot.spot >= 0 && slot.level > 0.0f);
    }
    renderContext()->lights()->apply();
}

void LauncherWindow::applyCamera()
{
    auto camera = cameraManipulator();
    camera->setCameraPosition(m_eye);
    camera->setCameraTarget(m_eye + viewDirection(m_yaw, m_pitch));
}

void LauncherWindow::doKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods)
{
    // The scene window's own shortcuts use A, S and the digits: keep those keys for walking and
    // halls (onKey() still gets them through GLFWWindow::doKey()).
    const bool typing = ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput;
    const bool plain = !(mods.control() || mods.alt() || mods.super());
    const bool ours = key == ivf::Key::W || key == ivf::Key::A || key == ivf::Key::S || key == ivf::Key::D ||
                      key == ivf::Key::M || (key >= ivf::Key::Digit0 && key <= ivf::Key::Digit9);
    if (!typing && plain && ours)
    {
        GLFWWindow::doKey(key, scancode, action, mods);
        return;
    }
    GLFWSceneWindow::doKey(key, scancode, action, mods);
}

void LauncherWindow::onKey(ivf::Key key, int /*scancode*/, ivf::InputAction action, ivf::Modifiers mods)
{
    m_idleTime = 0.0;
    m_attract = false;
    if (action != ivf::InputAction::Press || (ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput))
        return;
    if (mods.control() || mods.alt() || mods.super())
        return;

    if (key >= ivf::Key::Digit1 && key <= ivf::Key::Digit9)
        travelToHall(static_cast<int>(key) - static_cast<int>(ivf::Key::Digit1));
    else if (key == ivf::Key::Digit0)
        travelTo(m_plan.start, m_plan.startYaw);
    else if (key == ivf::Key::Right)
        step(+1);
    else if (key == ivf::Key::Left)
        step(-1);
    else if ((key == ivf::Key::Enter || key == ivf::Key::KeypadEnter) && m_current >= 0)
        run(m_current);
    else if (key == ivf::Key::Tab)
        m_showCode = !m_showCode;
    else if (key == ivf::Key::M)
        m_showMap = !m_showMap;
    else if (key == ivf::Key::Escape && m_runner.running())
        m_runner.kill();
}

void LauncherWindow::onMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers /*mods*/)
{
    m_idleTime = 0.0;
    m_attract = false;
    const bool overUi = ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse;

    if (button == ivf::MouseButton::Right)
    {
        m_looking = action == ivf::InputAction::Press && !overUi;
        m_lastMouseX = mouseX();
        m_lastMouseY = mouseY();
        if (m_looking)
            m_traveling = false;
        return;
    }

    // Left button: a drag looks around, a click goes to the picture under the mouse
    if (button == ivf::MouseButton::Left)
    {
        if (action == ivf::InputAction::Press && !overUi)
        {
            m_leftDown = true;
            m_dragged = false;
            m_pressX = m_lastMouseX = mouseX();
            m_pressY = m_lastMouseY = mouseY();
        }
        else if (action == ivf::InputAction::Release && m_leftDown)
        {
            if (!m_dragged && m_hoverSpot >= 0)
            {
                const ExhibitSpot &spot = m_plan.spots[m_hoverSpot];
                select(spot.exhibit);
                travelTo(spot.standPoint, spot.yaw);
            }
            m_leftDown = false;
            m_dragged = false;
            m_looking = false;
        }
    }
}

void LauncherWindow::onDoubleClick(ivf::MouseButton button, ivf::Modifiers /*mods*/)
{
    if (button == ivf::MouseButton::Left && m_hoverSpot >= 0 &&
        !(ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse))
        run(m_plan.spots[m_hoverSpot].exhibit);
}

void LauncherWindow::onMousePosition(double x, double y)
{
    if (m_leftDown && !m_dragged && std::hypot(x - m_pressX, y - m_pressY) > 4.0)
    {
        m_dragged = true;
        m_looking = true;
        m_traveling = false;
    }
    if (m_looking)
    {
        constexpr float sensitivity = 0.0035f;
        m_yaw += static_cast<float>(x - m_lastMouseX) * sensitivity;
        m_pitch = std::clamp(m_pitch - static_cast<float>(y - m_lastMouseY) * sensitivity, -1.2f, 1.2f);
        m_idleTime = 0.0;
        m_attract = false;
    }
    m_lastMouseX = x;
    m_lastMouseY = y;
}

void LauncherWindow::onScroll(double /*xoffset*/, double yoffset)
{
    if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse)
        return;
    m_idleTime = 0.0;
    m_attract = false;
    m_traveling = false;
    const glm::vec3 dir = viewDirection(m_yaw);
    const glm::vec2 delta = glm::vec2(dir.x, dir.z) * static_cast<float>(yoffset) * 0.6f;
    glm::vec2 p{m_eye.x, m_eye.z};
    if (!collides({p.x + delta.x, p.y}))
        p.x += delta.x;
    if (!collides({p.x, p.y + delta.y}))
        p.y += delta.y;
    m_eye = {p.x, EyeHeight, p.y};
}

void LauncherWindow::onClose()
{
    m_runner.kill();
    if (!m_scripted)
        saveSettings();
}

void LauncherWindow::onUpdate()
{
    const float dt = static_cast<float>(std::min(frameTime(), 0.1));
    pollRunner();

    // Attract mode: wander from picture to picture when nobody is using the launcher
    m_idleTime += dt;
    if (!m_scripted && !m_runner.running() && m_idleTime > AttractAfter && !m_attract)
    {
        m_attract = true;
        m_attractTimer = AttractDwell;
    }
    if (m_attract && !m_traveling)
    {
        m_attractTimer += dt;
        if (m_attractTimer >= AttractDwell)
        {
            m_attractTimer = 0.0;
            step(+1);
            m_idleTime = AttractAfter + 1.0; // stepping is not user input
        }
    }

    if (m_traveling)
        updateTravel(dt);
    else
        updateWalking(dt);
    if (!m_traveling)
        updateProximity();
    updateHover();
    updateSpotLights(dt);
    applySearchHighlight();
    applyCamera();

    // Leave the GPU to the example while it runs
    if (m_runner.running())
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
}

// ---------------------------------------------------------------------------------------------
// Running examples

fs::path LauncherWindow::logFile(const std::string &name) const
{
    std::error_code ec;
    fs::path dir = fs::temp_directory_path(ec) / "ivf2_launcher";
    fs::create_directories(dir, ec);
    return dir / (name + ".log");
}

void LauncherWindow::run(int exhibit)
{
    if (exhibit < 0 || m_runner.running())
        return;
    const Exhibit &ex = m_catalog.exhibits[exhibit];
    if (!ex.available)
        return;

    const fs::path log = logFile(ex.name);
    std::error_code ec;
    fs::remove(log, ec);

    // The launcher's own automation variables must not reach the example
    const ProcessRunner::Environment env{{"IVF2_LOG_FILE", log.string()},
                                         {"IVF2_HIDE_WINDOWS", ""},
                                         {"IVF2_EXIT_AFTER_FRAMES", ""},
                                         {"IVF2_SCREENSHOT", ""},
                                         {"IVF2_FIXED_TIMESTEP", ""}};
    m_runError.clear();
    m_logTail.clear();
    if (auto started = m_runner.start(ex.exe, m_catalog.root, env); !started)
    {
        m_runError = started.error().message;
        return;
    }
    m_runningExhibit = exhibit;
    m_lastRunExhibit = exhibit;
    m_generating = false;
    m_runStart = wallSeconds();
    m_visited.insert(ex.name);
    saveSettings();
    ivf::logInfo("Running " + ex.exe.filename().string(), "Launcher");
}

void LauncherWindow::generateThumbnail(int exhibit)
{
    if (exhibit < 0 || m_runner.running())
        return;
    const Exhibit &ex = m_catalog.exhibits[exhibit];
    if (!ex.available)
        return;

    std::error_code ec;
    const fs::path thumbs = m_catalog.root / "launcher" / "thumbs";
    fs::create_directories(thumbs, ec);
    const fs::path image = thumbs / (ex.name + ".png");
    const fs::path log = logFile(ex.name);
    fs::remove(log, ec);

    // Like the visual tests: hidden window, fixed time step, screenshot without UI
    const ProcessRunner::Environment env{{"IVF2_LOG_FILE", log.string()},  {"IVF2_HIDE_WINDOWS", "1"},
                                         {"IVF2_EXIT_AFTER_FRAMES", "30"}, {"IVF2_FIXED_TIMESTEP", "0.0333333"},
                                         {"IVF2_RANDOM_SEED", "1"},        {"IVF2_SCREENSHOT", image.string()},
                                         {"IVF2_SCREENSHOT_UI", "0"}};
    m_runError.clear();
    m_logTail.clear();
    if (auto started = m_runner.start(ex.exe, m_catalog.root, env); !started)
    {
        m_runError = started.error().message;
        return;
    }
    m_runningExhibit = exhibit;
    m_lastRunExhibit = exhibit;
    m_generating = true;
    m_runStart = wallSeconds();
}

void LauncherWindow::readLogTail(const fs::path &file)
{
    m_logTail.clear();
    std::ifstream in(file);
    std::deque<std::string> lines;
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        lines.push_back(line);
        if (lines.size() > 40)
            lines.pop_front();
    }
    m_logTail.assign(lines.begin(), lines.end());
    if (m_logTail.empty())
        m_logTail.push_back("(the example wrote no log: " + file.string() + ")");
}

void LauncherWindow::pollRunner()
{
    if (m_runningExhibit < 0)
        return;
    if (m_runner.poll() == ProcessRunner::State::Running)
    {
        m_runElapsed = wallSeconds() - m_runStart;
        return;
    }

    const int exhibit = m_runningExhibit;
    Exhibit &ex = m_catalog.exhibits[exhibit];
    m_runningExhibit = -1;
    m_lastExitCode = m_runner.exitCode();

    if (m_generating)
    {
        m_generating = false;
        const fs::path image = m_catalog.root / "launcher" / "thumbs" / (ex.name + ".png");
        if (m_lastExitCode == 0 && fs::exists(image))
        {
            ex.thumb = image;
            m_builder->reloadThumbnail(exhibit, m_plan);
            ivf::logInfo("Thumbnail of " + ex.name + " generated", "Launcher");
            return;
        }
        m_runError = "Could not render a thumbnail of " + ex.name;
    }

    if (m_lastExitCode != 0 && !m_runner.killed())
        readLogTail(logFile(ex.name));
}

// ---------------------------------------------------------------------------------------------
// Panels

void LauncherWindow::select(int exhibit)
{
    if (exhibit < 0 || exhibit >= static_cast<int>(m_catalog.exhibits.size()))
        return;
    m_current = exhibit;
    const Exhibit &ex = m_catalog.exhibits[exhibit];
    m_codeView.setFiles(ex.name, ex.sources);
}

bool LauncherWindow::matchesSearch(int exhibit) const
{
    if (m_search[0] == '\0')
        return true;
    const std::string needle = lower(m_search);
    const Exhibit &ex = m_catalog.exhibits[exhibit];
    return lower(ex.name).find(needle) != std::string::npos || lower(ex.shows).find(needle) != std::string::npos ||
           lower(ex.brief).find(needle) != std::string::npos;
}

void LauncherWindow::applySearchHighlight()
{
    // Pictures that do not match the search show their dark canvas instead of the thumbnail
    for (auto &spot : m_plan.spots)
    {
        const bool match = matchesSearch(spot.exhibit);
        if (auto thumbnail = m_builder->thumbnail(spot.exhibit))
        {
            const bool shown = spot.canvas->texture() != nullptr;
            if (match && !shown)
                spot.canvas->setTexture(thumbnail);
            else if (!match && shown)
                spot.canvas->clearTextures();
        }
        else
            spot.canvasMaterial->setDiffuseColor({glm::vec3(0.22f, 0.24f, 0.28f) * (match ? 1.0f : 0.3f), 1.0f});
    }
}

void LauncherWindow::onDrawUi()
{
    if (m_runner.running())
        drawRunOverlay();
    if (m_showDirectory)
        drawDirectory();
    drawPlaque();
    if (m_showMap)
        drawMinimap();
    if (m_showCode)
    {
        ivfui::placeNextWindow(ivfui::PanelPlacement::BottomRight);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 32.0f, ImGui::GetMainViewport()->WorkSize.y * 0.6f},
                                 ImGuiCond_FirstUseEver);
        m_codeView.draw(&m_showCode, uiRenderer() ? uiRenderer()->monoFont() : nullptr);
    }
#if !IVF2_HAS_FREETYPE
    drawFallbackLabels();
#endif
}

void LauncherWindow::drawRunOverlay()
{
    // Dim the museum while an example runs
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    draw->AddRectFilled(vp->Pos, {vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y}, IM_COL32(0, 0, 0, 150));
}

void LauncherWindow::drawDirectory()
{
    ivfui::placeNextWindow(ivfui::PanelPlacement::TopLeft, 0);
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 15.0f, ImGui::GetFontSize() * 13.0f}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Directory", &m_showDirectory))
    {
        ImGui::End();
        return;
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##search", "Search examples", m_search, sizeof(m_search));

    ImGui::BeginChild("##halls");
    if (ImGui::Selectable("Lobby", false))
        travelTo(m_plan.start, m_plan.startYaw);
    for (int h = 0; h < static_cast<int>(m_catalog.halls.size()); ++h)
    {
        const auto exhibits = m_catalog.exhibitsInHall(h);
        int matches = 0;
        for (int e : exhibits)
            matches += matchesSearch(e) ? 1 : 0;
        if (matches == 0)
            continue;

        ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(hallColor(h)));
        const std::string label = (h < 9 ? std::to_string(h + 1) + "  " : std::string("   ")) + m_catalog.halls[h] +
                                  "###hall" + std::to_string(h);
        const bool searching = m_search[0] != '\0';
        if (searching)
            ImGui::SetNextItemOpen(true);
        const bool open =
            ImGui::TreeNodeEx(label.c_str(), ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth);
        ImGui::PopStyleColor();
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
            travelToHall(h);
        if (!open)
            continue;
        for (int e : exhibits)
        {
            if (!matchesSearch(e))
                continue;
            const Exhibit &ex = m_catalog.exhibits[e];
            if (!ex.available)
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
            const std::string item = (m_visited.contains(ex.name) ? "* " : "  ") + ex.name;
            if (ImGui::Selectable(item.c_str(), e == m_current))
                travelToExhibit(e);
            if (!ex.available)
                ImGui::PopStyleColor();
            if (ImGui::IsItemHovered() && !ex.shows.empty())
                ImGui::SetItemTooltip("%s", ex.shows.c_str());
        }
        ImGui::TreePop();
    }
    ImGui::EndChild();
    ImGui::End();
}

void LauncherWindow::drawPlaque()
{
    ivfui::placeNextWindow(ivfui::PanelPlacement::BottomLeft);
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 15.0f, 0.0f}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Plaque", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::End();
        return;
    }
    if (m_current < 0)
    {
        ImGui::TextDisabled("Walk up to a picture or pick one in the directory.");
        ImGui::End();
        return;
    }

    const Exhibit &ex = m_catalog.exhibits[m_current];
    const float width = ImGui::GetFontSize() * 14.0f;

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4f);
    ImGui::TextUnformatted(ex.name.c_str());
    ImGui::PopFont();
    ImGui::SameLine();
    if (m_visited.contains(ex.name))
        ImGui::TextDisabled("(visited)");
    ImGui::TextColored(toImVec4(hallColor(ex.hallIndex)), "%s", ex.hall.c_str());

    if (auto texture = m_builder ? m_builder->thumbnail(m_current) : nullptr)
        ImGui::Image(textureId(texture), {width, width * 9.0f / 16.0f});

    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    if (!ex.shows.empty())
        ImGui::TextUnformatted(ex.shows.c_str());
    if (!ex.brief.empty() && ex.brief != ex.shows)
        ImGui::TextDisabled("%s", ex.brief.c_str());
    if (!ex.available)
        ImGui::TextColored({0.95f, 0.55f, 0.35f, 1.0f}, "Not built: needs %s", ex.needs.c_str());
    ImGui::PopTextWrapPos();

    // Actions
    const bool busy = m_runner.running();
    ImGui::BeginDisabled(!ex.available || busy);
    if (ImGui::Button("Run (Enter)"))
        run(m_current);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (!ex.guide.empty() && ImGui::Button("Guide"))
        openWithSystem(ex.guide);
    if (!ex.guide.empty() && ImGui::IsItemHovered())
        ImGui::SetItemTooltip("%s", (ex.guideTitle.empty() ? ex.guide : ex.guideTitle).c_str());
    ImGui::SameLine();
    if (!ex.sources.empty() && ImGui::Button("Source folder"))
        openWithSystem(ex.sources.front().parent_path().string());
    ImGui::SameLine();
    if (ImGui::Button(m_showCode ? "Hide code" : "Code"))
        m_showCode = !m_showCode;
    if (ex.available && ex.thumb.empty())
    {
        ImGui::BeginDisabled(busy);
        if (ImGui::Button("Generate thumbnail"))
            generateThumbnail(m_current);
        ImGui::EndDisabled();
    }

    // Run status
    if (m_runningExhibit >= 0)
    {
        ImGui::Separator();
        const Exhibit &running = m_catalog.exhibits[m_runningExhibit];
        if (m_generating)
            ImGui::Text("Rendering a thumbnail of %s... %.0f s", running.name.c_str(), m_runElapsed);
        else
            ImGui::Text("Running %s... %.0f s", running.name.c_str(), m_runElapsed);
        ImGui::SameLine();
        if (ImGui::SmallButton("Stop (Esc)"))
            m_runner.kill();
    }
    else if (!m_runError.empty())
    {
        ImGui::Separator();
        ImGui::TextColored({0.95f, 0.4f, 0.35f, 1.0f}, "%s", m_runError.c_str());
    }
    else if (m_lastRunExhibit >= 0 && m_runner.state() == ProcessRunner::State::Exited)
    {
        ImGui::Separator();
        const std::string name = m_catalog.exhibits[m_lastRunExhibit].name;
        if (m_runner.killed())
            ImGui::TextDisabled("%s was stopped.", name.c_str());
        else if (m_lastExitCode == 0)
            ImGui::TextDisabled("%s finished.", name.c_str());
        else
        {
            ImGui::TextColored({0.95f, 0.4f, 0.35f, 1.0f}, "%s exited with code %d. Its log:", name.c_str(),
                               m_lastExitCode);
            ImGui::BeginChild("##log", {width, ImGui::GetTextLineHeightWithSpacing() * 10.0f}, ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_HorizontalScrollbar);
            ImFont *mono = uiRenderer() ? uiRenderer()->monoFont() : nullptr;
            ImGui::PushFont(mono, ImGui::GetStyle().FontSizeBase * 0.75f);
            for (const auto &line : m_logTail)
                ImGui::TextUnformatted(line.c_str());
            if (ImGui::IsWindowAppearing())
                ImGui::SetScrollHereY(1.0f);
            ImGui::PopFont();
            ImGui::EndChild();
        }
    }
    ImGui::End();
}

void LauncherWindow::drawMinimap()
{
    ivfui::placeNextWindow(ivfui::PanelPlacement::TopRight);
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 11.0f, ImGui::GetFontSize() * 11.0f}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Map", &m_showMap))
    {
        ImGui::End();
        return;
    }
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.x < 20.0f || avail.y < 20.0f)
    {
        ImGui::End();
        return;
    }
    const glm::vec2 size = m_plan.bounds.max - m_plan.bounds.min;
    const float scale = std::min(avail.x / size.x, avail.y / size.y);
    const ImVec2 offset{origin.x + (avail.x - size.x * scale) * 0.5f, origin.y + (avail.y - size.y * scale) * 0.5f};
    // x to the right, the lobby (+z) at the top
    auto toMap = [&](glm::vec2 p) {
        return ImVec2{offset.x + (p.x - m_plan.bounds.min.x) * scale, offset.y + (m_plan.bounds.max.y - p.y) * scale};
    };
    auto fromMap = [&](ImVec2 q) {
        return glm::vec2{(q.x - offset.x) / scale + m_plan.bounds.min.x,
                         m_plan.bounds.max.y - (q.y - offset.y) / scale};
    };

    ImDrawList *draw = ImGui::GetWindowDrawList();
    for (const auto &floor : m_plan.floors)
        draw->AddRectFilled(toMap({floor.min.x, floor.max.y}), toMap({floor.max.x, floor.min.y}),
                            IM_COL32(60, 58, 55, 200));
    for (const auto &hall : m_plan.halls)
    {
        const ImU32 color = ImGui::GetColorU32(toImVec4(hall.color, 0.35f));
        draw->AddRectFilled(toMap({hall.area.min.x, hall.area.max.y}), toMap({hall.area.max.x, hall.area.min.y}),
                            color);
        if (hall.hall < 9)
        {
            const std::string number = std::to_string(hall.hall + 1);
            const ImVec2 c = toMap({hall.area.center().x, hall.area.center().y});
            draw->AddText({c.x - 4.0f, c.y - 8.0f}, IM_COL32(255, 255, 255, 200), number.c_str());
        }
    }
    for (const auto &wall : m_plan.walls)
        draw->AddRectFilled(toMap({wall.min.x, wall.max.y}), toMap({wall.max.x, wall.min.y}),
                            IM_COL32(200, 196, 188, 255));

    // Pictures: current gold, visited ticked, search matches bright
    for (const auto &spot : m_plan.spots)
    {
        const ImVec2 p = toMap({spot.canvasCenter.x, spot.canvasCenter.z});
        const Exhibit &ex = m_catalog.exhibits[spot.exhibit];
        ImU32 color = matchesSearch(spot.exhibit) ? IM_COL32(230, 230, 230, 255) : IM_COL32(110, 110, 110, 160);
        if (!ex.available)
            color = IM_COL32(150, 90, 80, 220);
        if (spot.exhibit == m_current)
            color = IM_COL32(240, 180, 60, 255);
        draw->AddCircleFilled(p, std::max(2.0f, scale * 0.45f), color);
        if (m_visited.contains(ex.name))
            draw->AddCircle(p, std::max(3.5f, scale * 0.75f), IM_COL32(120, 220, 120, 220));
    }

    // You are here
    const ImVec2 me = toMap({m_eye.x, m_eye.z});
    const glm::vec2 f{std::sin(m_yaw), std::cos(m_yaw)}; // map y grows towards -z
    const glm::vec2 r{f.y, -f.x};
    const float s = std::max(6.0f, scale * 1.4f);
    draw->AddTriangleFilled({me.x + f.x * s, me.y + f.y * s},
                            {me.x - f.x * s * 0.6f + r.x * s * 0.6f, me.y - f.y * s * 0.6f + r.y * s * 0.6f},
                            {me.x - f.x * s * 0.6f - r.x * s * 0.6f, me.y - f.y * s * 0.6f - r.y * s * 0.6f},
                            IM_COL32(90, 200, 255, 255));

    // Click to travel: to the nearest picture, else to the point clicked
    ImGui::InvisibleButton("##map", avail);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        const glm::vec2 target = fromMap(ImGui::GetIO().MousePos);
        int best = -1;
        float bestDistance = 2.0f;
        for (const auto &spot : m_plan.spots)
        {
            const float d = glm::distance(target, glm::vec2(spot.canvasCenter.x, spot.canvasCenter.z));
            if (d < bestDistance)
            {
                best = spot.exhibit;
                bestDistance = d;
            }
        }
        if (best >= 0)
            travelToExhibit(best);
        else if (!collides(target))
        {
            bool onFloor = false;
            for (const auto &floor : m_plan.floors)
                onFloor = onFloor || floor.contains(target);
            if (onFloor)
                travelTo({target.x, EyeHeight, target.y}, m_yaw);
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetItemTooltip("Click to go there");
    ImGui::End();
}

void LauncherWindow::drawFallbackLabels()
{
    // Without FreeType there is no 3D text: label the pictures near the viewer with ImGui
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    const float aspect = vp->Size.y > 0.0f ? vp->Size.x / vp->Size.y : 1.0f;
    const glm::mat4 projection = glm::perspective(glm::radians(55.0f), aspect, 0.05f, 250.0f);
    const glm::mat4 view = glm::lookAt(m_eye, m_eye + viewDirection(m_yaw, m_pitch), glm::vec3(0.0f, 1.0f, 0.0f));
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    for (const auto &spot : m_plan.spots)
    {
        const glm::vec3 p = spot.canvasCenter - glm::vec3(0.0f, spot.width * 0.32f + 0.3f, 0.0f);
        if (glm::distance(p, m_eye) > 14.0f)
            continue;
        const glm::vec4 clip = projection * view * glm::vec4(p, 1.0f);
        if (clip.w <= 0.0f)
            continue;
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (std::abs(ndc.x) > 1.0f || std::abs(ndc.y) > 1.0f)
            continue;
        const std::string &name = m_catalog.exhibits[spot.exhibit].name;
        const ImVec2 size = ImGui::CalcTextSize(name.c_str());
        const ImVec2 at{vp->Pos.x + (ndc.x * 0.5f + 0.5f) * vp->Size.x - size.x * 0.5f,
                        vp->Pos.y + (0.5f - ndc.y * 0.5f) * vp->Size.y};
        draw->AddRectFilled({at.x - 4, at.y - 2}, {at.x + size.x + 4, at.y + size.y + 2}, IM_COL32(20, 20, 24, 200),
                            3.0f);
        draw->AddText(at, IM_COL32(240, 240, 235, 255), name.c_str());
    }
}

// ---------------------------------------------------------------------------------------------
// Settings: visited examples, position and current example (launcher.ini next to imgui.ini)

void LauncherWindow::loadSettings()
{
    std::ifstream in(m_catalog.root / "launcher.ini");
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        std::istringstream values(value);
        if (key == "visited")
        {
            std::string name;
            while (std::getline(values, name, ','))
                if (!name.empty())
                    m_visited.insert(name);
        }
        else if (key == "position")
        {
            float x = 0.0f, z = 0.0f, yaw = 0.0f;
            char c1 = 0, c2 = 0;
            if ((values >> x >> c1 >> z >> c2 >> yaw) && !collides({x, z}))
            {
                bool onFloor = false;
                for (const auto &floor : m_plan.floors)
                    onFloor = onFloor || floor.contains({x, z});
                if (onFloor)
                {
                    m_eye = {x, EyeHeight, z};
                    m_yaw = yaw;
                }
            }
        }
        else if (key == "current")
        {
            if (const int e = m_catalog.find(value); e >= 0)
                select(e);
        }
        else if (key == "code")
            m_showCode = value == "1";
        else if (key == "map")
            m_showMap = value == "1";
    }
}

void LauncherWindow::saveSettings()
{
    std::ofstream out(m_catalog.root / "launcher.ini");
    if (!out)
        return;
    out << "# ivf2 launcher state\n";
    out << "visited=";
    bool first = true;
    for (const auto &name : m_visited)
    {
        out << (first ? "" : ",") << name;
        first = false;
    }
    out << "\n";
    out << "position=" << m_eye.x << "," << m_eye.z << "," << m_yaw << "\n";
    if (m_current >= 0)
        out << "current=" << m_catalog.exhibits[m_current].name << "\n";
    out << "code=" << (m_showCode ? 1 : 0) << "\n";
    out << "map=" << (m_showMap ? 1 : 0) << "\n";
}

} // namespace launcher
