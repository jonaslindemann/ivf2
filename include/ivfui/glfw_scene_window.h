#pragma once

/**
 * @file glfw_scene_window.h
 * @brief Declares the GLFWSceneWindow class for interactive 3D scene rendering and UI in the ivfui library.
 */

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <ivfui/ui.h>
#include <ivf/nodes.h>
#include <ivf/gl.h>
#include <ivf/framebuffer.h>
#include <ivf/program.h>
#include <ivf/post_processor.h>
#include <ivf/effect.h>
#include <ivf/cursor.h>
#include <ivf/planar_reflection.h>
#include <ivf/picking.h>
#include <ivf/renderer.h>
#include <ivf/tone_mapping.h>

#include <ivfui/scene_control_panel.h>
#include <ivfui/camera_window.h>
#include <ivfui/effect_inspector.h>
#include <ivfui/ui_menu.h>
#include <ivfui/ui_input_dialog.h>
#include <ivfui/render_stats_window.h>
#include <ivfui/shortcuts_window.h>
#include <ivfui/scene_window_extension.h>

#include <optional>

namespace ivfui {

/**
 * @brief How the window finds the node under the mouse for onEnterNode(), onOverNode(),
 *        onLeaveNode() and clicks.
 */
enum class SelectionMethod {
    Buffer, ///< Render object ids into a selection buffer and read the pixel (default; pixel-exact).
    Ray     ///< Cast a ray against the meshes on the CPU (ivf::pick(); no extra rendering).
};

/**
 * @class GLFWSceneWindow
 * @brief Main window for 3D scene rendering, UI integration, and post-processing effects.
 *
 * The GLFWSceneWindow class provides a comprehensive window for rendering a 3D scene using
 * a scene graph (CompositeNode), camera manipulation, UI overlays, and post-processing effects.
 * It supports node selection, render-to-texture, axis/grid overlays, and integration with
 * custom UI windows and control panels. Inherits from GLFWWindow and implements EffectListProvider
 * to provide effect management capabilities to UI components like EffectInspector.
 */
class GLFWSceneWindow : public GLFWWindow, public EffectListProvider {
private:
    ivf::CompositeNodePtr m_scene;               ///< Root scene node.
    ivfui::CameraManipulatorPtr m_camManip;      ///< Camera manipulator for navigation.
    std::vector<ivfui::UiWindowPtr> m_uiWindows; ///< List of additional UI windows.
    ivf::BufferSelectionPtr m_bufferSelection;   ///< Buffer for selection rendering.
    ivf::FrameBufferPtr m_frameBuffer;           ///< Framebuffer for offscreen rendering.
    ivf::PostProcessorPtr m_postProcessor;       ///< Post-processing pipeline.
    ivfui::UiMainMenuPtr m_mainMenu;             ///< Main menu UI.

    SceneControlPanelPtr m_sceneControlPanel; ///< Scene control panel UI.
    CameraWindowPtr m_cameraWindow;           ///< Camera control window UI.
    EffectInspectorPtr m_effectInspector;     ///< Effect inspector window UI.
    SceneInspectorPtr m_sceneInspector;       ///< Scene inspector for debugging.

    glm::vec4 m_clearColor{0.07f, 0.13f, 0.17f, 1.0f}; ///< Clear color for the scene.

    bool m_selectionEnabled{false}; ///< Selection mode enabled.
    SelectionMethod m_selectionMethod{SelectionMethod::Buffer}; ///< See setSelectionMethod().
    // Shared: a node can be removed from the scene while the mouse is over it
    ivf::NodePtr m_lastNode;    ///< The node that got onEnterNode() and not yet onLeaveNode().
    std::vector<ivf::NodePtr> m_hoverGroups; ///< The groups it was in then, for their behaviors.
    ivf::NodePtr m_currentNode; ///< Node under the cursor.

    // Box selection
    bool m_boxSelectEnabled{false};
    bool m_boxSelecting{false};
    double m_boxStartX{0}, m_boxStartY{0};
    double m_boxCurrentX{0}, m_boxCurrentY{0};
    static constexpr double k_boxSelectMinDrag = 5.0; ///< Min pixels to initiate box select.

