#include <ivfui/glfw_window.h>
#include <ivf/render_context.h>

#include <ivf/gl_debug.h>
#include <ivf/image_io.h>

#undef GLAD_GL_IMPLEMENTATION
#include <glad/glad.h>

#include "glfw_error.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <filesystem>
#include <iostream>
#include <stdexcept>

// ivf::Key, ivf::MouseButton, ivf::InputAction and ivf::Modifiers use GLFW's values, so the
// callbacks convert with a cast.
static_assert(static_cast<int>(ivf::Key::A) == GLFW_KEY_A && static_cast<int>(ivf::Key::Escape) == GLFW_KEY_ESCAPE);
static_assert(static_cast<int>(ivf::Key::Keypad0) == GLFW_KEY_KP_0 && static_cast<int>(ivf::Key::Menu) == GLFW_KEY_MENU);
static_assert(static_cast<int>(ivf::Key::F25) == GLFW_KEY_F25 && static_cast<int>(ivf::Key::World2) == GLFW_KEY_WORLD_2);
static_assert(static_cast<int>(ivf::MouseButton::Middle) == GLFW_MOUSE_BUTTON_MIDDLE &&
              static_cast<int>(ivf::MouseButton::Button8) == GLFW_MOUSE_BUTTON_8);
static_assert(static_cast<int>(ivf::InputAction::Repeat) == GLFW_REPEAT && static_cast<int>(ivf::InputAction::Press) == GLFW_PRESS);
static_assert(ivf::Modifiers::Shift == GLFW_MOD_SHIFT && ivf::Modifiers::Control == GLFW_MOD_CONTROL &&
              ivf::Modifiers::Alt == GLFW_MOD_ALT && ivf::Modifiers::Super == GLFW_MOD_SUPER &&
              ivf::Modifiers::CapsLock == GLFW_MOD_CAPS_LOCK && ivf::Modifiers::NumLock == GLFW_MOD_NUM_LOCK);
#include <vector>

#include <ivf/config.h>
#include <ivf/logger.h>
#include <ivfui/glfw_window.h>
#include <ivf/shader_manager.h>

#include <imgui.h>


namespace {

// Value of an environment variable, or nullptr if unset or empty.
const char *envValue(const char *name)
{
    const char *value = std::getenv(name);
    return (value != nullptr && *value != '\0') ? value : nullptr;
}

// True if the environment variable is set to something other than "0".
bool envFlag(const char *name)
{
    const char *value = envValue(name);
    return value != nullptr && std::string_view(value) != "0";
}

// OpenGL debug context: on in debug builds, IVF2_GL_DEBUG=1/0 forces it on/off.
bool debugContextRequested()
{
    if (const char *value = envValue("IVF2_GL_DEBUG"))
        return std::string_view(value) != "0";
#ifndef NDEBUG
    return true;
#else
    return false;
#endif
}

bool g_createHidden = false; // GLFWWindow::setCreateHidden()

int g_windowCount = 0; // numbers IVF2_SCREENSHOT files when there are several windows

} // namespace

using namespace std;
using namespace ivfui;

std::shared_ptr<GLFWWindow> GLFWWindow::create(int width, int height, const std::string &title, GLFWmonitor *monitor,
                                               GLFWwindow *shared)
{
    return GLFWWindowPtr(new GLFWWindow(width, height, title, monitor, shared));
}

GLFWWindow::GLFWWindow(int width, int height, const std::string &title, GLFWmonitor *monitor, GLFWwindow *shared)
    : m_width(width), m_height(height), m_title(title), m_mouseX(-1), m_mouseY(-1), m_shiftDown(false), m_ctrlDown(false),
      m_altDown(false), m_escQuit(true), m_enabled(true), m_runSetup(true), m_closeNotified(false),
      m_t0(0.0), m_t1(0.0), m_frameTime(0.0), m_lastFrameTime(0.0), m_frameCount(0), m_lastError(0), m_scrollX(0.0),
      m_scrollY(0.0), m_prevMouseX(-1.0), m_prevMouseY(-1.0), m_isDragging(false), m_lastClickTime(-1.0)
{
    // Core profile; the version is chosen below (stock shaders need GLSL 4.00).
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    // Forward compatibility only where required (macOS core profiles). Elsewhere it would
    // make glLineWidth() reject widths above 1 (see RenderContext::wideLinesSupported()).
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#else
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_FALSE);
#endif
    const bool debugContext = debugContextRequested();
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, debugContext ? GLFW_TRUE : GLFW_FALSE);

    // Automation for scripted runs and CI (see class documentation)
    m_hidden = g_createHidden || envFlag("IVF2_HIDE_WINDOWS");
    if (const char *frames = envValue("IVF2_EXIT_AFTER_FRAMES"))
        m_autoExitFrames = std::max(0, std::atoi(frames));
    if (const char *shot = envValue("IVF2_SCREENSHOT"))
    {
        std::filesystem::path path(shot);
        if (g_windowCount > 0) // second and later windows: name_2.png, name_3.png, ...
            path = path.parent_path() /
                   (path.stem().string() + "_" + std::to_string(g_windowCount + 1) + path.extension().string());
        m_autoScreenshot = path.string();
    }
    if (const char *ui = envValue("IVF2_SCREENSHOT_UI"))
        m_autoScreenshotUi = std::string_view(ui) != "0";
    m_traceInput = envFlag("IVF2_TRACE_INPUT");
    if (const char *step = envValue("IVF2_FIXED_TIMESTEP"))
        setFixedTimeStep(std::atof(step));
    ++g_windowCount;
    if (m_hidden)
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

