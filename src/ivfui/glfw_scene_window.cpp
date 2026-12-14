#include <ivfui/glfw_scene_window.h>
#include <ivf/render_context.h>
#include <imgui.h>
#include <ivf/logger.h>

using namespace std;
using namespace ivfui;

#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivf/shader_manager.h>
#include <ivf/font_manager.h>

#include <ivf/stock_shaders.h>
#include <ivf/tween.h>
#include <ivf/timer_manager.h>
#include <ivf/debug_draw.h>
#include <ivf/resource_watcher.h>
#include <ivf/shader_watcher.h>
#include <ivf/time_controller.h>
#include <ivf/transform_manager.h>
#include <ivf/composite_node.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>
#include <glm/gtx/intersect.hpp>

using namespace ivf;

// The node as a shared pointer, so that it stays while callbacks change the scene
static ivf::NodePtr sharedNode(ivf::Node *node)
{
    return node != nullptr ? node->weak_from_this().lock() : nullptr;
}

// Recursively update behaviors on all nodes in the scene graph.
static void updateSceneBehaviors(ivf::CompositeNode* composite, float dt)
{
    for (size_t i = 0; i < composite->count(); ++i) {
        auto child = composite->at(i);
        if (!child) continue;
        child->updateBehaviors(child.get(), dt);
        if (auto* sub = dynamic_cast<ivf::CompositeNode*>(child.get()))
            updateSceneBehaviors(sub, dt);
    }
}

GLFWSceneWindow::GLFWSceneWindow(int width, int height, const std::string &title, GLFWmonitor *monitor,
                                 GLFWwindow *shared)
    : GLFWWindow(width, height, title, monitor, shared), m_scene(nullptr), m_camManip(nullptr), m_uiWindows(),
      m_bufferSelection(nullptr), m_frameBuffer(nullptr), m_postProcessor(nullptr), m_mainMenu(nullptr),
      m_sceneControlPanel(nullptr), m_cameraWindow(nullptr), m_effectInspector(nullptr), m_sceneInspector(nullptr),
      m_clearColor(0.07f, 0.13f, 0.17f, 1.0f), m_selectionEnabled(false),
      m_renderToTexture(false), m_selectionRendering(false), m_showAxis(false), m_showGrid(false), m_showMainMenu(false),
      m_axis(nullptr), m_grid(nullptr), m_cursor(nullptr), m_gridSnapValue(0.1f), m_snapToGrid(false),
      m_lockPosXZ(false), m_currentIntersectionPoint(0.0f, 0.0f, 0.0f), m_inputDialog(nullptr), m_effects()
{
    m_scene = ivf::CompositeNode::create();
    if (auto context = renderContext())
    {
        // Passes draw into this window's context, never the current one
        m_renderer.emplace(*context, ivf::RenderPass::Main);
        m_renderer->setTransparencyBlending(true);
        m_selectionRenderer.emplace(*context, ivf::RenderPass::Selection);
    }
    if (const char *interval = std::getenv("IVF2_RENDER_STATS"))
        m_renderStatsInterval = std::max(0, std::atoi(interval));
    m_camManip = ivfui::CameraManipulator::create(this->ref());
    m_bufferSelection = ivf::BufferSelection::create(m_scene);
    m_frameBuffer = ivf::FrameBuffer::create(width, height);
    m_postProcessor = ivf::PostProcessor::create(width, height);
    m_mainMenu = ivfui::UiMainMenu::create();
    m_inputDialog = ivfui::UiInputDialog::create("Grid Snap Value", "Snap Value:");

    // The keyboard shortcuts window (? or Help menu); applications add theirs with
    // addShortcutHelp(), the built-in ones are added after them when it opens
    m_shortcutsWindow = ivfui::ShortcutsWindow::create();
    m_shortcutsWindow->hide();

    // A loading screen with the log messages while setup runs, and why it failed if it does
    setStartupScreen(true);
}

GLFWSceneWindow::~GLFWSceneWindow()
{}

std::shared_ptr<GLFWSceneWindow> GLFWSceneWindow::create(int width, int height, const std::string &title,
                                                         GLFWmonitor *monitor, GLFWwindow *shared)
{
    return std::make_shared<GLFWSceneWindow>(width, height, title, monitor, shared);
}

void ivfui::GLFWSceneWindow::add(ivf::NodePtr node)
{
    m_scene->add(node);
}

void ivfui::GLFWSceneWindow::remove(ivf::NodePtr node)
{
    m_scene->remove(node);
}

void ivfui::GLFWSceneWindow::clear()
{
    m_scene->clear();
    // Re-add essential scene elements after clearing
    if (m_cursor)
    {
        this->add(m_cursor);
    }
    if (m_axis)
    {
        this->add(m_axis);
    }
    if (m_grid)
    {
        this->add(m_grid);
    }
}

void ivfui::GLFWSceneWindow::setSelectionEnabled(bool enabled)
{
    m_selectionEnabled = enabled;
    m_selectionDirty = true;
    // If called after doSetup() (e.g. from onSetup()), the FBO hasn't been
    // initialized yet because doSetup() checks the flag before onSetup() runs.
    if (enabled && width() > 0 && height() > 0)
        initializeSelectionBuffer();
}

bool ivfui::GLFWSceneWindow::selectionEnabled() const
{
    return m_selectionEnabled;
}

void ivfui::GLFWSceneWindow::setRenderToTexture(bool renderToTexture)
{
    m_renderToTexture = renderToTexture;
}

bool ivfui::GLFWSceneWindow::renderToTexture() const
{
    return m_renderToTexture;
}

void ivfui::GLFWSceneWindow::setToneMapping(ivf::ToneMapping toneMapping)
{
    m_toneMapping = toneMapping;
}

ivf::ToneMapping ivfui::GLFWSceneWindow::toneMapping() const
{
    return m_toneMapping;
}

void ivfui::GLFWSceneWindow::setExposure(float exposure)
{
    m_exposure = std::max(exposure, 0.0f);
}

float ivfui::GLFWSceneWindow::exposure() const
{
    return m_exposure;
}

void ivfui::GLFWSceneWindow::setGamma(float gamma)
{
    m_gamma = std::max(gamma, 0.01f);
}

float ivfui::GLFWSceneWindow::gamma() const
{
    return m_gamma;
}

void ivfui::GLFWSceneWindow::setFxaa(bool enabled)
{
    m_fxaa = enabled;
}

bool ivfui::GLFWSceneWindow::fxaa() const
{
    return m_fxaa;
}

void ivfui::GLFWSceneWindow::setMsaaSamples(int samples)
{
    samples = std::max(samples, 0);
    if (samples == m_msaaSamples)
        return;
    m_msaaSamples = samples;
    m_msaaDirty = true; // applied to the offscreen image before the next frame
}

int ivfui::GLFWSceneWindow::msaaSamples() const
{
    return m_msaaSamples;
}

void ivfui::GLFWSceneWindow::applyMsaaSamples()
{
    GLint maxSamples = 1;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    // OpenGL ES may allow fewer samples for float formats (the first value is the highest)
    if (ivf::RenderContext::isGles() && glGetInternalformativ != nullptr)
    {
        GLint formatMax = 0;
        glGetInternalformativ(GL_RENDERBUFFER, GL_RGBA16F, GL_SAMPLES, 1, &formatMax);
        maxSamples = std::min(maxSamples, formatMax);
    }
    const int samples = std::min(m_msaaSamples, int(maxSamples));
    if (samples > 1)
    {
        m_frameBuffer->setSamples(samples);
        m_frameBuffer->setMultisample(true);
    }
    else
    {
        m_frameBuffer->setMultisample(false);
    }
    m_msaaDirty = false;
}

