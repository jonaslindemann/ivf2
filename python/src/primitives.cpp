// The primitives: cube, sphere, cylinder, lines, extrusions, axis and grid.

#include "node_args.h"

#include <ivf/arrow.h>
#include <ivf/axis.h>
#include <ivf/box.h>
#include <ivf/capped_cone.h>
#include <ivf/capped_cylinder.h>
#include <ivf/capped_tube.h>
#include <ivf/capsule.h>
#include <ivf/cone.h>
#include <ivf/cube.h>
#include <ivf/cylinder.h>
#include <ivf/disk.h>
#include <ivf/dodecahedron.h>
#include <ivf/extrusion.h>
#include <ivf/extrusion_profile.h>
#include <ivf/grid.h>
#include <ivf/plane.h>
#include <ivf/rounded_box.h>
#include <ivf/solid_line.h>
#include <ivf/solid_polyline.h>
#include <ivf/sphere.h>
#include <ivf/tube.h>

using namespace ivfpy;

namespace {

using Mesh = ivf::MeshNode;
constexpr double Turn = 6.283185307179586;

// A vector as a default value, shown as a tuple in the signature
nb::object vector(double x, double y, double z)
{
    return nb::make_tuple(x, y, z);
}

void bindBoxes(nb::module_ &m)
{
    nb::class_<ivf::Cube, Mesh> cube(m, "Cube", "A cube with edges of length size.");
    defNode(cube, +[](float size) { return std::make_shared<ivf::Cube>(size); }, "size"_a = 1.0f);
    defProperties(cube, std::make_tuple(IVFPY_FIELD(ivf::Cube, "size", size, setSize)));

    nb::class_<ivf::Box, Mesh> box(m, "Box",
                                   "A box. size is the distance from the center to each side: the edges are twice "
                                   "as long.");
    defNode(box, &ivf::Box::create, "size"_a = vector(1, 1, 1), "segments"_a = vector(8, 8, 8));
    defProperties(box, std::make_tuple(IVFPY_FIELD(ivf::Box, "size", size, setSize)));

    using R = ivf::RoundedBox;
    nb::class_<R, Mesh> rounded(m, "RoundedBox", "A box with round edges.");
    defNode(rounded, &R::create, "size"_a = vector(0.75, 0.75, 0.75), "segments"_a = vector(8, 8, 8),
            "radius"_a = 0.25, "slices"_a = 4);
    defProperties(rounded, std::make_tuple(IVFPY_FIELD(R, "size", size, setSize),
                                           IVFPY_FIELD(R, "radius", radius, setRadius)));

    nb::class_<ivf::Plane, Mesh> plane(m, "Plane", "A flat rectangle in the xz plane.");
    defNode(plane, &ivf::Plane::create, "width"_a = 1.0, "depth"_a = 1.0, "rows"_a = 8, "columns"_a = 8);
    defInspected<double>(plane, "width", "Width");
    defInspected<double>(plane, "depth", "Depth");

    using D = ivf::Dodecahedron;
    nb::class_<D, Mesh> dodecahedron(m, "Dodecahedron", "Twelve pentagons.");
    defNode(dodecahedron, &D::create, "radius"_a = 1.0, "segments"_a = 1, "rings"_a = 1);
    defProperties(dodecahedron, std::make_tuple(IVFPY_FIELD(D, "radius", radius, setRadius)));
}

// Part of a turn: start and sweep in radians
template <typename Cls> void defAngles(Cls &cls, const char *start, const char *sweep)
{
    defInspected<double>(cls, "start", start);
    defInspected<double>(cls, "sweep", sweep);
}

void bindRound(nb::module_ &m)
{
    nb::class_<ivf::Sphere, Mesh> sphere(m, "Sphere", "A sphere.");
    defNode(
        sphere,
        +[](double radius, int slices, int segments) { return ivf::Sphere::create(radius, slices, segments); },
        "radius"_a = 1.0, "slices"_a = 32, "segments"_a = 16);
    defInspected<double>(sphere, "radius", "Radius");
    defInspected<int>(sphere, "slices", "Slices");
    defInspected<int>(sphere, "segments", "Segments");

    nb::class_<ivf::Capsule, Mesh> capsule(m, "Capsule", "A cylinder with round ends.");
    defNode(capsule, &ivf::Capsule::create, "radius"_a = 1.0, "height"_a = 0.5, "slices"_a = 32, "segments"_a = 4,
            "rings"_a = 8, "start"_a = 0.0, "sweep"_a = Turn);
    defInspected<double>(capsule, "radius", "Radius");
    defInspected<double>(capsule, "height", "Height");
    defAngles(capsule, "Start angle", "Sweep angle");

    nb::class_<ivf::Cylinder, Mesh> cylinder(m, "Cylinder", "An open cylinder; CappedCylinder is closed.");
    defNode(cylinder, &ivf::Cylinder::create, "radius"_a = 1.0, "height"_a = 1.0, "slices"_a = 32, "segments"_a = 8,
            "start"_a = 0.0, "sweep"_a = Turn);
    defInspected<double>(cylinder, "radius", "Base radius");
    defInspected<double>(cylinder, "height", "Height");
    defAngles(cylinder, "Start angle", "Sweep angle");

    nb::class_<ivf::CappedCylinder, Mesh> cappedCylinder(m, "CappedCylinder", "A closed cylinder.");
    defNode(cappedCylinder, &ivf::CappedCylinder::create, "radius"_a = 1.0, "height"_a = 1.0, "slices"_a = 32,
            "segments"_a = 8, "rings"_a = 4, "start"_a = 0.0, "sweep"_a = Turn);
    defInspected<double>(cappedCylinder, "radius", "Radius");
    defInspected<double>(cappedCylinder, "height", "Height");
    defAngles(cappedCylinder, "Start angle", "Sweep angle");

    nb::class_<ivf::Cone, Mesh> cone(m, "Cone", "A cone without a base; CappedCone is closed.");
    defNode(cone, &ivf::Cone::create, "radius"_a = 1.0, "height"_a = 1.0, "slices"_a = 32, "segments"_a = 8,
            "start"_a = 0.0, "sweep"_a = Turn);
    defInspected<double>(cone, "radius", "Base radius");
    defInspected<double>(cone, "height", "Height");
    defAngles(cone, "Start angle", "Sweep angle");

    nb::class_<ivf::CappedCone, Mesh> cappedCone(m, "CappedCone", "A closed cone.");
    defNode(cappedCone, &ivf::CappedCone::create, "radius"_a = 1.0, "height"_a = 1.0, "slices"_a = 32,
            "segments"_a = 8, "rings"_a = 4, "start"_a = 0.0, "sweep"_a = Turn);
    defInspected<double>(cappedCone, "radius", "Base radius");
    defInspected<double>(cappedCone, "height", "Height");
    defAngles(cappedCone, "Start angle", "Sweep angle");

    nb::class_<ivf::Tube, Mesh> tube(m, "Tube", "A pipe with open ends; CappedTube is closed.");
    defNode(tube, &ivf::Tube::create, "radius"_a = 1.0, "inner_radius"_a = 0.75, "height"_a = 1.0, "slices"_a = 32,
            "segments"_a = 8, "start"_a = 0.0, "sweep"_a = Turn);
    defInspected<double>(tube, "radius", "Outer Radius");
    defInspected<double>(tube, "inner_radius", "Inner Radius");
    defInspected<double>(tube, "height", "Size");
    defAngles(tube, "Start Angle", "Sweep Angle");

    nb::class_<ivf::CappedTube, Mesh> cappedTube(m, "CappedTube", "A pipe with closed ends.");
    defNode(cappedTube, &ivf::CappedTube::create, "radius"_a = 1.0, "inner_radius"_a = 0.75, "height"_a = 1.0,
            "slices"_a = 32, "segments"_a = 8, "rings"_a = 1, "start"_a = 0.0, "sweep"_a = Turn);
    defInspected<double>(cappedTube, "radius", "Outer radius");
    defInspected<double>(cappedTube, "inner_radius", "Inner radius");
    defInspected<double>(cappedTube, "height", "Height");
    defAngles(cappedTube, "Start angle", "Sweep angle");

    nb::class_<ivf::Disk, Mesh> disk(m, "Disk", "A flat disk, or a ring with an inner radius.");
    defNode(disk, &ivf::Disk::create, "radius"_a = 1.0, "inner_radius"_a = 0.0, "slices"_a = 32, "rings"_a = 4,
            "start"_a = 0.0, "sweep"_a = Turn);
    defInspected<double>(disk, "radius", "Outer radius");
    defInspected<double>(disk, "inner_radius", "Inner radius");
    defAngles(disk, "Start angle", "Sweep angle");
}

void setPolylinePoints(ivf::SolidPolyLine &self, const ArrayLike &points)
{
    std::vector<glm::dvec3> values;
    for (const auto &p : toVectors<glm::vec3>(points, "points"))
        values.emplace_back(p);
    if (values.size() < 2)
        throw nb::value_error("A line needs at least two points");
    self.setPoints(values);
}

void bindLines(nb::module_ &m)
{
    nb::class_<ivf::SolidLine, Mesh> line(m, "SolidLine", "A thin cylinder between two points.");
    defNode(line, &ivf::SolidLine::create, "start"_a, "end"_a, "radius"_a = 0.1);
    line.def("set_points", &ivf::SolidLine::setPoints, "start"_a, "end"_a);

    nb::class_<ivf::SolidPolyLine, Mesh> polyline(m, "SolidPolyLine", "A round line through points (n, 3).");
    defNode(
        polyline,
        +[](const ArrayLike &points, double radius, int segments) {
            auto node = ivf::SolidPolyLine::create(radius, segments);
            setPolylinePoints(*node, points);
            return node;
        },
        "points"_a, "radius"_a = 0.1, "segments"_a = 8);
    polyline.def("set_points", &setPolylinePoints, "points"_a);

    nb::class_<ivf::Arrow, ivf::CompositeNode> arrow(m, "Arrow", "An arrow.");
    defNode(
        arrow,
        +[](std::optional<float> length, std::optional<float> radius, std::optional<float> coneLength,
            std::optional<float> coneRadius) {
            auto node = ivf::Arrow::create();
            if (length)
                node->setLength(*length);
            if (radius)
                node->setBodyRadius(*radius);
            if (coneLength)
                node->setConeLength(*coneLength);
            if (coneRadius)
                node->setConeRadius(*coneRadius);
            node->refresh();
            return node;
        },
        "length"_a = nb::none(), "radius"_a = nb::none(), "cone_length"_a = nb::none(), "cone_radius"_a = nb::none());

    using Profile = ivf::ExtrusionProfile;
    nb::class_<Profile>(m, "ExtrusionProfile", "The cross-section of an Extrusion.")
        .def(
            "__init__",
            [](Profile *self, const ArrayLike &points, bool closed) {
                new (self) Profile(toVectors<glm::vec2>(points, "points"), closed);
            },
            "points"_a, "closed"_a = true, "From points (n, 2).")
        .def_static("circle", &Profile::circle, "radius"_a = 1.0f, "segments"_a = 32, "start"_a = 0.0f,
                    "sweep"_a = static_cast<float>(Turn))
        .def_static("rectangle", &Profile::rectangle, "width"_a = 1.0f, "height"_a = 1.0f)
        .def_static("rounded_rectangle", &Profile::roundedRect, "width"_a, "height"_a, "radius"_a,
                    "corner_segments"_a = 4)
        .def_static("regular_polygon", &Profile::regularPolygon, "sides"_a, "radius"_a = 1.0f);

    nb::class_<ivf::Extrusion, Mesh> extrusion(m, "Extrusion", "A profile swept along a path of points (n, 3).");
    defNode(
        extrusion,
        +[](const Profile &profile, const ArrayLike &path, bool smooth, bool closed, bool caps, int samples) {
            const auto points = toVectors<glm::vec3>(path, "path");
            if (points.size() < 2)
                throw nb::value_error("The path needs at least two points");
            auto node = ivf::Extrusion::create();
            node->setProfile(profile);
            node->setSpine(points, smooth ? ivf::SpineInterp::CatmullRom : ivf::SpineInterp::Polyline, samples);
            node->setClosedSpine(closed);
            node->setCaps(caps, caps);
            node->refresh();
            return node;
        },
        "profile"_a, "path"_a, "smooth"_a = false, "closed"_a = false, "caps"_a = true, "samples"_a = 64);
}

void bindHelpers(nb::module_ &m)
{
    nb::class_<ivf::Axis, Mesh> axis(m, "Axis", "The coordinate axes: x red, y green, z blue.");
    defNode(axis, &ivf::Axis::create, "size"_a = 1.0f);

    using P = ivf::GridPlane;
    nb::enum_<P>(m, "GridPlane")
        .value("FULL_3D", P::Full3D)
        .value("XY", P::XY)
        .value("XZ", P::XZ)
        .value("YZ", P::YZ);
    nb::class_<ivf::Grid, Mesh> grid(m, "Grid", "A grid of lines.");
    defNode(
        grid,
        +[](std::optional<glm::vec3> ticks, std::optional<glm::vec3> spacing, std::optional<EnumArg<P>> plane) {
            auto node = ivf::Grid::create();
            if (ticks)
                node->setTicks(static_cast<int>(ticks->x), static_cast<int>(ticks->y), static_cast<int>(ticks->z));
            if (spacing)
                node->setSpacing(spacing->x, spacing->y, spacing->z);
            node->setPlane(plane ? enumValue<P>(*plane) : P::XZ);
            node->refresh();
            return node;
        },
        "ticks"_a = nb::none(), "spacing"_a = nb::none(), "plane"_a = nb::none());
}

} // namespace

void bindPrimitives(nb::module_ &m)
{
    bindBoxes(m);
    bindRound(m);
    bindLines(m);
    bindHelpers(m);
}
