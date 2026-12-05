// Compiles against the public headers of every ivf2 library and links them.
// It deliberately makes no OpenGL or windowing calls, so it can run on
// headless CI machines.

#include <ivf/geometry_builders.h>
#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivf/version.h>
#include <ivfmath/spline.h>
#include <ivfui/glfw_application.h>
#include <ivfui/glfw_window.h>
#ifdef IVF2_PACKAGE_TEST_GENERATOR
#include <generator/generator.hpp>
#include <ivfgenerator/generator_mesh.h>
#endif

#include <iostream>

int main()
{
    std::cout << ivf::version_long_name << " " << ivf::version_string << "\n";

    auto spline = ivfmath::Spline::create();
    spline->addPoint({0, 0, 0});
    spline->addPoint({1, 0, 0});

    const bool sphereOk = !ivf::geometry::sphere(1.0, 8, 4).indices.empty();
#ifdef IVF2_PACKAGE_TEST_GENERATOR
    const bool generatorOk = !ivfgenerator::toMeshData(generator::SphereMesh(1.0, 8, 4)).indices.empty();
#else
    const bool generatorOk = true;
#endif

    return (spline->size() == 2 && sphereOk && generatorOk) ? 0 : 1;
}
