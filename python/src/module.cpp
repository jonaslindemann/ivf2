// The extension module ivf2._ivf2; the package ivf2 (python/ivf2/) is its public face.

#include "bindings.h"

#include <ivf/logger.h>
#include <ivf/resources.h>
#include <ivf/version.h>

namespace {

// Log messages go to a Python function (level, message, context). The logger copies its sinks
// without the GIL, so the sink itself must not own a Python object.
PyObject *g_logFunction = nullptr;
int g_logSink = -1;

int pythonLevel(ivf::LogLevel level)
{
    switch (level)
    {
    case ivf::LogLevel::Debug:
        return 10;
    case ivf::LogLevel::Info:
        return 20;
    case ivf::LogLevel::Warning:
        return 30;
    default:
        return 40;
    }
}

void logToPython(ivf::LogLevel level, const std::string &message, const std::string &context)
{
    if (!nb::is_alive())
        return;
    nb::gil_scoped_acquire gil; // messages come from worker threads, too
    nb::error_scope keep;       // and while a Python exception is on its way
    if (g_logFunction == nullptr)
        return;
    try
    {
        // Text from drivers and file names need not be UTF-8
        const auto text = [](const std::string &s) {
            return nb::steal(PyUnicode_DecodeUTF8(s.data(), static_cast<Py_ssize_t>(s.size()), "replace"));
        };
        nb::borrow<nb::object>(g_logFunction)(pythonLevel(level), text(message), text(context));
    }
    catch (nb::python_error &e)
    {
        e.discard_as_unraisable("ivf2 log message");
    }
}

void setLogFunction(nb::object function)
{
    if (g_logSink >= 0)
        ivf::Logger::instance()->removeSink(g_logSink);
    g_logSink = -1;
    Py_XDECREF(g_logFunction);
    g_logFunction = nullptr;
    if (!function.is_none())
    {
        g_logFunction = function.release().ptr();
        g_logSink = ivf::Logger::instance()->addSink(&logToPython);
    }
}

} // namespace

NB_MODULE(_ivf2, m)
{
    m.attr("__cpp_version__") = IVF2_VERSION_STRING;
    m.def("_set_resource_path", &ivf::setResourcePath);
    m.def("_set_console_output", &ivf::setConsoleOutput);
    m.def("_set_log_function", &setLogFunction, nb::arg("function").none());

    bindErrors(m);
    bindMaterials(m);
    bindNodes(m);
    bindPrimitives(m);
    bindModels(m);
    bindLights(m);
    bindEffects(m);
    bindAnimation(m);
    ivfpy::bindParticles(m);
    ivfpy::bindVis(m);
    bindWindow(m);
    ivfpy::bindPhysics(m);
    ivfpy::bindProc(m);
}
