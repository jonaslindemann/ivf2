// Windows, the application loop and the shutdown.
//
// The module owns one hidden ivfui::GLFWApplication, created with the first window. At
// interpreter exit (atexit, while Python still works) it destroys the OpenGL context of every
// window that still exists and then GLFW; Python objects left over afterwards hold no GL state.

#include "behaviors.h"
#include "light_fields.h"
#include "scene_window.h"

#include <nanobind/stl/vector.h>

#include <imgui.h>

#include <ivf/composite_node.h>
#include <ivf/effect.h>
#include <ivf/light_manager.h>
#include <ivf/render_context.h>
#include <ivf/tone_mapping.h>
#include <ivfui/camera_manipulator.h>

#include <algorithm>
#include <cstring>
#include <vector>

using namespace ivfpy;

namespace ivfpy {

Application &application()
{
    static Application instance;
    return instance;
}

PySceneWindow::PySceneWindow(int width, int height, const std::string &title)
    : ivfui::GLFWSceneWindow(width, height, title)
{
    application().windows.push_back(this);
    ImGui::GetIO().IniFilename = nullptr; // no imgui.ini wherever a script happens to run
}

PySceneWindow::~PySceneWindow()
{
    std::erase(application().windows, this);
}

void raisePending()
{
    if (application().pending)
        std::rethrow_exception(std::exchange(application().pending, nullptr));
}

Window &open(Window &window)
{
    if (!window.ref())
        throw std::runtime_error("The window is closed");
    window.makeCurrent();
    return window;
}

} // namespace ivfpy