    bool m_prepared{false};           ///< prepare() has run.
    bool m_renderToTexture{false};    ///< Render to texture enabled.

    // HDR output step (see setToneMapping())
    ivf::ToneMapping m_toneMapping{ivf::ToneMapping::None};
    float m_exposure{1.0f};
    float m_gamma{1.0f};
    bool m_fxaa{false};
    int m_msaaSamples{4};       ///< Samples of the offscreen scene image (0 or 1: no MSAA).
    bool m_msaaDirty{false};    ///< m_msaaSamples changed after setup.
    bool m_selectionRendering{false}; ///< Selection rendering in progress.
    bool m_showAxis{false};           ///< Show axis overlay.
    bool m_showGrid{false};           ///< Show grid overlay.
    bool m_showMainMenu{false};       ///< Show main menu (hidden by default; Ctrl+M, menu button).
    bool m_menuButtonVisible{true};   ///< Show the menu button while the menu is hidden.
    float m_menuButtonAlpha{0.0f};    ///< Current opacity of the menu button (fades in and out).
    double m_lastMouseActivity{0.0};  ///< ImGui time of the last mouse movement or click.
    ShortcutsWindowPtr m_shortcutsWindow; ///< Keyboard shortcuts (? or Help menu).

    ivf::AxisPtr m_axis; ///< Axis overlay object.
    ivf::GridPtr m_grid; ///< Grid overlay object.
    ivf::CursorPtr m_cursor;

    float m_gridSnapValue{0.1f}; ///< Grid snapping value.
    bool m_snapToGrid{false};    ///< Snap to grid enabled.
    bool m_lockPosXZ{false};     ///< Lock position in XZ plane.

    glm::vec3 m_currentIntersectionPoint; ///< Current intersection point with the grid.

    // Dialog state for grid snap value
    UiInputDialogPtr m_inputDialog; ///< Generic input dialog.

    std::vector<ivf::EffectPtr> m_effects; ///< List of post-processing effects.

    std::vector<SceneWindowExtensionPtr> m_extensions; ///< Created after onSetup().
    std::vector<ivf::Key> m_reservedKeys;               ///< Keys extensions are not offered.
    bool m_extensionsEnabled{true};

    std::vector<ivf::PlanarReflectionPtr> m_reflections; ///< Reflection passes rendered before the scene.

    ivf::RenderQueue m_queue; ///< Scene items collected once per frame, shared by all passes.

    void drawMenuButton(); ///< The button that opens the hidden menu bar.
    std::optional<ivf::Renderer> m_renderer;          ///< Main pass (blends transparent items); this window's context.
    std::optional<ivf::Renderer> m_selectionRenderer; ///< Selection pass (no blending); this window's context.
    ivf::RenderStats m_renderStats;                   ///< Counts of the last frame's passes.
    RenderStatsWindowPtr m_renderStatsWindow;         ///< Readout of m_renderStats (Windows menu).
    int m_renderStatsInterval{0};                     ///< IVF2_RENDER_STATS: log every n frames (0: off).
    void logRenderStats();
    void applyMsaaSamples();    ///< Set up the offscreen image's multisampling from m_msaaSamples.
    void applyOutputSettings(); ///< Upload the HDR output uniforms to the output program.

    // Selection is rendered on demand: after mouse movement, button presses, resizing,
    // or when the camera changed since the last selection render.
    bool m_selectionDirty{true};     ///< Input since the last selection render.
    glm::mat4 m_selectionView{0.0f}; ///< View matrix of the last selection render.
    glm::mat4 m_selectionProj{0.0f}; ///< Projection matrix of the last selection render.
    void updateSelection();
    void hoverNode(ivf::NodePtr node); ///< Send leave and enter events; nullptr for no node.
    void initializeSelectionBuffer();

    void collectScene();
    [[nodiscard]] ivf::Frustum cameraFrustum() const;
    void renderReflections();
    void renderScenePasses();
    void renderSelection(bool collectFresh);

public:
    /**
     * @brief Construct a GLFWSceneWindow with the given size and title.
     * @param width Window width in pixels.
     * @param height Window height in pixels.
     * @param title Window title.
     * @param monitor Optional monitor for fullscreen mode.
     * @param shared Optional shared OpenGL context.
     */
    GLFWSceneWindow(int width, int height, const std::string &title, GLFWmonitor *monitor = nullptr,
                    GLFWwindow *shared = nullptr);