void ivfui::GLFWSceneWindow::applyOutputSettings()
{
    // Uniforms of the output program, used by FrameBuffer::draw() and the post processor
    auto program = renderContext()->shaders()->program("render_to_texture");
    if (!program)
        return;
    program->use();
    program->uniformInt("toneMapping", static_cast<int>(m_toneMapping));
    program->uniformFloat("exposure", m_exposure);
    program->uniformFloat("gamma", m_gamma);
    program->uniformBool("fxaa", m_fxaa);
}

void ivfui::GLFWSceneWindow::addUiWindow(ivfui::UiWindowPtr uiWindow)
{
    // Application panels stack down the top left in the order added; with more than one they
    // start collapsed, as a list of title bars, instead of covering each other
    if (uiWindow && uiWindow->placementIndex() < 0 && uiWindow->placement() != PanelPlacement::Free)
    {
        int index = 0;
        for (const auto &other : m_uiWindows)
            if (other && other->placement() == uiWindow->placement())
                ++index;
        uiWindow->setPlacement(uiWindow->placement(), index);
        if (index > 0 && uiWindow->placement() == PanelPlacement::TopLeft)
        {
            for (const auto &other : m_uiWindows)
                if (other && other->placement() == PanelPlacement::TopLeft)
                    other->setStartCollapsed(true);
            uiWindow->setStartCollapsed(true);
        }
    }
    m_uiWindows.push_back(uiWindow);
}

void ivfui::GLFWSceneWindow::addEffect(ivf::EffectPtr effect)
{
    if (!effect)
    {
        ivf::logError("addEffect(): no effect", "GLFWSceneWindow");
        return;
    }
    // Not loaded yet: load it here. A failure is logged by load(); the effect is left out.
    if (!effect->program() && !effect->load())
        return;

    m_effects.push_back(effect);
    m_postProcessor->addEffect(effect->program(), effect->prePassProgram());
}

void ivfui::GLFWSceneWindow::addReflection(ivf::PlanarReflectionPtr reflection)
{
    if (reflection)
        m_reflections.push_back(reflection);
}

void ivfui::GLFWSceneWindow::removeReflection(ivf::PlanarReflectionPtr reflection)
{
    std::erase(m_reflections, reflection);
}

void ivfui::GLFWSceneWindow::clearReflections()
{
    m_reflections.clear();
}

void ivfui::GLFWSceneWindow::collectScene()
{
    auto *xfm = renderContext()->transforms();
    m_queue.clear();
    ivf::CollectState state;
    state.world = xfm->modelMatrix();
    m_scene->collect(m_queue, state);
    // Layers, then opaque by program/material front to back, transparent back to front
    m_queue.sortForView(xfm->viewPos());
}

void ivfui::GLFWSceneWindow::renderReflections()
{
    m_renderStats.reflection = {};
    for (auto &reflection : m_reflections)
    {
        reflection->render(*renderContext(), m_queue);
        m_renderStats.reflection += reflection->stats();
    }
}

ivf::Frustum ivfui::GLFWSceneWindow::cameraFrustum() const
{
    auto *xfm = renderContext()->transforms();
    return ivf::Frustum(xfm->projectionMatrix() * xfm->viewMatrix());
}

void ivfui::GLFWSceneWindow::renderScenePasses()
{
    if (!m_renderer)
        return; // no render context (OpenGL failed to load)

    // One traversal per frame; the shadow, reflection and main passes draw the same items
    auto &context = *renderContext();
    context.shaders()->applyProgram("basic");
    collectScene();
    context.lights()->renderShadowMaps(context, m_queue);
    m_renderStats.shadow = context.lights()->shadowStats();
    context.lights()->syncLightsBlock(); // lights changed without LightManager::apply()
    renderReflections();
    m_renderer->execute(m_queue, cameraFrustum());
    m_renderStats.main = m_renderer->stats();

    auto *xfm = context.transforms();
    glm::mat4 vp = xfm->projectionMatrix() * xfm->viewMatrix();
    context.debugDraw()->flush(vp, {0, 0, float(width()), float(height())}, float(frameTime()));

    if (m_renderStatsInterval > 0 && frameCount() % m_renderStatsInterval == 0)
        logRenderStats();
}

void ivfui::GLFWSceneWindow::logRenderStats()
{
    auto line = [](const char *pass, const ivf::Renderer::Stats &s) {
        return ivf::logStr(pass, " ", s.drawn, "/", s.items, " drawn, ", s.culled, " culled, ", s.drawCalls,
                           " draw calls, ", s.programChanges, " programs, ", s.materialApplies, " materials, ",
                           s.uniformLookups, " uniform lookups, ", s.instances, " instanced");
    };
    ivf::logInfo(ivf::logStr("Frame ", frameCount(), ": ", line("main", m_renderStats.main)), "RenderStats");
    if (m_renderStats.shadow.items > 0)
        ivf::logInfo(line("  shadow", m_renderStats.shadow), "RenderStats");
    if (m_renderStats.reflection.items > 0)
        ivf::logInfo(line("  reflection", m_renderStats.reflection), "RenderStats");
}

void ivfui::GLFWSceneWindow::renderSelection(bool collectFresh)
{
    // Draws object ids into the selection buffer (bound by BufferSelection::begin()).
    // Uses the frame's items unless called outside a frame (box selection from input).
    // The buffer has the window size in screen coordinates, like the mouse position
    // (on high-DPI displays the framebuffer is larger).
    int w = 0, h = 0;
    glfwGetWindowSize(ref(), &w, &h);
    glViewport(0, 0, w, h);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    // The clear colour encodes an id no node has (id 0 is the scene root)
    glClearColor(m_clearColor.r, m_clearColor.g, m_clearColor.b, m_clearColor.a);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!m_selectionRenderer)
        return;
    renderContext()->shaders()->applyProgram("basic");
    if (collectFresh)
        collectScene();
    m_bufferSelection->refresh(); // nodes come and go after setup
    m_selectionRenderer->execute(m_queue, cameraFrustum());
    m_renderStats.selection = m_selectionRenderer->stats();
}

// EffectListProvider interface implementation

int GLFWSceneWindow::effectCount() const
{
    return static_cast<int>(m_effects.size());
}

std::shared_ptr<ivf::Effect> GLFWSceneWindow::effect(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_effects.size()))
    {
        return nullptr;
    }
    return m_effects[index];
}

void GLFWSceneWindow::enableEffect(int index)
{
    if (index < 0 || index >= static_cast<int>(m_effects.size()))
    {
        ivf::logWarning(ivf::logStr("Invalid effect index: ", index), "GLFWSceneWindow");
        return;
    }

    auto effect = m_effects[index];
    if (effect)
    {
        effect->program()->setEnabled(true);
    }
    else
    {
        ivf::logWarning(ivf::logStr("Effect at index ", index, " is null."), "GLFWSceneWindow");
    }
}

void GLFWSceneWindow::disableEffect(int index)
{
    if (index < 0 || index >= static_cast<int>(m_effects.size()))
    {
        ivf::logWarning(ivf::logStr("Invalid effect index: ", index), "GLFWSceneWindow");
        return;
    }

    auto effect = m_effects[index];
    if (effect)
    {
        effect->program()->setEnabled(false);
    }
    else
    {
        ivf::logWarning(ivf::logStr("Effect at index ", index, " is null."), "GLFWSceneWindow");
    }
}

bool GLFWSceneWindow::isEffectEnabled(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_effects.size()))
    {
        ivf::logWarning(ivf::logStr("Invalid effect index: ", index), "GLFWSceneWindow");
        return false;
    }
    auto effect = m_effects[index];
    if (effect)
    {
        return effect->program()->enabled();
    }
    else
    {
        ivf::logWarning(ivf::logStr("Effect at index ", index, " is null."), "GLFWSceneWindow");
        return false;
    }
}

