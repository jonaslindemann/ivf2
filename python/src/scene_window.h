#pragma once
// The window class behind ivf2.SceneWindow, and the application that runs it (window.cpp); its
// events are in events.cpp.

#include "bindings.h"

#include <nanobind/trampoline.h>

#include <ivfui/glfw_application.h>
#include <ivfui/glfw_scene_window.h>

#include <array>
#include <exception>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace ivfpy {

using Window = ivfui::GLFWSceneWindow;
class PySceneWindow;

struct Application {
    std::shared_ptr<ivfui::GLFWApplication> app;
    std::vector<PySceneWindow *> windows; // all that exist, also those not shown yet
    std::exception_ptr pending;           // from a Python callback, raised when the frame is over
    bool running{false};
    bool mouseBehaviors{false}; // behaviors want to know about the mouse: windows watch it
};

Application &application();
void raisePending();

// The window with its OpenGL context current; an error if it was closed
Window &open(Window &window);

// What a window tells Python, in the order of eventNames: methods to override in a subclass, or
// decorators adding a function to one window
enum class Event {
    Setup,
    Update,
    Resize,
    Close,
    Key,
    KeyRelease,
    MousePress,
    MouseRelease,
    MouseMove,
    MouseDrag,
    Click,
    DoubleClick,
    Scroll,
    EnterNode,
    LeaveNode,
    Ui,
    Count
};
constexpr size_t eventCount = static_cast<size_t>(Event::Count);
extern const std::array<const char *, eventCount> eventNames;

// Every Python window is one of these, also without a Python subclass
class PySceneWindow : public ivfui::GLFWSceneWindow {
public:
    nb::detail::trampoline nb_trampoline{this};
    bool added{false};     // known to the application
    bool testMouse{false}; // tests move the mouse of a hidden window

    // Functions added with the decorators; Python's garbage collector sees them (window.cpp)
    std::array<std::vector<nb::object>, eventCount> handlers;
    nb::object animator; // timers and tweens (ivf2/_animation.py), called before on_update()

    std::map<std::string, int> panels; // frames each panel was shown in (ui.cpp)

    PySceneWindow(int width, int height, const std::string &title);
    ~PySceneWindow() override;

    void addHandler(Event event, nb::object function);
    void clearHandlers();
    std::optional<glm::dvec2> mousePosition(); // nothing while it is outside

    // Input as GLFW reports it
    void testKey(ivf::Key key, ivf::InputAction action, ivf::Modifiers mods) { doKey(key, 0, action, mods); }
    void testMouseMove(double x, double y);
    void testMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods);
    void testScroll(double dx, double dy) { doScroll(dx, dy); }
    void testUiMouse(double x, double y, bool pressed);

protected:
    int onSetup() override;
    void onUpdate() override;
    void onResize(int width, int height) override;
    void onClose() override;
    void onKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods) override;
    void onMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods) override;
    void onMousePosition(double x, double y) override;
    void onMouseDrag(double x, double y, double dx, double dy, ivf::MouseButton button) override;
    void onDoubleClick(ivf::MouseButton button, ivf::Modifiers mods) override;
    void onScroll(double dx, double dy) override;
    void onEnterNode(ivf::Node *node) override;
    void onLeaveNode(ivf::Node *node) override;
    void onDrawUi() override;
    void doClickNode(const ivf::NodePtr &, ivf::MouseButton) override {} // on_click() sends it, not a press
    bool cursorOverWindow() override;

private:
    template <typename Call> void guarded(Call call);
    template <typename... Args> void emit(Event event, const Args &...args);
    void emitMouse(Event event, ivf::MouseButton button, ivf::Modifiers mods, double dx = 0.0, double dy = 0.0);
    void emitUi(); // for ui.cpp: emit() is known only in events.cpp
    bool overrides(Event event);
    void watchNodes();

    // Keys and buttons pressed in the scene, not in the user interface: their releases are events
    std::set<ivf::Key> m_keys;
    std::set<ivf::MouseButton> m_buttons;
    ivf::Modifiers m_mods; // of the last button
    double m_x{0.0}, m_y{0.0};
    double m_pressX{0.0}, m_pressY{0.0};
    bool m_double{false}; // the press that follows is the second of a double click
    bool m_moved{false};  // since the press, too far for a click
};

void bindEvents(nb::module_ &m);
void bindUi(nb::module_ &m);
void bindWindowEvents(nb::class_<Window, PySceneWindow> &cls);

} // namespace ivfpy