    /**
     * @brief Destructor. Cleans up resources.
     */
    virtual ~GLFWSceneWindow();

    /**
     * @brief Factory method to create a shared pointer to a GLFWSceneWindow instance.
     * @param width Window width in pixels.
     * @param height Window height in pixels.
     * @param title Window title.
     * @param monitor Optional monitor for fullscreen mode.
     * @param shared Optional shared OpenGL context.
     * @return std::shared_ptr<GLFWSceneWindow> New GLFWSceneWindow instance.
     */
    [[nodiscard]] static std::shared_ptr<GLFWSceneWindow> create(int width, int height, const std::string &title,
                                                   GLFWmonitor *monitor = nullptr, GLFWwindow *shared = nullptr);

    /**
     * @brief Add a node to the scene.
     * @param node Shared pointer to the node to add.
     */
    void add(ivf::NodePtr node);

    /**
     * @brief Create what the window needs before the application's setup: default shaders,
     * font and light, the offscreen image, axis, grid and the built-in panels.
     *
     * Runs by itself before onSetup(). Call it to use lights(), effects, textures or the axis
     * and grid functions right after creating the window, without a subclass:
     * @code
     * auto window = GLFWSceneWindow::create(800, 600, "Scene");
     * window->prepare();
     * window->renderContext()->lights()->addPointLight();
     * @endcode
     * @return false if the default shaders did not compile (logged). Further calls do nothing.
     */
    bool prepare();

    /**
     * @brief Remove a node from the scene.
     * @param node Shared pointer to the node to remove.
     */
    void remove(ivf::NodePtr node);

    /**
     * @brief Remove all nodes from the scene.
     */
    void clear();

    /**
     * @brief Enable or disable selection mode.
     * @param enabled True to enable selection, false to disable.
     */
    void setSelectionEnabled(bool enabled);

    /**
     * @brief Check if selection mode is enabled.
     * @return bool True if selection is enabled.
     */
    bool selectionEnabled() const;

    /**
     * @brief How the node under the mouse is found (default SelectionMethod::Buffer).
     *
     * SelectionMethod::Ray casts a ray from the camera through the mouse (pick()) instead of
     * rendering the selection buffer: no extra pass, and every node can be hit, but
     * nodes are hit by their triangles (lines and points only by their bounding box).
     * Box selection always uses the buffer.
     */
    void setSelectionMethod(SelectionMethod method);

    /** @brief How the node under the mouse is found. */
    [[nodiscard]] SelectionMethod selectionMethod() const;

    /**
     * @brief The ray from the camera through window position (@p x, @p y) (mouse coordinates).
     */
    [[nodiscard]] ivf::Ray cameraRay(double x, double y);

    /**
     * @brief The nearest node and surface point under window position (@p x, @p y), by ray
     *        casting the scene as it is now (see ivf::pick()).
     *
     * The window's axis, grid and 3D cursor are not hit.
     *
     * Collects the scene for each call, so nodes can be changed or removed between calls; for
     * many rays at once collect a RenderQueue and use ivf::pick(). The node and mesh of the
     * hit are raw pointers: keep `hit.node->shared_from_this()` to use them later.
     *
     * Works whether or not selection is enabled, e.g. to place objects where the user
     * clicks: `if (auto hit = pick(mouseX(), mouseY())) marker->setPos(hit.position);`
     */
    [[nodiscard]] ivf::RayHit pick(double x, double y, const ivf::PickOptions &options = {});

    /**
     * @brief Enable or disable render-to-texture mode.
     * @param renderToTexture True to enable, false to disable.
     */
    void setRenderToTexture(bool renderToTexture);

    /**
     * @brief Check if render-to-texture mode is enabled.
     * @return bool True if enabled.
     */
    bool renderToTexture() const;

