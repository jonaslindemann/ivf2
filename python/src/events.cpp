// Events of a window: what GLFW reports, sent to Python, and picking.
//
// One name serves both styles. A subclass overrides on_key(); on an ordinary window the same
// name is a decorator, because the base method keeps a function it is called with.

#include "scene_window.h"

#include <nanobind/stl/vector.h>

#include <imgui.h>

#include <ivf/render_queue.h>

#include <cmath>
#include <unordered_set>

namespace ivfpy {

const std::array<const char *, eventCount> eventNames{
    "on_setup",       "on_update",      "on_resize",        "on_close",      "on_key",
    "on_key_release", "on_mouse_press", "on_mouse_release", "on_mouse_move", "on_mouse_drag",
    "on_click",       "on_double_click", "on_scroll",       "on_enter_node", "on_leave_node",
    "on_ui"};

namespace {

// Dragging moves the camera: a press and release farther apart than this is no click
constexpr double clickTolerance = 4.0;

struct Hit {
    ivf::NodePtr node; // RayHit has a raw pointer
    ivf::RayHit ray;
};

struct KeyEvent {
    ivf::Modifiers mods;
    ivf::Key key;
    bool repeat;
};

struct MouseEvent {
    ivf::Modifiers mods;
    double x, y, dx, dy;
    ivf::MouseButton button;
    nb::object window; // a weak reference: an event kept by the script must not keep the window
    bool picked{false};
    std::optional<Hit> hit{};
};

std::optional<Hit> pick(Window &window, double x, double y, const ivf::PickOptions &options = {})
{
    const ivf::RayHit ray = open(window).pick(x, y, options);
    if (!ray)
        return std::nullopt;
    return Hit{ray.node->shared_from_this(), ray};
}

std::optional<Hit> pickExcept(Window &window, double x, double y,
                              const std::optional<std::variant<ivf::NodePtr, std::vector<ivf::NodePtr>>> &skip,
                              bool boundsFallback, bool includeTransparent, std::optional<float> maxDistance)
{
    std::unordered_set<const ivf::Node *> skipped;
    if (skip)
    {
        if (const auto *node = std::get_if<ivf::NodePtr>(&*skip))
            skipped.insert(node->get());
        else
            for (const auto &each : std::get<std::vector<ivf::NodePtr>>(*skip))
                skipped.insert(each.get());
    }

    ivf::PickOptions options;
    options.boundsFallback = boundsFallback;
    options.includeTransparent = includeTransparent;
    if (maxDistance)
        options.maxDistance = *maxDistance;
    if (!skipped.empty())
        options.skip = [&skipped](const ivf::DrawItem &item) {
            if (skipped.contains(item.node))
                return true;
            for (auto parent = item.node->parent(); parent; parent = parent->parent())
                if (skipped.contains(parent.get()))
                    return true;
            return false;
        };
    return pick(window, x, y, options);
}

// Over a panel or the menu the interface gets the mouse, in a text field the keyboard
bool uiWantsMouse()
{
    return ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureMouse;
}

bool uiWantsKeys()
{
    return ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput;
}

template <typename T> void defModifiers(nb::class_<T> &cls)
{
    cls.def_prop_ro("shift", [](const T &self) { return self.mods.shift(); })
        .def_prop_ro("control", [](const T &self) { return self.mods.control(); })
        .def_prop_ro("alt", [](const T &self) { return self.mods.alt(); })
        .def_prop_ro(
            "super", [](const T &self) { return self.mods.super(); }, "The Windows or Command key.");
}

} // namespace

// --- Sending events ------------------------------------------------------------------------------

// Calls the method if a Python subclass defines it, then the functions added with the decorator.
// GLFW's callbacks are C code, so a Python exception must not pass through: it is kept until the
// frame is over.
template <typename Call> void PySceneWindow::guarded(Call call)
{
    auto &pending = application().pending;
    if (pending)
        return;
    nb::gil_scoped_acquire gil;
    bool called = true;
    try
    {
        called = call();
    }
    catch (...)
    {
        pending = std::current_exception();
    }
    if (called && ref())
        makeCurrent(); // Python may have used another window
}

template <typename... Args> void PySceneWindow::emit(Event event, const Args &...args)
{
    guarded([&] {
        const char *name = eventNames[static_cast<size_t>(event)];
        bool called = false;
        {
            nb::detail::ticket ticket(nb_trampoline, name, nb::detail::str_hash(name), false);
            if (ticket.key.is_valid())
            {
                called = true;
                nb_trampoline.base().attr(ticket.key)(args...);
            }
        }
        const auto functions = handlers[static_cast<size_t>(event)]; // a copy: they may add more
        for (const auto &function : functions)
        {
            called = true;
            function(args...);
        }
        return called;
    });
}

void PySceneWindow::emitUi()
{
    emit(Event::Ui);
}

bool PySceneWindow::overrides(Event event)
{
    const char *name = eventNames[static_cast<size_t>(event)];
    nb::gil_scoped_acquire gil;
    const nb::detail::ticket ticket(nb_trampoline, name, nb::detail::str_hash(name), false);
    return ticket.key.is_valid();
}

void PySceneWindow::addHandler(Event event, nb::object function)
{
    if (event == Event::EnterNode || event == Event::LeaveNode)
    {
        open(*this);
        watchNodes();
    }
    handlers[static_cast<size_t>(event)].push_back(std::move(function));
}

void PySceneWindow::clearHandlers()
{
    const auto dropped = std::exchange(handlers, {}); // freeing them may run Python code
    const auto droppedAnimator = std::exchange(animator, {});
}

// Hover events cost a ray per mouse movement, so only windows that listen have them
void PySceneWindow::watchNodes()
{
    setSelectionMethod(ivfui::SelectionMethod::Ray);
    setSelectionEnabled(true);
}

void PySceneWindow::emitMouse(Event event, ivf::MouseButton button, ivf::Modifiers mods, double dx, double dy)
{
    if (application().pending)
        return;
    nb::gil_scoped_acquire gil;
    emit(event, nb::cast(MouseEvent{mods, m_x, m_y, dx, dy, button, nb::weakref(nb_trampoline.base())}));
}

// --- What GLFW reports ---------------------------------------------------------------------------

int PySceneWindow::onSetup()
{
    if (overrides(Event::EnterNode) || overrides(Event::LeaveNode))
        watchNodes();
    emit(Event::Setup);
    return application().pending ? -1 : 0;
}

void PySceneWindow::onUpdate()
{
    makeCurrent(); // behaviors ran before
    if (application().mouseBehaviors && !selectionEnabled())
        watchNodes();
    guarded([this] {
        const nb::object animations = animator; // closing the window drops it
        if (!animations.is_valid())
            return false;
        animations(frameTime());
        return true;
    });
    emit(Event::Update, frameTime());
}

void PySceneWindow::onResize(int width, int height)
{
    emit(Event::Resize, width, height);
}

void PySceneWindow::onClose()
{
    emit(Event::Close);
}

void PySceneWindow::onKey(ivf::Key key, int, ivf::InputAction action, ivf::Modifiers mods)
{
    if (action == ivf::InputAction::Press)
    {
        if (uiWantsKeys())
            return;
        m_keys.insert(key);
    }
    else if (!m_keys.contains(key))
        return;
    const bool release = action == ivf::InputAction::Release;
    if (release)
        m_keys.erase(key);
    nb::gil_scoped_acquire gil;
    emit(release ? Event::KeyRelease : Event::Key, KeyEvent{mods, key, action == ivf::InputAction::Repeat});
}

void PySceneWindow::onMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods)
{
    if (!testMouse)
        glfwGetCursorPos(ref(), &m_x, &m_y); // a window opened under the mouse had no movement yet
    const bool twice = std::exchange(m_double, false);
    m_mods = mods;
    if (action == ivf::InputAction::Press)
    {
        if (uiWantsMouse())
            return;
        m_buttons.insert(button);
        m_pressX = m_x;
        m_pressY = m_y;
        m_moved = false;
        emitMouse(Event::MousePress, button, mods);
        if (twice)
            emitMouse(Event::DoubleClick, button, mods);
    }
    else if (m_buttons.erase(button) > 0)
    {
        emitMouse(Event::MouseRelease, button, mods);
        if (!m_moved)
        {
            if (application().mouseBehaviors)
                if (const auto hit = ivfpy::pick(*this, m_x, m_y))
                    ivfui::GLFWSceneWindow::doClickNode(hit->node, button); // on_click() of behaviors
            emitMouse(Event::Click, button, mods);
        }
    }
}