namespace {

// Windows start hidden: run() and show() show them, render() draws them without
struct HiddenScope {
    bool before = ivfui::GLFWWindow::createHidden();
    HiddenScope() { ivfui::GLFWWindow::setCreateHidden(true); }
    ~HiddenScope() { ivfui::GLFWWindow::setCreateHidden(before); }
};

PySceneWindow &python(Window &window)
{
    return static_cast<PySceneWindow &>(window);
}

// A window does not come back once it is closed: free its context, and let go of its callbacks
// and of the window itself
void destroyClosed()
{
    std::vector<nb::object> closed; // freeing a window changes the list of windows
    for (auto *window : application().windows)
        if (window->added && window->isClosing())
            closed.push_back(nb::borrow(window->nb_trampoline.base()));
    for (const auto &object : closed)
    {
        const auto window = nb::cast<std::shared_ptr<Window>>(object);
        window->destroy();
        python(*window).clearHandlers();
        dropPythonBehaviors(*window->scene());
        python(*window).added = false;
        application().app->removeWindow(window);
    }
}

// Known to the application and visible; drawn by run()
void show(const std::shared_ptr<Window> &window)
{
    open(*window);
    if (window->isClosing())
        throw std::runtime_error("The window is closed");
    if (auto &added = python(*window).added; !added)
    {
        application().app->addWindow(window);
        added = true;
    }
    window->show();
}

void run()
{
    auto &state = application();
    struct Running {
        Running() { application().running = true; }
        ~Running()
        {
            application().running = false;
            destroyClosed();
        }
    } running;
    for (bool open = true; open;)
    {
        {
            // Other Python threads run while a frame is drawn; callbacks take the GIL again
            nb::gil_scoped_release release;
            open = state.app->frame();
            if (open)
                state.app->pollEvents();
        }
        raisePending();
        destroyClosed(); // now, not when the last window is closed: it would stay on the screen
        if (PyErr_CheckSignals() != 0) // Ctrl+C
            throw nb::python_error();
    }
}

void shutdown()
{
    auto &state = application();
    for (auto *window : state.windows)
    {
        window->destroy();
        window->clearHandlers();
    }
    dropAllPythonBehaviors();
    state.pending = nullptr;
    state.app.reset();
}

ivf::LightManager &lights(Window &window)
{
    return *open(window).renderContext()->lights();
}

// The camera belongs to its window, which it keeps alive. Python's garbage collector must see
// that: a window in a script refers to the script's variables, the camera among them.
struct Camera {
    nb::object window;
    ivfui::CameraManipulator &get() const { return *open(nb::cast<Window &>(window)).cameraManipulator(); }
};

int traverseCamera(PyObject *self, visitproc visit, void *arg)
{
    Py_VISIT(Py_TYPE(self));
    if (nb::inst_ready(self))
        Py_VISIT(nb::inst_ptr<Camera>(self)->window.ptr());
    return 0;
}

int clearCamera(PyObject *self)
{
    nb::inst_ptr<Camera>(self)->window.reset();
    return 0;
}

// Functions added with the decorators usually refer to the window, or to the script it is in
int traverseWindow(PyObject *self, visitproc visit, void *arg)
{
    Py_VISIT(Py_TYPE(self));
    if (nb::inst_ready(self))
    {
        const auto &window = python(*nb::inst_ptr<Window>(self));
        Py_VISIT(window.animator.ptr());
        for (const auto &functions : window.handlers)
            for (const auto &function : functions)
                Py_VISIT(function.ptr());
    }
    return 0;
}

int clearWindow(PyObject *self)
{
    if (nb::inst_ready(self))
        python(*nb::inst_ptr<Window>(self)).clearHandlers();
    return 0;
}

PyType_Slot windowSlots[] = {{Py_tp_traverse, reinterpret_cast<void *>(traverseWindow)},
                             {Py_tp_clear, reinterpret_cast<void *>(clearWindow)},
                             {0, nullptr}};

PyType_Slot cameraSlots[] = {{Py_tp_traverse, reinterpret_cast<void *>(traverseCamera)},
                             {Py_tp_clear, reinterpret_cast<void *>(clearCamera)},
                             {0, nullptr}};

void bindCamera(nb::module_ &m)
{
    nb::class_<Camera>(m, "Camera", nb::type_slots(cameraSlots), "The camera of a window, moved with the mouse.")
        .def_prop_rw(
            "position", [](const Camera &self) { return self.get().cameraPosition(); },
            [](Camera &self, glm::vec3 position) { self.get().setCameraPosition(position); })
        .def_prop_rw(
            "target", [](const Camera &self) { return self.get().cameraTarget(); },
            [](Camera &self, glm::vec3 target) { self.get().setCameraTarget(target); },
            "The point the camera looks at and turns around.")
        .def_prop_rw(
            "fov", [](const Camera &self) { return self.get().fov(); },
            [](Camera &self, double degrees) { self.get().setFov(degrees); }, "Vertical field of view in degrees.")
        .def_prop_rw(
            "near", [](const Camera &self) { return self.get().nearZ(); },
            [](Camera &self, double distance) { self.get().setNearZ(distance); }, "Distance of the near plane.")
        .def_prop_rw(
            "far", [](const Camera &self) { return self.get().farZ(); },
            [](Camera &self, double distance) { self.get().setFarZ(distance); }, "Distance of the far plane.")
        .def("__eq__",
             [](const Camera &self, nb::handle other) {
                 return nb::isinstance<Camera>(other) && nb::cast<const Camera &>(other).window.is(self.window);
             },
             nb::sig("def __eq__(self, other: object, /) -> bool"))
        .def("__hash__", [](const Camera &self) { return nb::hash(self.window); })
        .def("save", [](Camera &self) { self.get().saveState(); }, "Keep this view for reset().")
        .def("reset", [](Camera &self) { self.get().reset(); }, "Return to the view of save(), or the first one.");
}

// add_..._light(): the light's properties as keywords
template <typename L, typename Cls, typename... F>
void defAddLight(Cls &cls, const char *name, std::shared_ptr<L> (ivf::LightManager::*add)(),
                 const std::tuple<F...> &fields, const char *doc)
{
    std::apply(
        [&](const F &...f) {
            cls.def(
                name,
                [add, f...](Window &self, std::optional<typename F::Value>... values) {
                    auto &manager = lights(self);
                    auto light = (manager.*add)();
                    (applyField(*light, f, values), ...);
                    if (light->castsShadows())
                        manager.setUseShadows(true);
                    return light;
                },
                nb::kw_only(), (nb::arg(f.keyword()) = nb::none())..., doc);
        },
        fields);
}

template <typename Cls> void bindWindowLights(Cls &cls)
{
    defAddLight<ivf::DirectionalLight>(cls, "add_directional_light", &ivf::LightManager::addDirectionalLight,
                                       std::tuple_cat(lightFields<ivf::DirectionalLight>(), directionalLightFields()),
                                       "Add light from far away. New windows have one; see clear_lights().");
    defAddLight<ivf::PointLight>(cls, "add_point_light", &ivf::LightManager::addPointLight,
                                 std::tuple_cat(lightFields<ivf::PointLight>(), pointLightFields()),
                                 "Add light around a position.");
    defAddLight<ivf::SpotLight>(cls, "add_spot_light", &ivf::LightManager::addSpotLight,
                                std::tuple_cat(lightFields<ivf::SpotLight>(), spotLightFields()),
                                "Add a cone of light.");
    cls.def_prop_ro(
           "lights",
           [](Window &self) {
               auto &manager = lights(self);
               std::vector<std::shared_ptr<ivf::Light>> all;
               for (size_t i = 0; i < manager.dirLightCount(); ++i)
                   all.push_back(manager.directionalLight(static_cast<int>(i)));
               for (size_t i = 0; i < manager.pointLightCount(); ++i)
                   all.push_back(manager.pointLight(static_cast<int>(i)));
               for (size_t i = 0; i < manager.spotLightCount(); ++i)
                   all.push_back(manager.spotLight(static_cast<int>(i)));
               return all;
           },
           "All lights of the window, as a new list.")
        .def(
            "clear_lights",
            [](Window &self) {
                open(self).disableHeadlight();
                lights(self).clearLights();
            },
            "Remove all lights, also the one a new window has.")
        .def_prop_rw(
            "shadows", [](Window &self) { return lights(self).useShadows(); },
            [](Window &self, bool use) { lights(self).setUseShadows(use); },
            "Whether lights with cast_shadows do so; adding one turns it on.")
        .def_prop_rw(
            "headlight", [](Window &self) { return open(self).cameraManipulator()->headlight() != nullptr; },
            [](Window &self, bool on) {
                open(self);
                if (on)
                    self.enableHeadlight();
                else
                    self.disableHeadlight();
            },
            "Whether the first directional light shines from the camera.");
}

// Timers and animations are Python code (ivf2/_animation.py): they set properties of Python
// objects. They belong to a window, whose frames drive them.
template <typename Cls> void bindWindowAnimation(Cls &cls)
{
    const auto forward = [&cls](const char *name, const char *signature, const char *doc) {
        cls.def(
            name,
            [name](Window &self, const nb::args &args, const nb::kwargs &kwargs) {
                auto &window = python(open(self));
                if (!window.animator.is_valid())
                    window.animator = nb::module_::import_("ivf2._animation").attr("Animator")();
                return window.animator.attr(name)(*args, **kwargs);
            },
            nb::sig(signature), doc);
    };
    forward("after",
            "def after(self, seconds: float, function: collections.abc.Callable[[], object] | None = None) -> typing.Any",
            "Call a function once after a time, and return a Timer with cancel(). Without a function this is a\n"
            "decorator: @window.after(2.0).");
    forward("every",
            "def every(self, seconds: float, function: collections.abc.Callable[[], object] | None = None) -> typing.Any",
            "Call a function again and again, at most once per frame. Like after().");
    forward("tween",
            "def tween(self, target: object, attribute: str, to: typing.Any, duration: float = 1.0, *, "
            "easing: Easing | str | collections.abc.Callable[[float], float] = 'cubic_in_out', delay: float = 0.0, "
            "loop: bool | str = False, on_complete: collections.abc.Callable[[], object] | None = None) "
            "-> ivf2._animation.Animation",
            "Change a property from its present value to another one:\n\n"
            "    window.tween(cube, \"position\", (0, 2, 0), 1.5, easing=\"bounce_out\")\n\n"
            "Works for numbers, vectors and colors of any object, such as nodes, materials, lights and\n"
            "window.camera. loop can be True or \"ping_pong\". A new animation of the same property replaces the\n"
            "old one.");
    forward("keyframes",
            "def keyframes(self, target: object, attribute: str, times: ArrayLike, values: ArrayLike, *, "
            "interpolation: str = 'linear', delay: float = 0.0, loop: bool | str = False, "
            "on_complete: collections.abc.Callable[[], object] | None = None) -> ivf2._animation.Animation",
            "Lead a property through values at times in seconds. interpolation is \"linear\", \"smooth\" (a curve\n"
            "through the values) or \"step\". See tween() for the rest.");

    cls.def(
        "parameters",
        [](Window &self, const nb::args &args, const nb::kwargs &values) {
            nb::object all = nb::module_::import_("ivf2._parameters").attr("Parameters")(*args, **values);
            python(open(self)).addHandler(Event::Ui, all); // also if the class overrides on_ui()
            return all;
        },
        nb::sig("def parameters(self, title: str = 'Parameters', /, **values: typing.Any) -> ivf2._parameters.Parameters"),
        "Show a panel made from a description, and return an object with the values:\n\n"
        "    p = window.parameters(speed=(0.0, 5.0, 1.0), wireframe=False, color=\"#ff8800\")\n"
        "    ... p.speed ...\n\n"
        "(minimum, maximum, value) is a slider, True or False a checkbox, a number a number to drag, \"#rrggbb\" a\n"
        "color (read as a tuple), other text a text, a list a choice starting with its first item, an enum\n"
        "member a choice of its class, and a function a button that calls it.");
    cls.def(
        "add_shortcut_help",
        [](Window &self, const std::string &keys, const std::string &description, const std::string &group) {
            self.addShortcutHelp(keys, description, group);
        },
        "keys"_a, "description"_a, "group"_a = "Application",
        "List a key of yours in the window that opens with ?.");
}

template <typename Cls> void bindWindowImage(Cls &cls)
{
    cls.def_prop_rw(
           "clear_color", [](Window &self) { return self.clearColor(); },
           [](Window &self, const Color &color) { self.setClearColor(color); }, "The background.")
        .def_prop_rw(
            "tone_mapping", [](Window &self) { return self.toneMapping(); },
            [](Window &self, const EnumArg<ivf::ToneMapping> &mode) {
                self.setToneMapping(enumValue<ivf::ToneMapping>(mode));
            },
            "How bright colors are brought into the range of the screen.")
        .def_prop_rw("exposure", &Window::exposure, &Window::setExposure)
        .def_prop_rw("gamma", &Window::gamma, &Window::setGamma)
        .def_prop_rw("fxaa", &Window::fxaa, &Window::setFxaa, "Smooth edges after drawing.")
        .def_prop_rw("msaa_samples", &Window::msaaSamples, &Window::setMsaaSamples)
        .def_prop_rw("render_to_texture", &Window::renderToTexture, &Window::setRenderToTexture,
                     "Draw to an image first. Effects, tone mapping and FXAA turn it on.")
        .def(
            "add_effect",
            [](Window &self, std::shared_ptr<ivf::Effect> effect) {
                open(self);
                effect->load(); // also again: the program belongs to this window
                if (!effect->program())
                    throw IvfError(ivf::Error{ivf::ErrorCode::CompileFailed,
                                              "The shader of the effect did not compile; the log has the compiler's "
                                              "messages"});
                self.setRenderToTexture(true);
                self.addEffect(effect);
            },
            "effect"_a, "Run an effect after the others. An effect belongs to one window.")
        .def_prop_ro(
            "effects",
            [](Window &self) {
                std::vector<std::shared_ptr<ivf::Effect>> all;
                for (int i = 0; i < self.effectCount(); ++i)
                    all.push_back(self.effect(i));
                return all;
            },
            "The effects in their order, as a new list.")
        .def("clear_effects", [](Window &self) { open(self).clearEffects(); });
}

} // namespace

