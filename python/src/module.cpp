// The extension module ivf2._ivf2; the package ivf2 (python/ivf2/) is its public face.

#include "bindings.h"

#include <nanobind/stl/string.h>

#include <ivf/logger.h>
#include <ivf/resources.h>
#include <ivf/version.h>

NB_MODULE(_ivf2, m)
{
    nb::exception<ivfpy::IvfError>(m, "Error", PyExc_RuntimeError);

    m.attr("__cpp_version__") = IVF2_VERSION_STRING;
    m.def("_set_resource_path", &ivf::setResourcePath);
    m.def("_set_console_output", &ivf::setConsoleOutput);

    bindCore(m);
    bindWindow(m);
}