void PySceneWindow::onDoubleClick(ivf::MouseButton, ivf::Modifiers)
{
    m_double = true; // GLFWWindow reports it before the press it belongs to
}

void PySceneWindow::onMousePosition(double x, double y)
{
    const double dx = x - m_x, dy = y - m_y;
    m_x = x;
    m_y = y;
    if (std::hypot(x - m_pressX, y - m_pressY) > clickTolerance)
        m_moved = true;
    if (m_buttons.empty() && uiWantsMouse())
        return;
    emitMouse(Event::MouseMove, ivf::MouseButton::None, m_buttons.empty() ? ivf::Modifiers() : m_mods, dx, dy);
}

void PySceneWindow::onMouseDrag(double, double, double dx, double dy, ivf::MouseButton button)
{
    if (m_buttons.contains(button))
        emitMouse(Event::MouseDrag, button, m_mods, dx, dy);
}

void PySceneWindow::onScroll(double dx, double dy)
{
    if (!uiWantsMouse())
        emitMouse(Event::Scroll, ivf::MouseButton::None, ivf::Modifiers(), dx, dy);
}

void PySceneWindow::onEnterNode(ivf::Node *node)
{
    nb::gil_scoped_acquire gil;
    emit(Event::EnterNode, node->shared_from_this());
}

