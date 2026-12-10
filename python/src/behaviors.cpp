// Behaviors: what a node does by itself, as classes or functions in Python. They replace
// subclassing nodes, whose virtual functions Python cannot override.

#include "behaviors.h"

#include <nanobind/stl/vector.h>
#include <nanobind/trampoline.h>

#include <ivf/behaviors.h>
#include <ivf/composite_node.h>
#include <ivfmath/spline.h>

#include <exception>

namespace ivfpy {

namespace {

// Behaviors that hold Python objects, which their nodes keep alive out of sight of Python's
// garbage collector: they leave their nodes when the window closes and at exit
struct PythonBehavior {
    virtual ~PythonBehavior() = default;
    virtual bool wantsMouse() const { return false; }
};

// Behaviors run in the middle of a frame or of a GLFW callback: an exception is kept until that is over
template <typename Call> void guarded(Call call)
{
    auto &pending = application().pending;
    if (pending)
        return;
    nb::gil_scoped_acquire gil;
    try
    {
        call();
    }
    catch (...)
    {
        pending = std::current_exception();
    }
}

class PyBehavior : public ivf::Behavior, public PythonBehavior {
public:
    nb::detail::trampoline nb_trampoline{this};

    void onStart(ivf::Node *owner) override { call("on_start", owner); }
    void onUpdate(ivf::Node *owner, float dt) override { call("on_update", owner, dt); }
    void onMouseEnter(ivf::Node *owner) override { call("on_mouse_enter", owner); }
    void onMouseLeave(ivf::Node *owner) override { call("on_mouse_leave", owner); }
    void onClick(ivf::Node *owner, ivf::MouseButton button) override { call("on_click", owner, button); }