    /** @name HDR output
     *  With render to texture the scene is drawn into a floating-point (RGBA16F) image,
     *  so colours can exceed 1 (bright lights, additive glows); effects work on these
     *  values. The output step then scales the image by the exposure, applies the tone
     *  mapping curve and the gamma, and optionally FXAA, as the very last step. A tone
     *  mapping other than None or FXAA turns render to texture on by itself. Defaults
     *  (None, exposure 1, gamma 1, no FXAA) copy the image unchanged.
     */
    ///@{
    /** @brief Curve mapping HDR colours to the display (ivf::ToneMapping). */
    void setToneMapping(ivf::ToneMapping toneMapping);
    [[nodiscard]] ivf::ToneMapping toneMapping() const;

    /** @brief Brightness scale applied before tone mapping (1 = unchanged). */
    void setExposure(float exposure);
    [[nodiscard]] float exposure() const;

    /**
     * @brief Gamma applied after tone mapping (1 = none).
     *
     * ivf2's materials and lights are authored in display space, so 1 is right for most
     * scenes; use 2.2 for shaders that light in linear space.
     */
    void setGamma(float gamma);
    [[nodiscard]] float gamma() const;

    /** @brief Fast approximate anti-aliasing of the final image (cheap, softens edges). */
    void setFxaa(bool enabled);
    [[nodiscard]] bool fxaa() const;

    /**
     * @brief Multisampling of the offscreen scene image (default 4; 0 or 1 turns it off).
     *
     * Clamped to what the driver supports. Only affects render to texture; the window's
     * own framebuffer is multisampled through the GLFW_SAMPLES hint.
     */
    void setMsaaSamples(int samples);
    [[nodiscard]] int msaaSamples() const;
    ///@}

    /**
     * @brief Add a custom UI window to the scene window.
     * @param uiWindow Shared pointer to the UI window.
     */
    void addUiWindow(ivfui::UiWindowPtr uiWindow);

    /// @name Extensions (scene_window_extension.h)
    ///@{
    /**
     * @brief Keep @p key for the application: extensions (such as MIDI control's F5/F6) are
     *        not offered it. Call in the constructor or onSetup().
     */
    void reserveKey(ivf::Key key);
    [[nodiscard]] bool isKeyReserved(ivf::Key key) const;

    /** @brief Create no extensions for this window (call before onSetup() returns; default on). */
    void setExtensionsEnabled(bool enabled);
    [[nodiscard]] bool extensionsEnabled() const;

    /** @brief The extensions created after onSetup(). */
    [[nodiscard]] const std::vector<SceneWindowExtensionPtr> &extensions() const;
    ///@}

    /**
     * @brief Add a post-processing effect to the scene, after the ones added before.
     *
     * Loads the effect if it is not loaded yet (Effect::load()). An effect whose shaders do
     * not compile is logged and not added; call Effect::load() first to react to that.
     * @param effect Shared pointer to the effect.
     */
    void addEffect(ivf::EffectPtr effect);

    /**
     * @brief Add a planar reflection pass, rendered every frame before the main scene.
     * @param reflection Reflection to render.
     */
    void addReflection(ivf::PlanarReflectionPtr reflection);

    /**
     * @brief Remove a previously added reflection pass.
     */
    void removeReflection(ivf::PlanarReflectionPtr reflection);

    /**
     * @brief Remove all reflection passes.
     */
    void clearReflections();

    // EffectListProvider interface implementation

    /**
     * @brief Get the number of effects in the list.
     * @return int Number of effects.
     */
    virtual int effectCount() const override;

    /**
     * @brief Get an effect by index.
     * @param index Effect index.
     * @return std::shared_ptr<ivf::Effect> Effect at the given index, or nullptr if invalid.
     */
    virtual std::shared_ptr<ivf::Effect> effect(int index) const override;

    /**
     * @brief Enable a specific effect by index.
     * @param index Effect index.
     */
    virtual void enableEffect(int index) override;

    /**
     * @brief Disable a specific effect by index.
     * @param index Effect index.
     */
    virtual void disableEffect(int index) override;

    /**
     * @brief Check if a specific effect is enabled.
     * @param index Effect index.
     * @return bool True if enabled, false otherwise.
     */
    virtual bool isEffectEnabled(int index) const override;

    /**
     * @brief Disable all effects.
     */
    virtual void disableAllEffects() override;

