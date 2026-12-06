#pragma once

/**
 * @file launcher_window.h
 * @brief The launcher: a walkable museum of the examples with ImGui panels.
 */

#include "catalog.h"
#include "code_view.h"
#include "corridor_builder.h"
#include "process_runner.h"

#include <ivf/spot_light.h>
#include <ivf/ssao_effect.h>
#include <ivfui/glfw_scene_window.h>

#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace launcher {

class LauncherWindow : public ivfui::GLFWSceneWindow {
public:
    LauncherWindow(int width, int height, const std::string &title, Catalog catalog);

    [[nodiscard]] static std::shared_ptr<LauncherWindow> create(int width, int height, const std::string &title,
                                                                Catalog catalog);

    int onSetup() override;
    void onUpdate() override;
    void onDrawUi() override;
    void onKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods) override;
    void onMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods) override;
    void onMousePosition(double x, double y) override;
    void onScroll(double xoffset, double yoffset) override;
    void onDoubleClick(ivf::MouseButton button, ivf::Modifiers mods) override;
    void onClose() override;

protected:
    void doKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods) override;

private:
    // Navigation
    enum class Area {
        Lobby,
        Spine,
        Wing
    };
    struct Place {
        Area area{Area::Lobby};
        int hall{-1};
    };
    [[nodiscard]] Place placeOf(glm::vec3 p) const;
    void travelTo(glm::vec3 eye, float yaw, float pitch = 0.0f);
    void travelToExhibit(int exhibit);
    void travelToHall(int hall);
    void step(int direction);
    void updateWalking(float dt);
    void updateTravel(float dt);
    void updateProximity();
    void updateHover();
    void applyCamera();
    void updateSpotLights(float dt);
    [[nodiscard]] bool collides(glm::vec2 p) const;

    // Running
    void run(int exhibit);
    void generateThumbnail(int exhibit);
    void pollRunner();
    [[nodiscard]] std::filesystem::path logFile(const std::string &name) const;
    void readLogTail(const std::filesystem::path &file);

    // Panels
    void drawDirectory();
    void drawPlaque();
    void drawMinimap();
    void drawRunOverlay();
    void drawFallbackLabels();
    void select(int exhibit);
    [[nodiscard]] bool matchesSearch(int exhibit) const;
    void applySearchHighlight();

    // Settings
    void loadSettings();
    void saveSettings();

    Catalog m_catalog;
    std::unique_ptr<CorridorBuilder> m_builder;
    FloorPlan m_plan;
    CodeView m_codeView;
    ProcessRunner m_runner;

    // Camera
    glm::vec3 m_eye{0.0f, EyeHeight, 10.0f};
    float m_yaw{0.0f};
    float m_pitch{0.0f};
    bool m_looking{false};
    bool m_leftDown{false}; ///< Left button held: a drag looks around, a click travels.
    bool m_dragged{false};
    double m_pressX{0.0};
    double m_pressY{0.0};
    double m_lastMouseX{0.0};
    double m_lastMouseY{0.0};

    // Gallery spot lights that follow the viewer: the pictures nearest to the eye are lit
    struct SpotSlot {
        ivf::SpotLightPtr light;
        int spot{-1};      ///< Index in FloorPlan::spots, -1 if free.
        float level{0.0f}; ///< Fade 0..1.
    };
    std::vector<SpotSlot> m_spotSlots;
    ivf::SsaoEffectPtr m_ssao;

    // Travel along a path of points
    bool m_traveling{false};
    std::vector<glm::vec3> m_path;
    float m_pathLength{0.0f};
    float m_pathPos{0.0f};
    float m_travelSpeed{8.0f};
    float m_finalYaw{0.0f};
    float m_finalPitch{0.0f};

    // Selection
    int m_current{-1};   ///< Exhibit shown in the plaque and the code view.
    int m_hoverSpot{-1}; ///< Spot under the mouse.
    bool m_showCode{false};
    bool m_showMap{true};
    bool m_showDirectory{true};
    char m_search[64]{};
    std::set<std::string> m_visited;

    // Child process
    int m_runningExhibit{-1};
    bool m_generating{false}; ///< The child renders a thumbnail.
    double m_runStart{0.0};
    double m_runElapsed{0.0};
    std::string m_runError;
    std::vector<std::string> m_logTail;
    int m_lastExitCode{0};
    int m_lastRunExhibit{-1};

    // Idle and attract mode
    double m_idleTime{0.0};
    bool m_attract{false};
    double m_attractTimer{0.0};
    bool m_scripted{false}; ///< Screenshot/test run: fixed view, no saved state, no attract mode.
};

} // namespace launcher