#ifdef __EMSCRIPTEN__
    // The page's canvas with a WebGL 2 context (OpenGL ES 3.0); the version hints don't apply.
    // Scale to monitor: the drawing buffer gets device pixels (devicePixelRatio times the CSS
    // size), so high-DPI screens are sharp; window and mouse coordinates stay in CSS pixels,
    // as on macOS Retina displays.
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    m_window = glfwCreateWindow(width, height, title.c_str(), monitor, shared);
#else
    // Request the newest OpenGL first: drivers return exactly the requested version, and
    // 4.3+ provides debug output (and compute shaders). macOS supports at most 4.1.
    constexpr int versions[][2] = {{4, 6}, {4, 3}, {4, 1}};
    for (const auto &version : versions)
    {
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, version[0]);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, version[1]);
        m_window = glfwCreateWindow(width, height, title.c_str(), monitor, shared);
        if (m_window)
            break;
    }
#endif
    glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE); // don't leak the hint to other windows

    if (!m_window)
    {
        const std::string message = "Could not create the window '" + title + "'" + detail::glfwErrorSuffix();
        ivf::logError(message, "GLFWWindow");
        throw std::runtime_error(message);
    }

    this->makeCurrent();

    // Every GL context gets its own ivf RenderContext, which also loads the GL functions.
    m_renderContext = ivf::RenderContext::create(reinterpret_cast<ivf::GLLoadProc>(glfwGetProcAddress));
    if (!m_renderContext)
    {
        // The destructor does not run for a constructor that throws
        glfwDestroyWindow(m_window);
        m_window = nullptr;
        const std::string message = "Could not load the OpenGL functions for the window '" + title + "'";
        ivf::logError(message, "GLFWWindow");
        throw std::runtime_error(message);
    }
    m_renderContext->makeCurrent();

    // Route driver messages (errors, undefined behaviour, performance hints) to the Logger.
    if (debugContext && !ivf::RenderContext::isGles() && !ivf::enableGLDebugOutput())
        ivf::logInfo("OpenGL debug output not available (requires OpenGL 4.3)", "GLFWWindow");

    m_uiRenderer = UiRenderer::create(m_window);
}

GLFWWindow::~GLFWWindow()
{
    this->destroy();
}

void GLFWWindow::makeCurrent()
{
    if (m_window)
    {
        if (glfwGetCurrentContext() != m_window)
            glfwMakeContextCurrent(m_window);

#ifndef __EMSCRIPTEN__ // in a browser the page's repaints pace the frames
        // Exports render as fast as possible instead of at the display refresh rate
        // and so does the startup screen, which draws between the setup's log messages
        const int interval = (m_exporting || m_startupRunning) ? 0 : 1;
        if (interval != m_swapInterval)
        {
            glfwSwapInterval(interval);
            m_swapInterval = interval;
        }
#endif
    }

    if (m_renderContext)
        m_renderContext->makeCurrent();

    if (m_uiRenderer)
        m_uiRenderer->makeCurrent();
}

bool GLFWWindow::isClosing() const
{
    if (m_window)
        return glfwWindowShouldClose(m_window);
    else
        return true;
}

void GLFWWindow::close()
{
    glfwSetWindowShouldClose(m_window, GLFW_TRUE);

    // Closed while setup runs: onClose() follows when setup has finished (draw())
    if (!m_closeNotified && !m_startupRunning)
    {
        m_closeNotified = true;
        doClose();
    }
}

void GLFWWindow::swapBuffers()
{
    if (m_window)
        glfwSwapBuffers(m_window);
}

void GLFWWindow::destroy()
{
    if (m_window)
    {
        // Release ImGui and ivf resources while this window's GL context is still current.
        this->makeCurrent();

        if (m_uiRenderer)
            m_uiRenderer->shutdown();

        m_renderContext.reset();

        glfwDestroyWindow(m_window);
        m_window = nullptr;
    }
}

GLFWwindow *GLFWWindow::ref()
{
    return m_window;
}

ivf::MouseButton GLFWWindow::mouseButton() const
{
    return m_mouseButton;
}

ivf::InputAction GLFWWindow::mouseAction() const
{
    return m_mouseAction;
}

ivf::Modifiers GLFWWindow::mouseMods() const
{
    return m_mouseMods;
}

int GLFWWindow::mouseX() const
{
    return m_mouseX;
}

int GLFWWindow::mouseY() const
{
    return m_mouseY;
}

bool GLFWWindow::isAnyMouseButtonDown() const
{
    return ((m_mouseButton == ivf::MouseButton::Left) || (m_mouseButton == ivf::MouseButton::Right) ||
            (m_mouseButton == ivf::MouseButton::Middle)) &&
           (m_mouseAction == ivf::InputAction::Press);
}

bool GLFWWindow::isShiftDown() const
{
    return m_shiftDown;
}

