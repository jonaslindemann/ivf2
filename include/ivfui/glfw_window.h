#pragma once

/**
 * @file glfw_window.h
 * @brief Declares the GLFWWindow class for window management and event handling in the ivfui library.
 */

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <vector>

#include <ivf/input.h>
#include <ivf/render_context.h>
#include <ivf/result.h>

#include <ivfui/frame_writer.h>
#include <ivfui/startup_screen.h>
#include <ivfui/ui_manager.h>

namespace ivfui {

/** @brief Pixels of a rendered frame, see GLFWWindow::renderToImage(). */
struct FrameImage {
    int width{0};                      ///< Width in (framebuffer) pixels.
    int height{0};                     ///< Height in pixels.
    std::vector<unsigned char> pixels; ///< RGB, 3 bytes per pixel, top row first, no padding.
};

/**
 * @class GLFWWindow
 * @brief Window abstraction for OpenGL rendering and UI integration using GLFW.
 *
 * The GLFWWindow class encapsulates a GLFW window, providing methods for window management,
 * event handling, OpenGL context control, and UI rendering. It supports mouse and keyboard
 * input, window resizing, frame timing, and integration with the ivfui UI system.
 *
 * Startup screen (setStartupScreen(), on in GLFWSceneWindow): while doSetup() runs, the window
 * shows a spinner and the latest log messages, redrawn as messages arrive, and stays
 * responsive; input reaches the application only after setup. If setup fails, the window
 * keeps showing the messages with the error and a Quit button instead of closing. With
 * setStartupDelay() it stays a while after a successful setup, so the messages can be read.
 * Not shown for hidden windows, with IVF2_EXIT_AFTER_FRAMES, or in web builds.
 *
 * Environment variables (read when a window is created):
 * - `IVF2_GL_DEBUG=1|0` - request an OpenGL debug context and route driver messages
 *   to the Logger (default: on in debug builds, off in release builds).
 * - `IVF2_HIDE_WINDOWS=1` - create windows invisible (scripted runs, CI).
 * - `IVF2_EXIT_AFTER_FRAMES=N` - close the window after N frames.
 * - `IVF2_SCREENSHOT=file.png` - with IVF2_EXIT_AFTER_FRAMES, save the last frame
 *   (including the UI); further windows write file_2.png, file_3.png, ...
 * - `IVF2_SCREENSHOT_UI=0` - leave the UI out of the IVF2_SCREENSHOT image.
 * - `IVF2_FIXED_TIMESTEP=seconds` - advance time by a fixed step per frame instead of
 *   the wall clock (see setFixedTimeStep()), so scripted runs render the same frames.
 * - `IVF2_TRACE_INPUT=1` - log mouse button events and, while a button is down, per frame
 *   whether the UI captures input (blocking the camera) and how long the frame's parts take.
 * - `IVF2_IMGUI_VIEWPORTS=0` - keep ImGui windows inside the main window (no platform windows).
 * - `IVF2_STARTUP_DELAY=seconds` - keep the startup screen this long after setup (see
 *   setStartupDelay()).
 * - `IVF2_STARTUP_SCREEN=0|1` - never show the startup screen, or show it also for hidden
 *   windows and with IVF2_EXIT_AFTER_FRAMES (to test it; a failed setup's screen then counts
 *   as frames and IVF2_SCREENSHOT captures it).
 */
class GLFWWindow {
private:
    GLFWwindow *m_window;       ///< Native GLFW window handle.
    int m_width, m_height;      ///< Window dimensions.
    std::string m_title;        ///< Window title.
    ivf::MouseButton m_mouseButton{ivf::MouseButton::None}; ///< Last mouse button event.
    ivf::InputAction m_mouseAction{ivf::InputAction::Release}; ///< Last mouse action event.
    ivf::Modifiers m_mouseMods;  ///< Last mouse modifier keys.
    int m_mouseX;               ///< Last mouse X position.
    int m_mouseY;               ///< Last mouse Y position.
    bool m_shiftDown;           ///< Shift key state.
    bool m_ctrlDown;            ///< Control key state.
    bool m_altDown;             ///< Alt key state.
    bool m_escQuit;             ///< ESC key closes window if true.
    bool m_enabled;             ///< Window enabled state.
    bool m_runSetup;            ///< True if setup should be run.
    bool m_closeNotified;       ///< True after close callback has been dispatched.

