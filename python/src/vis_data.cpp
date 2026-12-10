// ivf2.vis, data: grids and point sets with named arrays, colormaps, readers.

#include "node_args.h"
#include "vis.h"

#include <ivf/mesh_node.h>

#include <ivfvis/readers.h>
#include <ivfvis/scalar_coloring.h>

#include <nanobind/stl/filesystem.h>
#include <nanobind/stl/vector.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>

namespace ivfpy {

namespace {

using Shape = std::vector<size_t>;

nb::module_ numpy()
{
    return nb::module_::import_("numpy");
}

std::string textOf(const Shape &shape)
{
    std::string text;
    for (const size_t n : shape)
        text += (text.empty() ? "" : ", ") + std::to_string(n);
    return "(" + text + (shape.size() == 1 ? ",)" : ")");
}

std::string quoted(const std::vector<std::string> &names)
{
    std::string text;
    for (const auto &name : names)
        text += (text.empty() ? "'" : ", '") + name + "'";
    return text.empty() ? "none" : text;
}

// --- Data sets -----------------------------------------------------------------------------------

// A grid whose arrays have the shape (nx, ny, nz) in Python. The values are stored as in any grid.
class IjGrid : public vis::UniformGrid {
public:
    using UniformGrid::UniformGrid;
};

bool isIj(const vis::DataSet &data)
{
    return dynamic_cast<const IjGrid *>(&data) != nullptr;
}

vis::UniformGridPtr makeGrid(const Shape &shape, const glm::vec3 &origin, const Scale &spacing,
                             const std::optional<Box> &bounds, const std::string &indexing)
{
    if (indexing != "zyx" && indexing != "ij")
        throw nb::value_error(
            ("indexing is 'zyx' for arrays (nz, ny, nx) or 'ij' for (nx, ny, nz), not '" + indexing + "'").c_str());
    const bool ij = indexing == "ij";
    if (shape.size() != 3 || std::find(shape.begin(), shape.end(), 0u) != shape.end())
        throw nb::value_error(("A grid needs three dimensions of at least 1, not " + textOf(shape)).c_str());

    glm::ivec3 n;
    for (glm::length_t i = 0; i < 3; ++i)
        n[i] = static_cast<int>(shape[static_cast<size_t>(ij ? i : 2 - i)]);
    glm::vec3 from = origin, step = scaleValue(spacing);
    if (bounds)
    {
        from = bounds->first;
        step = (bounds->second - bounds->first) / glm::vec3(glm::max(n - 1, glm::ivec3(1)));
    }
    for (glm::length_t i = 0; i < 3; ++i)
        if (!(step[i] > 0.0f))
        {
            if (n[i] > 1)
                throw nb::value_error(bounds ? "bounds are ((x0, y0, z0), (x1, y1, z1)) with the smaller values first"
                                             : "spacing must be positive");
            step[i] = 1.0f; // of a single layer
        }
    if (ij)
        return std::make_shared<IjGrid>(n, from, step);
    return vis::UniformGrid::create(n, from, step);
}

// The shape of an array of scalars as it is stored: x fastest
Shape storedShape(const vis::DataSet &data)
{
    const auto *grid = dynamic_cast<const vis::UniformGrid *>(&data);
    if (!grid)
        return {data.pointCount()};
    const glm::ivec3 n = grid->dimensions();
    return {static_cast<size_t>(n.z), static_cast<size_t>(n.y), static_cast<size_t>(n.x)};
}

// ... and as Python sees it
Shape shapeOf(const vis::DataSet &data)
{
    Shape shape = storedShape(data);
    if (isIj(data))
        std::reverse(shape.begin(), shape.end());
    return shape;
}

// The first three dimensions in the other order
nb::object reverseGrid(const nb::object &array, size_t dimensions)
{
    return dimensions == 4 ? array.attr("transpose")(2, 1, 0, 3) : array.attr("transpose")();
}

// Stored values as a read-only array with the shape of the data set
nb::object toArray(const vis::DataSet &data, const float *values, size_t components)
{
    Shape shape = storedShape(data);
    if (components > 1)
        shape.push_back(components);
    const nb::object flat = nb::steal(numbersToNumpy(values, nullptr, data.pointCount() * components));
    const nb::object array = flat.attr("reshape")(nb::cast(shape));
    return isIj(data) ? reverseGrid(array, shape.size()) : array;
}

std::vector<glm::vec3> positionsOf(const vis::DataSet &data)
{
    std::vector<glm::vec3> positions(data.pointCount());
    for (size_t i = 0; i < positions.size(); ++i)
        positions[i] = data.position(i);
    return positions;
}

bool hasArray(const vis::DataSet &data, const std::string &name)
{
    return data.hasScalars(name) || data.hasVectors(name);
}

std::vector<std::string> arrayNames(const vis::DataSet &data)
{
    auto names = data.scalarNames();
    for (auto &name : data.vectorNames())
        names.push_back(std::move(name));
    return names;
}

void requireArray(const vis::DataSet &data, const std::string &name)
{
    if (!hasArray(data, name))
        throw nb::key_error(("no array '" + name + "'; there is " + quoted(arrayNames(data))).c_str());
}

nb::object getArray(const vis::DataSet &self, const std::string &name)
{
    requireArray(self, name);
    if (self.hasScalars(name))
        return toArray(self, self.scalars(name).data(), 1);
    return toArray(self, reinterpret_cast<const float *>(self.vectors(name).data()), 3);
}

// f(points) for all points (n, 3) at once
Values evaluate(nb::handle function, const std::vector<glm::vec3> &points)
{
    Values values(function(rowsToNumpy(points)));
    const auto &shape = values.shape;
    if (!shape.empty() && !(shape[0] == points.size() && (shape.size() == 1 || values.isVectors(1))))
        throw nb::value_error(("The function got points of the shape (" + std::to_string(points.size()) +
                               ", 3) and returned " + values.shapeText() + ", not one value or three for each point")
                                  .c_str());
    return values;
}

// Values at points (n, 3), or at one point
nb::object sampleGrid(const vis::UniformGrid &self, const std::string &name, const ArrayLike &points)
{
    requireArray(self, name);
    const nb::object array = numpy().attr("asarray")(points);
    const bool one = nb::cast<int>(array.attr("ndim")) == 1;
    auto where = toVectors<glm::vec3>(one ? nb::object(array.attr("reshape")(1, -1)) : array, "points");
    nb::object result;
    if (self.hasVectors(name))
    {
        for (auto &each : where)
            each = self.sampleVector(name, each);
        result = rowsToNumpy(where);
    }
    else
    {
        std::vector<float> values(where.size());
        std::transform(where.begin(), where.end(), values.begin(),
                       [&](const glm::vec3 &p) { return self.sample(name, p); });
        result = nb::steal(numbersToNumpy(values.data(), nullptr, values.size()));
    }
    return one ? nb::object(result[0]) : result;
}

std::string describe(const vis::DataSet &self, const char *type)
{
    return std::string("<") + type + " " + textOf(shapeOf(self)) + ", arrays: " + quoted(arrayNames(self)) + ">";
}

void bindDataSets(nb::module_ &m)
{
    using D = vis::DataSet;
    nb::class_<D>(m, "DataSet",
                  "Points with named arrays: one number or three for each point.\n\n"
                  "data[\"name\"] = array copies the values and converts them to 32-bit floats. Assigning to a name\n"
                  "again reuses its memory. data[\"name\"] = f calls f(points) once with all points (n, 3).")
        .def("__getitem__", &getArray, "name"_a, nb::sig("def __getitem__(self, name: str) -> numpy.typing.NDArray"),
             "The values as a read-only copy.")
        .def(
            "__setitem__",
            [](D &self, const std::string &name, const ArrayLike &values) { setArray(self, name, values); }, "name"_a,
            "values"_a,
            nb::sig("def __setitem__(self, name: str, values: numpy.typing.ArrayLike | "
                    "collections.abc.Callable[[numpy.typing.NDArray], numpy.typing.ArrayLike]) -> None"))
        .def("__delitem__",
             [](D &self, const std::string &name) {
                 requireArray(self, name);
                 self.removeArray(name);
             })
        .def("__contains__", &hasArray)
        .def("__iter__", [](const D &self) { return nb::iter(nb::cast(arrayNames(self))); },
             nb::sig("def __iter__(self) -> collections.abc.Iterator[str]"))
        .def_prop_ro("scalar_names", &D::scalarNames)
        .def_prop_ro("vector_names", &D::vectorNames)
        .def_prop_ro("point_count", &D::pointCount)
        .def(
            "range",
            [](const D &self, const std::string &name) {
                requireArray(self, name);
                const auto range = rangeOrNone(self.range(name));
                if (!range)
                    throw nb::value_error(("'" + name + "' has only NaN").c_str());
                return *range;
            },
            "name"_a, "The smallest and the largest value, or length of vectors. NaN does not count.");

    using G = vis::UniformGrid;
    nb::class_<G, D>(m, "UniformGrid",
                     "Points in rows along x, y and z. Arrays have the shape (nz, ny, nx), or (nx, ny, nz) with\n"
                     "indexing=\"ij\", and a last dimension of 3 for vectors.\n\n"
                     "It is placed by origin and spacing, or by bounds: the first and the last point.")
        .def(nb::new_(&makeGrid), "shape"_a, nb::kw_only(), "origin"_a = glm::vec3(0.0f), "spacing"_a = 1.0f,
             "bounds"_a = nb::none(), "indexing"_a = "zyx")
        .def_static(
            "from_array",
            [](const ArrayLike &array, const std::string &name, const glm::vec3 &origin, const Scale &spacing,
               const std::optional<Box> &bounds, const std::string &indexing) {
                const Values values(array);
                Shape shape = values.shape;
                if (values.isVectors(3))
                    shape.pop_back();
                if (shape.size() != 3)
                    throw nb::value_error(("A grid is made from an array with three dimensions, or four with vectors "
                                           "last, not from " +
                                           values.shapeText())
                                              .c_str());
                auto grid = makeGrid(shape, origin, spacing, bounds, indexing);
                setArray(*grid, name, values.array);
                return grid;
            },
            "array"_a, "name"_a = "values", nb::kw_only(), "origin"_a = glm::vec3(0.0f), "spacing"_a = 1.0f,
            "bounds"_a = nb::none(), "indexing"_a = "zyx", "A grid of the shape of an array, with its values.")
        .def_prop_ro("shape", [](const G &self) { return nb::tuple(nb::cast(shapeOf(self))); },
                     nb::sig("def shape(self) -> tuple[int, int, int]"), "Of an array of scalars.")
        .def_prop_ro("indexing", [](const G &self) { return isIj(self) ? "ij" : "zyx"; })
        .def_prop_rw("origin", &G::origin, &G::setOrigin)
        .def_prop_rw("spacing", &G::spacing,
                     [](G &self, const Scale &spacing) {
                         const glm::vec3 step = scaleValue(spacing);
                         if (!glm::all(glm::greaterThan(step, glm::vec3(0.0f))))
                             throw nb::value_error("spacing must be positive");
                         self.setSpacing(step);
                     })
        .def_prop_ro("bounds", [](const G &self) { return Box(self.bounds().min(), self.bounds().max()); },
                     "The first and the last point.")
        .def_prop_ro(
            "positions",
            [](const G &self) {
                const auto positions = positionsOf(self);
                return toArray(self, reinterpret_cast<const float *>(positions.data()), 3);
            },
            nb::sig("def positions(self) -> numpy.typing.NDArray"), "Of all points, shaped as an array of vectors.")
        .def("sample", &sampleGrid, "name"_a, "points"_a,
             nb::sig("def sample(self, name: str, points: numpy.typing.ArrayLike) -> numpy.typing.NDArray | float"),
             "Values between the grid points, at points (n, 3) or at one point.")
        .def("__repr__", [](const G &self) { return describe(self, "UniformGrid"); });

    using P = vis::PointSet;
    nb::class_<P, D>(m, "PointSet", "Points anywhere, from positions (n, 3).")
        .def(nb::new_([](const ArrayLike &positions) { return P::create(toVectors<glm::vec3>(positions, "positions")); }),
             "positions"_a)
        .def_prop_rw(
            "positions", [](const P &self) { return rowsToNumpy(self.positions()); },
            [](P &self, const ArrayLike &positions) {
                auto vectors = toVectors<glm::vec3>(positions, "positions");
                if (vectors.size() != self.pointCount() && !arrayNames(self).empty())
                    throw nb::value_error(("positions has " + std::to_string(vectors.size()) + " rows, but the arrays " +
                                           quoted(arrayNames(self)) + " have " + std::to_string(self.pointCount()) +
                                           ": make a new PointSet")
                                              .c_str());
                self.setPositions(std::move(vectors));
            },
            nb::for_getter(nb::sig("def positions(self) -> numpy.typing.NDArray")),
            "As a copy (n, 3); can be assigned.")
        .def_prop_ro("bounds", [](const P &self) { return boxOrNone(self.bounds()); },
                     nb::sig("def bounds(self) -> tuple[numpy.typing.NDArray, numpy.typing.NDArray] | None"),
                     "(minimum, maximum) of the positions.")
        .def("__repr__", [](const P &self) { return describe(self, "PointSet"); });
}

// --- Colormaps -----------------------------------------------------------------------------------

using C = vis::Colormap;

// Colours evenly from 0 to 1
std::vector<vis::ColorStop> evenStops(const std::vector<glm::vec4> &colors)
{
    std::vector<vis::ColorStop> stops;
    for (size_t i = 0; i < colors.size(); ++i)
        stops.push_back({static_cast<float>(i) / static_cast<float>(colors.size() - 1), colors[i]});
    return stops;
}

vis::ColormapPtr fromMatplotlib(const nb::object &colors)
{
    const int count = std::clamp(nb::cast<int>(colors.attr("N")), 2, 4096);
    const nb::object table = colors(numpy().attr("linspace")(0.0, 1.0, count));
    auto colormap = C::create(nb::cast<std::string>(nb::str(nb::object(colors.attr("name")))), evenStops(toColors(table, "colors")));
    if (count <= 32) // "tab10" and others have a few colours that are not mixed
        colormap->setSteps(count);
    return colormap;
}

vis::ColormapPtr namedColormap(const std::string &name)
{
    const bool reversed = name.ends_with("_r");
    std::string base = reversed ? name.substr(0, name.size() - 2) : name;
    std::transform(base.begin(), base.end(), base.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (base == "grey")
        base = "gray";
    const auto builtin = C::builtinNames();
    if (std::find(builtin.begin(), builtin.end(), base) != builtin.end())
    {
        auto colormap = unwrap(C::named(base));
        colormap->setReversed(reversed);
        return colormap;
    }

    const std::string missing = "No colormap '" + name + "'. There is " + quoted(builtin);
    nb::object maps;
    try
    {
        maps = nb::module_::import_("matplotlib").attr("colormaps");
    }
    catch (nb::python_error &e)
    {
        if (!e.matches(PyExc_ImportError))
            throw;
        throw nb::value_error((missing + ", and more with Matplotlib installed").c_str());
    }
    if (!nb::cast<bool>(maps.attr("__contains__")(name)))
        throw nb::value_error((missing + ", and those of Matplotlib").c_str());
    return fromMatplotlib(maps[name.c_str()]);
}

nb::object mapColors(const C &self, const ArrayLike &source)
{
    const Values values(source);
    size_t count = 1;
    for (const size_t n : values.shape)
        count *= n;
    std::vector<float> numbers(count);
    values.copyTo(numbers.data(), values.shape);
    std::vector<glm::vec4> colors(count);
    std::transform(numbers.begin(), numbers.end(), colors.begin(), [&self](float v) { return self.color(v); });
    Shape shape = values.shape;
    shape.push_back(4);
    return nb::steal(numbersToNumpy(reinterpret_cast<const float *>(colors.data()), nullptr, count * 4))
        .attr("reshape")(nb::cast(shape));
}

auto colormapFields()
{
    using OptColor = std::optional<Color>;
    using OptVec4 = std::optional<glm::vec4>;
    const auto toPython = [](const OptVec4 &color) { return color ? OptColor(Color(*color)) : OptColor(); };
    const auto fromPython = [](const OptColor &color) { return color ? OptVec4(*color) : OptVec4(); };
    return onChange(std::make_tuple(
        field<C, Range>(
            "range", [](C &self) { return Range(self.range().min, self.range().max); },
            [](C &self, const Range &range) { self.setRange(range.first, range.second); },
            "The values of the first and the last colour."),
        IVFPY_FIELD_ENUM(C, vis::ColormapScale, "scale", scale, setScale),
        IVFPY_FIELD(C, "reversed", reversed, setReversed),
        field<C, int>(
            "steps", [](C &self) { return self.steps(); }, [](C &self, const int &steps) { self.setSteps(steps); },
            "Number of bands of one colour each; 0 for a smooth colormap."),
        field<C, OptColor>(
            "below", [=](C &self) { return toPython(self.belowRangeColor()); },
            [=](C &self, const OptColor &color) { self.setOutOfRangeColors(fromPython(color), self.aboveRangeColor()); },
            "Colour of values below the range; None for the first colour."),
        field<C, OptColor>(
            "above", [=](C &self) { return toPython(self.aboveRangeColor()); },
            [=](C &self, const OptColor &color) { self.setOutOfRangeColors(self.belowRangeColor(), fromPython(color)); },
            "Colour of values above the range; None for the last colour."),
        IVFPY_FIELD_AS(C, Color, "nan_color", nanColor, setNanColor)));
}

void bindColormaps(nb::module_ &m)
{
    nb::enum_<vis::ColormapScale>(m, "ColormapScale")
        .value("LINEAR", vis::ColormapScale::Linear)
        .value("LOG", vis::ColormapScale::Log, "Evenly in the logarithm; the range must be positive.");

    nb::class_<C> colormap(
        m, "Colormap",
        "Colours for a range of values: a name (\"viridis\", \"plasma_r\", ..., and Matplotlib's names if it is\n"
        "installed), a colormap of Matplotlib, colours (n, 3), or a list of (position, colour) with positions\n"
        "from 0 to 1.\n\n"
        "Views and colour bars that share a Colormap follow its changes.");
    std::apply(
        [&](const auto &...f) {
            colormap.def(
                nb::new_([f...](const ColormapArg &colors, Keyword<typename std::decay_t<decltype(f)>::Value>... values) {
                    auto object = makeColormap(colors);
                    if (std::holds_alternative<vis::ColormapPtr>(colors))
                        object = object->copy();
                    (applyField(*object, f, values), ...);
                    return object;
                }),
                "colors"_a = "viridis", nb::kw_only(), (nb::arg(f.keyword()) = nb::none())...);
        },
        colormapFields());
    defProperties(colormap, colormapFields());
    colormap.def_prop_ro("name", &C::name)
        .def("copy", &C::copy, "To give another view another range.")
        .def("__call__", &mapColors, "values"_a,
             nb::sig("def __call__(self, values: numpy.typing.ArrayLike) -> numpy.typing.NDArray"),
             "The colours of values: their shape and a last dimension of 4.")
        .def("__repr__",
             [](const C &self) {
                 return nb::str("Colormap({!r}, range=({:g}, {:g}))").format(self.name(), self.range().min, self.range().max);
             })
        .def_static("builtin_names", &C::builtinNames, "The names that do not need Matplotlib.");
}

// --- Files, and colours on any mesh ---------------------------------------------------------------

nb::dict readCsv(const std::filesystem::path &path, const std::optional<std::string> &delimiter,
                 const std::optional<bool> &header, const std::optional<std::string> &comment)
{
    const auto character = [](const std::optional<std::string> &text, const char *name) {
        if (text && text->size() != 1)
            throw nb::value_error((std::string(name) + " must be one character").c_str());
        return text ? text->front() : '\0';
    };
    vis::CsvOptions options;
    options.delimiter = character(delimiter, "delimiter");
    options.header = header ? static_cast<int>(*header) : -1;
    options.comment = character(comment, "comment");
    const auto table = unwrap(vis::readCsv(path, options));
    nb::dict columns;
    for (size_t i = 0; i < table.names.size(); ++i)
        columns[table.names[i].c_str()] =
            nb::steal(numbersToNumpy(table.columns[i].data(), nullptr, table.columns[i].size()));
    return columns;
}

template <typename Vec> nb::object indicesToNumpy(const std::vector<Vec> &rows)
{
    return nb::steal(numbersToNumpy(reinterpret_cast<const std::uint32_t *>(rows.data()), nullptr, rows.size(),
                                    static_cast<size_t>(Vec::length())));
}

vis::ColormapPtr colorMesh(ivf::MeshNode &node, const ArrayLike &source, const std::optional<ColormapArg> &colors)
{
    if (node.meshes().size() != 1)
        throw nb::value_error(("The node has " + std::to_string(node.meshes().size()) + " meshes, not one").c_str());
    auto &mesh = *node.meshes().front();
    std::vector<glm::vec3> positions(mesh.vertexCount());
    for (size_t i = 0; i < positions.size(); ++i)
        positions[i] = mesh.vertices()->vertex(static_cast<GLuint>(i));

    const Values values = PyCallable_Check(source.ptr()) ? evaluate(source, positions) : Values(source);
    if (values.shape != Shape{positions.size()})
        throw nb::value_error(("values has the shape " + values.shapeText() + "; the mesh has " +
                               std::to_string(positions.size()) + " vertices")
                                  .c_str());
    std::vector<float> numbers(positions.size());
    values.copyTo(numbers.data(), values.shape);
    vis::ValueRange range;
    for (const float number : numbers)
        range.add(number);
    auto colormap = colormapFor(colors, range);
    vis::colorVertices(mesh, numbers, *colormap);
    vis::useVertexColors(node);
    return colormap;
}

void bindReaders(nb::module_ &m)
{
    using V = vis::VtkData;
    nb::class_<V>(m, "VtkData", "What read_vtk() found in a file.")
        .def_prop_ro("grid", [](const V &self) { return self.grid; }, nb::sig("def grid(self) -> UniformGrid | None"))
        .def_prop_ro("points", [](const V &self) { return self.points; }, nb::sig("def points(self) -> PointSet | None"))
        .def_prop_ro("triangles", [](const V &self) { return indicesToNumpy(self.triangles); },
                     nb::sig("def triangles(self) -> numpy.typing.NDArray"), "Indices of points (n, 3).")
        .def_prop_ro("lines", [](const V &self) { return indicesToNumpy(self.lines); },
                     nb::sig("def lines(self) -> numpy.typing.NDArray"), "Indices of points (n, 2): line segments.")
        .def(
            "mesh",
            [](const V &self, const std::optional<std::string> &scalars, const std::optional<ColormapArg> &colormap) {
                if (!self.points || self.triangles.empty())
                    throw nb::value_error("The file has no triangles");
                auto node = vis::createMeshNode(*self.points, self.triangles);
                if (scalars)
                {
                    const auto name = scalarsOf(*self.points, scalars);
                    vis::colorVertices(*node->mesh(), std::as_const(*self.points).scalars(name),
                                       *colormapFor(colormap, self.points->range(name)));
                    vis::useVertexColors(*node);
                }
                return node;
            },
            nb::kw_only(), "scalars"_a = nb::none(), "colormap"_a = nb::none(),
            "A new node that draws the triangles, coloured by an array of points if it is named.");

    m.def("read_csv", &readCsv, "path"_a, nb::kw_only(), "delimiter"_a = nb::none(), "header"_a = nb::none(),
          "comment"_a.none() = "#",
          nb::sig("def read_csv(path: str | os.PathLike, *, delimiter: str | None = None, header: bool | None = None, "
                  "comment: str | None = '#') -> dict[str, numpy.typing.NDArray]"),
          "The columns of a table of numbers by name, NaN where there is none. The delimiter and whether there\n"
          "is a header are found out unless given.");
    m.def("read_vtk", [](const std::filesystem::path &path) { return unwrap(vis::readVtk(path)); }, "path"_a,
          "Read a .vtk, .vti or .vtu file: a uniform grid, or points with cells.");
    m.def("color_vertices", &colorMesh, "node"_a, "values"_a, "colormap"_a = nb::none(),
          nb::sig("def color_vertices(node: _ivf2.MeshNode, values: numpy.typing.ArrayLike | "
                  "collections.abc.Callable[[numpy.typing.NDArray], numpy.typing.ArrayLike], colormap: Colormap | str | "
                  "object | None = None) -> Colormap"),
          "Colour a mesh by one value per vertex, or by a function of the positions (n, 3).\n\n"
          "Returns the colormap, for a ColorBar. Call it again after changing the colormap or the mesh.");
}

std::string pickArray(const std::vector<std::string> &names, const std::optional<std::string> &name, const char *kind)
{
    if (name)
    {
        if (std::find(names.begin(), names.end(), *name) == names.end())
            throw nb::key_error((std::string("no ") + kind + " '" + *name + "'; there is " + quoted(names)).c_str());
        return *name;
    }
    if (names.size() != 1)
        throw nb::value_error((std::string("Name the ") + kind + " to show (" + kind + "=...): there is " + quoted(names))
                                  .c_str());
    return names.front();
}

} // namespace

// --- Shared (vis.h) ------------------------------------------------------------------------------

Values::Values(nb::handle values)
{
    if (nb::cast<bool>(numpy().attr("ma").attr("isMaskedArray")(values)))
        array = values.attr("astype")("float32").attr("filled")(std::nanf(""));
    else
        array = numpy().attr("asarray")(values);
    shape = nb::cast<Shape>(array.attr("shape"));
}

std::string Values::shapeText() const
{
    return textOf(shape);
}

void Values::copyTo(float *target, const Shape &targetShape, bool reversed) const
{
    // NumPy converts and reorders, directly into the memory of the target
    nb::object view = nb::cast(
        nb::ndarray<nb::numpy, float>(target, targetShape.size(), targetShape.data(), nb::handle()), nb::rv_policy::reference);
    if (reversed)
        view = reverseGrid(view, targetShape.size());
    numpy().attr("copyto")(view, array, "casting"_a = "same_kind");
}

void setArray(vis::DataSet &data, const std::string &name, nb::handle source)
{
    // A function gets and returns the points in rows, in the order they are stored
    const bool function = PyCallable_Check(source.ptr()) != 0;
    const Values values = function ? evaluate(source, positionsOf(data)) : Values(source);
    const Shape shape = function ? Shape{data.pointCount()} : shapeOf(data);
    Shape vectorShape = shape;
    vectorShape.push_back(3);

    const bool vectors = values.shape == vectorShape;
    if (!vectors && !values.shape.empty() && values.shape != shape)
    {
        Shape turned = values.shape;
        if (turned.size() >= 3)
            std::reverse(turned.begin(), turned.begin() + 3);
        const bool isTurned = shape.size() == 3 && !isIj(data) && (turned == shape || turned == vectorShape);
        throw nb::value_error(("'" + name + "' has the shape " + values.shapeText() + "; the points need " + textOf(shape) +
                               ", or " + textOf(vectorShape) + " for vectors" +
                               (isTurned ? ". A grid made with indexing='ij' takes (nx, ny, nz)" : ""))
                                  .c_str());
    }
    // Before anything changes
    if (!nb::cast<bool>(numpy().attr("can_cast")(values.array.attr("dtype"), "float32", "same_kind")))
        throw nb::type_error(("'" + name + "' has the type " + nb::cast<std::string>(nb::str(nb::object(values.array.attr("dtype")))) +
                              ", not real numbers")
                                 .c_str());

    Shape target = function ? shape : storedShape(data);
    const bool reversed = !function && isIj(data);
    if (vectors)
    {
        target.push_back(3);
        if (data.hasScalars(name)) // a name is one or the other
            data.removeArray(name);
        const auto span = data.hasVectors(name) ? data.vectors(name) : data.addVectors(name);
        values.copyTo(reinterpret_cast<float *>(span.data()), target, reversed);
        return;
    }
    if (data.hasVectors(name))
        data.removeArray(name);
    const auto span = data.hasScalars(name) ? data.scalars(name) : data.addScalars(name);
    values.copyTo(span.data(), target, reversed);
}

vis::UniformGridPtr toGrid(const GridArg &data, bool vectors)
{
    if (const auto *grid = std::get_if<vis::UniformGridPtr>(&data))
        return *grid;
    const Values values(std::get<ArrayLike>(data));
    if (vectors ? !values.isVectors(3) : values.shape.size() != 3)
        throw nb::value_error((std::string("This needs a UniformGrid or an array ") +
                               (vectors ? "(nz, ny, nx, 3)" : "(nz, ny, nx)") + ", not the shape " + values.shapeText())
                                  .c_str());
    auto grid = makeGrid({values.shape.begin(), values.shape.begin() + 3}, glm::vec3(0.0f), 1.0f, std::nullopt, "zyx");
    setArray(*grid, vectors ? "vectors" : "values", values.array);
    return grid;
}

vis::UniformGridPtr sampleFunction(nb::handle function, const Box &bounds, const Resolution &resolution)
{
    glm::ivec3 n(1);
    if (const int *longest = std::get_if<int>(&resolution))
    {
        const glm::vec3 size = bounds.second - bounds.first;
        const float side = std::max({size.x, size.y, size.z});
        if (*longest < 2 || !(side > 0.0f))
            throw nb::value_error("A function needs bounds with a size, and a resolution of at least 2");
        n = glm::max(glm::ivec3(glm::round(size / side * static_cast<float>(*longest - 1))) + 1, glm::ivec3(2));
    }
    else
        n = glm::max(std::get<glm::ivec3>(resolution), glm::ivec3(0)); // 0 is refused below
    auto grid = makeGrid({static_cast<size_t>(n.z), static_cast<size_t>(n.y), static_cast<size_t>(n.x)}, glm::vec3(0.0f),
                         1.0f, bounds, "zyx");
    setArray(*grid, "vectors", function);
    if (!grid->hasVectors("vectors"))
        throw nb::value_error("The function of a vector field returns vectors (n, 3)");
    return grid;
}

std::string scalarsOf(const vis::DataSet &data, const std::optional<std::string> &name)
{
    return pickArray(data.scalarNames(), name, "scalars");
}

std::string vectorsOf(const vis::DataSet &data, const std::optional<std::string> &name)
{
    return pickArray(data.vectorNames(), name, "vectors");
}

nb::object rowsToNumpy(std::span<const glm::vec3> rows)
{
    return nb::steal(numbersToNumpy(reinterpret_cast<const float *>(rows.data()), nullptr, rows.size(), 3));
}

nb::object boxOrNone(const ivf::BoundingBox &box)
{
    if (!box.isValid())
        return nb::none();
    return nb::make_tuple(box.min(), box.max());
}

std::optional<Range> rangeOrNone(const vis::ValueRange &range)
{
    return range.valid() ? std::optional(Range(range.min, range.max)) : std::nullopt;
}

vis::ColormapPtr makeColormap(const ColormapArg &colors)
{
    if (const auto *colormap = std::get_if<vis::ColormapPtr>(&colors))
        return *colormap;
    if (const auto *name = std::get_if<std::string>(&colors))
        return namedColormap(*name);
    const nb::object &object = std::get<nb::object>(colors);
    if (PyCallable_Check(object.ptr()) && nb::hasattr(object, "N"))
        return fromMatplotlib(object);

    std::vector<std::pair<float, Color>> pairs;
    if (nb::try_cast(object, pairs) && !pairs.empty())
    {
        std::vector<vis::ColorStop> stops;
        for (const auto &[position, color] : pairs)
            stops.push_back({position, color});
        return C::create("custom", std::move(stops));
    }
    const auto table = toColors(object, "colors");
    if (table.size() < 2)
        throw nb::value_error("A colormap needs at least two colours");
    return C::create("custom", evenStops(table));
}

vis::ColormapPtr colormapFor(const ColormapArg &colors, const vis::ValueRange &range)
{
    auto colormap = makeColormap(colors);
    if (!std::holds_alternative<vis::ColormapPtr>(colors) && range.valid())
        colormap->setRange(range);
    return colormap;
}

void bindVis(nb::module_ &m)
{
    nb::module_ sub = m.def_submodule(
        "vis", "Scientific visualisation of NumPy arrays: points, isosurfaces, slices, vectors and volumes.\n\n"
               "    distance = np.linalg.norm(np.mgrid[-1:1:64j, -1:1:64j, -1:1:64j], axis=0)\n"
               "    ivf2.show(vis.Isosurface(distance, 0.8))\n\n"
               "Arrays on a grid have the shape (nz, ny, nx), as images and most files do; a UniformGrid with\n"
               "indexing=\"ij\" takes (nx, ny, nz). The name of a colormap gives one with the range of the data.\n"
               "Views follow changes of a Colormap by themselves; after changing data, call their update().");
    bindDataSets(sub);
    bindColormaps(sub);
    bindReaders(sub);
    bindVisViews(sub);
}

} // namespace ivfpy