    bool wantsMouse() const override
    {
        for (const char *name : {"on_mouse_enter", "on_mouse_leave", "on_click"})
            if (nb::detail::ticket(nb_trampoline, name, nb::detail::str_hash(name), false).key.is_valid())
                return true;
        return false;
    }

private:
    template <typename... Args> void call(const char *name, ivf::Node *owner, const Args &...args)
    {
        guarded([&] {
            const nb::detail::ticket ticket(nb_trampoline, name, nb::detail::str_hash(name), false);
            if (ticket.key.is_valid())
                nb_trampoline.base().attr(ticket.key)(owner->shared_from_this(), args...);
        });
    }
};

// A function (node, dt)
class FunctionBehavior : public ivf::Behavior, public PythonBehavior {
public:
    explicit FunctionBehavior(nb::object function) : m_function(std::move(function)) {}
    ~FunctionBehavior() override
    {
        if (nb::is_alive())
        {
            nb::gil_scoped_acquire gil; // nodes are freed while frames are drawn, too
            m_function.reset();
        }
        else
            m_function.release();
    }
    void onUpdate(ivf::Node *owner, float dt) override
    {
        guarded([&] { m_function(owner->shared_from_this(), dt); });
    }
    const nb::object &function() const { return m_function; }

private:
    nb::object m_function;
};

// Nodes that got a behavior from Python
std::vector<std::weak_ptr<ivf::Node>> g_hosts;

void remember(const ivf::NodePtr &node)
{
    if (g_hosts.size() == g_hosts.capacity()) // before it grows
        std::erase_if(g_hosts, [](const auto &host) { return host.expired(); });
    g_hosts.push_back(node);
}

void dropFrom(ivf::Node &node)
{
    const auto all = node.behaviors(); // a copy
    for (const auto &behavior : all)
        if (dynamic_cast<PythonBehavior *>(behavior.get()) != nullptr)
            node.removeBehavior(behavior);
}

// In Python a function stays a function: an object around it would be part of a reference cycle
// that Python's garbage collector cannot see
nb::object toPython(const ivf::BehaviorPtr &behavior)
{
    if (const auto *function = dynamic_cast<FunctionBehavior *>(behavior.get()))
        return function->function();
    return nb::cast(behavior);
}

nb::object addBehavior(const ivf::NodePtr &self, const nb::object &what)
{
    ivf::BehaviorPtr behavior;
    if (nb::isinstance<ivf::Behavior>(what))
        behavior = nb::cast<ivf::BehaviorPtr>(what);
    else if (PyCallable_Check(what.ptr()) && !PyType_Check(what.ptr()))
        behavior = std::make_shared<FunctionBehavior>(what);
    else
        throw nb::type_error("A behavior is an object of a Behavior class or a function (node, dt)");
    const auto *python = dynamic_cast<PythonBehavior *>(behavior.get());
    if ((python && python->wantsMouse()) || dynamic_cast<ivf::HoverHighlightBehavior *>(behavior.get()))
        application().mouseBehaviors = true;
    if (python)
        remember(self);
    self->addBehavior(behavior);
    return what;
}

void removeBehavior(ivf::Node &self, nb::handle what)
{
    const auto all = self.behaviors(); // a copy
    for (const auto &behavior : all)
        if (toPython(behavior).equal(what))
            self.removeBehavior(behavior);
}



std::shared_ptr<ivfmath::Spline> makeSpline(const ArrayLike &points)
{
    const auto all = toVectors<glm::vec3>(points, "points");
    if (all.size() < 2)
        throw nb::value_error("A spline needs at least two points");
    auto spline = ivfmath::Spline::create();
    for (const auto &point : all)
        spline->addPoint(point);
    return spline;
}

} // namespace

void dropPythonBehaviors(ivf::CompositeNode &group)
{
    dropFrom(group);
    for (size_t i = 0; i < group.count(); ++i)
        if (const auto child = group.at(i))
        {
            if (auto *inner = dynamic_cast<ivf::CompositeNode *>(child.get()))
                dropPythonBehaviors(*inner);
            else
                dropFrom(*child);
        }
}

void dropAllPythonBehaviors()
{
    const auto hosts = std::exchange(g_hosts, {});
    for (const auto &host : hosts)
        if (const auto node = host.lock())
            dropFrom(*node);
}

void bindNodeBehaviors(nb::class_<ivf::Node> &node)
{
    node.def("add_behavior", &addBehavior, "behavior"_a,
             nb::sig("def add_behavior(self, behavior: B) -> B"),
             "Let the node do something by itself, with a Behavior or a function (node, dt) called in each\n"
             "frame. Returns it, so this is a decorator for functions, too.\n\n"
             "Closing a window removes behaviors made in Python from the nodes in it.")
        .def("remove_behavior", &removeBehavior, "behavior"_a)
        .def("clear_behaviors", [](ivf::Node &self) { self.clearBehaviors(); })
        .def_prop_ro(
            "behaviors",
            [](const ivf::Node &self) {
                nb::list all;
                for (const auto &behavior : self.behaviors())
                    all.append(toPython(behavior));
                return all;
            },
            nb::sig("def behaviors(self) -> list[typing.Any]"), "The behaviors and functions in the order added, as a new list.");
}

void bindBehaviors(nb::module_ &m)
{
    m.attr("B") = nb::module_::import_("typing").attr("TypeVar")("B");
    const auto nothing = [](ivf::Behavior &, const nb::args &) {};
    nb::class_<ivf::Behavior, PyBehavior>(
        m, "Behavior", nb::is_weak_referenceable(),
        "What a node does by itself. Override the methods needed and give an object to\n"
        "node.add_behavior():\n\n"
        "    class Spin(ivf2.Behavior):\n"
        "        def on_update(self, node, dt):\n"
        "            node.rotation_angle += 45 * dt\n\n"
        "A behavior on a group or model gets the mouse events of everything in it. A class with its own\n"
        "__init__() has to call super().__init__().")
        .def(nb::init<>())
        .def("on_start", nothing, nb::sig("def on_start(self, node: typing.Any) -> None"),
             "Called once before the first on_update().")
        .def("on_update", nothing, nb::sig("def on_update(self, node: typing.Any, dt: float) -> None"),
             "Called before each frame with the seconds since the last one.")
        .def("on_mouse_enter", nothing, nb::sig("def on_mouse_enter(self, node: typing.Any) -> None"))
        .def("on_mouse_leave", nothing, nb::sig("def on_mouse_leave(self, node: typing.Any) -> None"))
        .def("on_click", nothing, nb::sig("def on_click(self, node: typing.Any, button: MouseButton) -> None"),
             "A mouse button was pressed and released on the node.");

    nb::class_<ivf::SpinBehavior, ivf::Behavior>(m, "SpinBehavior", nb::is_final(), "Turns a node all the time.")
        .def(nb::new_([](glm::vec3 axis, float speed) { return std::make_shared<ivf::SpinBehavior>(axis, speed); }),
             "axis"_a = nb::make_tuple(0, 1, 0), "speed"_a = 45.0f, "speed is in degrees per second.");
    nb::class_<ivf::PulseBehavior, ivf::Behavior>(m, "PulseBehavior", nb::is_final(), "Grows and shrinks a node.")
        .def(nb::new_([](float minimum, float maximum, float frequency) {
                 return std::make_shared<ivf::PulseBehavior>(minimum, maximum, frequency);
             }),
             "minimum"_a = 0.8f, "maximum"_a = 1.2f, "frequency"_a = 1.0f,
             "The smallest and largest scale, and how often per second.");
    nb::class_<ivf::HoverHighlightBehavior, ivf::Behavior>(m, "HoverHighlightBehavior", nb::is_final(),
                                                           "Changes the material while the mouse is on a node.")
        .def(nb::new_([](ivf::MaterialPtr normal, ivf::MaterialPtr hover) {
                 return std::make_shared<ivf::HoverHighlightBehavior>(normal, hover);
             }),
             "normal"_a, "hover"_a);

    using S = ivfmath::Spline;
    nb::class_<S>(m, "Spline", "A smooth curve through points.")
        .def(nb::new_(&makeSpline), "points"_a, "points is an array (n, 3).")
        .def_prop_ro("length", &S::totalLength)
        .def("position", &S::positionByDistance, "distance"_a, "The point at a distance from the start.")
        .def("__len__", &S::size);
    nb::class_<ivf::FollowSplineBehavior, ivf::Behavior>(m, "FollowSplineBehavior", nb::is_final(),
                                                         "Moves a node along a spline.")
        .def(nb::new_([](std::shared_ptr<S> spline, float speed, bool loop) {
                 return std::make_shared<ivf::FollowSplineBehavior>(spline, speed, loop);
             }),
             "spline"_a, "speed"_a = 1.0f, "loop"_a = true, "speed is in units per second.");
}

} // namespace ivfpy