    // Automation (environment variables, see the class documentation)
    bool m_hidden{false};          ///< IVF2_HIDE_WINDOWS: window created invisible.
    int m_autoExitFrames{0};       ///< IVF2_EXIT_AFTER_FRAMES: close after this many frames (0 = never).
    std::string m_autoScreenshot;  ///< IVF2_SCREENSHOT: PNG written from the last frame before closing.
    bool m_autoScreenshotUi{true}; ///< IVF2_SCREENSHOT_UI: include the UI in the screenshot.
    bool m_traceInput{false};      ///< IVF2_TRACE_INPUT: log input handling per frame.
    double m_tracePressTime{0.0};  ///< IVF2_TRACE_INPUT: glfwGetTime() of the last button press.
    double m_tracePressX{0.0};     ///< IVF2_TRACE_INPUT: cursor position at the last button press.
    double m_tracePressY{0.0};
    int m_drawnFrames{0};          ///< Frames completed by draw().
    std::mutex m_mutex;         ///< Mutex for thread safety.
    double m_t0;                ///< Start time for frame timing.
    double m_t1;                ///< End time for frame timing.
    double m_frameTime;         ///< Last frame time in seconds (wall-clock delta between frames).
    double m_lastFrameTime;     ///< glfwGetTime() at the start of the previous frame.
    int m_frameCount;           ///< Number of frames rendered.
    int m_lastError;            ///< Last error code.
    UiRendererPtr m_uiRenderer; ///< UI renderer for this window.
    ivf::RenderContextPtr m_renderContext; ///< ivf resources of this window's GL context.
    [[maybe_unused]] int m_swapInterval{-1}; ///< Swap interval last set (-1 = not set; unused in web builds).

    // Startup screen (see setStartupScreen())
    bool m_startupScreenEnabled{false};   ///< Show the startup screen during setup.
    StartupScreenPtr m_startupScreen;     ///< While setup runs, during the delay or after it failed.
    double m_startupDelay{0.0};           ///< Seconds the screen stays after a successful setup.
    double m_startupHoldStart{0.0};       ///< glfwGetTime() when the delay began.
    bool m_startupRunning{false};         ///< doSetup() runs with the startup screen.
    bool m_startupDrawing{false};         ///< Drawing a startup frame (log messages are only queued).
    int m_startupSink{0};                 ///< Logger sink id while setup runs.
    double m_startupLastDraw{0.0};        ///< glfwGetTime() of the last startup frame.
    std::thread::id m_startupThread;      ///< Thread running setup (only it draws).

    // Scroll
    double m_scrollX;           ///< Last scroll X offset.
    double m_scrollY;           ///< Last scroll Y offset.

    // Drag tracking
    double m_prevMouseX;        ///< Mouse X on previous position event.
    double m_prevMouseY;        ///< Mouse Y on previous position event.
    bool m_isDragging;          ///< True while a button is held and mouse moves.

    // Double-click detection
    double m_lastClickTime;     ///< glfwGetTime() of the most recent button press.
    ivf::MouseButton m_lastClickButton{ivf::MouseButton::None}; ///< Button of the most recent click.
    static constexpr double k_doubleClickInterval = 0.3; ///< Max seconds between two clicks.