void GLFWSceneWindow::disableAllEffects()
{
    for (auto &effect : m_effects)
    {
        if (effect)
            effect->program()->setEnabled(false);
        else
        {
            ivf::logWarning(std::string("Effect is null."), "GLFWSceneWindow");
        }
    }
}

void GLFWSceneWindow::clearEffects()
{
    m_effects.clear();
    m_postProcessor->clearEffects();
}

bool GLFWSceneWindow::reorderEffect(int fromIndex, int toIndex)
{
    if (fromIndex < 0 || fromIndex >= static_cast<int>(m_effects.size()) || toIndex < 0 ||
        toIndex >= static_cast<int>(m_effects.size()) || fromIndex == toIndex)
    {
        return false;
    }

    // Reorder in the effects vector
    auto effect = m_effects[fromIndex];
    m_effects.erase(m_effects.begin() + fromIndex);
    m_effects.insert(m_effects.begin() + toIndex, effect);

    // Rebuild the post-processor with the new order
    m_postProcessor->clearEffects();
    for (const auto &eff : m_effects)
    {
        if (eff)
        {
            m_postProcessor->addEffect(eff->program(), eff->prePassProgram());
        }
    }

    return true;
}

void ivfui::GLFWSceneWindow::enableHeadlight()
{
    auto lightMgr = ivf::RenderContext::currentOrFallback()->lights();

    if (lightMgr->dirLightCount() == 0)
    {
        auto dirLight = lightMgr->addDirectionalLight();
        dirLight->setAmbientColor(glm::vec3(0.3, 0.3, 0.3));
        dirLight->setDiffuseColor(glm::vec3(1.0, 1.0, 1.0));
        dirLight->setSpecularColor(glm::vec3(1.0, 1.0, 1.0));
        dirLight->setDirection(glm::vec3(-1.0, -2.0, -3.0));
        dirLight->setEnabled(true);
        m_camManip->setHeadlight(dirLight);
        lightMgr->apply();
    }
    else
    {
        auto dirLight = lightMgr->directionalLight(0);
        dirLight->setAmbientColor(glm::vec3(0.3, 0.3, 0.3));
        dirLight->setDiffuseColor(glm::vec3(1.0, 1.0, 1.0));
        dirLight->setSpecularColor(glm::vec3(1.0, 1.0, 1.0));
        dirLight->setDirection(glm::vec3(-1.0, -2.0, -3.0));
        dirLight->setEnabled(true);
        m_camManip->setHeadlight(dirLight);
        lightMgr->apply();
    }
}

void ivfui::GLFWSceneWindow::disableHeadlight()
{
    m_camManip->setHeadlight(nullptr);
}

glm::vec4 ivfui::GLFWSceneWindow::clearColor() const
{
    return m_clearColor;
}

void ivfui::GLFWSceneWindow::setClearColor(const glm::vec4 &color)
{
    m_clearColor = color;
}

void ivfui::GLFWSceneWindow::enableAxis()
{
    m_showAxis = true;
    m_axis->setVisible(true);
}

void ivfui::GLFWSceneWindow::disableAxis()
{
    m_showAxis = false;
    m_axis->setVisible(false);
}

bool ivfui::GLFWSceneWindow::axisEnabled() const
{
    return m_showAxis;
}

void ivfui::GLFWSceneWindow::setAxisVisible(bool visible)
{
    m_showAxis = visible;
    m_axis->setVisible(visible);
}

bool ivfui::GLFWSceneWindow::axisVisible() const
{
    return m_showAxis;
}

void ivfui::GLFWSceneWindow::enableGrid()
{
    m_showGrid = true;
    m_grid->setVisible(true);
}

void ivfui::GLFWSceneWindow::disableGrid()
{
    m_showGrid = false;
    m_grid->setVisible(false);
}

bool ivfui::GLFWSceneWindow::gridEnabled() const
{
    return m_showGrid;
}

void ivfui::GLFWSceneWindow::setGridVisible(bool visible)
{
    m_showGrid = visible;
    m_grid->setVisible(visible);
}

bool ivfui::GLFWSceneWindow::gridVisible() const
{
    return m_showGrid;
}

void ivfui::GLFWSceneWindow::setAxisLength(float length)
{
    m_axis->setSize(length);
}

void ivfui::GLFWSceneWindow::setGridTicks(int x, int y, int z)
{
    m_grid->setTicks(x, y, z);
}

void ivfui::GLFWSceneWindow::setGridSpacing(float x, float y, float z)
{
    m_grid->setSpacing(x, y, z);
}

ivf::GridPtr ivfui::GLFWSceneWindow::grid() const
{
    return m_grid;
}

ivf::CursorPtr ivfui::GLFWSceneWindow::cursor() const
{
    return m_cursor;
}

void ivfui::GLFWSceneWindow::enableCursor()
{
    if (m_cursor)
    {
        m_cursor->setVisible(true);
    }
}

void ivfui::GLFWSceneWindow::disableCursor()
{
    if (m_cursor)
    {
        m_cursor->setVisible(false);
    }
}

bool ivfui::GLFWSceneWindow::cursorEnabled() const
{
    return m_cursor ? m_cursor->visible() : false;
}

void ivfui::GLFWSceneWindow::setCursorVisible(bool visible)
{
    if (m_cursor)
    {
        m_cursor->setVisible(visible);
    }
}

bool ivfui::GLFWSceneWindow::cursorVisible() const
{
    return m_cursor ? m_cursor->visible() : false;
}

void ivfui::GLFWSceneWindow::setCursorPosition(float x, float y, float z)
{
    if (m_cursor)
    {
        m_cursor->setPos(glm::vec3(x, y, z));
        m_currentIntersectionPoint = glm::vec3(x, y, z);
#ifdef IVF_DEBUG
        ivf::logDebug(ivf::logStr("Cursor position manually set to: ", x, ", ", y, ", ", z), "GLFWSceneWindow");
#endif
    }
}

void ivfui::GLFWSceneWindow::setGridSnapValue(float value)
{
    m_gridSnapValue = value;
}

float ivfui::GLFWSceneWindow::gridSnapValue() const
{
    return m_gridSnapValue;
}

void ivfui::GLFWSceneWindow::setSnapToGrid(bool snap)
{
    m_snapToGrid = snap;
}

bool ivfui::GLFWSceneWindow::snapToGrid() const
{
    return m_snapToGrid;
}

void ivfui::GLFWSceneWindow::resetView()
{
    m_camManip->reset();
}

void ivfui::GLFWSceneWindow::saveView()
{
    m_camManip->saveState();
}

void ivfui::GLFWSceneWindow::showControlPanel()
{
    m_sceneControlPanel->show();
}

void ivfui::GLFWSceneWindow::showCameraWindow()
{
    m_cameraWindow->show();
}

void ivfui::GLFWSceneWindow::showEffectInspector()
{
    m_effectInspector->show();
}

void ivfui::GLFWSceneWindow::showSceneInspector()
{
    m_sceneInspector->show();
}

void ivfui::GLFWSceneWindow::showRenderStats()
{
    if (m_renderStatsWindow)
        m_renderStatsWindow->show();
}

void ivfui::GLFWSceneWindow::zoomToExtent(bool includeInvisible)
{
    m_camManip->zoomToExtent(m_scene, includeInvisible);
}

void ivfui::GLFWSceneWindow::setMenuButtonVisible(bool visible)
{
    m_menuButtonVisible = visible;
}

bool ivfui::GLFWSceneWindow::menuButtonVisible() const
{
    return m_menuButtonVisible;
}