bool GLFWWindow::isCtrlDown() const
{
    return m_ctrlDown;
}

bool GLFWWindow::isAltDown() const
{
    return m_altDown;
}

bool GLFWWindow::useEscQuit() const
{
    return m_escQuit;
}

void GLFWWindow::setUseEscQuit(bool flag)
{
    m_escQuit = flag;
}

int GLFWWindow::width()
{
    if (m_window)
    {
        glfwGetFramebufferSize(m_window, &m_width, &m_height);
        return m_width;
    }
    else
        return -1;
}

int GLFWWindow::height()
{
    if (m_window)
    {
        glfwGetFramebufferSize(m_window, &m_width, &m_height);
        return m_height;
    }
    else
        return -1;
}

void GLFWWindow::setSize(int width, int height)
{
    if (!m_window || width <= 0 || height <= 0)
        return;
    glfwSetWindowSize(m_window, width, height);
    // The size callback is installed only for windows of the application, and comes later on some
    // systems: resize the render targets now. Before setup, setup itself does it.
    if (!m_runSetup)
    {
        int windowWidth = 0, windowHeight = 0;
        glfwGetWindowSize(m_window, &windowWidth, &windowHeight);
        this->makeCurrent();
        this->doResize(windowWidth, windowHeight);
    }
}

void GLFWWindow::getSize(int &width, int &height)
{
    if (m_window)
    {
        glfwGetFramebufferSize(m_window, &m_width, &m_height);
        width = m_width;
        height = m_height;
    }
    else
    {
        width = -1;
        height = -1;
    }
}

void GLFWWindow::setWindowIcon(const std::string &filename)
{
    GLFWimage images[1];
    images[0].pixels = ivf::loadImage(filename.c_str(), &images[0].width, &images[0].height, nullptr, 4); // rgba
    if (!images[0].pixels)
    {
        ivf::logError("Could not load window icon: " + filename, "GLFWWindow");
        return;
    }
    glfwSetWindowIcon(m_window, 1, images);
    ivf::freeImage(images[0].pixels);
}

void GLFWWindow::maximize()
{
    // Maximizing would show a window created hidden (IVF2_HIDE_WINDOWS).
    if (!m_hidden)
        glfwMaximizeWindow(m_window);
}

void GLFWWindow::setCreateHidden(bool hidden)
{
    g_createHidden = hidden;
}

bool GLFWWindow::createHidden()
{
    return g_createHidden;
}

void GLFWWindow::show()
{
    // Unattended runs (IVF2_HIDE_WINDOWS) keep their windows hidden
    if (!m_window || envFlag("IVF2_HIDE_WINDOWS"))
        return;
    m_hidden = false;
    glfwShowWindow(m_window);
}

void GLFWWindow::hide()
{
    if (!m_window)
        return;
    m_hidden = true;
    glfwHideWindow(m_window);
}

bool GLFWWindow::isHidden() const
{
    return m_hidden;
}

void GLFWWindow::enable()
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_enabled = true;
}

void GLFWWindow::disable()
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_enabled = false;
}

bool GLFWWindow::isEnabled() const
{
    return m_enabled;
}