void PySceneWindow::onLeaveNode(ivf::Node *node)
{
    nb::gil_scoped_acquire gil;
    emit(Event::LeaveNode, node->shared_from_this());
}

bool PySceneWindow::cursorOverWindow()
{
    if (!testMouse)
        return ivfui::GLFWSceneWindow::cursorOverWindow();
    return m_x >= 0 && m_y >= 0 && m_x < width() && m_y < height();
}

void PySceneWindow::testMouseMove(double x, double y)
{
    testMouse = true;
    doMousePosition(x, y);
}

void PySceneWindow::testMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers mods)
{
    testMouse = true;
    doMouseButton(button, action, mods);
}

std::optional<glm::dvec2> PySceneWindow::mousePosition()
{
    if (!cursorOverWindow())
        return std::nullopt;
    glm::dvec2 position(m_x, m_y);
    if (!testMouse)
        glfwGetCursorPos(ref(), &position.x, &position.y);
    return position;
}

// --- Bindings ------------------------------------------------------------------------------------

namespace {

void bindKeys(nb::module_ &m)
{
    using K = ivf::Key;
    nb::enum_<K> key(m, "Key", "A key, named after its place on a US keyboard.");
    // Runs of keys: the letters, digits, keypad digits and function keys
    const auto several = [&key](const std::string &prefix, K start, int count, auto label) {
        for (int i = 0; i < count; ++i)
            key.value((prefix + label(i)).c_str(), static_cast<K>(static_cast<int>(start) + i));
    };
    several("", K::A, 26, [](int i) { return std::string(1, static_cast<char>('A' + i)); });
    several("DIGIT_", K::Digit0, 10, [](int i) { return std::to_string(i); });
    several("KEYPAD_", K::Keypad0, 10, [](int i) { return std::to_string(i); });
    several("F", K::F1, 25, [](int i) { return std::to_string(i + 1); });
    key.value("UNKNOWN", K::Unknown)
        .value("SPACE", K::Space)
        .value("APOSTROPHE", K::Apostrophe)
        .value("COMMA", K::Comma)
        .value("MINUS", K::Minus)
        .value("PERIOD", K::Period)
        .value("SLASH", K::Slash)
        .value("SEMICOLON", K::Semicolon)
        .value("EQUAL", K::Equal)
        .value("LEFT_BRACKET", K::LeftBracket)
        .value("BACKSLASH", K::Backslash)
        .value("RIGHT_BRACKET", K::RightBracket)
        .value("GRAVE_ACCENT", K::GraveAccent)
        .value("WORLD_1", K::World1)
        .value("WORLD_2", K::World2)
        .value("ESCAPE", K::Escape)
        .value("ENTER", K::Enter)
        .value("TAB", K::Tab)
        .value("BACKSPACE", K::Backspace)
        .value("INSERT", K::Insert)
        .value("DELETE", K::Delete)
        .value("RIGHT", K::Right)
        .value("LEFT", K::Left)
        .value("DOWN", K::Down)
        .value("UP", K::Up)
        .value("PAGE_UP", K::PageUp)
        .value("PAGE_DOWN", K::PageDown)
        .value("HOME", K::Home)
        .value("END", K::End)
        .value("CAPS_LOCK", K::CapsLock)
        .value("SCROLL_LOCK", K::ScrollLock)
        .value("NUM_LOCK", K::NumLock)
        .value("PRINT_SCREEN", K::PrintScreen)
        .value("PAUSE", K::Pause)
        .value("KEYPAD_DECIMAL", K::KeypadDecimal)
        .value("KEYPAD_DIVIDE", K::KeypadDivide)
        .value("KEYPAD_MULTIPLY", K::KeypadMultiply)
        .value("KEYPAD_SUBTRACT", K::KeypadSubtract)
        .value("KEYPAD_ADD", K::KeypadAdd)
        .value("KEYPAD_ENTER", K::KeypadEnter)
        .value("KEYPAD_EQUAL", K::KeypadEqual)
        .value("LEFT_SHIFT", K::LeftShift)
        .value("LEFT_CONTROL", K::LeftControl)
        .value("LEFT_ALT", K::LeftAlt)
        .value("LEFT_SUPER", K::LeftSuper)
        .value("RIGHT_SHIFT", K::RightShift)
        .value("RIGHT_CONTROL", K::RightControl)
        .value("RIGHT_ALT", K::RightAlt)
        .value("RIGHT_SUPER", K::RightSuper)
        .value("MENU", K::Menu);

    using B = ivf::MouseButton;
    nb::enum_<B>(m, "MouseButton")
        .value("LEFT", B::Left)
        .value("RIGHT", B::Right)
        .value("MIDDLE", B::Middle)
        .value("BUTTON_4", B::Button4)
        .value("BUTTON_5", B::Button5)
        .value("BUTTON_6", B::Button6)
        .value("BUTTON_7", B::Button7)
        .value("BUTTON_8", B::Button8);
}

std::optional<Hit> eventHit(MouseEvent &event)
{
    if (!event.picked)
    {
        const nb::object window = event.window();
        if (window.is_none())
            throw std::runtime_error("The window of this event is gone");
        event.hit = pick(nb::cast<Window &>(window), event.x, event.y);
        event.picked = true;
    }
    return event.hit;
}

std::optional<ivf::MouseButton> eventButton(const MouseEvent &event)
{
    return event.button == ivf::MouseButton::None ? std::nullopt : std::optional(event.button);
}

} // namespace