    /**
     * @brief Remove all effects.
     */
    virtual void clearEffects() override;

    /**
     * @brief Reorder an effect from one index to another.
     * @param fromIndex Source index.
     * @param toIndex Target index.
     * @return bool True if reordering was successful.
     */
    virtual bool reorderEffect(int fromIndex, int toIndex) override;

    /**
     * @brief Get the clear color of the scene.
     * @return glm::vec4 Clear color.
     */
    glm::vec4 clearColor() const;

    /**
     * @brief Set the clear color of the scene.
     * @param color Clear color.
     */
    void setClearColor(const glm::vec4& color);

    /**
     * @brief Enable the headlight (camera-attached directional light).
     */
    void enableHeadlight();

    /**
     * @brief Disable the headlight.
     */
    void disableHeadlight();

    /**
     * @brief Enable the axis overlay.
     */
    void enableAxis();

    /**
     * @brief Disable the axis overlay.
     */
    void disableAxis();

    /**
     * @brief Check if the axis overlay is enabled.
     * @return bool True if enabled.
     */
    bool axisEnabled() const;

    /**
     * @brief Set the axis overlay visibility.
     * @param visible True to show, false to hide.
     */
    void setAxisVisible(bool visible);

    /**
     * @brief Check if the axis overlay is visible.
     * @return bool True if visible.
     */
    bool axisVisible() const;

    /**
     * @brief Enable the grid overlay.
     */
    void enableGrid();

    /**
     * @brief Disable the grid overlay.
     */
    void disableGrid();

    /**
     * @brief Check if the grid overlay is enabled.
     * @return bool True if enabled.
     */
    bool gridEnabled() const;

    /**
     * @brief Set the grid overlay visibility.
     * @param visible True to show, false to hide.
     */
    void setGridVisible(bool visible);

    /**
     * @brief Check if the grid overlay is visible.
     * @return bool True if visible.
     */
    bool gridVisible() const;

    /**
     * @brief Set the length of the axis overlay.
     * @param length Axis length.
     */
    void setAxisLength(float length);

    /**
     * @brief Set the number of grid ticks along each axis.
     * @param x Number of ticks along X.
     * @param y Number of ticks along Y.
     * @param z Number of ticks along Z.
     */
    void setGridTicks(int x, int y, int z);

    /**
     * @brief Set the grid spacing along each axis.
     * @param x Spacing along X.
     * @param y Spacing along Y.
     * @param z Spacing along Z.
     */
    void setGridSpacing(float x, float y, float z);

    ivf::GridPtr grid() const;

    /**
     * @brief Get the cursor node.
     * @return ivf::CursorPtr Shared pointer to the cursor.
     */
    ivf::CursorPtr cursor() const;

    /**
     * @brief Enable the cursor overlay.
     */
    void enableCursor();

    /**
     * @brief Disable the cursor overlay.
     */
    void disableCursor();

    /**
     * @brief Check if the cursor overlay is enabled.
     * @return bool True if enabled.
     */
    bool cursorEnabled() const;

    /**
     * @brief Set the cursor overlay visibility.
     * @param visible True to show, false to hide.
     */
    void setCursorVisible(bool visible);

    /**
     * @brief Check if the cursor overlay is visible.
     * @return bool True if visible.
     */
    bool cursorVisible() const;

    /**
     * @brief Set the cursor position.
     * @param x X coordinate.
     * @param y Y coordinate.
     * @param z Z coordinate.
     */
    void setCursorPosition(float x, float y, float z);

    /**
     * @brief Set the grid snapping value for transformations.
     * @param value Snapping value.
     */
    void setGridSnapValue(float value);

    /**
     * @brief Get the current grid snapping value.
     * @return float Snapping value.
     */
    float gridSnapValue() const;

    /**
     * @brief Enable or disable snapping to the grid during transformations.
     * @param snap True to enable snapping, false to disable.
     */
    void setSnapToGrid(bool snap);

    /**
     * @brief Check if snapping to the grid is enabled.
     * @return bool True if snapping is enabled.
     */
    bool snapToGrid() const;

    /**
     * @brief Reset the camera view to the default state.
     */
    void resetView();