void ivfui::GLFWSceneWindow::addShortcutHelp(const std::string &keys, const std::string &description,
                                             const std::string &group)
{
    m_shortcutsWindow->addShortcut(group, keys, description);
}

void ivfui::GLFWSceneWindow::showShortcuts()
{
    // The built-in shortcuts, after the application's (re-added each time, so they stay last)
    auto &w = *m_shortcutsWindow;
    for (const char *group : {"Mouse", "View", "Windows"})
        w.removeGroup(group);
    w.addShortcut("Mouse", "Left drag", "Rotate the camera");
    w.addShortcut("Mouse", "Right drag", "Pan");
    w.addShortcut("Mouse", "Middle drag", "Move closer or farther");
    w.addShortcut("Mouse", "Shift+right drag", "Move closer or farther");
    w.addShortcut("View", "F", "Zoom to the extent of the scene");
    w.addShortcut("View", "Ctrl+R", "Reset the view");
    w.addShortcut("View", "Ctrl+1-9, Ctrl+0", "Save the view to a slot");
    w.addShortcut("View", "1-9, 0", "Restore a saved view");
    w.addShortcut("View", "A", "Axis");
    w.addShortcut("View", "G", "Grid");
    w.addShortcut("View", "C", "3D cursor");
    w.addShortcut("View", "H", "Headlight");
    w.addShortcut("Windows", "Ctrl+M", "Show or hide the main menu");
    w.addShortcut("Windows", "?", "This list");
    w.addShortcut("Windows", "V", "Camera");
    w.addShortcut("Windows", "S", "Scene inspector");
    w.addShortcut("Windows", "E", "Effect inspector");
    w.addShortcut("Windows", "Ctrl+G", "Grid snap value");
    if (useEscQuit()) // unless the application turned it off
        w.addShortcut("Windows", "Esc", "Quit");
    w.show();
}

void ivfui::GLFWSceneWindow::hideShortcuts()
{
    m_shortcutsWindow->hide();
}

void ivfui::GLFWSceneWindow::toggleShortcuts()
{
    if (m_shortcutsWindow->visible())
        hideShortcuts();
    else
        showShortcuts();
}

ivfui::ShortcutsWindow *ivfui::GLFWSceneWindow::shortcutsWindow() const
{
    return m_shortcutsWindow.get();
}

void ivfui::GLFWSceneWindow::drawMenuButton()
{
    // A small tab in the top-left corner: faint while the mouse is idle, brighter when it
    // moves, fully visible on hover. A click opens the menu bar.
    ImGuiIO &io = ImGui::GetIO();
    const double now = ImGui::GetTime();
    if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || ImGui::IsAnyMouseDown())
        m_lastMouseActivity = now;

    const float fontSize = ImGui::GetFontSize();
    const ImVec2 size(2.4f * fontSize, ivfui::menuButtonReserve()); // panels at the top left start below it
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking;
    if (ImGui::Begin("##ivf_menu_button", nullptr, flags))
    {
        ImGui::InvisibleButton("##open_menu", size);
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked())
            this->showMainMenu();

        constexpr double fadeDelay = 3.0; // seconds of mouse inactivity before it fades
        const float target = hovered ? 0.95f : (now - m_lastMouseActivity < fadeDelay ? 0.5f : 0.12f);
        m_menuButtonAlpha += (target - m_menuButtonAlpha) * std::min(1.0f, io.DeltaTime * 8.0f);

        const ImVec2 p0 = ImGui::GetItemRectMin();
        const ImVec2 p1 = ImGui::GetItemRectMax();
        ImDrawList *drawList = ImGui::GetWindowDrawList();
        const auto alpha = [this](float scale) { return static_cast<int>(255.0f * m_menuButtonAlpha * scale); };
        drawList->AddRectFilled(p0, p1, IM_COL32(25, 30, 40, alpha(0.85f)), 0.45f * fontSize,
                                ImDrawFlags_RoundCornersBottomRight);

        // Three bars
        const float cx = 0.5f * (p0.x + p1.x);
        const float halfWidth = 0.42f * fontSize;
        const float thickness = std::max(1.0f, 0.09f * fontSize);
        for (int i = 0; i < 3; ++i)
        {
            const float y = p0.y + (0.3f + 0.2f * static_cast<float>(i)) * size.y;
            drawList->AddRectFilled(ImVec2(cx - halfWidth, y - 0.5f * thickness),
                                    ImVec2(cx + halfWidth, y + 0.5f * thickness),
                                    IM_COL32(235, 240, 250, alpha(1.0f)), 0.5f * thickness);
        }

        if (hovered)
            ImGui::SetTooltip("Menu (Ctrl+M)\nKeyboard shortcuts (?)");
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
}

void ivfui::GLFWSceneWindow::showMainMenu()
{
    m_showMainMenu = true;
}

void ivfui::GLFWSceneWindow::hideMainMenu()
{
    m_showMainMenu = false;
}

bool ivfui::GLFWSceneWindow::isMainMenuVisible() const
{
    return m_showMainMenu;
}

ivf::CompositeNodePtr ivfui::GLFWSceneWindow::scene() const
{
    return m_scene;
}

ivfui::CameraManipulatorPtr ivfui::GLFWSceneWindow::cameraManipulator() const
{
    return m_camManip;
}

ivfui::UiMainMenu *ivfui::GLFWSceneWindow::mainMenu() const
{
    return m_mainMenu.get();
}

bool ivfui::GLFWSceneWindow::prepare()
{
    if (m_prepared)
        return true;
    this->makeCurrent();

    glClearColor(0.0, 0.0, 0.0, 1.0);
    glEnable(GL_DEPTH_TEST);

    // Default shaders, font and light live in this window's render context.
    if (!this->renderContext()->setupDefaults())
        return false;
    m_prepared = true;
    m_camManip->applyMatrices(); // pick() and cameraRay() work before the first frame

    m_axis = ivf::Axis::create();
    m_grid = ivf::Grid::create();
    m_grid->setPlane(ivf::GridPlane::XZ);
    m_cursor = ivf::Cursor::create(0.5f, 0.05f, true); // Make cursor larger: 0.5 size, 0.05 gap
    m_cursor->setPos(glm::vec3(0.0f, 0.0f, 0.0f));
    m_cursor->refresh();

    this->add(m_axis);
    this->add(m_grid);
    this->add(m_cursor);

    m_axis->setVisible(m_showAxis);
    m_grid->setVisible(m_showGrid);
    m_cursor->setVisible(false); // Start with cursor hidden

    // Make cursor visible by default and position it at origin

#ifdef IVF_DEBUG
    ivf::logDebug(ivf::logStr("Cursor created and positioned at origin: ", m_cursor->pos().x, ", ", m_cursor->pos().y, ", ", m_cursor->pos().z), "GLFWSceneWindow");
    ivf::logDebug(ivf::logStr("Cursor visible: ", m_cursor->visible()), "GLFWSceneWindow");
#endif
    if (m_selectionEnabled)
        initializeSelectionBuffer();

    m_frameBuffer->initialize();
    applyMsaaSamples();

    m_postProcessor->initialize();

    renderContext()->shaders()->setCurrentProgram("basic");

    m_sceneControlPanel = ivfui::SceneControlPanel::create("Control panel", this);
    m_sceneControlPanel->hide();
    m_sceneControlPanel->setPlacement(PanelPlacement::TopRight, 0);

    this->addUiWindow(m_sceneControlPanel);

    m_cameraWindow = ivfui::CameraWindow::create(m_camManip, "Camera");
    m_cameraWindow->setScene(m_scene); // Set scene reference for extent calculation
    m_cameraWindow->hide();
    m_cameraWindow->setPlacement(PanelPlacement::TopRight, 0);

    this->addUiWindow(m_cameraWindow);

    // Create EffectInspector with the new interface, passing 'this' as EffectListProvider
    m_effectInspector = ivfui::EffectInspector::create("Effect Inspector", this);
    m_effectInspector->hide();
    m_effectInspector->setPlacement(PanelPlacement::TopRight, 1);

    this->addUiWindow(m_effectInspector);

    m_sceneInspector = ivfui::SceneInspector::create("Scene Inspector");
    m_sceneInspector->hide();
    m_sceneInspector->setPlacement(PanelPlacement::TopRight, 2);
    m_sceneInspector->setRootNode(m_scene);

    this->addUiWindow(m_sceneInspector);

    m_renderStatsWindow = ivfui::RenderStatsWindow::create(&m_renderStats);
    m_renderStatsWindow->hide();
    m_renderStatsWindow->setPlacement(PanelPlacement::TopRight, 3);

    this->addUiWindow(m_renderStatsWindow);
    return true;
}