void bindEvents(nb::module_ &m)
{
    bindKeys(m);

    nb::class_<Hit>(m, "Hit", "Where a ray from the camera met the scene.")
        .def_prop_ro(
            "node", [](const Hit &self) { return self.node; },
            "The node that was hit; in a model or group this is one of its parts.")
        .def_prop_ro("position", [](const Hit &self) { return self.ray.position; }, "In world coordinates.")
        .def_prop_ro(
            "normal", [](const Hit &self) { return self.ray.normal; }, "Of the surface, on the side of the camera.")
        .def_prop_ro("distance", [](const Hit &self) { return self.ray.distance; }, "From the camera's near plane.")
        .def_prop_ro(
            "triangle",
            [](const Hit &self) { return self.ray.triangle < 0 ? std::nullopt : std::optional(self.ray.triangle); },
            "Index of the triangle, or None if only the bounding box was hit (lines, text).")
        .def_prop_ro(
            "point",
            [](const Hit &self) { return self.ray.point < 0 ? std::nullopt : std::optional(self.ray.point); },
            "Index of the point of an ivf2.vis.PointCloud, otherwise None.")
        .def_prop_ro(
            "barycentric", [](const Hit &self) { return self.ray.barycentric; },
            "Weights of the second and third corner of the triangle.")
        .def_prop_ro("exact", [](const Hit &self) { return self.ray.exact; }, "False for a bounding box.")
        .def("__repr__", [](const Hit &self) {
            const auto &p = self.ray.position;
            return nb::str("Hit(node={!r}, position=({:.4g}, {:.4g}, {:.4g}))").format(self.node, p.x, p.y, p.z);
        });

    nb::class_<KeyEvent> keyEvent(m, "KeyEvent");
    keyEvent.def_prop_ro("key", [](const KeyEvent &self) { return self.key; })
        .def_prop_ro(
            "repeat", [](const KeyEvent &self) { return self.repeat; }, "True when the key is held down and repeats.")
        .def("__repr__", [](const KeyEvent &self) { return nb::str("KeyEvent({})").format(self.key); });
    defModifiers(keyEvent);

    nb::class_<MouseEvent> mouseEvent(m, "MouseEvent");
    mouseEvent
        .def_prop_ro(
            "x", [](const MouseEvent &self) { return self.x; }, "From the left edge of the window, in its units.")
        .def_prop_ro("y", [](const MouseEvent &self) { return self.y; }, "From the top edge.")
        .def_prop_ro(
            "dx", [](const MouseEvent &self) { return self.dx; },
            "Distance moved since the last event, or scrolled sideways.")
        .def_prop_ro(
            "dy", [](const MouseEvent &self) { return self.dy; },
            "Distance moved down since the last event, or scrolled up.")
        .def_prop_ro("button", &eventButton, "None for movement and scrolling.")
        .def_prop_ro("hit", &eventHit, "What is under the mouse, or None; looked up when first asked for.")
        .def("__repr__", [](const MouseEvent &self) {
            return nb::str("MouseEvent(x={:g}, y={:g}, button={})").format(self.x, self.y, eventButton(self));
        });
    defModifiers(mouseEvent);
}

