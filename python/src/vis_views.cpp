// ivf2.vis, views: the nodes that draw data sets.

#include "node_args.h"
#include "vis.h"

#include <ivf/composite_node.h>
#include <ivf/flow_field.h>
#include <ivf/mesh_node.h>
#include <ivf/overlay_node.h>

#include <ivfvis/axes.h>
#include <ivfvis/color_bar.h>
#include <ivfvis/glyphs.h>
#include <ivfvis/isosurface.h>
#include <ivfvis/point_cloud.h>
#include <ivfvis/scalar_coloring.h>
#include <ivfvis/slice_plane.h>
#include <ivfvis/streamlines.h>
#include <ivfvis/vector_field.h>
#include <ivfvis/volume.h>

#include <nanobind/stl/array.h>
#include <nanobind/stl/vector.h>

#include <algorithm>

namespace ivfpy {

namespace {

using OptName = std::optional<std::string>;
using OptColormap = std::optional<ColormapArg>;
using ArrayArg = std::variant<std::string, ArrayLike>; // the name of an array, or values for a new one

// The constructor of a view: make() gives one without data, so that the keywords are cheap to
// apply; finish() gets the arguments described by names (with nb::kw_only() among them) and adds
// the data.
template <typename Cls, typename T, typename... F, typename... Args, typename... Names>
void defView(Cls &cls, std::shared_ptr<T> (*make)(), const std::tuple<F...> &fields, void (*finish)(T &, Args...),
             const Names &...names)
{
    std::apply(
        [&](const F &...f) {
            cls.def(nb::new_([make, finish, f...](Args... args, Keyword<typename F::Value>... values, IVFPY_NODE_PARAMETERS) {
                        auto node = withArgs(make(), IVFPY_NODE_ARGS);
                        (applyField(*node, f, values), ...);
                        finish(*node, std::move(args)...);
                        return node;
                    }),
                    names..., (nb::arg(f.keyword()) = nb::none())..., IVFPY_NODE_NAMES);
        },
        fields);
}

// --- Point clouds --------------------------------------------------------------------------------

using Cloud = vis::PointCloud;

// The array to use: a name, or values that are added to the points as "scalars" or "sizes"
std::string pointArray(Cloud &self, const ArrayArg &values, const char *newName)
{
    if (!self.points())
        throw nb::value_error("The point cloud has no points");
    if (const auto *name = std::get_if<std::string>(&values))
        return scalarsOf(*self.points(), *name);
    setArray(*self.points(), newName, std::get<ArrayLike>(values));
    return scalarsOf(*self.points(), std::string(newName)); // KeyError for vectors
}

vis::ValueRange cloudRange(const Cloud &self)
{
    if (!self.points() || self.colorBy().empty() || !self.points()->hasScalars(self.colorBy()))
        return {};
    return self.points()->range(self.colorBy());
}

void colorCloud(Cloud &self, const ArrayArg &values, const OptColormap &colormap)
{
    const auto name = pointArray(self, values, "scalars");
    const auto kept = self.colormap();
    self.setColorBy(name, colormap || !kept ? colormapFor(colormap, self.points()->range(name)) : kept);
}

void finishCloud(Cloud &self, std::variant<vis::PointSetPtr, ArrayLike> points, std::optional<ArrayArg> scalars,
                 OptColormap colormap, std::optional<ArrayArg> sizes, Range sizeRange)
{
    if (const auto *array = std::get_if<ArrayLike>(&points))
        self.setPoints(vis::PointSet::create(toVectors<glm::vec3>(*array, "points")));
    else
        self.setPoints(std::get<vis::PointSetPtr>(points));
    if (scalars)
        colorCloud(self, *scalars, colormap);
    else if (colormap)
        throw nb::value_error("A colormap needs scalars: the name of an array, or one value for each point");
    if (sizes)
        self.setSizeBy(pointArray(self, *sizes, "sizes"), sizeRange.first, sizeRange.second);
}

auto cloudFields()
{
    return onChange(std::make_tuple(
        IVFPY_FIELD(Cloud, "color", color, setColor),
        field<Cloud, float>(
            "point_size", [](Cloud &self) { return self.pointSize(); },
            [](Cloud &self, const float &size) { self.setPointSize(size); }, "Diameter, in the unit of size_mode."),
        IVFPY_FIELD_ENUM(Cloud, vis::PointSizeMode, "size_mode", sizeMode, setSizeMode),
        IVFPY_FIELD_ENUM(Cloud, vis::PointShape, "shape", shape, setShape),
        IVFPY_FIELD(Cloud, "opacity", opacity, setOpacity)));
}

OptName nameOrNone(const std::string &name)
{
    return name.empty() ? std::nullopt : std::optional(name);
}

void bindPointCloud(nb::module_ &m)
{
    nb::enum_<vis::PointShape>(m, "PointShape")
        .value("DISC", vis::PointShape::Disc)
        .value("SPHERE", vis::PointShape::Sphere, "Shaded like a small sphere.")
        .value("SQUARE", vis::PointShape::Square);
    nb::enum_<vis::PointSizeMode>(m, "PointSizeMode")
        .value("WORLD", vis::PointSizeMode::World, "In the unit of the positions: smaller with distance.")
        .value("PIXELS", vis::PointSizeMode::Pixels, "The same size at any distance.");

    nb::class_<Cloud, ivf::TransformNode> cloud(
        m, "PointCloud",
        "Many points, from a PointSet or positions (n, 3).\n\n"
        "scalars and sizes are the name of an array of the PointSet, or one value for each point. The diameter of\n"
        "a point is point_size times a factor between the two of size_range, by the values of sizes.\n"
        "Hit.point tells which point was clicked.");
    defView(
        cloud, +[] { return Cloud::create(); }, cloudFields(), &finishCloud, "points"_a, nb::kw_only(),
        "scalars"_a = nb::none(), "colormap"_a = nb::none(), "sizes"_a = nb::none(), "size_range"_a = Range(0.25f, 1.0f));
    defProperties(cloud, cloudFields());
    cloud
        .def_prop_rw(
            "points", &Cloud::points,
            [](Cloud &self, const vis::PointSetPtr &points) {
                if (!self.colorBy().empty())
                    static_cast<void>(scalarsOf(*points, self.colorBy()));
                if (!self.sizeBy().empty())
                    static_cast<void>(scalarsOf(*points, self.sizeBy()));
                self.setPoints(points);
            },
            "The PointSet. Call update() after changing it.")
        .def_prop_ro("scalars", [](const Cloud &self) { return nameOrNone(self.colorBy()); },
                     "The array that gives the colours, see color_by().")
        .def("color_by", &colorCloud, "scalars"_a, "colormap"_a = nb::none(),
             "Colour by an array of the points, or by new values. Without a colormap the last one is kept.")
        .def("clear_colors", &Cloud::clearColorBy, "One colour for all points.")
        .def_prop_rw(
            "colormap", &Cloud::colormap,
            [](Cloud &self, const ColormapArg &colormap) { self.setColormap(colormapFor(colormap, cloudRange(self))); })
        .def_prop_ro("sizes", [](const Cloud &self) { return nameOrNone(self.sizeBy()); },
                     "The array that gives the sizes, see size_by().")
        .def(
            "size_by",
            [](Cloud &self, const ArrayArg &sizes, const Range &range) {
                self.setSizeBy(pointArray(self, sizes, "sizes"), range.first, range.second);
            },
            "sizes"_a, "size_range"_a = Range(0.25f, 1.0f), "Let an array of the points, or new values, give the sizes.")
        .def("clear_sizes", &Cloud::clearSizeBy, "One size for all points.")
        .def_prop_ro("point_count", &Cloud::pointCount)
        .def("update", &Cloud::update, "Show changed positions and values.");
}

// --- Scalar fields on a grid ---------------------------------------------------------------------

// The properties that isosurfaces, slices and volumes have in common
template <typename T, typename Cls> void defGridView(Cls &cls)
{
    cls.def_prop_rw(
           "grid", &T::grid,
           [](T &self, const vis::UniformGridPtr &grid) {
               static_cast<void>(scalarsOf(*grid, self.scalars()));
               self.setGrid(grid);
           },
           "The UniformGrid with the data. Call update() after changing it.")
        .def_prop_rw(
            "scalars", &T::scalars,
            [](T &self, const std::string &name) { self.setScalars(scalarsOf(*self.grid(), name)); },
            "Name of the array that is shown.")
        .def("update", &T::update, "Show changed values of the grid.");
}

template <typename T> void setGridColormap(T &self, const ColormapArg &colormap)
{
    self.setColormap(colormapFor(colormap, self.grid()->range(self.scalars())));
}

using Surface = vis::Isosurface;

void colorSurface(Surface &self, const OptName &scalars, const OptColormap &colormap)
{
    if (!scalars)
    {
        self.clearColorBy();
        return;
    }
    const auto name = scalarsOf(*self.grid(), scalars);
    const auto kept = self.colormap();
    self.setColorBy(name, colormap || !kept ? colormapFor(colormap, self.grid()->range(name)) : kept);
}

void bindIsosurface(nb::module_ &m)
{
    nb::class_<Surface, ivf::MeshNode> surface(
        m, "Isosurface",
        "The surface where a scalar field has a value, from a UniformGrid or an array (nz, ny, nx).\n\n"
        "scalars names the array if the grid has several, color_by another one that gives the colours.");
    defView(
        surface, +[] { return Surface::create(nullptr, "", 0.0f); }, std::make_tuple(),
        +[](Surface &self, GridArg data, float value, OptName scalars, OptName colorBy, OptColormap colormap) {
            const auto grid = toGrid(data, false);
            // Without a grid nothing is computed, so the surface is made once, by setGrid()
            self.setScalars(scalarsOf(*grid, scalars));
            self.setIsoValue(value);
            if (colorBy)
            {
                const auto name = scalarsOf(*grid, colorBy);
                self.setColorBy(name, colormapFor(colormap, grid->range(name)));
            }
            else if (colormap)
                throw nb::value_error("A colormap needs color_by: the name of an array");
            self.setGrid(grid);
        },
        "data"_a, "value"_a, nb::kw_only(), "scalars"_a = nb::none(), "color_by"_a = nb::none(), "colormap"_a = nb::none());
    defGridView<Surface>(surface);
    surface
        .def_prop_rw(
            "value", &Surface::isoValue,
            [](Surface &self, float value) {
                if (value != self.isoValue())
                    self.setIsoValue(value);
            },
            "The value on the surface.")
        .def_prop_rw(
            "color_by", [](const Surface &self) { return nameOrNone(self.colorBy()); },
            [](Surface &self, const OptName &name) {
                if (name.value_or("") != self.colorBy())
                    colorSurface(self, name, std::nullopt);
            }, "name"_a.none(),
            "Name of the array that gives the colours, or None for the colour of the material.")
        .def_prop_rw(
            "colormap", &Surface::colormap,
            [](Surface &self, const ColormapArg &colormap) {
                if (self.colorBy().empty())
                    throw nb::value_error("Set color_by first: the name of the array that gives the colours");
                colorSurface(self, self.colorBy(), colormap);
            })
        .def_prop_ro("triangle_count", &Surface::triangleCount);
}

using Slice = vis::SlicePlane;
using SliceAxisArg = EnumArg<vis::SliceAxis>;
using Contours = std::variant<int, ArrayLike>;

void movePlane(Slice &self, const glm::vec3 &origin, const glm::vec3 &normal)
{
    if (glm::length(normal) == 0.0f)
        throw nb::value_error("The normal has no direction");
    if (origin != self.planeOrigin() || normal != self.planeNormal())
        self.setPlane(origin, normal);
}

void setSliceAxis(Slice &self, const SliceAxisArg &axisArg, const std::optional<float> &at)
{
    const auto axis = static_cast<glm::length_t>(enumValue<vis::SliceAxis>(axisArg));
    glm::vec3 origin = self.grid()->bounds().center(), normal(0.0f);
    origin[axis] = at.value_or(origin[axis]);
    normal[axis] = 1.0f;
    movePlane(self, origin, normal);
}

void setContours(Slice &self, const Contours &contours)
{
    if (const int *count = std::get_if<int>(&contours))
    {
        self.setContours(*count);
        return;
    }
    const Values input(std::get<ArrayLike>(contours));
    if (input.shape.size() != 1)
        throw nb::value_error("contours is a number of lines or a list of values");
    std::vector<float> values(input.shape[0]);
    input.copyTo(values.data(), input.shape);
    self.setContourValues(std::move(values));
}

auto sliceFields()
{
    return onChange(std::make_tuple(
        field<Slice, int>(
            "resolution", [](Slice &self) { return self.resolution(); },
            [](Slice &self, const int &n) { self.setResolution(n); }, "Number of samples along the longer side."),
        IVFPY_FIELD(Slice, "contour_color", contourColor, setContourColor)));
}

void bindSlicePlane(nb::module_ &m)
{
    nb::enum_<vis::SliceAxis>(m, "SliceAxis")
        .value("X", vis::SliceAxis::X)
        .value("Y", vis::SliceAxis::Y)
        .value("Z", vis::SliceAxis::Z);

    nb::class_<Slice, ivf::MeshNode> slice(
        m, "SlicePlane",
        "A plane through a scalar field, coloured by its values: from a UniformGrid or an array (nz, ny, nx).\n\n"
        "The plane is perpendicular to an axis at a coordinate (axis=\"y\", at=0.5), or goes through origin with a\n"
        "normal; the default is the middle of the grid. contours is a number of contour lines, or their values.");
    defView(
        slice, +[] { return Slice::create(nullptr, "", nullptr); }, sliceFields(),
        +[](Slice &self, GridArg data, OptName scalars, OptColormap colormap, std::optional<SliceAxisArg> axis,
            std::optional<float> at, OptVec3 origin, OptVec3 normal, std::optional<Contours> contours) {
            if (axis && (origin || normal))
                throw nb::value_error("Give axis and at, or origin and normal");
            if (at && !axis)
                throw nb::value_error("at is the coordinate on an axis: axis=\"x\", \"y\" or \"z\"");
            const auto grid = toGrid(data, false);
            const auto name = scalarsOf(*grid, scalars);
            self.setScalars(name);
            self.setColormap(colormapFor(colormap, grid->range(name)));
            if (contours)
                setContours(self, *contours);
            movePlane(self, origin.value_or(grid->bounds().center()), normal.value_or(glm::vec3(0.0f, 0.0f, 1.0f)));
            self.setGrid(grid);
            if (axis)
                setSliceAxis(self, *axis, at);
        },
        "data"_a, nb::kw_only(), "scalars"_a = nb::none(), "colormap"_a = nb::none(), "axis"_a = nb::none(),
        "at"_a = nb::none(), "origin"_a = nb::none(), "normal"_a = nb::none(), "contours"_a = nb::none());
    defProperties(slice, sliceFields());
    defGridView<Slice>(slice);
    slice.def_prop_rw("colormap", &Slice::colormap, &setGridColormap<Slice>)
        .def_prop_rw("origin", &Slice::planeOrigin,
                     [](Slice &self, const glm::vec3 &origin) { movePlane(self, origin, self.planeNormal()); })
        .def_prop_rw("normal", &Slice::planeNormal,
                     [](Slice &self, const glm::vec3 &normal) { movePlane(self, self.planeOrigin(), normal); })
        .def("set_axis", &setSliceAxis, "axis"_a, "at"_a = nb::none(),
             "Move the plane: perpendicular to an axis at a coordinate, by default in the middle.")
        .def_prop_rw(
            "contours",
            [](const Slice &self) {
                const auto values = self.contourValues();
                return nb::steal(numbersToNumpy(values.data(), nullptr, values.size()));
            },
            &setContours, nb::for_getter(nb::sig("def contours(self) -> numpy.typing.NDArray")),
            "The values of the contour lines; assign values, or a number of lines within the colormap's range.");
}

using Vol = vis::Volume;

auto volumeFields()
{
    return onChange(std::make_tuple(
        field<Vol, float>(
            "density", [](Vol &self) { return self.density(); },
            [](Vol &self, const float &density) { self.setDensity(density); }, "Scales the opacity of all values."),
        field<Vol, int>(
            "samples", [](Vol &self) { return self.samples(); },
            [](Vol &self, const int &samples) { self.setSamples(samples); },
            "Steps along a ray through the whole volume: more are finer and slower."),
        IVFPY_FIELD(Vol, "shading", shading, setShading)));
}

void bindVolume(nb::module_ &m)
{
    const auto setOpacity = [](Vol &self, const ArrayLike &points) {
        auto curve = toVectors<glm::vec2>(points, "opacity");
        if (curve.empty())
            throw nb::value_error("opacity needs at least one point");
        self.setOpacity(std::move(curve));
    };
    nb::class_<Vol, ivf::TransformNode> volume(
        m, "Volume",
        "A scalar field seen as a cloud: from a UniformGrid or an array (nz, ny, nx).\n\n"
        "The colormap gives the colours, and opacity a curve of points (position, opacity) over its range, with\n"
        "positions from 0 to 1. Opaque objects inside stay visible.");
    defView(
        volume, +[] { requireOpenGL("Volume"); return Vol::create(nullptr, "", nullptr); }, volumeFields(),
        +[](Vol &self, GridArg data, OptName scalars, OptColormap colormap, std::optional<ArrayLike> opacity) {
            const auto grid = toGrid(data, false);
            const auto name = scalarsOf(*grid, scalars);
            self.setScalars(name);
            self.setColormap(colormapFor(colormap, grid->range(name)));
            if (opacity)
                self.setOpacity(toVectors<glm::vec2>(*opacity, "opacity"));
            self.setGrid(grid);
        },
        "data"_a, nb::kw_only(), "scalars"_a = nb::none(), "colormap"_a = nb::none(), "opacity"_a = nb::none());
    defProperties(volume, volumeFields());
    defGridView<Vol>(volume);
    volume.def_prop_rw("colormap", &Vol::colormap, &setGridColormap<Vol>)
        .def_prop_rw(
            "opacity",
            [](const Vol &self) {
                const auto &curve = self.opacity();
                return nb::steal(numbersToNumpy(reinterpret_cast<const float *>(curve.data()), nullptr, curve.size(), 2));
            },
            setOpacity, nb::for_getter(nb::sig("def opacity(self) -> numpy.typing.NDArray")),
            "Points (n, 2) of the curve: position in the range of the colormap from 0 to 1, opacity.");
}

// --- Vector fields -------------------------------------------------------------------------------

using Field = vis::VectorField;
using FieldArg = std::variant<vis::VectorFieldPtr, vis::UniformGridPtr, ArrayLike>;

vis::VectorFieldPtr makeField(const nb::object &source, const OptName &vectors, const std::optional<Box> &bounds,
                              const Resolution &resolution)
{
    if (nb::isinstance<ivf::FlowField>(source))
    {
        if (!bounds)
            throw nb::value_error("A FlowField is everywhere: bounds=((x0, y0, z0), (x1, y1, z1)) tell where to show it");
        return Field::fromFlowField(nb::cast<ivf::FlowFieldPtr>(source), ivf::BoundingBox(bounds->first, bounds->second));
    }
    if (PyCallable_Check(source.ptr()))
    {
        if (!bounds)
            throw nb::value_error("A function needs bounds=((x0, y0, z0), (x1, y1, z1))");
        return Field::fromGrid(sampleFunction(source, *bounds, resolution), "vectors");
    }
    if (bounds)
        throw nb::value_error("bounds are for functions; place an array with a UniformGrid");
    const auto grid = toGrid(nb::cast<GridArg>(source), true);
    return Field::fromGrid(grid, vectorsOf(*grid, vectors));
}

vis::VectorFieldPtr toField(const FieldArg &data, const OptName &vectors)
{
    if (const auto *field = std::get_if<vis::VectorFieldPtr>(&data))
    {
        if (vectors)
            throw nb::value_error("vectors names an array of a UniformGrid; this is a VectorField");
        return *field;
    }
    if (const auto *grid = std::get_if<vis::UniformGridPtr>(&data))
        return Field::fromGrid(*grid, vectorsOf(**grid, vectors));
    const auto &source = std::get<ArrayLike>(data);
    if (PyCallable_Check(source.ptr()) || nb::isinstance<ivf::FlowField>(source))
        throw nb::type_error("Make a field of it first: VectorField(f, bounds=...)");
    return Field::fromGrid(toGrid(GridArg(source), true), "vectors");
}

void bindVectorField(nb::module_ &m)
{
    nb::class_<Field>(m, "VectorField",
                      "Vectors in space, for Glyphs and Streamlines: a UniformGrid (vectors names the array if there are\n"
                      "several), an array (nz, ny, nx, 3), a FlowField with bounds, or a function with bounds.\n\n"
                      "A function is called once with points (n, 3) and returns vectors (n, 3). They fill a grid with\n"
                      "resolution points along the longest side, or (nx, ny, nz) points.")
        .def(nb::new_(&makeField), "source"_a, "vectors"_a = nb::none(), nb::kw_only(), "bounds"_a = nb::none(),
             "resolution"_a = 64)
        .def_prop_ro("bounds", [](const Field &self) { return boxOrNone(self.bounds()); },
                     nb::sig("def bounds(self) -> tuple[numpy.typing.NDArray, numpy.typing.NDArray] | None"))
        .def(
            "sample",
            [](const Field &self, const ArrayLike &points) -> nb::object {
                const nb::object array = nb::module_::import_("numpy").attr("asarray")(points);
                const bool one = nb::cast<int>(array.attr("ndim")) == 1;
                auto rows = toVectors<glm::vec3>(one ? nb::object(array.attr("reshape")(1, -1)) : array, "points");
                for (auto &each : rows)
                    each = self.sample(each);
                return one ? nb::cast(rows[0]) : rowsToNumpy(rows);
            },
            "points"_a, nb::sig("def sample(self, points: numpy.typing.ArrayLike) -> numpy.typing.NDArray"),
            "The vectors at points (n, 3), or at one point.");
}

using Glyphs = vis::Glyphs;

auto glyphFields()
{
    // Assigned again, the grid replaces positions
    const auto grid = std::make_tuple(
        field<Glyphs, glm::ivec3>(
            "sample_grid", [](Glyphs &self) { return self.sampleGrid(); },
            [](Glyphs &self, const glm::ivec3 &counts) { self.setSampleGrid(counts); },
            "Number of glyphs along x, y and z when there are no positions."));
    return std::tuple_cat(grid, onChange(std::make_tuple(
        IVFPY_FIELD_ENUM(Glyphs, vis::GlyphShape, "shape", shape, setShape),
        IVFPY_FIELD_ENUM(Glyphs, vis::GlyphScaling, "scaling", scaling, setScaling),
        field<Glyphs, float>(
            "length", [](Glyphs &self) { return self.scale(); },
            [](Glyphs &self, const float &length) { self.setScale(length); },
            "Length of a glyph: times the length of its vector, or of all with scaling \"constant\"."),
        IVFPY_FIELD_ENUM(Glyphs, vis::GlyphAnchor, "anchor", anchor, setAnchor),
        IVFPY_FIELD(Glyphs, "thickness", thickness, setThickness),
        field<Glyphs, float>(
            "min_magnitude", [](Glyphs &self) { return self.minMagnitude(); },
            [](Glyphs &self, const float &magnitude) { self.setMinMagnitude(magnitude); },
            "Vectors shorter than this are left out."))));
}

void setGlyphVectors(Glyphs &self, const ArrayLike &positions, const ArrayLike &vectors)
{
    auto p = toVectors<glm::vec3>(positions, "positions");
    auto v = toVectors<glm::vec3>(vectors, "vectors");
    if (p.size() != v.size())
        throw nb::value_error(
            ("There are " + std::to_string(v.size()) + " vectors for " + std::to_string(p.size()) + " positions").c_str());
    self.setVectors(std::move(p), std::move(v));
}

void finishGlyphs(Glyphs &self, std::optional<FieldArg> field, std::optional<ArrayLike> positions,
                  std::optional<ArrayArg> vectors, OptColormap colormap)
{
    const auto *name = vectors ? std::get_if<std::string>(&*vectors) : nullptr;
    if (field && (!vectors || name))
    {
        const auto source = toField(*field, name ? OptName(*name) : std::nullopt);
        if (positions)
            self.setPositions(toVectors<glm::vec3>(*positions, "positions"));
        self.setField(source);
    }
    else if (!field && positions && vectors && !name)
        setGlyphVectors(self, *positions, std::get<ArrayLike>(*vectors));
    else
        throw nb::value_error("Glyphs need a field, or positions (n, 3) and vectors (n, 3)");
    if (colormap)
        self.setColormap(colormapFor(colormap, self.magnitudeRange()));
}

void bindGlyphs(nb::module_ &m)
{
    nb::enum_<vis::GlyphShape>(m, "GlyphShape")
        .value("ARROW", vis::GlyphShape::Arrow)
        .value("CONE", vis::GlyphShape::Cone)
        .value("LINE", vis::GlyphShape::Line);
    nb::enum_<vis::GlyphScaling>(m, "GlyphScaling")
        .value("MAGNITUDE", vis::GlyphScaling::Magnitude, "Longer vectors make longer glyphs.")
        .value("CONSTANT", vis::GlyphScaling::Constant, "All have the same length.");
    nb::enum_<vis::GlyphAnchor>(m, "GlyphAnchor")
        .value("TAIL", vis::GlyphAnchor::Tail, "The glyph starts at its position.")
        .value("CENTER", vis::GlyphAnchor::Center);

    nb::class_<Glyphs, ivf::MeshNode> glyphs(
        m, "Glyphs",
        "Arrows showing vectors: Glyphs(field) on a grid of samples, Glyphs(field, positions=p) at points (n, 3),\n"
        "or Glyphs(positions=p, vectors=v) with a vector for each.\n\n"
        "field is a VectorField, a UniformGrid (vectors names the array if it has several) or an array\n"
        "(nz, ny, nx, 3). The colormap shows the length of the vectors.");
    defView(
        glyphs, +[] { return Glyphs::create(nullptr); }, glyphFields(), &finishGlyphs, "field"_a = nb::none(),
        nb::kw_only(), "positions"_a = nb::none(), "vectors"_a = nb::none(), "colormap"_a = nb::none());
    defProperties(glyphs, glyphFields());
    const auto getVectors = [](const Glyphs &self, bool vectors) {
        std::vector<glm::vec3> rows(self.glyphCount());
        for (size_t i = 0; i < rows.size(); ++i)
            rows[i] = vectors ? self.glyphVector(i) : self.glyphPosition(i);
        return rowsToNumpy(rows);
    };
    glyphs
        .def_prop_rw(
            "field", &Glyphs::field, [](Glyphs &self, const FieldArg &field) { self.setField(toField(field, std::nullopt)); },
            nb::for_getter(nb::sig("def field(self) -> VectorField | None")))
        .def(
            "set_positions",
            [](Glyphs &self, const ArrayLike &positions) {
                if (!self.field())
                    throw nb::value_error("There is no field to sample: use set_vectors()");
                self.setPositions(toVectors<glm::vec3>(positions, "positions"));
            },
            "positions"_a, "Sample the field at points (n, 3).")
        .def("set_vectors", &setGlyphVectors, "positions"_a, "vectors"_a, "Show these vectors (n, 3) instead of a field.")
        .def_prop_rw(
            "colormap", &Glyphs::colormap,
            [](Glyphs &self, const OptColormap &colormap) {
                self.setColormap(colormap ? colormapFor(colormap, self.magnitudeRange()) : nullptr);
            },
            "colormap"_a.none())
        .def_prop_ro("magnitude_range", [](const Glyphs &self) { return rangeOrNone(self.magnitudeRange()); },
                     "Length of the shortest and the longest vector shown, or None.")
        .def("__len__", &Glyphs::glyphCount)
        .def("__bool__", [](const Glyphs &) { return true; })
        .def_prop_ro("glyph_positions", [=](const Glyphs &self) { return getVectors(self, false); },
                     nb::sig("def glyph_positions(self) -> numpy.typing.NDArray"), "Of the glyphs shown (n, 3).")
        .def_prop_ro("glyph_vectors", [=](const Glyphs &self) { return getVectors(self, true); },
                     nb::sig("def glyph_vectors(self) -> numpy.typing.NDArray"), "Of the glyphs shown (n, 3).")
        .def(
            "glyph_index",
            [](const Glyphs &self, const std::optional<int> &triangle) {
                const int index = self.glyphIndex(triangle.value_or(-1));
                return index < 0 ? std::nullopt : std::optional(index);
            },
            "triangle"_a.none(), "Which glyph was hit, from Hit.triangle: a row of glyph_positions, or None.")
        .def("update", &Glyphs::update, "Sample the field again.");
}

using Lines = vis::Streamlines;

template <auto Member> auto optionField(const char *name, const char *doc)
{
    using T = std::decay_t<decltype(std::declval<vis::StreamlineOptions>().*Member)>;
    return field<Lines, T>(
        name, [](Lines &self) { return self.options().*Member; },
        [](Lines &self, const T &value) {
            auto options = self.options();
            options.*Member = value;
            self.setOptions(options);
        },
        doc);
}

auto lineFields()
{
    using O = vis::StreamlineOptions;
    return onChange(std::make_tuple(
        optionField<&O::step>("step", "Length of a step; 0 for 1/200 of the size of the field."),
        optionField<&O::maxSteps>("max_steps", "Most steps in each direction."),
        optionField<&O::maxLength>("max_length", "Longest line in each direction; 0 for no limit."),
        optionField<&O::minSpeed>("min_speed", "Lines end where the field is weaker."),
        field<Lines, EnumArg<vis::TraceDirection>>(
            "direction", [](Lines &self) { return self.options().direction; },
            [](Lines &self, const EnumArg<vis::TraceDirection> &value) {
                auto options = self.options();
                options.direction = enumValue<vis::TraceDirection>(value);
                self.setOptions(options);
            }),
        field<Lines, bool>(
            "tubes", [](Lines &self) { return self.tubes(); }, [](Lines &self, const bool &tubes) { self.setTubes(tubes); },
            "Round tubes instead of thin lines."),
        IVFPY_FIELD(Lines, "tube_radius", tubeRadius, setTubeRadius),
        IVFPY_FIELD(Lines, "tube_sides", tubeSides, setTubeSides),
        field<Lines, glm::vec3>(
            "color", [](Lines &self) { return self.color(); },
            [](Lines &self, const glm::vec3 &color) { self.setColor(color); },
            "Of thin lines without a colormap; tubes have the colour of the material.")));
}

void bindStreamlines(nb::module_ &m)
{
    nb::enum_<vis::TraceDirection>(m, "TraceDirection")
        .value("FORWARD", vis::TraceDirection::Forward)
        .value("BACKWARD", vis::TraceDirection::Backward)
        .value("BOTH", vis::TraceDirection::Both);

    nb::class_<Lines, ivf::MeshNode> lines(
        m, "Streamlines",
        "Lines that follow a vector field through seeds, points (n, 3) such as seed_circle() gives.\n\n"
        "field is a VectorField, a UniformGrid (vectors names the array if it has several) or an array\n"
        "(nz, ny, nx, 3). The colormap shows the length of the vectors.");
    defView(
        lines, +[] { return Lines::create(nullptr, {}); }, lineFields(),
        +[](Lines &self, FieldArg field, ArrayLike seeds, OptName vectors, OptColormap colormap) {
            const auto source = toField(field, vectors);
            self.setSeeds(toVectors<glm::vec3>(seeds, "seeds"));
            self.setField(source);
            if (colormap)
                self.setColormap(colormapFor(colormap, self.speedRange()));
        },
        "field"_a, "seeds"_a, nb::kw_only(), "vectors"_a = nb::none(), "colormap"_a = nb::none());
    defProperties(lines, lineFields());
    lines
        .def_prop_rw("field", &Lines::field,
                     [](Lines &self, const FieldArg &field) { self.setField(toField(field, std::nullopt)); },
                     nb::for_getter(nb::sig("def field(self) -> VectorField")))
        .def_prop_rw(
            "seeds", [](const Lines &self) { return rowsToNumpy(self.seeds()); },
            [](Lines &self, const ArrayLike &seeds) { self.setSeeds(toVectors<glm::vec3>(seeds, "seeds")); },
            nb::for_getter(nb::sig("def seeds(self) -> numpy.typing.NDArray")), "Points (n, 3) the lines go through.")
        .def_prop_rw(
            "colormap", &Lines::colormap,
            [](Lines &self, const OptColormap &colormap) {
                self.setColormap(colormap ? colormapFor(colormap, self.speedRange()) : nullptr);
            },
            "colormap"_a.none())
        .def_prop_ro(
            "lines",
            [](const Lines &self) {
                nb::list result;
                for (const auto &line : self.lines())
                    result.append(rowsToNumpy(line.points));
                return result;
            },
            nb::sig("def lines(self) -> list[numpy.typing.NDArray]"), "The points (n, 3) of each line.")
        .def_prop_ro(
            "speeds",
            [](const Lines &self) {
                nb::list result;
                for (const auto &line : self.lines())
                    result.append(nb::steal(numbersToNumpy(line.speeds.data(), nullptr, line.speeds.size())));
                return result;
            },
            nb::sig("def speeds(self) -> list[numpy.typing.NDArray]"), "The length of the vector at each point of lines.")
        .def_prop_ro("speed_range", [](const Lines &self) { return rangeOrNone(self.speedRange()); },
                     "The smallest and the largest of the speeds, or None.")
        .def("update", &Lines::update, "Trace the lines again after the field changed.");

    m.def("seed_line", [](const glm::vec3 &start, const glm::vec3 &end, int count) {
             return rowsToNumpy(vis::seedLine(start, end, count));
         }, "start"_a, "end"_a, "count"_a, nb::sig("def seed_line(start: numpy.typing.ArrayLike, end: "
         "numpy.typing.ArrayLike, count: int) -> numpy.typing.NDArray"), "Points (n, 3) on a line.");
    m.def("seed_plane", [](const glm::vec3 &origin, const glm::vec3 &u, const glm::vec3 &v, const std::pair<int, int> &counts) {
             return rowsToNumpy(vis::seedPlane(origin, u, v, counts.first, counts.second));
         }, "origin"_a, "u"_a, "v"_a, "counts"_a, nb::sig("def seed_plane(origin: numpy.typing.ArrayLike, u: "
         "numpy.typing.ArrayLike, v: numpy.typing.ArrayLike, counts: tuple[int, int]) -> numpy.typing.NDArray"),
         "Points (n, 3) on the parallelogram with the sides u and v from origin.");
    m.def("seed_circle", [](const glm::vec3 &center, const glm::vec3 &normal, float radius, int count) {
             return rowsToNumpy(vis::seedCircle(center, normal, radius, count));
         }, "center"_a, "normal"_a, "radius"_a, "count"_a, nb::sig("def seed_circle(center: numpy.typing.ArrayLike, "
         "normal: numpy.typing.ArrayLike, radius: float, count: int) -> numpy.typing.NDArray"), "Points (n, 3) on a circle.");
    m.def("seed_random", [](const Box &bounds, int count, unsigned seed) {
             return rowsToNumpy(vis::seedRandom(ivf::BoundingBox(bounds.first, bounds.second), count, seed));
         }, "bounds"_a, "count"_a, "seed"_a = 1u, nb::sig("def seed_random(bounds: tuple[numpy.typing.ArrayLike, "
         "numpy.typing.ArrayLike], count: int, seed: int = 1) -> numpy.typing.NDArray"), "Points (n, 3) anywhere in a box.");
}

// --- Axes and colour bars ------------------------------------------------------------------------

using Axes = vis::Axes3D;
using BoundsArg = std::variant<vis::UniformGridPtr, vis::PointSetPtr, Box>;

ivf::BoundingBox toBounds(const BoundsArg &bounds)
{
    if (const auto *grid = std::get_if<vis::UniformGridPtr>(&bounds))
        return (*grid)->bounds();
    if (const auto *points = std::get_if<vis::PointSetPtr>(&bounds))
        return (*points)->bounds();
    const auto &box = std::get<Box>(bounds);
    return {box.first, box.second};
}

auto axesFields()
{
    using Titles = std::array<std::string, 3>;
    return onChange(std::make_tuple(
        field<Axes, Titles>(
            "titles", [](Axes &self) { return Titles{self.title(0), self.title(1), self.title(2)}; },
            [](Axes &self, const Titles &titles) { self.setTitles(titles[0], titles[1], titles[2]); },
            "Of the x, y and z axis."),
        field<Axes, int>(
            "tick_count", [](Axes &self) { return self.tickCount(); },
            [](Axes &self, const int &count) { self.setTickCount(count); }, "About how many ticks an axis has."),
        field<Axes, bool>(
            "grid", [](Axes &self) { return self.grid(); }, [](Axes &self, const bool &grid) { self.setGrid(grid); },
            "Lines on the walls behind the data."),
        field<Axes, float>(
            "tick_length", [](Axes &self) { return self.tickLength(); },
            [](Axes &self, const float &length) { self.setTickLength(length); }, "As a fraction of the size of the box."),
        IVFPY_FIELD(Axes, "color", color, setColor), IVFPY_FIELD(Axes, "grid_color", gridColor, setGridColor),
        IVFPY_FIELD(Axes, "text_color", textColor, setTextColor),
        field<Axes, int>(
            "text_size", [](Axes &self) { return self.textSize(); },
            [](Axes &self, const int &size) { self.setTextSize(size); }, "In pixels.")));
}

using Bar = vis::ColorBar;

auto barFields()
{
    return onChange(std::make_tuple(
        IVFPY_FIELD(Bar, "title", title, setTitle),
        IVFPY_FIELD_ENUM(Bar, vis::ColorBarPlacement, "placement", placement, setPlacement),
        field<Bar, float>(
            "length", [](Bar &self) { return self.length(); },
            [](Bar &self, const float &length) { self.setLength(length); }, "As a fraction of the window."),
        IVFPY_FIELD(Bar, "thickness", thickness, setThickness), IVFPY_FIELD(Bar, "margin", margin, setMargin),
        field<Bar, int>(
            "tick_count", [](Bar &self) { return self.tickCount(); },
            [](Bar &self, const int &count) { self.setTickCount(count); }, "About how many ticks there are."),
        field<Bar, std::vector<double>>(
            "ticks", [](Bar &self) { return self.ticks(); },
            [](Bar &self, const std::vector<double> &ticks) { self.setTicks(ticks); },
            "Values with a tick; empty to let tick_count choose them."),
        IVFPY_FIELD(Bar, "text_size", textSize, setTextSize), IVFPY_FIELD(Bar, "text_color", textColor, setTextColor),
        IVFPY_FIELD(Bar, "frame", frame, setFrame)));
}

void bindAnnotations(nb::module_ &m)
{
    nb::class_<Axes, ivf::CompositeNode> axes(
        m, "Axes3D", "A box with ticks, numbers and titles around data: a UniformGrid, a PointSet or (minimum, maximum).");
    defView(
        axes, +[] { return Axes::create(ivf::BoundingBox()); }, axesFields(),
        +[](Axes &self, BoundsArg bounds) { self.setBounds(toBounds(bounds)); }, "bounds"_a, nb::kw_only());
    defProperties(axes, axesFields());
    axes.def_prop_rw(
        "bounds", [](const Axes &self) { return boxOrNone(self.bounds()); },
        [](Axes &self, const BoundsArg &bounds) { self.setBounds(toBounds(bounds)); },
        nb::for_getter(nb::sig("def bounds(self) -> tuple[numpy.typing.NDArray, numpy.typing.NDArray] | None")));

    nb::enum_<vis::ColorBarPlacement>(m, "ColorBarPlacement")
        .value("RIGHT", vis::ColorBarPlacement::Right)
        .value("LEFT", vis::ColorBarPlacement::Left)
        .value("BOTTOM", vis::ColorBarPlacement::Bottom)
        .value("TOP", vis::ColorBarPlacement::Top);
    nb::class_<Bar, ivf::OverlayNode> bar(
        m, "ColorBar", "The scale of a Colormap at an edge of the window. thickness, margin and text_size are in pixels.");
    std::apply(
        [&](const auto &...f) {
            bar.def(nb::new_([f...](const vis::ColormapPtr &colormap,
                                    Keyword<typename std::decay_t<decltype(f)>::Value>... values) {
                        auto object = Bar::create(colormap);
                        (applyField(*object, f, values), ...);
                        return object;
                    }),
                    "colormap"_a, nb::kw_only(), (nb::arg(f.keyword()) = nb::none())...);
        },
        barFields());
    defProperties(bar, barFields());
    bar.def_prop_rw(
        "colormap", &Bar::colormap,
        [](Bar &self, const ColormapArg &colormap) {
            self.setColormap(colormapFor(colormap, self.colormap() ? self.colormap()->range() : vis::ValueRange()));
        },
        "A Colormap, or the name of one: it keeps the range of the colormap shown before.");
}

} // namespace

void bindVisViews(nb::module_ &m)
{
    bindPointCloud(m);
    bindIsosurface(m);
    bindSlicePlane(m);
    bindVolume(m);
    bindVectorField(m);
    bindGlyphs(m);
    bindStreamlines(m);
    bindAnnotations(m);
}

} // namespace ivfpy