int ivfui::GLFWSceneWindow::doSetup()
{
    if (!this->prepare())
        return -1;

    this->doPreSetup();
    auto retVal = onSetup();
    if (retVal == 0 && m_extensionsEnabled)
        m_extensions = SceneWindowExtensions::create(*this); // after the application's effects and nodes
    this->doPostSetup();
    this->doSetupMainMenu();

    return retVal;
}

void ivfui::GLFWSceneWindow::doSetupMainMenu()
{
    if (!m_mainMenu)
        return;

    // Clear existing menus if any

    m_mainMenu->clear();

    // Create the File menu

    auto fileMenu = UiMenu::create("File");

    this->onAddMenuItems(fileMenu.get());

    fileMenu->addItem(UiMenuItem::create("Exit", "ALT+F4", [this]() { this->close(); }));
    m_mainMenu->addMenu(fileMenu);

    // Create the View menu

    auto viewMenu = UiMenu::create("View");

    viewMenu->addItem(UiMenuItem::create("Zoom to Extent", "F", [this]() { this->zoomToExtent(); }));
    viewMenu->addItem(UiMenuItem::create("Reset View", "CTRL+R", [this]() { this->resetView(); }));
    viewMenu->addItem(UiMenuItem::create("Save View", "", [this]() { this->saveView(); }));

    viewMenu->addSeparator();

    viewMenu->addItem(UiMenuItem::create(
        "Axis", "A",
        [this]() {
            if (m_showAxis)
                this->disableAxis();
            else
                this->enableAxis();
        },
        [this]() {
            return m_showAxis; // Enable/disable based on current state
        }));

    viewMenu->addItem(UiMenuItem::create(
        "Grid", "G",
        [this]() {
            if (m_showGrid)
                this->disableGrid();
            else
                this->enableGrid();
        },
        [this]() {
            return m_showGrid; // Enable/disable based on current state
        }));

    viewMenu->addItem(UiMenuItem::create(
        "Cursor", "C",
        [this]() {
            if (this->cursorVisible())
                this->disableCursor();
            else
                this->enableCursor();
        },
        [this]() {
            return this->cursorVisible(); // Enable/disable based on current state
        }));

    viewMenu->addItem(UiMenuItem::create(
        "Snap to Grid", "", [this]() { this->setSnapToGrid(!this->snapToGrid()); },
        [this]() { return this->snapToGrid(); }));

    viewMenu->addItem(UiMenuItem::create("Grid Snap Value...", "CTRL+G", [this]() { this->showGridSnapDialog(); }));

    viewMenu->addSeparator();

    viewMenu->addItem(UiMenuItem::create(
        "Headlight", "H",
        [this]() {
            if (m_camManip->headlight() != nullptr)
                this->disableHeadlight();
            else
                this->enableHeadlight();
        },
        [this]() {
            return (m_camManip->headlight() != nullptr); // Enable/disable based on headlight state
        }));

    viewMenu->addItem(UiMenuItem::create(
        "Main menu", "CTRL+M",
        [this]() {
            if (m_showMainMenu)
                this->hideMainMenu();
            else
                this->showMainMenu();
        },
        [this]() {
            return m_showMainMenu; // Enable/disable based on current state
        }));

    viewMenu->addSeparator();

    /*
    viewMenu->addItem(UiMenuItem::create(
        "Camera control", "V", [this]() { this->showCameraWindow(); },
        [this]() {
            return m_cameraWindow->visible(); // Enable/disable based on visibility
        }));

    viewMenu->addItem(UiMenuItem::create(
        "Scene Inspector", "S", [this]() { this->showSceneInspector(); },
        [this]() {
            return m_sceneInspector->visible(); // Enable/disable based on visibility
        }));
    viewMenu->addItem(UiMenuItem::create(
        "Effect Inspector", "E", [this]() { this->showEffectInspector(); },
        [this]() {
            return m_effectInspector->visible(); // Enable/disable based on visibility
        }));

    */

    this->onAddMenuItems(viewMenu.get());

    m_mainMenu->addMenu(viewMenu);

    if (!m_uiWindows.empty())
    {
        auto windowMenu = UiMenu::create("Windows");

        for (const auto &uiWindow : m_uiWindows)
        {
            if (uiWindow)
            {
                windowMenu->addItem(UiMenuItem::create(
                    uiWindow->name(), "", [uiWindow]() { uiWindow->toggleVisibility(); },
                    [uiWindow]() { return uiWindow->visible(); }));
            }
        }

        m_mainMenu->addMenu(windowMenu);
    }

    auto helpMenu = UiMenu::create("Help");
    helpMenu->addItem(UiMenuItem::create(
        "Keyboard shortcuts", "?", [this]() { this->toggleShortcuts(); },
        [this]() { return m_shortcutsWindow->visible(); }));
    this->onAddMenuItems(helpMenu.get());
    m_mainMenu->addMenu(helpMenu);
}

void GLFWSceneWindow::doResize(int width, int height)
{
    m_selectionDirty = true;
    m_camManip->update();
    m_bufferSelection->resize(width, height);

    // width/height are in screen coordinates; render targets need framebuffer pixels,
    // which differ on high-DPI displays (e.g. macOS Retina)
    m_frameBuffer->resize(this->width(), this->height());
    m_postProcessor->resize(this->width(), this->height());
    GLFWWindow::doResize(width, height);
}

void GLFWSceneWindow::doUpdate()
{
    float dt = static_cast<float>(frameTime());
    TweenManager::instance()->update(dt);
    TimerManager::instance()->update(dt);
    renderContext()->resourceWatcher()->update(dt); // textures, models and shaders (ShaderWatcher)
    TimeController::instance()->update(frameTime());
    updateSceneBehaviors(m_scene.get(), dt);
    for (const auto &extension : m_extensions)
        extension->update(frameTime());
    GLFWWindow::doUpdate();  // calls onUpdate()
}

void GLFWSceneWindow::reserveKey(ivf::Key key)
{
    if (!isKeyReserved(key))
        m_reservedKeys.push_back(key);
}

bool GLFWSceneWindow::isKeyReserved(ivf::Key key) const
{
    return std::find(m_reservedKeys.begin(), m_reservedKeys.end(), key) != m_reservedKeys.end();
}

void GLFWSceneWindow::setExtensionsEnabled(bool enabled)
{
    m_extensionsEnabled = enabled;
}

bool GLFWSceneWindow::extensionsEnabled() const
{
    return m_extensionsEnabled;
}

const std::vector<SceneWindowExtensionPtr> &GLFWSceneWindow::extensions() const
{
    return m_extensions;
}

