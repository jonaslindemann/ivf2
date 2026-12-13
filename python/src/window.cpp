// Windows, the application loop and the shutdown.
//
// The module owns one hidden ivfui::GLFWApplication, created with the first window. At
// interpreter exit (atexit, while Python still works) it destroys the OpenGL context of every
// window that still exists and then GLFW; Python objects left over afterwards hold no GL state.

#include "behaviors.h"
#include "light_fields.h"
#include "scene_window.h"

#include <nanobind/stl/pair.h>
#include <nanobind/stl/vector.h>

#include <GLFW/glfw3.h>

#include <imgui.h>

#include <ivf/composite_node.h>
#include <ivf/effect.h>
#include <ivf/light_manager.h>
#include <ivf/render_context.h>
#include <ivf/tone_mapping.h>
#include <ivfui/camera_manipulator.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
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

// One frame of all open windows, and their input; false when none is open
bool step()
{
    bool open = false;
    {
        // Other Python threads run while a frame is drawn; callbacks take the GIL again
        nb::gil_scoped_release release;
        open = application().app->frame();
        if (open)
            application().app->pollEvents();
    }
    raisePending();
    destroyClosed(); // now, not when the last window is closed: it would stay on the screen
    return open;
}

// For event loops of others (IPython): one frame, unless run() draws them already
bool drawOpenWindows()
{
    auto &state = application();
    if (state.running || !state.app)
        return false;
    state.running = true; // a callback must not call run()
    struct Done {
        ~Done() { application().running = false; }
    } done;
    return step();
}

void run()
{
    struct Running {
        Running() { application().running = true; }
        ~Running()
        {
            application().running = false;
            destroyClosed();
        }
    } running;
    while (step())
        if (PyErr_CheckSignals() != 0) // Ctrl+C
            throw nb::python_error();
}