    /**
     * @brief Save the current camera view state.
     */
    void saveView();

    /**
     * @brief Show the scene control panel UI.
     */
    void showControlPanel();

    /**
     * @brief Show the camera control window UI.
     */
    void showCameraWindow();

    /**
     * @brief Show the effect inspector window UI.
     */
    void showEffectInspector();

    /**
     * @brief Show scene inspector window UI.
     */
    void showSceneInspector();

    /**
     * @brief Show the render statistics window (also in the Windows menu).
     */
    void showRenderStats();

    /**
     * @brief What the render passes drew in the last frame.
     *
     * Items, culled items, draw calls, program changes and material applications of the
     * shadow, reflection and main passes, plus the last selection render. Setting the
     * environment variable IVF2_RENDER_STATS=n logs them every n frames.
     */
    [[nodiscard]] const ivf::RenderStats &renderStats() const
    {
        return m_renderStats;
    }

    /**
     * @brief Show grid snap value dialog.
     */
    void showGridSnapDialog();

    /**
     * @brief Zoom camera to fit the entire scene.
     * @param includeInvisible Whether to include invisible nodes.
     */
    void zoomToExtent(bool includeInvisible = false);

    /**
     * @brief Show the main menu bar.
     *
     * The menu is hidden by default: a small button at the top of the window, **Ctrl+M** and
     * Help > Keyboard shortcuts (**?**) lead to it. Call showMainMenu() in onSetup() to start
     * with it visible.
     */
    void showMainMenu();

    /**
     * @brief Hide the main menu bar (Ctrl+M or the menu button bring it back).
     */
    void hideMainMenu();

    /**
     * @brief Show or hide the small menu button in the top-left corner of the window.
     *
     * It is shown while the menu bar is hidden: faint when the mouse is idle, brighter when
     * the mouse moves, fully visible on hover; a click opens the menu. Hide it for a clean
     * presentation or kiosk use (Ctrl+M still works). Screenshots without UI
     * (IVF2_SCREENSHOT_UI=0) never show it.
     */
    void setMenuButtonVisible(bool visible);
    [[nodiscard]] bool menuButtonVisible() const;

    /**
     * @brief List a shortcut of your application in the keyboard shortcuts window (?).
     * @param keys How to trigger it, e.g. "Space", "Ctrl+O", "Left drag".
     * @param description What it does.
     * @param group Heading it is listed under. Groups appear in the order first used, before
     *              the built-in ones; an entry with the same group and keys is replaced.
     */
    void addShortcutHelp(const std::string &keys, const std::string &description,
                         const std::string &group = "Application");

    /** @brief Open, close or toggle the keyboard shortcuts window (also **?**). */
    void showShortcuts();
    void hideShortcuts();
    void toggleShortcuts();

    /**
     * @brief The keyboard shortcuts window. Your entries can be changed through it; the
     *        built-in groups ("Mouse", "View", "Windows") are rebuilt each time it opens.
     */
    [[nodiscard]] ShortcutsWindow *shortcutsWindow() const;

    /**
     * @brief Check if the main menu is currently visible.
     * @return bool True if the main menu is visible.
     */
    bool isMainMenuVisible() const;

    /**
     * @brief Get the root scene node.
     * @return ivf::CompositeNodePtr Shared pointer to the scene.
     */
    ivf::CompositeNodePtr scene() const;

    /**
     * @brief Get the camera manipulator.
     * @return ivfui::CameraManipulatorPtr Shared pointer to the camera manipulator.
     */
    ivfui::CameraManipulatorPtr cameraManipulator() const;

    /**
     * @brief Get the main menu UI.
     * @return ivfui::UiMainMenu* Pointer to the main menu.
     */
    ivfui::UiMainMenu *mainMenu() const;

    /**
     * @brief Called when the UI should be updated (override for custom behavior).
     */
    virtual void onUpdateUi();

    /**
     * @brief Called when effects should be updated (override for custom behavior).
     */
    virtual void onUpdateEffects();

    /**
     * @brief Called when the mouse enters a node (override for custom behavior).
     * @param node Pointer to the node entered.
     */
    virtual void onEnterNode(ivf::Node *node);