void GLFWSceneWindow::doPostSetup()
{
    GLFWWindow::doPostSetup();
}

void GLFWSceneWindow::doUpdateOtherUi()
{
    // Camera manipulator stays here so orbit/pan doesn't activate while clicking ImGui.
    m_camManip->update();
    GLFWWindow::doUpdateOtherUi();
}

void GLFWSceneWindow::doDraw()
{
    // Tone mapping and FXAA work on the offscreen image
    const bool offscreen = m_renderToTexture || m_toneMapping != ivf::ToneMapping::None || m_fxaa;
    if (offscreen && (!m_selectionRendering))
    {
        if (m_msaaDirty)
            applyMsaaSamples();
        m_frameBuffer->resize(width(), height());
        m_postProcessor->resize(width(), height());

        // m_frameBuffer->reset();

        // Draw scene to texture

        m_frameBuffer->begin();

        //glClearColor(0.07f, 0.13f, 0.17f, 1.0f);
        glClearColor(m_clearColor.r, m_clearColor.g, m_clearColor.b, m_clearColor.a);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        GLFWWindow::doDraw();

        renderScenePasses();

        m_frameBuffer->end();

        // Draw texture to screen (exposure, tone mapping, gamma, FXAA)

        applyOutputSettings();
        renderContext()->shaders()->applyProgram("render_to_texture");
        renderContext()->shaders()->currentProgram()->uniformInt("screenTexture", 0);

        m_frameBuffer->draw();

        this->doUpdateEffects();

        for (auto &effect : m_effects)
            effect->use();

        m_postProcessor->setTime(float(elapsedTime()));
        {
            auto &xfm = *RenderContext::currentOrFallback()->transforms();
            m_postProcessor->setCameraMatrices(xfm.viewMatrix(), xfm.projectionMatrix());
        }
        m_postProcessor->setDepthTexture(m_frameBuffer->depthTexture());
        m_postProcessor->apply(m_frameBuffer->colorTexture());

        // Reset shader to basic

        renderContext()->shaders()->applyProgram("basic");
    }
    else
    {
        GLFWWindow::doDraw();

        //glClearColor(0.07f, 0.13f, 0.17f, 1.0f);
        glClearColor(m_clearColor.r, m_clearColor.g, m_clearColor.b, m_clearColor.a);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        renderScenePasses();
    }

    for (auto &uiWindow : m_uiWindows)
        uiWindow->update();
}

void ivfui::GLFWSceneWindow::doDrawUi()
{
    if (m_showMainMenu)
        m_mainMenu->draw();

    // Draw the input dialog if open
    if (m_inputDialog)
        m_inputDialog->draw();

    for (auto uiWindow : m_uiWindows)
        uiWindow->draw();

    m_shortcutsWindow->draw();

    // Last, so it is above the other windows
    if (!m_showMainMenu && m_menuButtonVisible)
        this->drawMenuButton();

    // Draw rubber-band selection rectangle
    if (m_boxSelecting) {
        float x0 = float(m_boxStartX),   y0 = float(m_boxStartY);
        float x1 = float(m_boxCurrentX), y1 = float(m_boxCurrentY);
        // The main viewport's list: without one, ImGui takes the current window's viewport
        ImDrawList* dl = ImGui::GetForegroundDrawList(ImGui::GetMainViewport());
        dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1),
                    IM_COL32(100, 180, 255, 200), 0.0f, 0, 1.5f);
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1),
                          IM_COL32(100, 180, 255, 30));
    }

    // Text labels of DebugDraw, projected by its last flush() in window coordinates
    for (const auto &label : renderContext()->debugDraw()->labels())
    {
        const auto &c = label.color;
        ImGui::GetForegroundDrawList(ImGui::GetMainViewport())->AddText(
            ImVec2(label.position.x, label.position.y),
            IM_COL32(int(c.r * 255.0f), int(c.g * 255.0f), int(c.b * 255.0f), int(c.a * 255.0f)),
            label.text.c_str());
    }

    GLFWWindow::doDrawUi();
    this->doUpdateUi();
}

void ivfui::GLFWSceneWindow::initializeSelectionBuffer()
{
    // Screen coordinates, matching mouse positions and doResize() (not framebuffer pixels)
    int w = 0, h = 0;
    glfwGetWindowSize(ref(), &w, &h);
    if (w > 0 && h > 0)
        m_bufferSelection->initialize(w, h);
}

bool ivfui::GLFWSceneWindow::cursorOverWindow()
{
    // Outside the content area (or in a hidden window) nothing is under the cursor; reading
    // the selection buffer there would return undefined pixels.
    if (glfwGetWindowAttrib(ref(), GLFW_HOVERED) == GLFW_FALSE)
        return false;
    int w = 0, h = 0;
    glfwGetWindowSize(ref(), &w, &h);
    return mouseX() >= 0 && mouseY() >= 0 && mouseX() < w && mouseY() < h;
}

void ivfui::GLFWSceneWindow::hoverNode(ivf::NodePtr node)
{
    // The callbacks may remove nodes or change the selection settings: the local pointers keep
    // the nodes, and m_lastNode is up to date before they run
    const auto left = std::exchange(m_lastNode, node);
    std::vector<ivf::NodePtr> groups;
    if (node)
        for (auto parent = node->parent(); parent; parent = parent->parent())
            groups.push_back(parent);
    const auto leftGroups = std::exchange(m_hoverGroups, groups);
    const auto contains = [](const std::vector<ivf::NodePtr> &nodes, const ivf::NodePtr &each) {
        return std::find(nodes.begin(), nodes.end(), each) != nodes.end();
    };

    if (left)
        this->doLeaveNode(left.get());
    for (const auto &group : leftGroups)
        if (!contains(groups, group))
            group->notifyMouseLeave(group.get());
    for (const auto &group : groups)
        if (!contains(leftGroups, group))
            group->notifyMouseEnter(group.get());
    if (node)
        this->doEnterNode(node.get());
}

void ivfui::GLFWSceneWindow::doClickNode(const ivf::NodePtr &node, ivf::MouseButton button)
{
    // All nodes before the first call: a behavior may take the node out of its group
    std::vector<ivf::NodePtr> nodes;
    for (auto each = node; each; each = each->parent())
        nodes.push_back(each);
    for (const auto &each : nodes)
        each->notifyClick(each.get(), button);
}

void ivfui::GLFWSceneWindow::updateSelection()
{
    // Render the selection buffer only when the result can have changed: after input
    // (mouse movement, buttons, resize) or a camera change. Objects moving under a still
    // cursor update their hover state on the next mouse event.
    auto &xfm = *RenderContext::currentOrFallback()->transforms();
    const bool cameraChanged = xfm.viewMatrix() != m_selectionView || xfm.projectionMatrix() != m_selectionProj;
    if (!m_selectionDirty && !cameraChanged)
        return;

    m_selectionDirty = false;
    m_selectionView = xfm.viewMatrix();
    m_selectionProj = xfm.projectionMatrix();

    const bool useBuffer = m_selectionMethod == SelectionMethod::Buffer;
    if (useBuffer)
    {
        m_selectionRendering = true;
        m_bufferSelection->begin();
        this->renderSelection(false);
    }

    // Stored in the member: doMouseButton() sends click notifications to it.
    if (!cursorOverWindow())
        m_currentNode = nullptr;
    else if (useBuffer)
        m_currentNode = sharedNode(m_bufferSelection->nodeAtPixel(mouseX(), mouseY()));
    else
        m_currentNode = sharedNode(pick(mouseX(), mouseY()).node);

    if (m_currentNode && m_currentNode == m_lastNode)
        this->doOverNode(m_currentNode.get());
    else
        hoverNode(m_currentNode);

    if (useBuffer)
    {
        m_bufferSelection->end();
        m_selectionRendering = false;
    }
}