    // GPU frame timing (GL_TIME_ELAPSED queries, read back a few frames later)
    static constexpr int k_gpuQueryCount = 4;
    unsigned int m_gpuQueries[k_gpuQueryCount]{}; ///< Query objects, created on first draw.
    bool m_gpuQueryPending[k_gpuQueryCount]{};   ///< Query issued but its result not yet read.
    int m_gpuQueryIndex{0};                       ///< Query used for the current frame.
    bool m_gpuTimerRunning{false};                ///< A query was started this frame.
    double m_gpuFrameTime{0.0};                   ///< Smoothed GPU time per frame in seconds.

    // Simulation time
    double m_simTime{0.0};       ///< Time of the current frame, see elapsedTime().
    double m_timeOffset{0.0};    ///< glfwGetTime() minus simulation time in real-time mode.
    double m_fixedTimeStep{0.0}; ///< Fixed frame time in seconds, 0 for real time.
    bool m_fixedStepStarted{false};

    // Screenshot / recording
    bool        m_recording{false};       ///< Real-time recording (startRecording).
    bool        m_exporting{false};       ///< Fixed-step export (startFrameExport).
    bool        m_exportPending{false};   ///< Export starts with the next frame.
    double      m_exportStartTime{-1.0};
    std::string m_recordPath;
    int         m_recordFps{60};
    int         m_recordFrameIdx{0};
    int         m_recordedFrames{0};
    int         m_exportFrameCount{0};
    bool        m_recordIncludeUi{true};
    bool        m_exportCloseWhenDone{false};
    double      m_previousFixedTimeStep{0.0};
    double      m_recordAccum{0.0};
    std::string m_screenshotPath;
    bool        m_screenshotIncludeUi{false};
    std::unique_ptr<FrameWriter> m_frameWriter;
    bool        m_drawing{false};            ///< draw() runs.
    FrameImage *m_imageRequest{nullptr};     ///< Filled by the next captured frame (renderToImage()).
    bool        m_imageIncludeUi{false};

    std::vector<unsigned char> readFramePixels(int &width, int &height);
    void captureFrames(bool uiDrawn);
    void finishExport();

    void beginGpuTimer();
    void endGpuTimer();

    void beginStartupScreen();
    void endStartupScreen(int result);
    void drawStartupFrame();
    void endStartupHold();

public:
    /**
     * @brief Construct a GLFWWindow with the given size and title.
     * @param width Window width in pixels.
     * @param height Window height in pixels.
     * @param title Window title.
     * @param monitor Optional monitor for fullscreen mode.
     * @param shared Optional shared OpenGL context.
     * @throws std::runtime_error if the window or its OpenGL context cannot be created (no
     *         display, OpenGL too old, ...). The reason is also logged.
     */
    GLFWWindow(int width, int height, const std::string &title, GLFWmonitor *monitor = nullptr,
               GLFWwindow *shared = nullptr);

    /**
     * @brief Destructor. Cleans up window resources.
     */
    virtual ~GLFWWindow();

    /**
     * @brief Factory method to create a shared pointer to a GLFWWindow instance.
     * @param width Window width in pixels.
     * @param height Window height in pixels.
     * @param title Window title.
     * @param monitor Optional monitor for fullscreen mode.
     * @param shared Optional shared OpenGL context.
     * @return std::shared_ptr<GLFWWindow> New GLFWWindow instance.
     */
    [[nodiscard]] static std::shared_ptr<GLFWWindow> create(int width, int height, const std::string &title,
                                              GLFWmonitor *monitor = nullptr, GLFWwindow *shared = nullptr);

    /**
     * @brief Make this window current: its OpenGL context, its ivf RenderContext and
     *        its ImGui context. Called automatically before drawing and before input
     *        callbacks, so manager accessors always refer to this window's resources.
     */
    void makeCurrent();

    /**
     * @brief Check if the window is closing.
     * @return bool True if the window is closing.
     */
    bool isClosing() const;

    /**
     * @brief Request the window to close.
     */
    void close();

    /**
     * @brief Swap the front and back buffers.
     */
    void swapBuffers();

    /**
     * @brief Destroy the window and release resources.
     */
    void destroy();

    /**
     * @brief Get the window width in pixels.
     * @return int Window width.
     */
    int width();