// Pixels of a frame, of another size and with other multisampling for this one only
nb::object renderImage(Window &self, std::optional<int> width, std::optional<int> height, std::optional<int> samples,
                       bool ui)
{
    open(self);
    if (width.value_or(1) < 1 || height.value_or(1) < 1 || samples.value_or(0) < 0)
        throw nb::value_error("width, height and samples must be positive");
    int windowWidth = 0, windowHeight = 0;
    glfwGetWindowSize(self.ref(), &windowWidth, &windowHeight);
    const float ratio = self.renderContext()->pixelRatio();
    const int oldSamples = self.msaaSamples();
    const bool oldOffscreen = self.renderToTexture();
    const bool resize = width || height;
    const auto units = [ratio](int pixels) { return std::max(1, static_cast<int>(std::lround(pixels / ratio))); };

    struct Restore { // also after an exception from a callback
        std::function<void()> undo;
        ~Restore() { undo(); }
    } restore{[&] {
        if (resize)
            self.setSize(windowWidth, windowHeight);
        if (samples)
        {
            self.setMsaaSamples(oldSamples);
            self.setRenderToTexture(oldOffscreen);
        }
    }};
    int factor = 1; // images smaller than the smallest window are drawn larger and reduced
    if (resize)
    {
        // One of them keeps the shape of the window
        const int w = width ? units(*width) : std::max(1, units(*height) * windowWidth / std::max(windowHeight, 1));
        const int h = height ? units(*height) : std::max(1, units(*width) * windowHeight / std::max(windowWidth, 1));
        int gotWidth = 0, gotHeight = 0;
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            self.setSize(factor * w, factor * h);
            glfwGetWindowSize(self.ref(), &gotWidth, &gotHeight);
            if (gotWidth == factor * w && gotHeight == factor * h)
                break;
            if (gotWidth < factor * w || gotHeight < factor * h)
                throw nb::value_error(("A window of " + std::to_string(factor * w) + " x " +
                                       std::to_string(factor * h) + " is larger than this display allows (" +
                                       std::to_string(gotWidth) + " x " + std::to_string(gotHeight) +
                                       "); samples= makes smaller images smoother")
                                          .c_str());
            factor = std::max((gotWidth + w - 1) / w, (gotHeight + h - 1) / h);
        }
        if (gotWidth != factor * w || gotHeight != factor * h)
            throw nb::value_error(("This display has no window of " + std::to_string(w) + " x " + std::to_string(h) +
                                   " or a multiple of it")
                                      .c_str());
    }
    if (samples)
    {
        self.setRenderToTexture(true); // multisampling is a property of the offscreen image
        self.setMsaaSamples(*samples);
    }

    ivf::Result<ivfui::FrameImage> result;
    {
        nb::gil_scoped_release release;
        result = self.renderToImage(ui);
    }
    raisePending();
    auto *image = new ivfui::FrameImage(ivfpy::unwrap(std::move(result)));
    if (factor > 1) // the mean of each factor x factor block
    {
        const int w = image->width / factor, h = image->height / factor;
        std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * 3);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                for (int c = 0; c < 3; ++c)
                {
                    int sum = 0;
                    for (int j = 0; j < factor; ++j)
                        for (int i = 0; i < factor; ++i)
                            sum += image->pixels[(static_cast<size_t>(y * factor + j) * image->width + x * factor + i) * 3 + c];
                    pixels[(static_cast<size_t>(y) * w + x) * 3 + c] =
                        static_cast<unsigned char>((sum + factor * factor / 2) / (factor * factor));
                }
        image->pixels = std::move(pixels);
        image->width = w;
        image->height = h;
    }
    nb::capsule owner(image, [](void *p) noexcept { delete static_cast<ivfui::FrameImage *>(p); });
    return nb::cast(nb::ndarray<nb::numpy, unsigned char, nb::ndim<3>, nb::c_contig>(
        image->pixels.data(), {static_cast<size_t>(image->height), static_cast<size_t>(image->width), size_t(3)},
        owner));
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
        .def_prop_rw(
            "blocked", [](const Camera &self) { return self.get().isManipulationBlocked(); },
            [](Camera &self, bool blocked) { self.get().setManipulationBlocked(blocked); },
            "True while the mouse does not move the camera, e.g. while it drags something else.")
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
            "shadow_bounds",
            [](Window &self) -> std::optional<std::pair<glm::vec3, glm::vec3>> {
                auto &manager = lights(self);
                if (manager.autoCalcBBox())
                    return std::nullopt;
                const auto box = manager.sceneBoundingBox();
                return std::make_pair(box.min(), box.max());
            },
            [](Window &self, std::optional<std::pair<glm::vec3, glm::vec3>> bounds) {
                auto &manager = lights(self);
                manager.setAutoCalcBBox(!bounds);
                if (bounds)
                {
                    if (!glm::all(glm::lessThan(bounds->first, bounds->second)))
                        throw nb::value_error("shadow_bounds is (min, max) with min < max in x, y and z");
                    manager.setSceneBoundingBox(bounds->first, bounds->second);
                }
            },
            "value"_a.none(),
            "(min, max) of the space that shadows cover, or None to follow the scene (the default).\n"
            "Fixed bounds keep shadows sharp when something far away, such as a body falling off the\n"
            "ground, would make the scene's box very large.")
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
            "camera_ray",
            [](Window &self, double x, double y) {
                const ivf::Ray ray = open(self).cameraRay(x, y);
                return std::make_pair(ray.origin, ray.direction);
            },
            "x"_a, "y"_a,
            "(origin, direction) of the line from the camera through a position in the window (as in mouse\n"
            "events); direction has unit length. For physics.World.raycast(*window.camera_ray(x, y)).")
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
            "show",
            [](const std::shared_ptr<Window> &self) {
                show(self);
                nb::module_::import_("ivf2._notebook").attr("shown")(); // IPython draws it from now on
            },
            "Open the window without waiting: run() of any window draws all that are open. In IPython and\n"
            "Jupyter it is drawn between cells (%gui ivf2).")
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
        .def("render", &renderImage, "width"_a = nb::none(), "height"_a = nb::none(), nb::kw_only(),
             "samples"_a = nb::none(), "ui"_a = false,
             nb::sig("def render(self, width: int | None = None, height: int | None = None, *, samples: int | None = "
                     "None, ui: bool = False) -> numpy.typing.NDArray"),
             "Draw a frame and return it as an array (height, width, 3) of uint8. It works without run() and\n"
             "without showing the window.\n\n"
             "width and height in pixels, and samples for multisampling (such as 8), apply to this frame\n"
             "only. ui=True includes the panels.")
        .def_prop_rw(
            "size",
            [](Window &self) {
                int width = 0, height = 0;
                glfwGetWindowSize(open(self).ref(), &width, &height);
                return std::make_pair(width, height);
            },
            [](Window &self, const std::pair<int, int> &size) {
                if (size.first < 1 || size.second < 1)
                    throw nb::value_error("A window has a size of at least (1, 1)");
                open(self).setSize(size.first, size.second);
            },
            "(width, height) in window units; width and height are in pixels, which are pixel_ratio times\n"
            "more on high-DPI displays.")
        .def_prop_ro("pixel_ratio", [](Window &self) { return open(self).renderContext()->pixelRatio(); })
        .def_prop_rw(
            "time_step", [](Window &self) { return self.fixedTimeStep(); },
            [](Window &self, double step) {
                if (step < 0.0)
                    throw nb::value_error("time_step is positive, or 0 for the real time");
                self.setFixedTimeStep(step);
            },
            "Seconds each frame advances time by, or 0 for the time that really passed (the default).");

    // Pictures and films (ivf2/_figures.py)
    const auto figure = [&cls](const char *name, const char *signature, const char *doc) {
        cls.def(
            name,
            [name](nb::handle_t<Window> self, const nb::args &args, const nb::kwargs &kwargs) {
                return nb::module_::import_("ivf2._figures").attr(name)(self, *args, **kwargs);
            },
            nb::sig(signature), doc);
    };
    figure("save",
           "def save(self, path: str | os.PathLike, width: int | None = None, height: int | None = None, *, "
           "samples: int | None = None, ui: bool = False) -> None",
           "Draw a frame and write it to a file: PNG, or with Pillow installed any of its formats. The\n"
           "arguments are those of render().");
    figure("frames",
           "def frames(self, count: int, *, fps: float = 30.0, width: int | None = None, height: int | None = None, "
           "samples: int | None = None, ui: bool = False) -> collections.abc.Iterator[numpy.typing.NDArray]",
           "Draw count frames, 1 / fps seconds apart whatever drawing takes, and yield them as arrays:\n\n"
           "    for image in window.frames(90, fps=30):\n"
           "        writer.append_data(image)");
    figure("export_frames",
           "def export_frames(self, directory: str | os.PathLike, count: int, *, fps: float = 30.0, "
           "width: int | None = None, height: int | None = None, samples: int | None = None, ui: bool = False, "
           "name: str = 'frame_{:05d}.png') -> list[pathlib.Path]",
           "Write the frames of frames() to files in a directory, and return their paths.");
    figure("_repr_png_", "def _repr_png_(self) -> bytes", "A frame as PNG, shown by Jupyter.");

    bindWindowEvents(cls);
    bindWindowAnimation(cls);
    bindWindowLights(cls);
    bindWindowImage(cls);

    m.def("_shutdown", &shutdown);
    m.def("_draw_open_windows", &drawOpenWindows, "One frame of the open windows unless run() draws them.");
    bindUi(m);
}