void bindWindowEvents(nb::class_<Window, PySceneWindow> &cls)
{
    static const std::array<const char *, eventCount> docs{
        "on_setup(): create the scene; called once before the first frame.",
        "on_update(dt): called before each frame with the seconds since the last one.",
        "on_resize(width, height): also called once before the first frame.",
        "on_close(): the window is about to close.",
        "on_key(event): a key was pressed or repeats (event.repeat).\n\n"
        "The window itself uses A, C, E, F, G, H, S, V, the digits and Ctrl+G, M, R; press ? in it for a list.",
        "on_key_release(event)",
        "on_mouse_press(event)",
        "on_mouse_release(event)",
        "on_mouse_move(event)",
        "on_mouse_drag(event): the mouse moved by event.dx and event.dy with a button held down.",
        "on_click(event): a button was pressed and released in one place; event.hit is what was clicked.\n\n"
        "Dragging moves the camera and is no click.",
        "on_double_click(event): follows on_mouse_press() of the second press.",
        "on_scroll(event): the wheel turned by event.dy.",
        "on_enter_node(node): the mouse moved onto a node.",
        "on_leave_node(node): the mouse left a node, or the node left the scene.",
        "on_ui(): show panels with ivf2.ui; called in each frame."};
    static const auto signatures = [] {
        std::array<std::string, eventCount> result;
        for (size_t i = 0; i < eventCount; ++i)
            result[i] = std::string("def ") + eventNames[i] +
                        "(self, *args: typing.Any, **kwargs: typing.Any) -> typing.Any";
        return result;
    }();

    // Called with a function they are decorators. An override may call super(), which does nothing.
    for (size_t i = 0; i < eventCount; ++i)
        cls.def(
            eventNames[i],
            [i](Window &self, const nb::args &args, const nb::kwargs &kwargs) -> nb::object {
                if (args.size() != 1 || kwargs.size() != 0)
                    return nb::none();
                nb::object function = args[0];
                if (!PyCallable_Check(function.ptr()) || nb::isinstance<ivf::Node>(function))
                    return nb::none();
                static_cast<PySceneWindow &>(self).addHandler(static_cast<Event>(i), function);
                return function;
            },
            nb::sig(signatures[i].c_str()), docs[i]);

    cls.def("pick", &pickExcept, "x"_a, "y"_a, nb::kw_only(), "skip"_a = nb::none(), "bounds_fallback"_a = true,
            "include_transparent"_a = true, "max_distance"_a = nb::none(),
            "The nearest surface at a position in the window (as in mouse events), or None.\n\n"
            "skip is a node or a list of nodes to look through, with everything in them. Nodes without\n"
            "triangles are hit at their bounding box unless bounds_fallback is False.")
        .def_prop_ro(
            "mouse_position",
            [](Window &self) -> nb::object {
                const auto position = static_cast<PySceneWindow &>(open(self)).mousePosition();
                if (!position)
                    return nb::none();
                return nb::make_tuple(position->x, position->y);
            },
            nb::sig("def mouse_position(self) -> tuple[float, float] | None"),
            "(x, y), or None while the mouse is outside the window.");

    // For tests: hidden windows get no input
    cls.def(
           "_key",
           [](Window &self, ivf::Key key, int action, int mods) {
               static_cast<PySceneWindow &>(open(self))
                   .testKey(key, static_cast<ivf::InputAction>(action), ivf::Modifiers(mods));
               raisePending();
           },
           "key"_a, "action"_a = 1, "mods"_a = 0)
        .def("_mouse_move",
             [](Window &self, double x, double y) {
                 static_cast<PySceneWindow &>(open(self)).testMouseMove(x, y);
                 raisePending();
             })
        .def(
            "_mouse_button",
            [](Window &self, ivf::MouseButton button, int action, int mods) {
                static_cast<PySceneWindow &>(open(self))
                    .testMouseButton(button, static_cast<ivf::InputAction>(action), ivf::Modifiers(mods));
                raisePending();
            },
            "button"_a, "action"_a, "mods"_a = 0)
        .def("_ui_mouse",
             [](Window &self, double x, double y, bool pressed) {
                 static_cast<PySceneWindow &>(open(self)).testUiMouse(x, y, pressed);
             })
        .def("_scroll", [](Window &self, double dx, double dy) {
            static_cast<PySceneWindow &>(open(self)).testScroll(dx, dy);
            raisePending();
        });
}

} // namespace ivfpy
