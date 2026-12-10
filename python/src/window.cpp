// Windows, the application loop and the shutdown.
//
// The module owns one hidden ivfui::GLFWApplication, created with the first window. At
// interpreter exit (atexit, while Python still works) it destroys the OpenGL context of every
// window that still exists and then GLFW; Python objects left over afterwards hold no GL state.

#include "bindings.h"

#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>
#include <nanobind/trampoline.h>

#include <ivfui/glfw_application.h>
#include <ivfui/glfw_scene_window.h>

#include <algorithm>
#include <cstring>
#include <exception>
#include <vector>

using namespace nb::literals;

namespace {

class PySceneWindow;

struct Application {
    std::shared_ptr<ivfui::GLFWApplication> app;
    std::vector<PySceneWindow *> windows; // all that exist, also those not shown yet
    std::exception_ptr pending;           // from a Python callback, raised when the frame is over
};

Application &application()
{
    static Application instance;
    return instance;
}

// Windows start hidden: run() shows them, render() draws them without
struct HiddenScope {
    bool before = ivfui::GLFWWindow::createHidden();
    HiddenScope() { ivfui::GLFWWindow::setCreateHidden(true); }
    ~HiddenScope() { ivfui::GLFWWindow::setCreateHidden(before); }
};

// Every Python window is one of these, also without a Python subclass (see "__init__" below)
class PySceneWindow : public ivfui::GLFWSceneWindow {
public:
    nb::detail::trampoline nb_trampoline{this};
    bool added{false}; // known to the application

    PySceneWindow(int width, int height, const std::string &title)
        : ivfui::GLFWSceneWindow(width, height, title)
    {
        application().windows.push_back(this);
    }

    ~PySceneWindow() override { std::erase(application().windows, this); }

    int onSetup() override
    {
        call("on_setup", [](nb::handle method) { method(); });
        return application().pending ? -1 : 0;
    }

    void onUpdate() override
    {
        const double dt = frameTime();
        call("on_update", [dt](nb::handle method) { method(dt); });
    }

private:
    // Call the method if a Python subclass defines it. GLFW's callbacks are C code, so a Python
    // exception must not pass through: it is kept until the frame is over.
    template <typename F> void call(const char *name, F &&f)
    {
        if (application().pending)
            return;
        nb::detail::ticket ticket(nb_trampoline, name, nb::detail::str_hash(name), false);
        if (!ticket.key.is_valid())
            return;
        try
        {
            f(nb_trampoline.base().attr(ticket.key));
        }
        catch (...)
        {
            application().pending = std::current_exception();
        }
    }
};

void raisePending()
{
    if (application().pending)
        std::rethrow_exception(std::exchange(application().pending, nullptr));
}

void run()
{
    auto &state = application();
    if (!state.app)
        return;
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
        if (PyErr_CheckSignals() != 0) // Ctrl+C
            throw nb::python_error();
    }
}

// A window does not come back once it is closed: free its context
void destroyClosed()
{
    for (auto *window : application().windows)
        if (window->added && window->isClosing())
            window->destroy();
}

void shutdown()
{
    auto &state = application();
    for (auto *window : state.windows)
        window->destroy();
    state.pending = nullptr;
    state.app.reset();
}

} // namespace

void bindWindow(nb::module_ &m)
{
    nb::class_<ivfui::GLFWSceneWindow, PySceneWindow>(m, "SceneWindow", nb::is_weak_referenceable())
        // Not nb::init: it would create a plain GLFWSceneWindow unless the class is subclassed in Python
        .def(
            "__init__",
            [](ivfui::GLFWSceneWindow *self, int width, int height, const std::string &title) {
                auto &state = application();
                if (!state.app)
                    state.app = ivfui::GLFWApplication::create(); // GLFW must exist before a window
                HiddenScope hidden;
                new (static_cast<void *>(self)) PySceneWindow(width, height, title);
            },
            "width"_a = 1024, "height"_a = 768, "title"_a = "ivf2")
        .def_prop_ro("scene", [](ivfui::GLFWSceneWindow &self) { return self.scene(); })
        .def("add", [](ivfui::GLFWSceneWindow &self, ivf::NodePtr node) { self.add(node); }, "node"_a)
        .def("close", &ivfui::GLFWSceneWindow::close)
        // Overridden in subclasses; they must exist here for nanobind to look them up
        .def("on_setup", [](ivfui::GLFWSceneWindow &) {}, "Create the scene; called once before the first frame.")
        .def("on_update", [](ivfui::GLFWSceneWindow &, double) {}, "dt"_a, "Called before each frame.")
        .def(
            "run",
            [](std::shared_ptr<ivfui::GLFWSceneWindow> self) {
                auto *window = static_cast<PySceneWindow *>(self.get());
                if (!window->ref())
                    throw std::runtime_error("The window is closed");
                if (!window->added)
                {
                    application().app->addWindow(self);
                    window->added = true;
                }
                window->show();
                self.reset();
                struct Cleanup {
                    ~Cleanup() { destroyClosed(); }
                } cleanup;
                run();
            })
        .def(
            "render",
            [](ivfui::GLFWSceneWindow &self, bool ui) {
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

    m.def("_shutdown", &shutdown);
}