    /**
     * @brief Get the window height in pixels.
     * @return int Window height.
     */
    int height();

    /**
     * @brief Resize the window, in window units (on high-DPI displays the framebuffer is larger).
     *
     * Takes effect at once, also for hidden windows and windows that were never added to the
     * application, so renderToImage() can draw images of any size. The system may limit the size
     * of a visible window.
     */
    void setSize(int width, int height);

    /**
     * @brief Get the window size.
     * @param width Reference to store width.
     * @param height Reference to store height.
     */
    void getSize(int &width, int &height);

    /**
     * @brief Set the window icon from an image file.
     * @param filename Path to the icon image.
     */
    void setWindowIcon(const std::string &filename);

    /**
     * @brief Maximize the window.
     */
    void maximize();

    /**
     * @brief Create windows hidden from now on, like IVF2_HIDE_WINDOWS=1.
     *
     * For rendering images without showing a window (renderToImage()); show() makes a hidden
     * window visible.
     */
    static void setCreateHidden(bool hidden);

    /** @brief True if windows are created hidden, see setCreateHidden(). */
    [[nodiscard]] static bool createHidden();

    /** @brief Show a hidden window (not with IVF2_HIDE_WINDOWS=1). */
    void show();

    /** @brief Hide the window; it can still be drawn. */
    void hide();

    /** @brief True if the window was created hidden or hidden with hide(). */
    [[nodiscard]] bool isHidden() const;

    /**
     * @brief Enable the window (allow rendering and events).
     */
    void enable();

    /**
     * @brief Disable the window (suspend rendering and events).
     */
    void disable();

    /**
     * @brief Check if the window is enabled.
     * @return bool True if enabled.
     */
    bool isEnabled() const;

    /**
     * @brief Draw the window contents (calls doDraw and doDrawUi).
     */
    void draw();

    /**
     * @brief Draw the 3D scene (calls doDraw).
     */
    void drawScene();

    /**
     * @brief Show a loading screen with the latest log messages while setup runs.
     *
     * Off by default, on in GLFWSceneWindow. Can still be turned off in onSetup(), for
     * example for unattended runs: a failing setup then closes the window, as without it.
     */
    void setStartupScreen(bool enabled);

    /** @brief True if the startup screen is enabled. */
    [[nodiscard]] bool startupScreen() const;

    /**
     * @brief Keep the startup screen for a while after a successful setup (default 0: none).
     *
     * The screen then says "Scene loaded" and shows the messages that fit, with a bar counting
     * down the delay; a click or key press continues at once. Time stands still meanwhile, so
     * animations start when the scene appears. `IVF2_STARTUP_DELAY=seconds` overrides it.
     */
    void setStartupDelay(double seconds);

    /** @brief The delay set with setStartupDelay() (or IVF2_STARTUP_DELAY). */
    [[nodiscard]] double startupDelay() const;

    /**
     * @brief True while the startup screen shows: setup runs, the delay after it, or a failed setup.
     *
     * Input events are not passed to the window then (the application is not set up).
     */
    [[nodiscard]] bool inStartup() const;

    void scaleAllSizes(double scale);

    /**
     * @brief Get the native GLFWwindow pointer.
     * @return GLFWwindow* Native window handle.
     */
    GLFWwindow *ref();

    /**
     * @brief The button of the last mouse button event (MouseButton::None before the first).
     */
    ivf::MouseButton mouseButton() const;

    /**
     * @brief The action of the last mouse button event.
     */
    ivf::InputAction mouseAction() const;

    /**
     * @brief The modifier keys of the last mouse button event.
     */
    ivf::Modifiers mouseMods() const;

    /**
     * @brief Get the last mouse X position.
     * @return int Mouse X position.
     */
    int mouseX() const;

    /**
     * @brief Get the last mouse Y position.
     * @return int Mouse Y position.
     */
    int mouseY() const;