    /**
     * @brief Called when the mouse is over a node (override for custom behavior).
     *
     * Selection is updated on demand, so this is called when the mouse moves or a button
     * is pressed over the node, or when the camera changes while the cursor is over it -
     * not every frame.
     * @param node Pointer to the node.
     */
    virtual void onOverNode(ivf::Node *node);

    /**
     * @brief Called when the mouse leaves a node (override for custom behavior), also for a
     *        node removed from the scene meanwhile, and when selection is turned off.
     * @param node Pointer to the node left.
     */
    virtual void onLeaveNode(ivf::Node *node);

    virtual void onAddMenuItems(ivfui::UiMenu *menu);

    virtual void onMousePosition3D(double x, double y, double z);

    /**
     * @brief Enable or disable rubber-band (box) selection.
     * When enabled, holding left mouse button and dragging draws a selection rect.
     * @param enabled True to enable box selection.
     */
    void setBoxSelectionEnabled(bool enabled) { m_boxSelectEnabled = enabled; }

    /**
     * @brief Check if box selection is enabled.
     */
    bool boxSelectionEnabled() const { return m_boxSelectEnabled; }

    /**
     * @brief Called when a box selection completes. Override to handle selected nodes.
     * @param nodes All nodes fully inside the rubber-band rectangle.
     */
    virtual void onBoxSelect(std::vector<ivf::Node*> nodes);

protected:
    /**
     * @brief True if the mouse is over the window's content; nothing is hovered or clicked otherwise.
     */
    virtual bool cursorOverWindow();

    /**
     * @brief Internal handler for mouse entering a node.
     * @param node Pointer to the node entered.
     */
    virtual void doEnterNode(ivf::Node *node);

    /**
     * @brief Internal handler for mouse over a node.
     * @param node Pointer to the node.
     */
    virtual void doOverNode(ivf::Node *node);

    /**
     * @brief Internal handler for mouse leaving a node.
     * @param node Pointer to the node left.
     */
    virtual void doLeaveNode(ivf::Node *node);

    /**
     * @brief A mouse button was pressed on a node: tells its behaviors and those of the groups
     *        it is in.
     */
    virtual void doClickNode(const ivf::NodePtr &node, ivf::MouseButton button);

    /**
     * @brief Per-frame update (always runs, even when ImGui captures mouse).
     * Runs animation systems (tweens, timers, behaviors) then the user's onUpdate().
     */
    virtual void doUpdate() override;

    /**
     * @brief Called after onSetup(). Rebuilds the selection node map so nodes
     * added during onSetup() are visible to the picker.
     */
    virtual void doPostSetup() override;

    /**
     * @brief Internal handler for UI updates.
     */
    virtual void doUpdateUi();

    /**
     * @brief Internal handler for effect updates.
     */
    virtual void doUpdateEffects();

    /**
     * @brief Handle window resize events.
     * @param width New window width.
     * @param height New window height.
     */
    virtual void doResize(int width, int height) override;

    /**
     * @brief Perform setup operations for the window.
     * @return int Status code.
     */
    virtual int doSetup() override;

    virtual void doSetupMainMenu();

    /**
     * @brief Draw the scene (called per frame).
     */
    virtual void doDraw() override;

    /**
     * @brief Draw additional UI elements (called per frame).
     */
    virtual void doUpdateOtherUi() override;

    /**
     * @brief Draw UI overlays (called per frame).
     */
    virtual void doDrawUi() override;

    /**
     * @brief Called after drawing is complete (called per frame).
     */
    virtual void doDrawComplete() override;

    /**
     * @brief Handle key events.
     * @param key Key code.
     * @param scancode Scan code.
     * @param action Key action.
     * @param mods Modifier flags.
     */
    void doChar(unsigned int codepoint) override;

    virtual void doKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods) override;

    virtual void doMousePosition(double x, double y) override;
    virtual void doMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods) override;
};

/**
 * @typedef GLFWSceneWindowPtr
 * @brief Shared pointer type for GLFWSceneWindow.
 */
using GLFWSceneWindowPtr = std::shared_ptr<GLFWSceneWindow>;

}; // namespace ivfui