void GLFWWindow::draw()
{
    // Make sure only a single thread is drawing

    const std::lock_guard<std::mutex> lock(m_mutex);

    // Known to renderToImage(), which draws a frame itself (reset on every way out)

    struct DrawingScope {
        bool &drawing;
        explicit DrawingScope(bool &flag) : drawing(flag) { drawing = true; }
        ~DrawingScope() { drawing = false; }
    } drawingScope(m_drawing);

    // Make this window the current context

    this->makeCurrent();

    // Framebuffer pixels per window unit (high-DPI displays): overlays lay out in window units
    if (m_renderContext)
    {
        int windowWidth = 0, windowHeight = 0, fbWidth = 0, fbHeight = 0;
        glfwGetWindowSize(m_window, &windowWidth, &windowHeight);
        glfwGetFramebufferSize(m_window, &fbWidth, &fbHeight);
        if (windowWidth > 0 && fbWidth > 0)
            m_renderContext->setPixelRatio(static_cast<float>(fbWidth) / static_cast<float>(windowWidth));
    }

    // IVF2_SCREENSHOT: capture the last frame before IVF2_EXIT_AFTER_FRAMES closes the window
    if (!m_autoScreenshot.empty() && m_autoExitFrames > 0 && m_drawnFrames == m_autoExitFrames - 1)
        this->saveScreenshot(m_autoScreenshot, m_autoScreenshotUi);

    // Setup done, the startup screen stays for the delay (setStartupDelay()); a click or key
    // press ends it earlier (drawStartupFrame())
    if (m_startupScreen && m_startupScreen->ready())
    {
        if (!m_startupScreen->readyElapsed(glfwGetTime()) && !this->isClosing())
        {
            this->drawStartupFrame();
            return;
        }
        this->endStartupHold();
    }

    // Frame time: wall-clock delta since the previous draw(), or the fixed step
    // when exporting frames, so animation is deterministic and independent of
    // how long a frame takes to render.
    double now = glfwGetTime();
    if (m_exportPending)
    {
        // First exported frame: switch to fixed steps at the requested time
        m_exportPending = false;
        m_exporting = true;
        m_previousFixedTimeStep = m_fixedTimeStep;
        const double step = 1.0 / m_recordFps;
        m_simTime = m_exportStartTime >= 0.0 ? m_exportStartTime : m_simTime + step;
        m_fixedTimeStep = step;
        m_fixedStepStarted = true;
        m_frameTime = step;
        this->onFrameExportStarted();
    }
    else if (m_fixedTimeStep > 0.0)
    {
        // The frame that switched to fixed steps keeps its time; later frames advance
        if (m_fixedStepStarted)
            m_simTime += m_fixedTimeStep;
        m_fixedStepStarted = true;
        m_frameTime = m_fixedTimeStep;
    }
    else
    {
        if (m_lastFrameTime > 0.0)
            m_frameTime = now - m_lastFrameTime;
        m_simTime = now - m_timeOffset;
    }
    m_lastFrameTime = now;

    auto result = 0;

    // A failed setup: the startup screen shows why until the user quits
    if (m_startupScreen && m_startupScreen->failed())
    {
        if (!m_autoScreenshot.empty() && m_autoExitFrames > 0 && m_drawnFrames == m_autoExitFrames - 1)
            this->saveScreenshot(m_autoScreenshot, true);
        this->drawStartupFrame();
        if (m_autoExitFrames > 0 && ++m_drawnFrames >= m_autoExitFrames)
            this->close();
        return;
    }

    if (m_runSetup)
    {
        // Run window setup routine, with the startup screen showing its log messages

        this->beginStartupScreen();
        result = this->doSetup();
        this->endStartupScreen(result);

        setError(result);
        if (result != 0)
        {
            // Setup failed (the reason is logged): don't update or draw, since
            // onUpdate()/onDraw() may use objects onSetup() did not create. The startup
            // screen stays with the error; without it the window closes.
            m_runSetup = false;
            if (m_startupScreen && !this->isClosing())
                this->drawStartupFrame();
            else
                this->close(); // also notifies a close requested during setup
            return;
        }

        // Closed during setup: notify now that the application is set up
        if (this->isClosing() && !m_closeNotified)
            this->close();

        // If maximized called we need to do a resize

        glfwGetWindowSize(m_window, &m_width, &m_height);
        this->doResize(m_width, m_height);

        // Only run setup once.

        m_runSetup = false;
    }

    // Update scene graph here

    this->doUpdate();

    // Create user interfacee

    const double traceUiStart = glfwGetTime();
    m_uiRenderer->beginFrame();
    this->doDrawUi();
    const bool uiWantsMouse = m_uiRenderer->wantCaptureMouse();
    const bool uiWantsKeyboard = m_uiRenderer->wantCaptureKeyboard();
    if (!uiWantsMouse && !uiWantsKeyboard)
        this->doUpdateOtherUi();
    m_uiRenderer->endFrame();
    const double traceDrawStart = glfwGetTime();

    // Render scene

    this->beginGpuTimer();

    if (m_enabled && (result == 0))
    {
        if (auto shaderMgr = ivf::RenderContext::currentOrFallback()->shaders(); shaderMgr->currentProgram())
            shaderMgr->apply();
        this->doDraw();
    }

    // Capture the scene without the interface (before the back buffer is swapped)

    this->captureFrames(false);

    // Render user interfaec

    m_uiRenderer->draw();

    // Tell derived class to do any final rendering

    this->doDrawComplete();

    this->endGpuTimer();

    // Capture with the interface

    this->captureFrames(true);

    // Window/viewport handling

    ImGuiIO &io = ImGui::GetIO();
    (void)io;

    const double traceViewportStart = glfwGetTime();
    if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
    {
        GLFWwindow *backup_current_context = glfwGetCurrentContext();
        ImGui::UpdatePlatformWindows();
        ImGui::RenderPlatformWindowsDefault();
        glfwMakeContextCurrent(backup_current_context);
    }

    // Swap buffers

    const double traceSwapStart = glfwGetTime();
    this->swapBuffers();

    // IVF2_TRACE_INPUT: per-frame report while a mouse button is held
    if (m_traceInput)
    {
        const bool left = glfwGetMouseButton(m_window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        const bool right = glfwGetMouseButton(m_window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        const bool middle = glfwGetMouseButton(m_window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
        if (left || right || middle)
        {
            const double end = glfwGetTime();
            auto ms = [](double seconds) { return std::to_string(int(seconds * 1000.0 + 0.5)); };
            double cx = 0.0, cy = 0.0;
            glfwGetCursorPos(m_window, &cx, &cy);
            ivf::logInfo(std::string("frame ") + std::to_string(m_drawnFrames) + (left ? " L" : "") +
                             (right ? " R" : "") + (middle ? " M" : "") + " +" + ms(end - m_tracePressTime) +
                             "ms | cursor moved " + std::to_string(int(cx - m_tracePressX)) + "," +
                             std::to_string(int(cy - m_tracePressY)) + " | camera " + (uiWantsMouse || uiWantsKeyboard ? "BLOCKED" : "active") +
                             " (ui mouse " + (uiWantsMouse ? "1" : "0") + ", keyboard " +
                             (uiWantsKeyboard ? "1" : "0") + ") | ui " + ms(traceDrawStart - traceUiStart) +
                             " draw " + ms(traceViewportStart - traceDrawStart) + " viewports " +
                             ms(traceSwapStart - traceViewportStart) + " swap " + ms(end - traceSwapStart) +
                             " ms",
                         "InputTrace");
        }
    }

    // IVF2_EXIT_AFTER_FRAMES
    ++m_drawnFrames;
    if (m_autoExitFrames > 0 && m_drawnFrames >= m_autoExitFrames)
        this->close();

    // An export with a frame count ends after its last frame
    if (m_exporting && m_exportFrameCount > 0 && m_recordedFrames >= m_exportFrameCount)
    {
        bool closeWhenDone = m_exportCloseWhenDone;
        this->finishExport();
        if (closeWhenDone)
            this->close();
    }
}

void GLFWWindow::setStartupScreen(bool enabled)
{
    m_startupScreenEnabled = enabled;
}

bool GLFWWindow::startupScreen() const
{
    return m_startupScreenEnabled;
}

void GLFWWindow::setStartupDelay(double seconds)
{
    m_startupDelay = std::max(seconds, 0.0);
}

double GLFWWindow::startupDelay() const
{
    if (const char *env = envValue("IVF2_STARTUP_DELAY"))
        return std::max(std::atof(env), 0.0);
    return m_startupDelay;
}

bool GLFWWindow::inStartup() const
{
    return m_startupRunning || m_startupScreen != nullptr;
}

void GLFWWindow::endStartupHold()
{
    if (!m_startupScreen || !m_startupScreen->ready())
        return;

    // Time stood still: the scene's clock continues from the end of setup
    const double held = glfwGetTime() - m_startupHoldStart;
    m_timeOffset += held;
    if (m_lastFrameTime > 0.0)
        m_lastFrameTime += held;
    m_startupScreen.reset();
}

void GLFWWindow::beginStartupScreen()
{
#ifdef __EMSCRIPTEN__
    // The browser shows nothing until control returns to it, so a screen drawn during setup
    // would never appear; the page has its own loading text.
    return;
#else
    // IVF2_STARTUP_SCREEN=0 turns it off, =1 shows it also in unattended runs (testing)
    const char *env = envValue("IVF2_STARTUP_SCREEN");
    const bool forced = env != nullptr && std::string_view(env) == "1";
    if (env != nullptr && std::string_view(env) == "0")
        return;
    if (!m_uiRenderer || (!forced && (!m_startupScreenEnabled || m_hidden || m_autoExitFrames > 0)))
        return;

    m_startupScreen = StartupScreen::create();
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    m_startupScreen->setFooter(std::string("ivf2 ") + IVF2_VERSION_STRING + "  \xC2\xB7  OpenGL " +
                               std::to_string(major) + "." + std::to_string(minor));

    m_startupThread = std::this_thread::get_id();
    m_startupRunning = true;
    this->makeCurrent(); // no vsync while the screen draws between messages

    m_startupSink = ivf::Logger::instance()->addSink(
        [this](ivf::LogLevel level, const std::string &message, const std::string & /*context*/) {
            if (level == ivf::LogLevel::Debug || level == ivf::LogLevel::None || !m_startupScreen)
                return;
            const auto lineLevel = level == ivf::LogLevel::Error     ? StartupScreen::Level::Error
                                   : level == ivf::LogLevel::Warning ? StartupScreen::Level::Warning
                                                                     : StartupScreen::Level::Info;
            m_startupScreen->add(lineLevel, message);

            // Redraw from the setup's own thread, at most every 10 ms (messages come in bursts)
            if (m_startupRunning && !m_startupDrawing && std::this_thread::get_id() == m_startupThread &&
                glfwGetTime() - m_startupLastDraw >= 0.01)
                this->drawStartupFrame();
        });

    this->drawStartupFrame(); // the screen at once, before anything is loaded
#endif
}

void GLFWWindow::endStartupScreen(int result)
{
    if (!m_startupScreen)
        return;

    ivf::Logger::instance()->removeSink(m_startupSink);
    m_startupSink = 0;
    m_startupRunning = false;
    this->makeCurrent(); // vsync again

    // Turned off during setup (e.g. for an unattended run): a failure closes the window
    const char *env = envValue("IVF2_STARTUP_SCREEN");
    const bool forced = env != nullptr && std::string_view(env) == "1";
    if (result != 0 && (m_startupScreenEnabled || forced))
        m_startupScreen->setFailed(result);
    else if (result == 0 && startupDelay() > 0.0)
    {
        m_startupHoldStart = glfwGetTime();
        m_startupScreen->setReady(m_startupHoldStart, startupDelay());
    }
    else
        m_startupScreen.reset();
}

void GLFWWindow::drawStartupFrame()
{
    if (!m_startupScreen || !m_uiRenderer || m_startupDrawing)
        return;
    m_startupDrawing = true;

    // During setup nobody else polls: keep the window responsive. Input is not passed to the
    // application (inStartup()); other windows' callbacks may switch the context, so this
    // window's is made current again.
    if (m_startupRunning)
        glfwPollEvents();
    this->makeCurrent();

    // Setup may be in the middle of anything: keep the state it relies on (ImGui's renderer
    // restores programs, textures, vertex arrays, blending and the viewport itself)
    GLint drawFbo = 0, readFbo = 0;
    GLfloat clearColor[4]{};
    GLboolean colorMask[4]{};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clearColor);
    glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);

    int width = 0, height = 0;
    glfwGetFramebufferSize(m_window, &width, &height);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const ImVec4 bg = StartupScreen::backgroundColor();
    glClearColor(bg.x, bg.y, bg.z, bg.w);
    glClear(GL_COLOR_BUFFER_BIT);

    m_uiRenderer->beginFrame();
    const StartupScreen::Action action = m_startupScreen->draw(glfwGetTime(), m_uiRenderer->monoFont());
    m_uiRenderer->endFrame();
    m_uiRenderer->draw();
    if (!m_startupRunning)
        this->captureFrames(true); // IVF2_SCREENSHOT of the error screen

    if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
    {
        ImGui::UpdatePlatformWindows();
        ImGui::RenderPlatformWindowsDefault();
        this->makeCurrent();
    }
    this->swapBuffers();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFbo));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(readFbo));
    glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
    glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
    if (scissor)
        glEnable(GL_SCISSOR_TEST);

    m_startupLastDraw = glfwGetTime();
    m_startupDrawing = false;

    if (action == StartupScreen::Action::Quit)
        this->close();
    else if (action == StartupScreen::Action::Continue)
        this->endStartupHold();
}