void ivfui::GLFWSceneWindow::setSelectionMethod(SelectionMethod method)
{
    m_selectionMethod = method;
    m_selectionDirty = true;
}

ivfui::SelectionMethod ivfui::GLFWSceneWindow::selectionMethod() const
{
    return m_selectionMethod;
}

ivf::Ray ivfui::GLFWSceneWindow::cameraRay(double x, double y)
{
    // Mouse positions are in window coordinates (not framebuffer pixels on high-DPI displays)
    int w = 1, h = 1;
    glfwGetWindowSize(ref(), &w, &h);
    auto *xfm = renderContext()->transforms();
    return ivf::rayFromScreen(float(x), float(y), float(w), float(h), xfm->viewMatrix(), xfm->projectionMatrix());
}

ivf::RayHit ivfui::GLFWSceneWindow::pick(double x, double y, const ivf::PickOptions &options)
{
    // Not m_queue: its items point to nodes and meshes that may be gone since the last frame
    ivf::RenderQueue queue;
    ivf::CollectState state;
    state.world = renderContext()->transforms()->modelMatrix();
    m_scene->collect(queue, state);

    // The window's own helpers are not part of the application's scene; their lines would be
    // hit anywhere in their bounding box, and the 3D cursor is always under the mouse
    ivf::PickOptions sceneOnly = options;
    sceneOnly.skip = [this, &options](const ivf::DrawItem &item) {
        for (auto node = sharedNode(item.node); node; node = node->parent())
            if (node == m_axis || node == m_grid || node == m_cursor)
                return true;
        return options.skip && options.skip(item);
    };
    return ivf::pick(queue, cameraRay(x, y), sceneOnly);
}

void ivfui::GLFWSceneWindow::doDrawComplete()
{
    if (m_selectionEnabled)
        updateSelection();
    else
    {
        m_currentNode = nullptr;
        hoverNode(nullptr);
    }

    GLFWWindow::doDrawComplete();
}

void ivfui::GLFWSceneWindow::doChar(unsigned int codepoint)
{
    // "?" is a character, not a key: it sits on different keys in different layouts
    const bool typing = ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput;
    if (codepoint == '?' && !typing)
        this->toggleShortcuts();

    GLFWWindow::doChar(codepoint);
}

void ivfui::GLFWSceneWindow::doKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods)
{
#ifdef IVF_DEBUG
    ivf::logDebug(ivf::logStr("Key: ", key, " Scancode: ", scancode, " Action: ", action, " Mods: ", mods), "GLFWSceneWindow");
#endif

    // Built-in shortcuts (the labels in the View menu). They act on key presses only, so
    // holding a key does not flicker a toggle, and not while an ImGui text field has the
    // keyboard. Letter shortcuts need the key without Ctrl, Alt or Super, so that Ctrl+G and
    // Ctrl+R do not also toggle the grid; Shift is allowed (it locks XZ movement).
    const bool typing = ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput;
    if (action == ivf::InputAction::Press && !typing)
    {
        const bool ctrl = mods.control();
        const bool plain = !(mods.control() || mods.alt() || mods.super());

        if (plain)
        {
            switch (key)
            {
            case ivf::Key::V:
                this->showCameraWindow();
                break;
            case ivf::Key::S:
                this->showSceneInspector();
                break;
            case ivf::Key::E:
                this->showEffectInspector();
                break;
            case ivf::Key::A:
                if (m_showAxis)
                    this->disableAxis();
                else
                    this->enableAxis();
                break;
            case ivf::Key::G:
                if (m_showGrid)
                    this->disableGrid();
                else
                    this->enableGrid();
                break;
            case ivf::Key::C:
                if (this->cursorVisible())
                    this->disableCursor();
                else
                    this->enableCursor();
                break;
            case ivf::Key::H:
                if (m_camManip->headlight() != nullptr)
                    this->disableHeadlight();
                else
                    this->enableHeadlight();
                break;
            case ivf::Key::F: // Fit / frame the scene
                this->zoomToExtent();
                break;
            default:
                break;
            }
        }
        else if (ctrl)
        {
            if (key == ivf::Key::R)
                this->resetView();
            else if (key == ivf::Key::G)
                this->showGridSnapDialog();
            else if (key == ivf::Key::M)
            {
                if (m_showMainMenu)
                    this->hideMainMenu();
                else
                    this->showMainMenu();
            }
        }

        // Camera slots: Ctrl+0-9 saves, 0-9 restores (1-9 are slots 0-8, 0 is slot 9)
        if (key >= ivf::Key::Digit0 && key <= ivf::Key::Digit9 && (plain || ctrl))
        {
            const int slot = (key == ivf::Key::Digit0) ? 9 : static_cast<int>(key) - static_cast<int>(ivf::Key::Digit1);
            if (ctrl)
                m_camManip->saveStateToSlot(slot);
            else if (m_camManip->hasSlotData(slot))
                m_camManip->restoreStateFromSlot(slot);
        }
    }

    // Extensions (scene_window_extension.h) get the keys the application did not reserve
    if (!typing && !isKeyReserved(key))
        for (const auto &extension : m_extensions)
            if (extension->key(key, action, mods))
                break;

    if (mods.shift())
    {
        m_lockPosXZ = true;
    }
    else
    {
        m_lockPosXZ = false;
    }

    GLFWWindow::doKey(key, scancode, action, mods);
}