    /**
     * @brief Check if any mouse button is currently pressed.
     * @return bool True if any mouse button is down.
     */
    bool isAnyMouseButtonDown() const;

    /**
     * @brief Check if the Shift key is currently pressed.
     * @return bool True if Shift is down.
     */
    bool isShiftDown() const;

    /**
     * @brief Check if the Control key is currently pressed.
     * @return bool True if Control is down.
     */
    bool isCtrlDown() const;

    /**
     * @brief Check if the Alt key is currently pressed.
     * @return bool True if Alt is down.
     */
    bool isAltDown() const;

    /**
     * @brief Check if ESC key closes the window.
     * @return bool True if ESC closes the window.
     */
    bool useEscQuit() const;

    /**
     * @brief Set whether ESC key closes the window.
     * @param flag True to enable, false to disable.
     */
    void setUseEscQuit(bool flag);

    /**
     * @brief Get the last error code.
     * @return int Last error code.
     */
    int lastError() const;

    /**
     * @brief Clear the last error code.
     */
    void clearError();

    /**
     * @brief Set the last error code.
     * @param error Error code to set.
     */
    void setError(int error);

    /**
     * @brief Get the time taken to render the last frame (seconds).
     * @return double Frame time.
     */
    double frameTime() const;

    /**
     * @brief Get the GPU time spent rendering a frame (seconds).
     *
     * Measured with timer queries around scene and UI rendering and smoothed
     * over recent frames. Results lag a few frames behind so reading them never
     * stalls the CPU. Unlike frameTime(), this shows when the GPU is the
     * bottleneck even if the CPU loop still runs at the display refresh rate.
     * @return double GPU frame time, 0 until the first result is available.
     */
    double gpuFrameTime() const;

    /**
     * @brief Get the number of frames rendered.
     * @return int Frame count.
     */
    int frameCount() const;

    /**
     * @brief Get the time of the current frame in seconds.
     *
     * Sampled once at the start of each frame, so it is the same everywhere
     * during a frame. Follows the wall clock in real-time mode and advances by
     * exactly the fixed step with setFixedTimeStep() or startFrameExport().
     * @return double Elapsed time.
     */
    double elapsedTime() const;

    /**
     * @brief Get the UI renderer for this window.
     * @return UiRendererPtr Shared pointer to the UI renderer.
     */
    UiRendererPtr uiRenderer() const { return m_uiRenderer; }

    /**
     * @brief The render context of this window's OpenGL context.
     *
     * Gives access to the window's managers, e.g. renderContext()->lights().
     * @return ivf::RenderContextPtr The window's render context.
     */
    ivf::RenderContextPtr renderContext() const { return m_renderContext; }

    /**
     * @brief Save a PNG screenshot of the next rendered frame.
     *
     * The frame is captured once it has been drawn, so this can be called from
     * onUpdate() or a key handler. The file is written on a background thread.
     * @param path Output file path (should end in .png).
     * @param includeUi Include the ImGui interface in the screenshot.
     */
    void saveScreenshot(const std::string& path, bool includeUi = false);

    /**
     * @brief Draw a frame now and return its pixels.
     *
     * Runs a complete frame (setup if it has not run yet, onUpdate(), drawing), also for a
     * hidden window (setCreateHidden()) and without GLFWApplication::loop():
     * @code
     * ivfui::GLFWWindow::setCreateHidden(true);
     * auto window = MyWindow::create(800, 600, "Figure");
     * auto image = window->renderToImage();
     * if (image)
     *     usePixels(image->pixels, image->width, image->height);
     * @endcode
     * Call it between frames, not from the window's own event functions (that is an error; use
     * saveScreenshot() there).
     * @param includeUi Include the ImGui interface.
     * @return The image, or an Error if nothing was drawn (setup failed, window destroyed).
     */
    [[nodiscard]] ivf::Result<FrameImage> renderToImage(bool includeUi = false);