void ivfui::GLFWWindow::drawScene()
{
    this->doDraw();
}

void ivfui::GLFWWindow::scaleAllSizes(double scale)
{
    m_uiRenderer->scaleAllSizes(float(scale));
}

void GLFWWindow::doKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods)
{
    m_shiftDown = false;
    m_ctrlDown = false;
    m_altDown = false;

    if (glfwGetKey(m_window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        m_shiftDown = true;

    if (glfwGetKey(m_window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS)
        m_ctrlDown = true;

    if (glfwGetKey(m_window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS)
        m_altDown = true;

    onKey(key, scancode, action, mods);
}

void GLFWWindow::doChar(unsigned int codepoint)
{
    onChar(codepoint);
}

void GLFWWindow::onChar(unsigned int /*codepoint*/)
{}

void GLFWWindow::doMousePosition(double x, double y)
{
    double dx = (m_prevMouseX >= 0.0) ? x - m_prevMouseX : 0.0;
    double dy = (m_prevMouseY >= 0.0) ? y - m_prevMouseY : 0.0;
    m_prevMouseX = x;
    m_prevMouseY = y;

    m_mouseX = int(x);
    m_mouseY = int(y);
    onMousePosition(x, y);

    if (m_isDragging && (dx != 0.0 || dy != 0.0))
        onMouseDrag(x, y, dx, dy, m_mouseButton);
}

void GLFWWindow::doMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods)
{
    if (m_traceInput)
    {
        if (action == ivf::InputAction::Press)
        {
            m_tracePressTime = glfwGetTime();
            glfwGetCursorPos(m_window, &m_tracePressX, &m_tracePressY);
        }
        ivf::logInfo(std::string("button ") + std::to_string(static_cast<int>(button)) + (action == ivf::InputAction::Press ? " press" : " release") +
                         " (frame " + std::to_string(m_drawnFrames) + ")",
                     "InputTrace");
    }

    m_mouseButton = button;
    m_mouseAction = action;
    m_mouseMods = mods;

    if (action == ivf::InputAction::Press) {
        m_isDragging = true;

        double now = glfwGetTime();
        if (button == m_lastClickButton && (now - m_lastClickTime) <= k_doubleClickInterval)
            onDoubleClick(button, mods);
        m_lastClickTime = now;
        m_lastClickButton = button;
    } else if (action == ivf::InputAction::Release) {
        m_isDragging = false;
    }

    onMouseButton(button, action, mods);
}

void GLFWWindow::doResize(int width, int height)
{
    onResize(width, height);
}

void ivfui::GLFWWindow::doUpdate()
{
    onUpdate();
}

void GLFWWindow::doClose()
{
    onClose();
}

int ivfui::GLFWWindow::lastError() const
{
    return m_lastError;
}

void GLFWWindow::doDraw()
{
    int width, height;

    this->getSize(width, height);

    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    m_t0 = glfwGetTime();
    onDraw();
    m_t1 = glfwGetTime();
    m_frameCount++;
}

void ivfui::GLFWWindow::doDrawUi()
{
    onDrawUi();
}

void ivfui::GLFWWindow::doDrawComplete()
{
    onDrawComplete();
}

void ivfui::GLFWWindow::doUpdateOtherUi()
{
    onUpdateOtherUi();
}

void ivfui::GLFWWindow::doPreSetup()
{}

void ivfui::GLFWWindow::setError(int error)
{
    m_lastError = error;
}

double ivfui::GLFWWindow::frameTime() const
{
    return m_frameTime;
}

double ivfui::GLFWWindow::gpuFrameTime() const
{
    return m_gpuFrameTime;
}

void ivfui::GLFWWindow::beginGpuTimer()
{
    // OpenGL ES 3 / WebGL 2 have no GL_TIME_ELAPSED queries (only a rarely exposed extension)
    if (ivf::RenderContext::isGles())
        return;

    // Query objects are freed with the context
    if (m_gpuQueries[0] == 0)
        glGenQueries(k_gpuQueryCount, m_gpuQueries);

    // Collect finished results without waiting for the GPU
    for (int i = 0; i < k_gpuQueryCount; i++)
    {
        if (!m_gpuQueryPending[i])
            continue;

        GLint available = 0;
        glGetQueryObjectiv(m_gpuQueries[i], GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available)
            continue;

        GLuint64 elapsed = 0;
        glGetQueryObjectui64v(m_gpuQueries[i], GL_QUERY_RESULT, &elapsed);
        m_gpuQueryPending[i] = false;

        const double seconds = double(elapsed) * 1e-9;
        m_gpuFrameTime = (m_gpuFrameTime > 0.0) ? 0.9 * m_gpuFrameTime + 0.1 * seconds : seconds;
    }

    // All queries still in flight: skip timing this frame rather than stall
    m_gpuTimerRunning = !m_gpuQueryPending[m_gpuQueryIndex];
    if (m_gpuTimerRunning)
        glBeginQuery(GL_TIME_ELAPSED, m_gpuQueries[m_gpuQueryIndex]);
}

void ivfui::GLFWWindow::endGpuTimer()
{
    if (!m_gpuTimerRunning)
        return;

    glEndQuery(GL_TIME_ELAPSED);
    m_gpuQueryPending[m_gpuQueryIndex] = true;
    m_gpuQueryIndex = (m_gpuQueryIndex + 1) % k_gpuQueryCount;
    m_gpuTimerRunning = false;
}

int ivfui::GLFWWindow::frameCount() const
{
    return m_frameCount;
}

double ivfui::GLFWWindow::elapsedTime() const
{
    return m_simTime;
}

void GLFWWindow::setFixedTimeStep(double dt)
{
    dt = std::max(dt, 0.0);
    if (dt == m_fixedTimeStep)
        return;

    if (dt == 0.0)
    {
        // Continue real time from the current simulation time
        m_timeOffset = glfwGetTime() - m_simTime;
    }
    else if (m_fixedTimeStep == 0.0)
    {
        m_fixedStepStarted = false;
    }
    m_fixedTimeStep = dt;
}

void ivfui::GLFWWindow::clearError()
{
    m_lastError = 0;
}

int GLFWWindow::doSetup()
{
    // Run pre-setup routine
    this->doPreSetup();
    auto retval = onSetup();
    // Run post-setup routine
    this->doPostSetup();

    return retval;
}

void ivfui::GLFWWindow::doPostSetup()
{}

void GLFWWindow::onKey(ivf::Key /*key*/, int /*scancode*/, ivf::InputAction /*action*/, ivf::Modifiers /*mods*/)
{}

void GLFWWindow::onMousePosition(double /*x*/, double /*y*/)
{}

void GLFWWindow::onMouseButton(ivf::MouseButton /*button*/, ivf::InputAction /*action*/, ivf::Modifiers /*mods*/)
{}

void GLFWWindow::onResize(int /*width*/, int /*height*/)
{}

void ivfui::GLFWWindow::onUpdate()
{}

void GLFWWindow::onClose()
{}

void GLFWWindow::onDraw()
{
    glClear(GL_COLOR_BUFFER_BIT);
}

void ivfui::GLFWWindow::onDrawUi()
{}

void ivfui::GLFWWindow::onDrawComplete()
{}

void ivfui::GLFWWindow::onUpdateOtherUi()
{}

void GLFWWindow::doScroll(double xoffset, double yoffset)
{
    m_scrollX = xoffset;
    m_scrollY = yoffset;
    onScroll(xoffset, yoffset);
}

void ivfui::GLFWWindow::onScroll(double /*xoffset*/, double /*yoffset*/)
{}

void ivfui::GLFWWindow::onMouseDrag(double /*x*/, double /*y*/, double /*dx*/, double /*dy*/, ivf::MouseButton /*button*/)
{}

void ivfui::GLFWWindow::onDoubleClick(ivf::MouseButton /*button*/, ivf::Modifiers /*mods*/)
{}

int GLFWWindow::onSetup()
{
    return 0;
}

namespace {

std::string framePath(const std::string &directory, int index)
{
    char name[32];
    std::snprintf(name, sizeof(name), "frame_%06d.png", index);
    return (std::filesystem::path(directory) / name).string();
}

bool ensureDirectory(const std::string &directory)
{
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec)
        ivf::logError("Could not create directory " + directory + ": " + ec.message(), "GLFWWindow");
    return !ec;
}

} // namespace

std::vector<unsigned char> GLFWWindow::readFramePixels(int &width, int &height)
{
    getSize(width, height);
    if (width <= 0 || height <= 0)
        return {};

    // Read the finished frame from the back buffer, before it is swapped
    std::vector<unsigned char> pixels(size_t(width) * height * 3);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    return pixels;
}

void GLFWWindow::captureFrames(bool uiDrawn)
{
    if (m_imageRequest && m_imageIncludeUi == uiDrawn)
    {
        int imageWidth = 0, imageHeight = 0;
        const auto bottomUp = readFramePixels(imageWidth, imageHeight);
        if (!bottomUp.empty())
        {
            // OpenGL's first row is the bottom one, images start at the top
            const size_t stride = size_t(imageWidth) * 3;
            m_imageRequest->width = imageWidth;
            m_imageRequest->height = imageHeight;
            m_imageRequest->pixels.resize(bottomUp.size());
            for (size_t row = 0; row < size_t(imageHeight); ++row)
                std::copy_n(bottomUp.data() + (size_t(imageHeight) - 1 - row) * stride, stride,
                            m_imageRequest->pixels.data() + row * stride);
        }
        m_imageRequest = nullptr;
    }

    const bool screenshot = !m_screenshotPath.empty() && m_screenshotIncludeUi == uiDrawn;

    // Number of sequence frames this rendered frame stands for
    int copies = 0;
    if (m_exporting && m_recordIncludeUi == uiDrawn)
    {
        copies = 1;
    }
    else if (m_recording && m_recordIncludeUi == uiDrawn)
    {
        // Real time: repeat the frame when rendering is slower than the capture rate
        const double interval = 1.0 / m_recordFps;
        m_recordAccum += m_frameTime;
        while (m_recordAccum >= interval)
        {
            ++copies;
            m_recordAccum -= interval;
        }
    }

    if (!screenshot && copies == 0)
        return;

    int width, height;
    auto pixels = readFramePixels(width, height);
    if (pixels.empty())
        return;

    if (!m_frameWriter)
        m_frameWriter = std::make_unique<FrameWriter>();

    if (screenshot)
    {
        m_frameWriter->write(m_screenshotPath, width, height, copies > 0 ? pixels : std::move(pixels));
        m_screenshotPath.clear();
    }

    for (int i = 0; i < copies; ++i)
    {
        auto frame = (i + 1 < copies) ? pixels : std::move(pixels);
        m_frameWriter->write(framePath(m_recordPath, m_recordFrameIdx++), width, height, std::move(frame));
        ++m_recordedFrames;
    }
}

void GLFWWindow::saveScreenshot(const std::string &path, bool includeUi)
{
    m_screenshotPath = path;
    m_screenshotIncludeUi = includeUi;
}

ivf::Result<FrameImage> GLFWWindow::renderToImage(bool includeUi)
{
    if (!m_window)
        return ivf::makeError(ivf::ErrorCode::InvalidArgument, "renderToImage(): the window is destroyed", "GLFWWindow");
    if (m_drawing)
        return ivf::makeError(ivf::ErrorCode::InvalidArgument,
                              "renderToImage() cannot be called while the window draws (from onUpdate(), onDraw(), "
                              "onSetup(), ...); use saveScreenshot() there",
                              "GLFWWindow");

    this->makeCurrent();
    if (m_startupScreen && m_startupScreen->ready())
        this->endStartupHold();

    FrameImage image;
    m_imageRequest = &image;
    m_imageIncludeUi = includeUi;
    try
    {
        this->draw();
    }
    catch (...) // from the application's event functions
    {
        m_imageRequest = nullptr;
        throw;
    }
    m_imageRequest = nullptr;

    if (image.pixels.empty())
        return ivf::makeError(ivf::ErrorCode::Unknown,
                              m_lastError != 0 ? "renderToImage(): the window's setup failed"
                                               : "renderToImage(): no frame was drawn (empty window)",
                              "GLFWWindow");
    return image;
}

void GLFWWindow::startRecording(const std::string &directory, int fps, int startFrame, bool includeUi)
{
    stopRecording();
    if (!ensureDirectory(directory))
        return;

    m_recordPath = directory;
    m_recordFps = std::max(fps, 1);
    m_recordFrameIdx = startFrame;
    m_recordedFrames = 0;
    m_recordIncludeUi = includeUi;
    m_recordAccum = 1.0 / m_recordFps; // capture the current frame first
    m_recording = true;
}

void GLFWWindow::startFrameExport(const FrameExportSettings &settings)
{
    stopRecording();
    if (!ensureDirectory(settings.directory))
        return;

    m_recordPath = settings.directory;
    m_recordFps = std::max(settings.fps, 1);
    m_recordFrameIdx = settings.startFrame;
    m_recordedFrames = 0;
    m_exportFrameCount = std::max(settings.frameCount, 0);
    m_recordIncludeUi = settings.includeUi;
    m_exportCloseWhenDone = settings.closeWhenDone;
    m_exportStartTime = settings.startTime;

    // Takes effect at the start of the next frame, see draw()
    m_exportPending = true;

    ivf::logInfo("Exporting frames to " + m_recordPath + " at " + std::to_string(m_recordFps) + " fps", "GLFWWindow");
}

void GLFWWindow::finishExport()
{
    m_exportPending = false;
    if (!m_exporting)
        return;

    m_exporting = false;
    setFixedTimeStep(m_previousFixedTimeStep);
    if (m_frameWriter)
        m_frameWriter->finish();

    ivf::logInfo("Exported " + std::to_string(m_recordedFrames) + " frames to " + m_recordPath, "GLFWWindow");
    this->onFrameExportFinished();
}

void GLFWWindow::stopRecording()
{
    finishExport();
    m_recording = false;
    if (m_frameWriter)
        m_frameWriter->finish();
}