void ivfui::GLFWSceneWindow::doMousePosition(double x, double y)
{
    GLFWWindow::doMousePosition(x, y);
    m_selectionDirty = true;

    if (m_boxSelecting) {
        m_boxCurrentX = x;
        m_boxCurrentY = y;
    }

    // Only update cursor if it exists and is visible
    if (!m_cursor || !m_cursor->visible())
    {
        return;
    }

    auto vec3 = this->cameraManipulator()->computeMouseRay(static_cast<int>(x), static_cast<int>(y));

    // Compute intersection with XZ plane (ground plane at Y=0)

    if (!m_lockPosXZ)
    {
        glm::vec3 rayOrigin = this->cameraManipulator()->cameraPosition();
        glm::vec3 rayDirection = glm::normalize(vec3);
        glm::vec3 planeOrigin(0.0f, 0.0f, 0.0f); // A point on the XZ plane (Y=0)
        glm::vec3 planeNormal(0.0f, 1.0f, 0.0f); // Normal vector of the XZ plane (pointing up)

        float intersectionDistance;
        bool intersects = glm::intersectRayPlane(rayOrigin,           // Ray origin
                                                 rayDirection,        // Ray direction (should be normalized)
                                                 planeOrigin,         // Point on the plane
                                                 planeNormal,         // Plane normal (should be normalized)
                                                 intersectionDistance // Output: distance along ray to intersection
        );

        if (intersects && intersectionDistance > 0.0f) // Make sure intersection is in front of camera
        {
            // Calculate the actual intersection point
            glm::vec3 intersectionPoint = rayOrigin + rayDirection * intersectionDistance;

#ifdef IVF_DEBUG
            ivf::logDebug(std::string("Intersection found!"), "GLFWSceneWindow");
            ivf::logDebug(ivf::logStr("Distance: ", intersectionDistance), "GLFWSceneWindow");
            ivf::logDebug(ivf::logStr("Point: (", intersectionPoint.x, ", ", intersectionPoint.y, ", ", intersectionPoint.z, ")"), "GLFWSceneWindow");
#endif

            // Snap to grid
            if (m_snapToGrid && m_gridSnapValue > 0.0f)
            {
                intersectionPoint.x = round(intersectionPoint.x / m_gridSnapValue) * m_gridSnapValue;
                intersectionPoint.y = round(intersectionPoint.y / m_gridSnapValue) * m_gridSnapValue;
                intersectionPoint.z = round(intersectionPoint.z / m_gridSnapValue) * m_gridSnapValue;
            }

            m_currentIntersectionPoint = intersectionPoint;

            // Update cursor position
            if (m_cursor)
            {
                m_cursor->updatePosition(intersectionPoint);
            }

            this->onMousePosition3D(intersectionPoint.x, intersectionPoint.y, intersectionPoint.z);
        }
#ifdef IVF_DEBUG
        else
        {
            ivf::logDebug(std::string("No intersection found (ray parallel to plane or behind camera)"), "GLFWSceneWindow");
        }
#endif
    }
    else
    {
        // Lock position in XZ plane - constrain Y movement
        glm::vec3 rayOrigin = this->cameraManipulator()->cameraPosition();
        glm::vec3 rayDirection = glm::normalize(vec3);
        glm::vec3 planeOrigin = m_currentIntersectionPoint; // Use current intersection point as plane origin
        glm::vec3 planeNormal(0.0f, 0.0f, 1.0f);            // Normal vector of the YZ plane (constraining Z)

        float intersectionDistance;

        bool intersects = glm::intersectRayPlane(rayOrigin,           // Ray origin
                                                 rayDirection,        // Ray direction (should be normalized)
                                                 planeOrigin,         // Point on the plane
                                                 planeNormal,         // Plane normal (should be normalized)
                                                 intersectionDistance // Output: distance along ray to intersection
        );

        if (intersects && intersectionDistance > 0.0f)
        {
            // Calculate the actual intersection point
            glm::vec3 intersectionPoint = rayOrigin + rayDirection * intersectionDistance;

#ifdef IVF_DEBUG
            ivf::logDebug(std::string("Locked intersection found!"), "GLFWSceneWindow");
            ivf::logDebug(ivf::logStr("Distance: ", intersectionDistance), "GLFWSceneWindow");
            ivf::logDebug(ivf::logStr("Point: (", intersectionPoint.x, ", ", intersectionPoint.y, ", ", intersectionPoint.z, ")"), "GLFWSceneWindow");
#endif

            // Keep X and Z from previous position when locked
            intersectionPoint.x = m_currentIntersectionPoint.x;
            intersectionPoint.z = m_currentIntersectionPoint.z;

            if (m_snapToGrid && m_gridSnapValue > 0.0f)
            {
                intersectionPoint.x = round(intersectionPoint.x / m_gridSnapValue) * m_gridSnapValue;
                intersectionPoint.y = round(intersectionPoint.y / m_gridSnapValue) * m_gridSnapValue;
                intersectionPoint.z = round(intersectionPoint.z / m_gridSnapValue) * m_gridSnapValue;
            }

            m_currentIntersectionPoint = intersectionPoint;

            // Update cursor position
            if (m_cursor)
            {
                m_cursor->updatePosition(intersectionPoint);
            }

            this->onMousePosition3D(intersectionPoint.x, intersectionPoint.y, intersectionPoint.z);
        }
#ifdef IVF_DEBUG
        else
        {
            ivf::logDebug(std::string("No locked intersection found (ray parallel to plane or behind camera)"), "GLFWSceneWindow");
        }
#endif
    }
}

void ivfui::GLFWSceneWindow::doMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods)
{
    m_selectionDirty = true;

    // The hover result can be several frames old (selection is rendered on demand) and the
    // scene may have changed since: pick the node under the cursor again for the click.
    if (action == ivf::InputAction::Press && m_selectionEnabled && m_selectionMethod == SelectionMethod::Ray)
    {
        m_currentNode = cursorOverWindow() ? sharedNode(pick(mouseX(), mouseY()).node) : nullptr;
    }
    else if (action == ivf::InputAction::Press && m_selectionEnabled)
    {
        m_selectionRendering = true;
        m_bufferSelection->begin();
        this->renderSelection(true);
        m_currentNode = cursorOverWindow() ? sharedNode(m_bufferSelection->nodeAtPixel(mouseX(), mouseY())) : nullptr;
        m_bufferSelection->end();
        m_selectionRendering = false;
    }

    // Not the node behind a panel that is clicked
    if (const auto node = m_currentNode; node && action == ivf::InputAction::Press && !uiRenderer()->wantCaptureMouse())
        this->doClickNode(node, button);

    if (m_boxSelectEnabled && button == ivf::MouseButton::Left) {
        if (action == ivf::InputAction::Press) {
            m_boxSelecting = true;
            double cx, cy;
            glfwGetCursorPos(ref(), &cx, &cy);
            m_boxStartX = cx; m_boxStartY = cy;
            m_boxCurrentX = cx; m_boxCurrentY = cy;
        } else if (action == ivf::InputAction::Release && m_boxSelecting) {
            m_boxSelecting = false;
            double dx = m_boxCurrentX - m_boxStartX;
            double dy = m_boxCurrentY - m_boxStartY;
            if (std::sqrt(dx*dx + dy*dy) >= k_boxSelectMinDrag && m_selectionEnabled) {
                m_selectionRendering = true;
                m_bufferSelection->begin();
                this->renderSelection(true);
                auto nodes = m_bufferSelection->nodesInRegion(
                    int(m_boxStartX), int(m_boxStartY),
                    int(m_boxCurrentX), int(m_boxCurrentY));
                m_bufferSelection->end();
                m_selectionRendering = false;
                this->onBoxSelect(nodes);
            }
        }
    }

    // Drag tracking, double clicks and the onMouseButton()/onMouseDrag() callbacks
    GLFWWindow::doMouseButton(button, action, mods);
}

void ivfui::GLFWSceneWindow::onBoxSelect(std::vector<ivf::Node*> /*nodes*/)
{}

void ivfui::GLFWSceneWindow::onUpdateUi()
{}

void ivfui::GLFWSceneWindow::onUpdateEffects()
{}

void ivfui::GLFWSceneWindow::onEnterNode(ivf::Node * /*node*/)
{}

void ivfui::GLFWSceneWindow::onOverNode(ivf::Node * /*node*/)
{}

void ivfui::GLFWSceneWindow::onLeaveNode(ivf::Node * /*node*/)
{}

void ivfui::GLFWSceneWindow::onAddMenuItems(ivfui::UiMenu * /*menu*/)
{}

void ivfui::GLFWSceneWindow::onMousePosition3D(double /*x*/, double /*y*/, double /*z*/)
{}

void ivfui::GLFWSceneWindow::doEnterNode(ivf::Node *node)
{
    if (node) node->notifyMouseEnter(node);
    this->onEnterNode(node);
}

void ivfui::GLFWSceneWindow::doOverNode(ivf::Node *node)
{
    this->onOverNode(node);
}

void ivfui::GLFWSceneWindow::doLeaveNode(ivf::Node *node)
{
    if (node) node->notifyMouseLeave(node);
    this->onLeaveNode(node);
}

void ivfui::GLFWSceneWindow::doUpdateUi()
{
    this->onUpdateUi();
}

void ivfui::GLFWSceneWindow::doUpdateEffects()
{
    this->onUpdateEffects();
}

void ivfui::GLFWSceneWindow::showGridSnapDialog()
{
    m_inputDialog->openFloat(
        m_gridSnapValue,
        [this](bool accepted, const InputValue &value) {
            if (accepted)
            {
                float *floatValue = std::get<float *>(value);
                if (floatValue && *floatValue > 0.0f)
                {
                    m_gridSnapValue = *floatValue;
                }
            }
        },
        -FLT_MAX, FLT_MAX, 0.01f, 0.1f);
}