    /**
     * @brief Start capturing PNG frames in real time, e.g. to record an interactive session.
     *
     * Frames are sampled at @p fps of wall-clock time; when rendering is slower,
     * frames are repeated. For a smooth video at an exact frame rate, use
     * startFrameExport() instead.
     * @param directory Output directory, created if missing. Frames are named frame_000000.png, etc.
     * @param fps Capture rate.
     * @param startFrame Number of the first file, to continue an earlier recording.
     * @param includeUi Include the ImGui interface in the frames.
     */
    void startRecording(const std::string& directory, int fps = 60, int startFrame = 0, bool includeUi = true);

    /**
     * @brief Settings for startFrameExport().
     */
    struct FrameExportSettings {
        std::string directory;     ///< Output directory, created if missing.
        int fps{60};               ///< Frame rate of the exported video.
        int startFrame{0};         ///< Number of the first file (frame_000000.png, ...).
        int frameCount{0};         ///< Frames to export; 0 exports until stopRecording().
        bool includeUi{false};     ///< Include the ImGui interface in the frames.
        bool closeWhenDone{false}; ///< Close the window after frameCount frames.
        double startTime{-1.0};    ///< elapsedTime() of the first frame; negative continues the current time.
    };

    /**
     * @brief Export a PNG sequence at an exact frame rate, for rendering video.
     *
     * Switches to a fixed time step of 1/fps, so every rendered frame advances
     * elapsedTime() and frameTime() by exactly one video frame regardless of how
     * long it takes to render, and every frame is written. Time-driven animation
     * (tweens, timers, behaviors, effects) is therefore identical between runs.
     * The export starts with the next frame; with a startTime, frame k is
     * rendered at exactly startTime + k / fps. Assemble the video with e.g.
     * `ffmpeg -framerate 60 -i frame_%06d.png -i song.wav -c:v libx264 -pix_fmt yuv420p -crf 16 -shortest out.mp4`.
     *
     * The image size is the window's framebuffer size.
     */
    void startFrameExport(const FrameExportSettings &settings);

    /**
     * @brief Stop recording or exporting, and wait until all frames are written.
     */
    void stopRecording();

    /**
     * @brief Check if real-time recording or frame export is active.
     */
    bool isRecording() const { return m_recording || isExporting(); }

    /**
     * @brief Check if a fixed-step frame export is active or about to start.
     */
    bool isExporting() const { return m_exporting || m_exportPending; }

    /**
     * @brief Number of frames captured by the current or last recording/export.
     */
    int recordedFrameCount() const { return m_recordedFrames; }

    /**
     * @brief Advance time by a fixed step per frame instead of wall-clock time.
     *
     * With a fixed step, frameTime() returns @p dt and elapsedTime() advances by
     * @p dt every frame. Switching back to real time continues from the current
     * time without a jump.
     * @param dt Time step in seconds, 0 for real time.
     */
    void setFixedTimeStep(double dt);

    /**
     * @brief Current fixed time step, 0 in real-time mode.
     */
    double fixedTimeStep() const { return m_fixedTimeStep; }

public:
    /**
     * @brief Handle key events (override for custom behavior).
     * @param key Key code.
     * @param scancode Scan code.
     * @param action Key action.
     * @param mods Modifier flags.
     */
    virtual void doKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods);

    /**
     * @brief Handle a typed character (Unicode code point, after the keyboard layout).
     *
     * Calls onChar(). Use it for shortcuts that are characters rather than keys, such as
     * "?", which sits on different keys in different layouts.
     */
    virtual void doChar(unsigned int codepoint);

    /**
     * @brief Handle scroll events (override for custom behavior).
     * @param xoffset Horizontal scroll offset.
     * @param yoffset Vertical scroll offset.
     */
    virtual void doScroll(double xoffset, double yoffset);

    /**
     * @brief Handle mouse position events (override for custom behavior).
     * @param x Mouse X position.
     * @param y Mouse Y position.
     */
    virtual void doMousePosition(double x, double y);

