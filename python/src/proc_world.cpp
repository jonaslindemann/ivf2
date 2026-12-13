// ivf2.proc, the larger generators: terrain, scattering, L-systems and plants, Wave Function
// Collapse, voxels and growth. Grids are NumPy arrays in (z, y, x) order (rows of a height field
// are z), as the decision on axis order in roadmap/ROADMAP_PYTHON.md says.

#include "proc.h"

#include <nanobind/stl/array.h>
#include <nanobind/stl/map.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/string_view.h>

#include <algorithm>
#include <limits>
#include <map>
#include <string>

namespace ivfpy {
namespace {

using FloatArray = nb::ndarray<nb::numpy, const float, nb::c_contig, nb::device::cpu>;

std::string shapeText(const FloatArray &array)
{
    std::string text;
    for (size_t i = 0; i < array.ndim(); ++i)
        text += (i > 0 ? ", " : "") + std::to_string(array.shape(i));
    return "(" + text + ")";
}

// An array of rows x columns numbers (or rows * columns), as a vector
std::vector<float> gridValues(nb::handle values, size_t rows, size_t columns, const char *name)
{
    auto array = nb::cast<FloatArray>(asarray(values, "float32"));
    const bool fits = (array.ndim() == 2 && array.shape(0) == rows && array.shape(1) == columns) ||
                      (array.ndim() == 1 && array.shape(0) == rows * columns);
    if (!fits)
        throw nb::value_error((std::string(name) + " must have the shape (" + std::to_string(rows) + ", " +
                               std::to_string(columns) + "), not " + shapeText(array))
                                  .c_str());
    return {array.data(), array.data() + array.size()};
}

// glm::ivec3 (x, y, z) from a NumPy shape (z, y, x)
glm::ivec3 sizeOfShape(glm::ivec3 shape, const char *name)
{
    if (glm::any(glm::lessThan(shape, glm::ivec3(1))))
        throw nb::value_error((std::string(name) + " must be at least 1 in each direction").c_str());
    return {shape.z, shape.y, shape.x};
}

glm::ivec3 cellOfIndex(glm::ivec3 index, glm::ivec3 size)
{
    const glm::ivec3 cell(index.z, index.y, index.x);
    if (glm::any(glm::lessThan(cell, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(cell, size)))
        throw nb::index_error("The cell (z, y, x) is outside the grid");
    return cell;
}

// --- Terrain -------------------------------------------------------------------------------------------

using HF = proc::HeightField;

// A view of the heights; the property's policy (reference_internal) keeps the height field alive
nb::ndarray<nb::numpy, float, nb::ndim<2>, nb::c_contig> heightsView(HF &self)
{
    size_t shape[2] = {static_cast<size_t>(self.depth()), static_cast<size_t>(self.width())};
    return {self.heights().data(), 2, shape, nb::handle()};
}

void bindTerrain(nb::module_ &m)
{
    using L = proc::TerrainLayer;
    nb::class_<L>(m, "TerrainLayer", "A colour for colorize_terrain() within a range of heights and slopes.")
        .def(
            "__init__",
            [](L *self, glm::vec3 color, float minHeight, float maxHeight, float minSlope, float maxSlope, float blend) {
                new (self) L{color, minHeight, maxHeight, minSlope, maxSlope, blend};
            },
            "color"_a, nb::kw_only(), "min_height"_a = -1e9f, "max_height"_a = 1e9f, "min_slope"_a = 0.0f,
            "max_slope"_a = 1.0f, "blend"_a = 0.5f, "Slopes are 0 (flat) to 1 (vertical).")
        .def_rw("color", &L::color)
        .def_rw("min_height", &L::minHeight)
        .def_rw("max_height", &L::maxHeight)
        .def_rw("min_slope", &L::minSlope)
        .def_rw("max_slope", &L::maxSlope)
        .def_rw("blend", &L::blend);
    m.def(
        "colorize_terrain",
        [](ivf::MeshData &mesh, const std::vector<L> &layers) { proc::colorizeTerrain(mesh, layers); }, "mesh"_a,
        "layers"_a = std::vector<L>(),
        "Vertex colours of a terrain mesh by height and slope, in place: later layers paint over\n"
        "earlier ones; without layers sand, grass, rock and snow.");

    static const proc::TerrainNoise terrainNoise;
    static const proc::HydraulicErosion erosion;
    static const proc::RiverSettings river;
    nb::class_<HF>(m, "HeightField",
                   "A grid of heights: width x depth points cell_size apart, centred on the origin in the xz\n"
                   "plane. heights is a writable view (depth, width): row j is z, column i is x.\n\n"
                   "    terrain = proc.HeightField(257, 257, 0.5)\n"
                   "    terrain.add_noise(7, height=25, ridges=0.6)\n"
                   "    flow = terrain.erode_hydraulic(droplets=80000)\n"
                   "    node = ivf2.MeshNode.from_mesh(terrain.mesh(wetness=flow))")
        .def(
            "__init__",
            [](HF *self, int width, int depth, float cellSize, float height) {
                if (width < 2 || depth < 2)
                    throw nb::value_error("A height field has at least 2 x 2 points");
                if (!(cellSize > 0.0f))
                    throw nb::value_error("cell_size must be positive");
                new (self) HF(width, depth, cellSize, height);
            },
            "width"_a, "depth"_a, "cell_size"_a = 1.0f, "height"_a = 0.0f)
        .def_prop_ro("width", &HF::width, "Points along x.")
        .def_prop_ro("depth", &HF::depth, "Points along z.")
        .def_prop_ro("cell_size", &HF::cellSize)
        .def_prop_rw(
            "heights", &heightsView,
            [](HF &self, const ArrayLike &values) {
                self.heights() = gridValues(values, static_cast<size_t>(self.depth()),
                                            static_cast<size_t>(self.width()), "heights");
            },
            nb::for_getter(nb::rv_policy::reference_internal),
            nb::for_getter(nb::sig("def heights(self) -> numpy.typing.NDArray")),
            "The heights (depth, width), a view: changes go into the height field.")
        .def_prop_ro(
            "normals",
            [](const HF &self) {
                std::vector<glm::vec3> normals;
                normals.reserve(self.heights().size());
                for (int j = 0; j < self.depth(); ++j)
                    for (int i = 0; i < self.width(); ++i)
                        normals.push_back(self.normal(i, j));
                return arrayOf<float>(std::move(normals),
                                      {static_cast<size_t>(self.depth()), static_cast<size_t>(self.width()), 3});
            },
            nb::sig("def normals(self) -> numpy.typing.NDArray"), "Unit normals (depth, width, 3).")
        .def_prop_ro(
            "slopes",
            [](const HF &self) {
                std::vector<float> slopes;
                slopes.reserve(self.heights().size());
                for (int j = 0; j < self.depth(); ++j)
                    for (int i = 0; i < self.width(); ++i)
                        slopes.push_back(self.slope(i, j));
                return arrayOf<float>(std::move(slopes),
                                      {static_cast<size_t>(self.depth()), static_cast<size_t>(self.width())});
            },
            nb::sig("def slopes(self) -> numpy.typing.NDArray"), "Slopes (depth, width): 0 flat, 1 vertical.")
        .def_prop_ro(
            "range", [](const HF &self) { const auto r = self.range(); return std::pair(r.x, r.y); },
            "(lowest, highest) height.")
        .def_prop_ro(
            "bounds", [](const HF &self) { const auto b = self.bounds(); return Box(b.min, b.max); },
            "(minimum, maximum) of the terrain in the world.")
        .def(
            "sample",
            [](const HF &self, const ArrayLike &x, const ArrayLike &z) -> nb::object {
                nb::object numpy = nb::module_::import_("numpy");
                nb::object both = numpy.attr("broadcast_arrays")(asarray(x, "float32"), asarray(z, "float32"));
                auto xs = nb::cast<FloatArray>(asarray(both[0], "float32"));
                auto zs = nb::cast<FloatArray>(asarray(both[1], "float32"));
                std::vector<float> heights(xs.size());
                for (size_t i = 0; i < heights.size(); ++i)
                    heights[i] = self.sample(xs.data()[i], zs.data()[i]);
                if (xs.ndim() == 0)
                    return nb::float_(heights[0]);
                std::vector<size_t> shape(xs.ndim());
                for (size_t i = 0; i < shape.size(); ++i)
                    shape[i] = xs.shape(i);
                return arrayOf<float>(std::move(heights), shape);
            },
            "x"_a, "z"_a, "Heights at world positions (bilinear): numbers or arrays.")
        .def(
            "add_noise",
            [](HF &self, const NoiseArg &noise, float height, float ridges, float warp, float island,
               IVFPY_FRACTAL_PARAMETERS) {
                proc::TerrainNoise settings{fractal(proc::TerrainNoise{}.fractal, IVFPY_FRACTAL_ARGS), height, ridges,
                                            warp, island};
                const proc::Noise n = noiseOf(noise);
                nb::gil_scoped_release release;
                proc::addNoise(self, n, settings);
            },
            "noise"_a = 0, nb::kw_only(), "height"_a = terrainNoise.height, "ridges"_a = terrainNoise.ridges,
            "warp"_a = terrainNoise.warp, "island"_a = terrainNoise.island, IVFPY_FRACTAL_KEYWORDS,
            "Add relief from fractal noise (a Noise or a seed): height of the peaks above the valleys;\n"
            "ridges 0 (hills) to 1 (sharp ridges); warp bends the shapes; island 0 to 1 sinks the edges.\n"
            "frequency is in 1 / world units (default 0.02), octaves 6.")
        .def("terrace", &proc::terrace, "step"_a, "sharpness"_a = 0.8f, "Steps of height step; sharpness 0 to 1.")
        .def(
            "stamp_crater",
            [](HF &self, glm::vec2 center, float radius, float depth, float rim) {
                proc::stampCrater(self, center, radius, depth, rim);
            },
            "center"_a, "radius"_a, "depth"_a, "rim"_a = 0.3f, "A crater at center (x, z) with a raised rim.")
        .def(
            "stamp_plateau",
            [](HF &self, glm::vec2 center, float radius, float height, float falloff) {
                proc::stampPlateau(self, center, radius, height, falloff);
            },
            "center"_a, "radius"_a, "height"_a, "falloff"_a, "Level the terrain around center (x, z) towards height.")
        .def(
            "erode_thermal",
            [](HF &self, int iterations, float talusAngle, float rate) {
                nb::gil_scoped_release release;
                proc::erodeThermal(self, iterations, talusAngle, rate);
            },
            "iterations"_a, "talus_angle"_a = 35.0f, "rate"_a = 0.25f,
            "Material slides down slopes steeper than talus_angle (degrees): screes, softer cliffs.")
        .def(
            "erode_hydraulic",
            [](HF &self, int droplets, int lifetime, float inertia, float capacity, float minCapacity, float erosion,
               float deposition, float evaporation, float gravity, int radius, std::uint32_t seed) {
                const proc::HydraulicErosion settings{droplets, lifetime,    inertia, capacity, minCapacity, erosion,
                                                      deposition, evaporation, gravity, radius,   seed};
                std::vector<float> flow;
                {
                    nb::gil_scoped_release release;
                    proc::erodeHydraulic(self, settings, &flow);
                }
                return arrayOf<float>(std::move(flow),
                                      {static_cast<size_t>(self.depth()), static_cast<size_t>(self.width())});
            },
            nb::kw_only(), "droplets"_a = erosion.droplets, "lifetime"_a = erosion.lifetime,
            "inertia"_a = erosion.inertia, "capacity"_a = erosion.capacity, "min_capacity"_a = erosion.minCapacity,
            "erosion"_a = erosion.erosion, "deposition"_a = erosion.deposition, "evaporation"_a = erosion.evaporation,
            "gravity"_a = erosion.gravity, "radius"_a = erosion.radius, "seed"_a = erosion.seed,
            "Raindrops that carve valleys and deposit sediment. Returns the flow (depth, width) in [0, 1]:\n"
            "rivers and gullies, for mesh(wetness=...) and river_mesh().")
        .def(
            "flow_accumulation",
            [](const HF &self, std::optional<float> seaLevel) {
                auto flow = proc::flowAccumulation(self, seaLevel.value_or(-1e9f));
                return arrayOf<float>(std::move(flow),
                                      {static_cast<size_t>(self.depth()), static_cast<size_t>(self.width())});
            },
            "sea_level"_a = nb::none(),
            "A drainage network (depth, width) in [0, 1]: the area draining through each point.")
        .def(
            "mesh",
            [](const HF &self, float skirt, const std::optional<ArrayLike> &wetness,
               const std::variant<bool, std::vector<L>> &colors) {
                std::vector<float> wet;
                if (wetness)
                    wet = gridValues(*wetness, static_cast<size_t>(self.depth()), static_cast<size_t>(self.width()),
                                     "wetness");
                auto mesh = proc::terrainMesh(self, {.skirt = skirt, .wetness = wet});
                if (const auto *layers = std::get_if<std::vector<L>>(&colors))
                    proc::colorizeTerrain(mesh, *layers);
                else if (std::get<bool>(colors))
                {
                    if (wetness)
                        throw nb::value_error("wetness and colors both use the vertex colours: choose one");
                    proc::colorizeTerrain(mesh);
                }
                return mesh;
            },
            nb::kw_only(), "skirt"_a = 0.0f, "wetness"_a = nb::none(), "colors"_a = false,
            "A MeshData of the terrain (texture coordinates 0 to 1 over it). wetness (depth, width) goes into\n"
            "the vertex colours' red for TerrainMaterial(use_wetness=True); colors=True paints sand, grass,\n"
            "rock and snow, or give a list of TerrainLayer. skirt hides gaps along the edges.")
        .def(
            "river_mesh",
            [](const HF &self, const ArrayLike &flow, float threshold, float coverage, float depth, float minDepth,
               std::optional<float> seaLevel, int smoothing, float width) {
                const auto values =
                    gridValues(flow, static_cast<size_t>(self.depth()), static_cast<size_t>(self.width()), "flow");
                return proc::riverMesh(self, values,
                                       {threshold, coverage, depth, minDepth, seaLevel.value_or(-1e9f), smoothing, width});
            },
            "flow"_a, nb::kw_only(), "threshold"_a = river.threshold, "coverage"_a = river.coverage,
            "depth"_a = river.depth, "min_depth"_a = river.minDepth, "sea_level"_a = nb::none(),
            "smoothing"_a = river.smoothing, "width"_a = river.width,
            "Water surfaces where flow is above threshold (or on the given coverage of the land).")
        .def("__repr__", [](const HF &self) {
            return "HeightField(" + std::to_string(self.width()) + ", " + std::to_string(self.depth()) +
                   ", cell_size=" + std::to_string(self.cellSize()) + ")";
        });
}

// --- Scattering ------------------------------------------------------------------------------------------

Placements scatterOn(nb::handle surface, float spacing, nb::handle density, std::optional<glm::vec2> heightRange,
                     glm::vec2 slopeRange, const std::vector<std::pair<glm::vec2, float>> &exclusions,
                     float alignToNormal, glm::vec2 yawRange, float tilt, const std::variant<float, glm::vec2> &scale,
                     float squash, float sink, std::uint32_t seed)
{
    if (!(spacing > 0.0f))
        throw nb::value_error("spacing must be positive");
    proc::ScatterRules rules;
    rules.spacing = spacing;
    if (heightRange)
        rules.heightRange = *heightRange;
    rules.slopeRange = slopeRange;
    for (const auto &[center, radius] : exclusions)
        rules.exclusions.push_back({center, radius});
    rules.alignToNormal = alignToNormal;
    rules.yawRange = yawRange;
    rules.tilt = tilt;
    rules.scaleRange = std::holds_alternative<float>(scale) ? glm::vec2(std::get<float>(scale)) : std::get<glm::vec2>(scale);
    rules.squash = squash;
    rules.sink = sink;
    rules.seed = seed;

    const HF *terrain = nb::isinstance<HF>(surface) ? &nb::cast<const HF &>(surface) : nullptr;
    const ivf::MeshData *mesh = nb::isinstance<ivf::MeshData>(surface) ? &nb::cast<const ivf::MeshData &>(surface) : nullptr;
    if (!terrain && !mesh)
        throw nb::type_error("scatter() places on a HeightField or a MeshData");
    const auto run = [&] {
        nb::gil_scoped_release release;
        return terrain ? proc::scatter(*terrain, rules) : proc::scatter(*mesh, rules);
    };

    std::vector<float> keep; // the densities of the candidates, in order
    size_t next = 0;
    if (!density.is_none())
    {
        // Every candidate draws the same random numbers whether it is kept or not, so a first run
        // finds the candidates that pass the other rules, in order, and a second applies the
        // densities the Python function gave for all of them at once
        std::vector<glm::vec3> positions, normals;
        rules.density = [&](glm::vec3 p, glm::vec3 n) {
            positions.push_back(p);
            normals.push_back(n);
            return 1.0f;
        };
        static_cast<void>(run()); // only the candidates are needed
        nb::object values = PyCallable_Check(density.ptr())
                                ? density(rowsToNumpy(positions), rowsToNumpy(normals))
                                : nb::borrow<nb::object>(density);
        keep = valuesAt(values, positions, "density");
        rules.density = [&](glm::vec3, glm::vec3) { return next < keep.size() ? keep[next++] : 0.0f; };
    }
    return {run()};
}

void bindScatter(nb::module_ &m)
{
    m.def("scatter", &scatterOn, "surface"_a, nb::kw_only(), "spacing"_a = 1.0f, "density"_a = nb::none(),
          "height_range"_a = nb::none(), "slope_range"_a = glm::vec2(0.0f, 1.0f),
          "exclusions"_a = std::vector<std::pair<glm::vec2, float>>(), "align_to_normal"_a = 0.0f,
          "yaw_range"_a = glm::vec2(0.0f, 360.0f), "tilt"_a = 0.0f, "scale"_a = 1.0f, "squash"_a = 0.0f,
          "sink"_a = 0.0f, "seed"_a = 1,
          "Placements spread evenly over a HeightField or a MeshData, no two closer than spacing.\n\n"
          "density(positions, normals) returns the chance (n,) of keeping each; height_range and\n"
          "slope_range (0 flat, 1 vertical) filter; exclusions is a list of ((x, z), radius) kept free.\n"
          "align_to_normal 0 (upright) to 1 (along the surface); yaw_range and tilt in degrees; scale a\n"
          "number or a (low, high) range; squash varies the height; sink buries by a fraction of the size.");
}

// --- L-systems and plants --------------------------------------------------------------------------

struct Modules {
    std::vector<proc::Module> items;
};

using Plant = proc::PlantSkeleton;

void bindPlants(nb::module_ &m)
{
    nb::class_<Modules>(m, "Modules", "The string of an L-system: symbols with parameters.")
        .def("__len__", [](const Modules &self) { return self.items.size(); })
        .def("__str__", [](const Modules &self) { return proc::toString(self.items); })
        .def(
            "__getitem__",
            [](const Modules &self, nb::ssize_t index) {
                const auto count = static_cast<nb::ssize_t>(self.items.size());
                if (index < 0)
                    index += count;
                if (index < 0 || index >= count)
                    throw nb::index_error();
                const auto &module = self.items[static_cast<size_t>(index)];
                std::vector<float> params(module.params.begin(), module.params.begin() + module.count);
                return std::pair(std::string(1, module.symbol), params);
            },
            "index"_a, "(symbol, [parameters]).")
        .def("__repr__", [](const Modules &self) {
            std::string text = proc::toString(self.items);
            if (text.size() > 60)
                text = text.substr(0, 57) + "...";
            return "Modules(" + std::to_string(self.items.size()) + ": " + text + ")";
        });

    using LS = proc::LSystem;
    nb::class_<LS>(m, "LSystem",
                   "A parametric, stochastic L-system from text, one rule per line:\n\n"
                   "    iterations = 6\n"
                   "    angle = 25\n"
                   "    axiom: F(1)\n"
                   "    F(l) -> F(l*0.5) [+F(l*0.5)] F(l*0.5) [-F(l*0.5)]\n\n"
                   "Rules are [left <] symbol(params) [> right] [: condition] [~weight] -> successor;\n"
                   "an ignore: line lists symbols that contexts skip. Errors raise ivf2.Error with the line.")
        .def(
            "__init__", [](LS *self, std::string_view text) { new (self) LS(unwrap(LS::parse(text))); }, "text"_a)
        .def_prop_ro("constants", &LS::constants, "The constants by name (a copy).")
        .def("constant", &LS::constant, "name"_a, "default"_a = 0.0f)
        .def("set_constant", &LS::setConstant, "name"_a, "value"_a,
             "Define a constant for rules added after it with add_rule().")
        .def_prop_rw(
            "axiom", [](const LS &self) { return proc::toString(self.axiom()); },
            [](LS &self, std::string_view text) { unwrap(self.setAxiom(text)); })
        .def(
            "add_rule", [](LS &self, std::string_view text) { unwrap(self.addRule(text)); }, "text"_a)
        .def("ignore", &LS::setIgnored, "symbols"_a, "Symbols that contexts skip, as an ignore: line.")
        .def_prop_ro("rule_count", &LS::ruleCount)
        .def(
            "derive",
            [](const LS &self, std::optional<int> iterations, std::uint32_t seed, size_t maxModules) {
                if (!iterations)
                {
                    if (!self.constants().contains("iterations"))
                        throw nb::value_error("Give iterations, or define the constant iterations");
                    iterations = static_cast<int>(self.constant("iterations"));
                }
                ivf::Result<std::vector<proc::Module>> result;
                {
                    nb::gil_scoped_release release;
                    result = self.derive(*iterations, seed, maxModules);
                }
                return Modules{unwrap(std::move(result))};
            },
            "iterations"_a = nb::none(), "seed"_a = 1, "max_modules"_a = 4'000'000,
            "Rewrite the axiom iterations times (default: the constant iterations).")
        .def(
            "step", [](const LS &self, const Modules &modules, std::uint32_t seed) {
                return Modules{self.step(modules.items, seed)};
            },
            "modules"_a, "seed"_a = 1, "One rewriting step.")
        .def("__repr__", [](const LS &self) {
            return "LSystem(" + std::to_string(self.ruleCount()) + " rules, axiom " + proc::toString(self.axiom()) + ")";
        });

    using B = proc::Branch;
    nb::class_<B>(m, "Branch", "A branch of a plant: points with radii, attached to a point of its parent.")
        .def_prop_ro(
            "points", [](const B &self) { return rowsToNumpy(self.points); },
            nb::sig("def points(self) -> numpy.typing.NDArray"))
        .def_prop_ro(
            "radii",
            [](const B &self) { return arrayOf<float>(std::vector<float>(self.radii), {self.radii.size()}); },
            nb::sig("def radii(self) -> numpy.typing.NDArray"))
        .def_ro("parent", &B::parent, "Index of the parent branch, -1 for a root.")
        .def_ro("parent_point", &B::parentPoint)
        .def_ro("order", &B::order, "0 for the trunk, the parent's + 1.");

    static const proc::TurtleSettings turtle;
    static const proc::LeafRules leafRules;
    static const proc::BranchMeshSettings branch;
    nb::class_<Plant>(m, "Plant",
                      "A plant's branches and leaves, from interpret(), colonize() or Dla.skeleton().\n"
                      "mesh() makes the wood; leaves are Placements for an InstancedMeshNode of proc.leaf().")
        .def_prop_ro("branches", [](const Plant &self) { return self.branches; }, "A copy of the branches.")
        .def_prop_ro("branch_count", [](const Plant &self) { return self.branches.size(); })
        .def_prop_ro("segment_count", &Plant::segmentCount)
        .def_prop_ro("leaves", [](const Plant &self) { return Placements{self.leaves}; })
        .def_prop_ro("bounds", &Plant::bounds, "(minimum, maximum) of the branch points.")
        .def("pipe_model", &proc::pipeModel, "tip_radius"_a, "exponent"_a = 2.4f,
             "Radii from the branching: tips get tip_radius, branches thicken towards the trunk.")
        .def(
            "add_leaves",
            [](Plant &self, float maxRadius, float spacing, glm::vec2 sizeRange, float spread, float droop,
               std::uint32_t seed) {
                proc::addLeaves(self, {maxRadius, spacing, sizeRange, spread, droop, seed});
            },
            nb::kw_only(), "max_radius"_a = leafRules.maxRadius, "spacing"_a = leafRules.spacing,
            "size_range"_a = leafRules.sizeRange, "spread"_a = leafRules.spread, "droop"_a = leafRules.droop,
            "seed"_a = leafRules.seed, "Leaves along the branches thinner than max_radius.")
        .def(
            "mesh",
            [](const Plant &self, int sides, int minSides, int smoothing, float minRadius, float textureScale,
               float straightness) {
                nb::gil_scoped_release release;
                return proc::branchMesh(self, {sides, minSides, smoothing, minRadius, textureScale, straightness});
            },
            nb::kw_only(), "sides"_a = branch.sides, "min_sides"_a = branch.minSides, "smoothing"_a = branch.smoothing,
            "min_radius"_a = branch.minRadius, "texture_scale"_a = branch.textureScale,
            "straightness"_a = branch.straightness, "The branches as tubes.")
        .def(
            "polygon_mesh", [](const Plant &self) { return proc::polygonMesh(self); },
            "The polygons drawn with { } (petals, leaves) as one mesh.")
        .def("__repr__", [](const Plant &self) {
            return "Plant(" + std::to_string(self.branches.size()) + " branches, " + std::to_string(self.leaves.size()) +
                   " leaves)";
        });

    m.def(
        "interpret",
        [](const Modules &modules, float step, float angle, float radius, float radiusFactor, float stepFactor,
           float leafSize, glm::vec3 tropism, float tropismStrength, const std::string &drawSymbols, glm::vec3 origin,
           std::uint32_t seed) {
            const proc::TurtleSettings settings{step,     angle,           radius,      radiusFactor, stepFactor, leafSize,
                                                tropism,  tropismStrength, drawSymbols, origin,       seed};
            nb::gil_scoped_release release;
            return proc::interpret(modules.items, settings);
        },
        "modules"_a, nb::kw_only(), "step"_a = turtle.step, "angle"_a = turtle.angle, "radius"_a = turtle.radius,
        "radius_factor"_a = turtle.radiusFactor, "step_factor"_a = turtle.stepFactor, "leaf_size"_a = turtle.leafSize,
        "tropism"_a = turtle.tropism, "tropism_strength"_a = turtle.tropismStrength,
        "draw_symbols"_a = turtle.drawSymbols, "origin"_a = turtle.origin, "seed"_a = turtle.seed,
        "A Plant from the modules read as turtle commands: F draws, f moves, + - turn, & ^ pitch,\n"
        "\\ / roll, | turns around, [ ] branch, ! radius, \" step, L leaf, { . } polygons. The turtle\n"
        "starts heading up (+y); angles are degrees.");

    static const proc::ColonizationSettings colonization;
    m.def(
        "colonize",
        [](const ArrayLike &points, float influenceRadius, float killRadius, float segmentLength, int maxIterations,
           glm::vec3 root, glm::vec3 trunkDirection, glm::vec3 tropism, float tipRadius, float pipeExponent) {
            const auto attraction = toVectors<glm::vec3>(points, "points");
            const proc::ColonizationSettings settings{influenceRadius, killRadius,     segmentLength,
                                                      maxIterations,   root,           trunkDirection,
                                                      tropism,         tipRadius,      pipeExponent};
            nb::gil_scoped_release release;
            return proc::colonize(attraction, settings);
        },
        "points"_a, nb::kw_only(), "influence_radius"_a = colonization.influenceRadius,
        "kill_radius"_a = colonization.killRadius, "segment_length"_a = colonization.segmentLength,
        "max_iterations"_a = colonization.maxIterations, "root"_a = colonization.root,
        "trunk_direction"_a = colonization.trunkDirection, "tropism"_a = colonization.tropism,
        "tip_radius"_a = colonization.tipRadius, "pipe_exponent"_a = colonization.pipeExponent,
        "A tree grown towards attraction points (n, 3) by space colonisation (ellipsoid_points() makes a crown).");
}

// --- Wave Function Collapse ------------------------------------------------------------------------

nb::object gridArray(const proc::WfcGrid &grid)
{
    std::vector<std::int32_t> cells(grid.cells.begin(), grid.cells.end());
    return arrayOf<std::int32_t>(std::move(cells), {static_cast<size_t>(grid.size.z), static_cast<size_t>(grid.size.y),
                                                    static_cast<size_t>(grid.size.x)});
}

proc::WfcSettings wfcSettings(glm::ivec3 shape, std::uint32_t seed, bool periodic,
                              const std::optional<std::array<std::string, 6>> &boundary, int maxBacktracks)
{
    proc::WfcSettings settings{.size = sizeOfShape(shape, "shape"), .seed = seed, .periodic = periodic};
    if (boundary)
        settings.boundary = *boundary;
    settings.maxBacktracks = maxBacktracks;
    return settings;
}

#define IVFPY_WFC_PARAMETERS                                                                                           \
    glm::ivec3 shape, std::uint32_t seed, bool periodic, const std::optional<std::array<std::string, 6>> &boundary,   \
        int maxBacktracks
#define IVFPY_WFC_ARGS shape, seed, periodic, boundary, maxBacktracks
#define IVFPY_WFC_KEYWORDS                                                                                             \
    "shape"_a, nb::kw_only(), "seed"_a = 1, "periodic"_a = false, "boundary"_a = nb::none(), "max_backtracks"_a = 2000

struct OverlapModel {
    proc::WfcOverlapModel model;
    size_t sampleDims{2};
};

// A sample (rows, columns) or (z, y, x) of integers
struct Sample {
    std::vector<int> values;
    glm::ivec3 size{1}; // (x, y, z)
    size_t dims{2};
};

Sample sampleOf(const ArrayLike &sample)
{
    auto array = nb::cast<nb::ndarray<nb::numpy, const std::int32_t, nb::c_contig, nb::device::cpu>>(
        asarray(sample, "int32"));
    Sample result{{array.data(), array.data() + array.size()}, glm::ivec3(1), array.ndim()};
    if (array.ndim() == 2)
        result.size = {static_cast<int>(array.shape(1)), 1, static_cast<int>(array.shape(0))};
    else if (array.ndim() == 3)
        result.size = {static_cast<int>(array.shape(2)), static_cast<int>(array.shape(1)), static_cast<int>(array.shape(0))};
    else
        throw nb::value_error("sample must be an array of integers (rows, columns) or (z, y, x)");
    return result;
}

// For a 2D sample, shape (rows, columns) means (rows, 1, columns)
glm::ivec3 shape3(const std::vector<int> &shape, size_t sampleDims)
{
    if (shape.size() != sampleDims)
        throw nb::value_error(("shape must have " + std::to_string(sampleDims) + " numbers, as the sample").c_str());
    return sampleDims == 2 ? glm::ivec3(shape[0], 1, shape[1]) : glm::ivec3(shape[0], shape[1], shape[2]);
}

nb::object valuesOfOverlap(const proc::WfcGrid &grid, size_t sampleDims)
{
    nb::object values = gridArray(grid);
    return sampleDims == 2 ? values.attr("reshape")(grid.size.z, grid.size.x) : values;
}

void bindWfc(nb::module_ &m)
{
    using TS = proc::WfcTileSet;
    nb::class_<TS>(m, "WfcTileSet",
                   "Tiles with a socket per face, in the order +x, -x, +y, -y, +z, -z: faces fit when their\n"
                   "sockets are equal or connected. Turned copies about +y are added for rotations 2 or 4.\n\n"
                   "    tiles = proc.WfcTileSet()\n"
                   "    tiles.add(\"grass\", [\"g\", \"g\", \"up\", \"down\", \"g\", \"g\"])\n"
                   "    tiles.add(\"road\", [\"r\", \"r\", \"up\", \"down\", \"g\", \"g\"], rotations=2)")
        .def(nb::init<>())
        .def(
            "add",
            [](TS &self, const std::string &name, const std::array<std::string, 6> &sockets, int rotations, float weight,
               bool topTurns, bool bottomTurns) {
                if (rotations != 1 && rotations != 2 && rotations != 4)
                    throw nb::value_error("rotations must be 1, 2 or 4");
                return self.add({name, sockets, rotations, weight, topTurns, bottomTurns});
            },
            "name"_a, "sockets"_a, "rotations"_a = 1, "weight"_a = 1.0f, "top_turns"_a = false,
            "bottom_turns"_a = false, "Add a tile and its turned copies; returns its index.")
        .def(
            "connect",
            [](TS &self, const std::string &positive, const std::string &negative, bool bothWays) {
                self.connect(positive, negative, bothWays);
            },
            "positive"_a, "negative"_a, "both_ways"_a = true,
            "Let socket positive on a +x, +y or +z face fit negative on the neighbour's opposite face.")
        .def("fits", &TS::fits, "positive"_a, "negative"_a)
        .def_prop_ro(
            "tiles",
            [](const TS &self) {
                std::vector<std::string> names;
                for (const auto &tile : self.tiles())
                    names.push_back(tile.name);
                return names;
            },
            "The tiles' names.")
        .def_prop_ro(
            "variants",
            [](const TS &self) {
                std::vector<std::pair<std::string, int>> variants;
                for (const auto &v : self.variants())
                    variants.emplace_back(self.tiles()[static_cast<size_t>(v.tile)].name, v.rotation);
                return variants;
            },
            "(tile name, quarter turns) of each option: the values of a solved grid index this list.")
        .def(
            "tile_index", [](const TS &self, const std::string &name) { return self.tileIndex(name); }, "name"_a);

    using G = proc::WfcGrid;
    nb::class_<G>(m, "WfcGrid", "A solved grid of tiles: values (z, y, x) are indices into WfcTileSet.variants.")
        .def_prop_ro(
            "shape", [](const G &self) { return nb::make_tuple(self.size.z, self.size.y, self.size.x); })
        .def_prop_ro("values", &gridArray, nb::sig("def values(self) -> numpy.typing.NDArray"),
                     "The option of each cell (z, y, x), -1 where undecided.");

    m.def(
        "solve_tiles",
        [](const TS &tiles, IVFPY_WFC_PARAMETERS) {
            if (tiles.variants().empty())
                throw nb::value_error("The tile set has no tiles");
            const auto settings = wfcSettings(IVFPY_WFC_ARGS);
            ivf::Result<G> result;
            {
                nb::gil_scoped_release release;
                result = proc::solveTiles(tiles, settings);
            }
            return unwrap(std::move(result));
        },
        "tiles"_a, IVFPY_WFC_KEYWORDS,
        "Fill a grid of shape (z, y, x) with tiles that fit their neighbours. periodic wraps x and z;\n"
        "boundary gives the socket the outer faces must have (+x, -x, +y, -y, +z, -z; \"\" for any).\n"
        "Raises ivf2.Error when there is no solution within max_backtracks.");
    m.def(
        "tile_instances",
        [](const G &grid, const TS &tiles, glm::vec3 origin, float cellSize) {
            std::map<std::string, Placements> result;
            for (auto &[name, items] : proc::tileInstances(grid, tiles, origin, cellSize))
                result[name] = Placements{std::move(items)};
            return result;
        },
        "grid"_a, "tiles"_a, "origin"_a = glm::vec3(0.0f), "cell_size"_a = 1.0f,
        "Placements by tile name: cell (z, y, x) centred at origin + (x + 0.5, y + 0.5, z + 0.5) * cell_size,\n"
        "scaled by cell_size and turned. Model the tiles centred on the origin in a unit cube.");

    using S = proc::WfcSolver;
    using Status = S::Status;
    nb::enum_<Status>(m, "WfcStatus")
        .value("RUNNING", Status::Running)
        .value("DONE", Status::Done)
        .value("FAILED", Status::Failed);
    nb::class_<S>(m, "WfcSolver",
                  "Solves a grid step by step, to watch it being filled: from a WfcTileSet, or\n"
                  "WfcOverlapModel.solver(). Cells are (z, y, x).")
        .def(
            "__init__", [](S *self, const TS &tiles, IVFPY_WFC_PARAMETERS) { new (self) S(tiles, wfcSettings(IVFPY_WFC_ARGS)); },
            "tiles"_a, IVFPY_WFC_KEYWORDS)
        .def(
            "restrict",
            [](S &self, glm::ivec3 cell, const std::vector<int> &allowed) {
                return self.restrict(cellOfIndex(cell, self.size()), [&](int option) {
                    return std::find(allowed.begin(), allowed.end(), option) != allowed.end();
                });
            },
            "cell"_a, "allowed"_a, "Keep only the allowed options in a cell; False if no solution is left.")
        .def("step", &S::step, nb::call_guard<nb::gil_scoped_release>(), "Decide one cell (and propagate).")
        .def("run", &S::run, "max_steps"_a = -1, nb::call_guard<nb::gil_scoped_release>(),
             "Step until done or failed, at most max_steps (-1: no limit).")
        .def_prop_ro("status", &S::status)
        .def_prop_ro("cell_count", &S::cellCount)
        .def_prop_ro("decided_count", &S::decidedCount)
        .def_prop_ro("backtracks", &S::backtracks)
        .def(
            "option_count", [](const S &self, glm::ivec3 cell) { return self.optionCount(cellOfIndex(cell, self.size())); },
            "cell"_a)
        .def(
            "value", [](const S &self, glm::ivec3 cell) { return self.value(cellOfIndex(cell, self.size())); }, "cell"_a,
            "The option of a cell, or -1 while it has several.")
        .def_prop_ro("grid", &S::grid, "The options so far (tiles: a WfcGrid for tile_instances()).");

    nb::class_<OverlapModel>(m, "WfcOverlapModel",
                             "The n x n patterns of a sample of integers (rows, columns) or (z, y, x): solved grids\n"
                             "look like the sample. solve_overlapping() does it all in one call.")
        .def(
            "__init__",
            [](OverlapModel *self, const ArrayLike &sample, int n, bool rotations, bool reflections, bool periodicSample) {
                const Sample s = sampleOf(sample);
                new (self) OverlapModel{
                    unwrap(proc::WfcOverlapModel::fromSample(s.values, s.size, {n, rotations, reflections, periodicSample})),
                    s.dims};
            },
            "sample"_a, nb::kw_only(), "n"_a = 3, "rotations"_a = true, "reflections"_a = true,
            "periodic_sample"_a = true)
        .def_prop_ro("pattern_count", [](const OverlapModel &self) { return self.model.patternCount(); })
        .def(
            "solver",
            [](const OverlapModel &self, const std::vector<int> &shape, std::uint32_t seed, bool periodic, int maxBacktracks) {
                return self.model.solver(wfcSettings(shape3(shape, self.sampleDims), seed, periodic, std::nullopt, maxBacktracks));
            },
            "shape"_a, nb::kw_only(), "seed"_a = 1, "periodic"_a = false, "max_backtracks"_a = 2000,
            "A WfcSolver for a grid of shape (rows, columns), or (z, y, x) for a 3D sample.")
        .def(
            "values",
            [](const OverlapModel &self, const S &solver) { return valuesOfOverlap(self.model.values(solver), self.sampleDims); },
            "solver"_a, "The sample values of the solver's cells (-1 where undecided).");

    m.def(
        "solve_overlapping",
        [](const ArrayLike &sample, const std::vector<int> &shape, int n, std::uint32_t seed, bool periodic,
           bool rotations, bool reflections, bool periodicSample, int maxBacktracks) {
            const Sample s = sampleOf(sample);
            const auto settings = wfcSettings(shape3(shape, s.dims), seed, periodic, std::nullopt, maxBacktracks);
            ivf::Result<G> result;
            {
                nb::gil_scoped_release release;
                result = proc::solveOverlapping(s.values, s.size, settings, {n, rotations, reflections, periodicSample});
            }
            return valuesOfOverlap(unwrap(std::move(result)), s.dims);
        },
        "sample"_a, "shape"_a, nb::kw_only(), "n"_a = 3, "seed"_a = 1, "periodic"_a = false, "rotations"_a = true,
        "reflections"_a = true, "periodic_sample"_a = true, "max_backtracks"_a = 2000,
        "An array of the given shape that looks like the sample (integers, 2D or 3D): its n x n patterns,\n"
        "turned and mirrored if asked, fit where they overlap.");
}

// --- Voxels ----------------------------------------------------------------------------------------------

using VG = proc::VoxelGrid;

std::vector<glm::vec4> paletteOf(const std::optional<ArrayLike> &palette)
{
    return palette ? toColors(*palette, "palette") : std::vector<glm::vec4>();
}

void bindVoxels(nb::module_ &m)
{
    nb::class_<VG>(m, "VoxelGrid",
                   "A grid of voxels: 0 is empty, other numbers are materials. voxels is a writable view\n"
                   "(z, y, x) of uint8; origin is the lowest corner.")
        .def(
            "__init__",
            [](VG *self, glm::ivec3 shape, float voxelSize, glm::vec3 origin) {
                if (!(voxelSize > 0.0f))
                    throw nb::value_error("voxel_size must be positive");
                new (self) VG(sizeOfShape(shape, "shape"), voxelSize, origin);
            },
            "shape"_a, "voxel_size"_a = 1.0f, "origin"_a = glm::vec3(0.0f), "An empty grid of shape (z, y, x).")
        .def_prop_ro("shape", [](const VG &self) { return nb::make_tuple(self.size.z, self.size.y, self.size.x); })
        .def_ro("voxel_size", &VG::voxelSize)
        .def_ro("origin", &VG::origin)
        .def_prop_rw(
            "voxels",
            [](VG &self) {
                size_t shape[3] = {static_cast<size_t>(self.size.z), static_cast<size_t>(self.size.y),
                                   static_cast<size_t>(self.size.x)};
                return nb::ndarray<nb::numpy, std::uint8_t, nb::ndim<3>, nb::c_contig>(self.voxels.data(), 3, shape,
                                                                                       nb::handle());
            },
            [](VG &self, const ArrayLike &values) {
                auto array = nb::cast<nb::ndarray<nb::numpy, const std::uint8_t, nb::c_contig, nb::device::cpu>>(
                    asarray(values, "uint8"));
                if (array.ndim() != 3 || static_cast<int>(array.shape(0)) != self.size.z ||
                    static_cast<int>(array.shape(1)) != self.size.y || static_cast<int>(array.shape(2)) != self.size.x)
                    throw nb::value_error("voxels must have the grid's shape (z, y, x)");
                std::copy_n(array.data(), self.voxels.size(), self.voxels.begin());
            },
            nb::for_getter(nb::rv_policy::reference_internal),
            nb::for_getter(nb::sig("def voxels(self) -> numpy.typing.NDArray")),
            "The materials (z, y, x), a view: changes go into the grid.")
        .def_prop_ro("filled", &VG::filled, "The number of filled voxels.")
        .def_prop_ro("face_count", [](const VG &self) { return proc::voxelFaceCount(self); },
                     "Faces between filled and empty voxels (what greedy_mesh() merges).")
        .def(
            "greedy_mesh",
            [](const VG &self, const std::optional<ArrayLike> &palette) {
                const auto colors = paletteOf(palette);
                nb::gil_scoped_release release;
                return proc::greedyMesh(self, colors);
            },
            "palette"_a = nb::none(),
            "Blocks: the faces between filled and empty voxels merged into rectangles; vertex colours from\n"
            "palette (a colour per material, (k, 3 or 4)).")
        .def(
            "smooth_mesh",
            [](const VG &self, int smoothing, const std::optional<ArrayLike> &palette) {
                const auto colors = paletteOf(palette);
                nb::gil_scoped_release release;
                return proc::smoothVoxelMesh(self, smoothing, colors);
            },
            "smoothing"_a = 1, "palette"_a = nb::none(), "A smooth surface around the filled voxels.")
        .def("__repr__", [](const VG &self) {
            return "VoxelGrid(shape=(" + std::to_string(self.size.z) + ", " + std::to_string(self.size.y) + ", " +
                   std::to_string(self.size.x) + "), filled=" + std::to_string(self.filled()) + ")";
        });

    m.def(
        "voxelize",
        [](nb::handle field, const Box &bounds, float voxelSize, nb::handle material) {
            if (!(voxelSize > 0.0f))
                throw nb::value_error("voxel_size must be positive");
            const proc::Bounds b = toBounds(bounds);
            if (glm::any(glm::lessThanEqual(b.size(), glm::vec3(0.0f))))
                throw nb::value_error("bounds must be (minimum, maximum) with minimum < maximum in x, y and z");
            // The centres in the order voxelize() visits them (as its size and centres)
            const glm::ivec3 size = glm::max(glm::ivec3(glm::ceil(b.size() / voxelSize - 1e-4f)), glm::ivec3(1));
            const VG layout(size, voxelSize, b.min);
            std::vector<glm::vec3> centers;
            centers.reserve(layout.voxels.size());
            for (int k = 0; k < size.z; ++k)
                for (int j = 0; j < size.y; ++j)
                    for (int i = 0; i < size.x; ++i)
                        centers.push_back(layout.center({i, j, k}));
            const auto values = valuesAt(field, centers, "The field");
            std::vector<glm::vec3> inside;
            for (size_t i = 0; i < centers.size(); ++i)
                if (values[i] < 0.0f)
                    inside.push_back(centers[i]);
            std::vector<std::uint8_t> materials;
            if (!material.is_none())
                for (const float value : valuesAt(material, inside, "material"))
                    materials.push_back(static_cast<std::uint8_t>(std::clamp(value, 0.0f, 255.0f)));
            size_t nextValue = 0, nextMaterial = 0;
            proc::MaterialFunction materialAt;
            if (!material.is_none())
                materialAt = [&](glm::vec3) { return materials[nextMaterial++]; };
            return proc::voxelize([&](glm::vec3) { return values[nextValue++]; }, b, voxelSize, materialAt);
        },
        "field"_a, "bounds"_a, "voxel_size"_a, "material"_a = nb::none(),
        "Fill the voxels whose centres are inside a field (a function of points (n, 3) returning n\n"
        "numbers, negative inside); material is a function of the filled centres returning their\n"
        "materials (default 1).");
    m.def(
        "voxelize_tiles",
        [](const proc::WfcGrid &grid, const ArrayLike &materials, float voxelSize, glm::vec3 origin) {
            auto table = nb::cast<nb::ndarray<nb::numpy, const std::uint8_t, nb::c_contig, nb::device::cpu>>(
                asarray(materials, "uint8"));
            if (table.ndim() != 1)
                throw nb::value_error("materials must be a list: the material of each option");
            return proc::voxelize(
                grid, [&](int value) { return value < static_cast<int>(table.shape(0)) ? table.data()[value] : std::uint8_t{0}; },
                voxelSize, origin);
        },
        "grid"_a, "materials"_a, "voxel_size"_a = 1.0f, "origin"_a = glm::vec3(0.0f),
        "Voxels from a solved WfcGrid: materials[option] for each cell (0 empty).");
}

// --- Growth ----------------------------------------------------------------------------------------------

void bindGrowth(nb::module_ &m)
{
    using P = proc::GrayScottPreset;
    nb::enum_<P>(m, "GrayScottPreset", "Feed and kill rates of well-known patterns.")
        .value("CORAL", P::Coral)
        .value("MITOSIS", P::Mitosis)
        .value("SPOTS", P::Spots)
        .value("MAZE", P::Maze)
        .value("WORMS", P::Worms)
        .value("HOLES", P::Holes)
        .value("WAVES", P::Waves);

    using RD = proc::ReactionDiffusion;
    using GS = proc::GrayScottSettings;
    const auto setting = [](float GS::*member) {
        return std::make_pair([member](const RD &self) { return self.settings().*member; },
                              [member](RD &self, float value) {
                                  auto settings = self.settings();
                                  settings.*member = value;
                                  self.setSettings(settings);
                              });
    };
    const auto feed = setting(&GS::feed), kill = setting(&GS::kill), da = setting(&GS::diffusionA),
               db = setting(&GS::diffusionB), dt = setting(&GS::timeStep);
    const auto grid = [](const RD &self, std::span<const float> values) {
        return arrayOf<float>(std::vector<float>(values.begin(), values.end()),
                              {static_cast<size_t>(self.height()), static_cast<size_t>(self.width())});
    };
    nb::class_<RD>(m, "ReactionDiffusion",
                   "Two chemicals on a grid that wraps around (Gray-Scott): spots, stripes and mazes where b is\n"
                   "high. Start with seed_random() or add_spot(), then step().")
        .def(
            "__init__",
            [](RD *self, int width, int height, const std::optional<EnumArg<P>> &preset, std::optional<float> feed,
               std::optional<float> kill) {
                if (width < 3 || height < 3)
                    throw nb::value_error("The grid needs at least 3 x 3 cells");
                GS settings = preset ? proc::grayScottPreset(enumValue<P>(*preset)) : GS{};
                if (feed)
                    settings.feed = *feed;
                if (kill)
                    settings.kill = *kill;
                new (self) RD(width, height, settings);
            },
            "width"_a, "height"_a, "preset"_a = nb::none(), nb::kw_only(), "feed"_a = nb::none(), "kill"_a = nb::none())
        .def_prop_ro("width", &RD::width)
        .def_prop_ro("height", &RD::height)
        .def_prop_rw("feed", feed.first, feed.second)
        .def_prop_rw("kill", kill.first, kill.second)
        .def_prop_rw("diffusion_a", da.first, da.second)
        .def_prop_rw("diffusion_b", db.first, db.second)
        .def_prop_rw("time_step", dt.first, dt.second, "Above about 1.2 the update goes unstable.")
        .def("reset", &RD::reset, "a = 1 and b = 0 everywhere.")
        .def("add_spot", &RD::addSpot, "center"_a, "radius"_a, "b"_a = 1.0f, "Put b into a disk (cell coordinates).")
        .def("seed_random", &RD::seedRandom, "count"_a, "radius"_a, "seed"_a = 1)
        .def("step", &RD::step, "iterations"_a = 1, nb::call_guard<nb::gil_scoped_release>())
        .def_prop_ro("iterations", &RD::iterations)
        .def_prop_ro(
            "a", [grid](const RD &self) { return grid(self, self.a()); }, nb::sig("def a(self) -> numpy.typing.NDArray"),
            "(height, width), a copy.")
        .def_prop_ro(
            "b", [grid](const RD &self) { return grid(self, self.b()); }, nb::sig("def b(self) -> numpy.typing.NDArray"),
            "(height, width), a copy.")
        .def(
            "to_rgba",
            [](const RD &self, const Color &low, const Color &high, float lo, float hi) {
                auto pixels = self.toRgba(low, high, lo, hi);
                return arrayOf<std::uint8_t>(std::move(pixels),
                                             {static_cast<size_t>(self.height()), static_cast<size_t>(self.width()), 4});
            },
            "low"_a, "high"_a, "lo"_a = 0.1f, "hi"_a = 0.35f,
            "An image (height, width, 4) of uint8: low where b <= lo, high where b >= hi; for ivf2.Texture.")
        .def(
            "set_variation",
            [](RD &self, nb::handle function) {
                if (function.is_none())
                {
                    self.setVariation({});
                    return;
                }
                const size_t w = static_cast<size_t>(self.width()), h = static_cast<size_t>(self.height());
                std::vector<float> uv;
                uv.reserve(2 * w * h);
                for (size_t y = 0; y < h; ++y)
                    for (size_t x = 0; x < w; ++x)
                        uv.insert(uv.end(), {(static_cast<float>(x) + 0.5f) / static_cast<float>(w),
                                             (static_cast<float>(y) + 0.5f) / static_cast<float>(h)});
                nb::object result = function(arrayOf<float>(std::move(uv), {w * h, 2}));
                const Rows rows = toRows(result, "The variation", 2, 2);
                if (rows.count != w * h)
                    throw nb::value_error("The variation returns (feed, kill) for each point: (n, 2)");
                size_t next = 0;
                self.setVariation([&](glm::vec2) {
                    const float *fk = rows.row(next++);
                    return glm::vec2(fk[0], fk[1]);
                });
            },
            "function"_a.none(),
            "Feed and kill per cell from function(uv) -> (n, 2), uv (n, 2) in [0, 1); None: uniform again.");

    using DG = proc::DifferentialGrowth;
    using DS = proc::DifferentialGrowthSettings;
    static const DS growth;
    nb::class_<DG>(m, "DifferentialGrowth",
                   "A curve that grows and folds without crossing itself: points push each other away and\n"
                   "long edges split. constrain_to_sphere() or _plane() hold it to a surface.")
        .def(
            "__init__",
            [](DG *self, const ArrayLike &points, bool closed, float splitLength, float repulsionRadius, float repulsion,
               float attraction, float smoothing, float maxMove, float jitter, size_t maxPoints, std::uint32_t seed) {
                auto start = toVectors<glm::vec3>(points, "points");
                if (start.size() < 3)
                    throw nb::value_error("A growing curve starts with at least 3 points");
                new (self) DG(std::move(start), closed,
                              {splitLength, repulsionRadius, repulsion, attraction, smoothing, maxMove, jitter, maxPoints, seed});
            },
            "points"_a, "closed"_a = true, nb::kw_only(), "split_length"_a = growth.splitLength,
            "repulsion_radius"_a = growth.repulsionRadius, "repulsion"_a = growth.repulsion,
            "attraction"_a = growth.attraction, "smoothing"_a = growth.smoothing, "max_move"_a = growth.maxMove,
            "jitter"_a = growth.jitter, "max_points"_a = growth.maxPoints, "seed"_a = growth.seed)
        .def("step", &DG::step, "iterations"_a = 1, nb::call_guard<nb::gil_scoped_release>())
        .def(
            "constrain_to_sphere",
            [](DG &self, float radius, glm::vec3 center) {
                self.setConstraint([radius, center](glm::vec3 p) {
                    const glm::vec3 d = p - center;
                    const float length = glm::length(d);
                    return length > 0.0f ? center + d * (radius / length) : center + glm::vec3(0.0f, radius, 0.0f);
                });
            },
            "radius"_a, "center"_a = glm::vec3(0.0f), "Keep the points on a sphere.")
        .def(
            "constrain_to_plane",
            [](DG &self, glm::vec3 normal, float offset) {
                if (glm::length(normal) == 0.0f)
                    throw nb::value_error("normal must not be zero");
                const glm::vec3 n = glm::normalize(normal);
                self.setConstraint([n, offset](glm::vec3 p) { return p - n * (glm::dot(n, p) - offset); });
            },
            "normal"_a = glm::vec3(0.0f, 1.0f, 0.0f), "offset"_a = 0.0f,
            "Keep the points on the plane dot(normal, p) = offset.")
        .def(
            "clear_constraint", [](DG &self) { self.setConstraint({}); }, "Let the points move freely.")
        .def_prop_ro(
            "points", [](const DG &self) { return rowsToNumpy(self.points()); },
            nb::sig("def points(self) -> numpy.typing.NDArray"))
        .def_prop_ro("closed", &DG::closed)
        .def_prop_ro("iterations", &DG::iterations)
        .def_prop_ro("length", &DG::length)
        .def(
            "mesh",
            [](const DG &self, float radius, int sides) { return proc::curveMesh(self.points(), self.closed(), radius, sides); },
            "radius"_a, "sides"_a = 8, "A tube around the curve.");
    m.def(
        "curve_mesh",
        [](const ArrayLike &points, bool closed, float radius, int sides) {
            const auto curve = toVectors<glm::vec3>(points, "points");
            return proc::curveMesh(curve, closed, radius, sides);
        },
        "points"_a, "closed"_a, "radius"_a, "sides"_a = 8, "A tube around a curve (n, 3).");

    static const proc::DlaSettings dla;
    nb::class_<proc::Dla>(m, "Dla",
                          "Diffusion-limited aggregation: particles walk at random until they touch the cluster\n"
                          "and stick, growing branching corals and frost.")
        .def(
            "__init__",
            [](proc::Dla *self, const ArrayLike &seeds, float radius, float stickiness, glm::vec3 drift, bool planar,
               bool aboveGround, int maxWalk, std::uint32_t seed) {
                const auto start = toVectors<glm::vec3>(seeds, "seeds");
                if (start.empty())
                    throw nb::value_error("A cluster grows from at least one seed");
                new (self) proc::Dla(start, {radius, stickiness, drift, planar, aboveGround, maxWalk, seed});
            },
            "seeds"_a = std::vector<std::array<float, 3>>{{0.0f, 0.0f, 0.0f}}, nb::kw_only(), "radius"_a = dla.radius,
            "stickiness"_a = dla.stickiness, "drift"_a = dla.drift, "planar"_a = dla.planar,
            "above_ground"_a = dla.aboveGround, "max_walk"_a = dla.maxWalk, "seed"_a = dla.seed,
            "A cluster grown from seeds (n, 3). planar walks in the xz plane; above_ground keeps walkers above y = 0.")
        .def("grow", &proc::Dla::grow, "particles"_a, nb::call_guard<nb::gil_scoped_release>(),
             "Add particles; stops early if walkers no longer find the cluster (stalled).")
        .def_prop_ro("stalled", &proc::Dla::stalled)
        .def_prop_ro("extent", &proc::Dla::extent, "Distance of the farthest particle from the seeds' centre.")
        .def_prop_ro(
            "points", [](const proc::Dla &self) { return rowsToNumpy(self.cluster().points); },
            nb::sig("def points(self) -> numpy.typing.NDArray"), "The particles in the order they stuck.")
        .def_prop_ro(
            "parents",
            [](const proc::Dla &self) {
                const auto &parents = self.cluster().parents;
                return arrayOf<std::int32_t>(std::vector<std::int32_t>(parents.begin(), parents.end()), {parents.size()});
            },
            nb::sig("def parents(self) -> numpy.typing.NDArray"), "The particle each one touched (-1 for seeds).")
        .def(
            "skeleton", [](const proc::Dla &self, float tipRadius) { return proc::dlaSkeleton(self.cluster(), tipRadius); },
            "tip_radius"_a = 0.05f, "The cluster as a Plant, for Plant.mesh().");
}

} // namespace

void bindProcWorld(nb::module_ &m)
{
    bindTerrain(m);
    bindScatter(m);
    bindPlants(m);
    bindWfc(m);
    bindVoxels(m);
    bindGrowth(m);
}

} // namespace ivfpy