void bindWindow(nb::module_ &m)
{
    using T = ivf::ToneMapping;
    nb::enum_<T>(m, "ToneMapping")
        .value("NONE", T::None)
        .value("REINHARD", T::Reinhard)
        .value("ACES", T::Aces)
        .value("AGX", T::AgX);

    bindCamera(m);
    bindEvents(m);
    bindBehaviors(m);

    nb::class_<Window, PySceneWindow> cls(
        m, "SceneWindow", nb::is_weak_referenceable(), nb::type_slots(windowSlots),
        "A window with a scene, lights and a camera moved with the mouse.\n\n"
        "It stays hidden until run() or show(). The on_...() methods say what happens in it: override\n"
        "them in a subclass, or use them as decorators on a window:\n\n"
        "    @window.on_update\n"
        "    def move(dt): ...\n\n"
        "A class that overrides a method cannot also use it as a decorator.");
    cls
        // Not nb::init: it would create a plain GLFWSceneWindow unless the class is subclassed in Python
        .def(
            "__init__",
            [](Window *self, int width, int height, const std::string &title) {
                auto &state = application();
                if (!state.app)
                    state.app = ivfui::GLFWApplication::create(); // GLFW must exist before a window
                HiddenScope hidden;
                auto *window = new (static_cast<void *>(self)) PySceneWindow(width, height, title);
                if (!window->prepare())
                {
                    window->~PySceneWindow(); // Python does not know it yet
                    throw std::runtime_error("The default shaders did not compile; the log has the compiler's messages");
                }
            },
            "width"_a = 1024, "height"_a = 768, "title"_a = "ivf2")
        .def_prop_ro("scene", [](Window &self) { return self.scene(); })
        .def_prop_ro("width", &Window::width)
        .def_prop_ro("height", &Window::height)
        .def("add", [](Window &self, ivf::NodePtr node) { self.add(node); }, "node"_a, "Add a node to the scene.")
        .def("remove", [](Window &self, ivf::NodePtr node) { self.remove(node); }, "node"_a)
        .def("clear", &Window::clear, "Remove all nodes but the axis and grid.")
        .def_prop_ro("camera", [](nb::handle_t<Window> self) { return Camera{nb::borrow(self)}; })
        .def(
            "zoom_to_extent", [](Window &self) { open(self).zoomToExtent(); }, "Move the camera to show the whole scene.")
        .def_prop_rw(
            "axis_visible", [](Window &self) { return self.axisVisible(); },
            [](Window &self, bool visible) { self.setAxisVisible(visible); })
        .def_prop_rw(
            "grid_visible", [](Window &self) { return self.gridVisible(); },
            [](Window &self, bool visible) { self.setGridVisible(visible); })
        .def(
            "make_current", [](Window &self) { open(self); },
            "Textures, environments and shaders made from now on belong to this window.")
        .def(
            "close",
            [](Window &self) {
                if (self.ref())
                    self.close();
                raisePending(); // of on_close()
            },
            "Close the window; the frame being drawn is finished.")
        .def(
            "show", [](const std::shared_ptr<Window> &self) { show(self); },
            "Open the window without waiting: run() of any window draws all that are open.")
        .def(
            "run",
            [](std::shared_ptr<Window> self) {
                if (application().running)
                    throw std::runtime_error("The windows are running already; show() opens another one");
                show(self);
                self.reset();
                run();
            },
            "Open the window and draw all open windows until they are closed.")
        .def(
            "render",
            [](Window &self, bool ui) {
                ivf::Result<ivfui::FrameImage> result;
                {
                    nb::gil_scoped_release release;
                    result = self.renderToImage(ui);
                }
                raisePending();
                auto *image = new ivfui::FrameImage(ivfpy::unwrap(std::move(result)));
                nb::capsule owner(image, [](void *p) noexcept { delete static_cast<ivfui::FrameImage *>(p); });
                return nb::ndarray<nb::numpy, unsigned char, nb::ndim<3>, nb::c_contig>(
                    image->pixels.data(),
                    {static_cast<size_t>(image->height), static_cast<size_t>(image->width), size_t(3)}, owner);
            },
            nb::kw_only(), "ui"_a = false, "Draw a frame and return it as an array (height, width, 3) of uint8.");

    bindWindowEvents(cls);
    bindWindowAnimation(cls);
    bindWindowLights(cls);
    bindWindowImage(cls);

    m.def("_shutdown", &shutdown);
    bindUi(m);
}