    /**
     * @brief Handle mouse button events (override for custom behavior).
     * @param button Mouse button code.
     * @param action Mouse action code.
     * @param mods Modifier flags.
     */
    virtual void doMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods);

    /**
     * @brief Handle window resize events (override for custom behavior).
     * @param width New window width.
     * @param height New window height.
     */
    virtual void doResize(int width, int height);

    /**
     * @brief Update the window state (override for custom behavior).
     */
    virtual void doUpdate();

    /**
     * @brief Handle window close events (override for custom behavior).
     */
    virtual void doClose();

    /**
     * @brief Draw the window contents (override for custom behavior).
     */
    virtual void doDraw();

    /**
     * @brief Draw UI overlays (override for custom behavior).
     */
    virtual void doDrawUi();

    /**
     * @brief Called after drawing is complete (override for custom behavior).
     */
    virtual void doDrawComplete();

    /**
     * @brief Update other UI elements (override for custom behavior).
     */
    virtual void doUpdateOtherUi();

    virtual void doPreSetup();
    /**
     * @brief Perform setup operations for the window (override for custom behavior).
     * @return int Status code.
     */
    virtual int doSetup();

    virtual void doPostSetup();

    /**
     * @brief Scroll wheel event.
     * @param xoffset Horizontal scroll delta.
     * @param yoffset Vertical scroll delta.
     */
    virtual void onScroll(double xoffset, double yoffset);

    /**
     * Mouse drag event — fired every frame the mouse moves while a button is held.
     * dx/dy are the pixel deltas since the last position event.
     */
    virtual void onMouseDrag(double x, double y, double dx, double dy, ivf::MouseButton button);

    /** Double-click event — fired when the same button is clicked twice within k_doubleClickInterval seconds. */
    virtual void onDoubleClick(ivf::MouseButton button, ivf::Modifiers mods);

    virtual void onKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods);

    /**
     * @brief Called for each typed character (Unicode code point); see doChar().
     */
    virtual void onChar(unsigned int codepoint);

    /**
     * @brief Mouse position event callback (calls doMousePosition by default).
     * @param x Mouse X position.
     * @param y Mouse Y position.
     */
    virtual void onMousePosition(double x, double y);

    /**
     * @brief Mouse button event callback (calls doMouseButton by default).
     * @param button Mouse button code.
     * @param action Mouse action code.
     * @param mods Modifier flags.
     */
    virtual void onMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods);

    /**
     * @brief Window resize event callback (calls doResize by default).
     * @param width New window width.
     * @param height New window height.
     */
    virtual void onResize(int width, int height);

    /**
     * @brief Update callback (calls doUpdate by default).
     */
    virtual void onUpdate();

    /**
     * @brief Window close callback (calls doClose by default).
     */
    virtual void onClose();

    /**
     * @brief Draw callback (calls doDraw by default).
     */
    virtual void onDraw();

    /**
     * @brief Draw UI callback (calls doDrawUi by default).
     */
    virtual void onDrawUi();

    /**
     * @brief Draw complete callback (calls doDrawComplete by default).
     */
    virtual void onDrawComplete();

    /**
     * @brief Called at the start of the first frame of a frame export, before onUpdate().
     *
     * Reset animation state here (tweens, random seeds, song position) so that
     * repeated exports produce identical frames.
     */
    virtual void onFrameExportStarted() {}

    /**
     * @brief Called when a frame export has finished and all frames are written.
     */
    virtual void onFrameExportFinished() {}

    /**
     * @brief Update other UI callback (calls doUpdateOtherUi by default).
     */
    virtual void onUpdateOtherUi();

    /**
     * @brief Setup callback (calls doSetup by default).
     * @return int Status code.
     */
    virtual int onSetup();
};

/**
 * @typedef GLFWWindowPtr
 * @brief Shared pointer type for GLFWWindow.
 */
using GLFWWindowPtr = std::shared_ptr<GLFWWindow>;

}; // namespace ivfui
