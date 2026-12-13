// ivf2.proc: procedural generation (ivfproc). This file: noise, signed distance fields, fields,
// operations on MeshData, sampling, assets, and the nodes and materials that need OpenGL; the
// rest is in proc_world.cpp. Python functions are evaluated on arrays at once (valuesAt()),
// never stored in C++; long computations release the GIL.

#include "node_args.h"
#include "proc.h"

#include <ivf/instanced_mesh_node.h>

#include <algorithm>
#include <string>

namespace ivfpy {

std::vector<float> valuesAt(nb::handle function, std::span<const glm::vec3> points, const char *what)
{
    nb::object result =
        PyCallable_Check(function.ptr()) ? function(rowsToNumpy(points)) : nb::borrow<nb::object>(function);
    auto array =
        nb::cast<nb::ndarray<nb::numpy, const float, nb::c_contig, nb::device::cpu>>(asarray(result, "float32"));
    if (array.ndim() == 0 || (array.ndim() == 1 && array.shape(0) == 1 && points.size() != 1))
        return std::vector<float>(points.size(), array.data()[0]);
    if (array.ndim() != 1 || array.shape(0) != points.size())
    {
        std::string shape;
        for (size_t i = 0; i < array.ndim(); ++i)
            shape += (i > 0 ? ", " : "") + std::to_string(array.shape(i));
        throw nb::value_error((std::string(what) + " gave values of the shape (" + shape + ") for " +
                               std::to_string(points.size()) + " points: expected one number per point")
                                  .c_str());
    }
    return {array.data(), array.data() + points.size()};
}

glm::ivec3 gridSize(const Box &bounds, const Resolution &resolution)
{
    const glm::vec3 size = bounds.second - bounds.first;
    if (!(size.x > 0.0f && size.y > 0.0f && size.z > 0.0f))
        throw nb::value_error("bounds must be (minimum, maximum) with minimum < maximum in x, y and z");
    if (const int *longest = std::get_if<int>(&resolution))
    {
        if (*longest < 2)
            throw nb::value_error("resolution must be at least 2");
        const float side = std::max({size.x, size.y, size.z});
        return glm::max(glm::ivec3(glm::round(size / side * static_cast<float>(*longest - 1))) + 1, glm::ivec3(2));
    }
    const glm::ivec3 n = std::get<glm::ivec3>(resolution);
    if (glm::any(glm::lessThan(n, glm::ivec3(2))))
        throw nb::value_error("resolution must be at least 2 in each direction");
    return n;
}

namespace {

using FloatArray = nb::ndarray<nb::numpy, const float, nb::c_contig, nb::device::cpu>;

// --- Points: a point (d,) or any array of points (..., d) ------------------------------------------

struct Points {
    FloatArray array;
    size_t count{0};
    size_t dims{0};
    std::vector<size_t> shape; // the points' shape without the last axis: the shape of the result

    const float *at(size_t i) const { return array.data() + i * dims; }
};

Points pointsArg(const ArrayLike &points, size_t minDims, size_t maxDims)
{
    Points p{nb::cast<FloatArray>(asarray(points, "float32"))};
    const size_t ndim = p.array.ndim();
    p.dims = ndim > 0 ? p.array.shape(ndim - 1) : 0;
    if (p.dims < minDims || p.dims > maxDims)
    {
        const std::string allowed = minDims == maxDims ? std::to_string(minDims)
                                                       : std::to_string(minDims) + " to " + std::to_string(maxDims);
        throw nb::value_error(("points must be a point or an array of points (..., d) with d = " + allowed).c_str());
    }
    for (size_t i = 0; i + 1 < ndim; ++i)
        p.shape.push_back(p.array.shape(i));
    p.count = p.array.size() / p.dims;
    return p;
}

// Numbers per point: a float for one point, else an array of the points' shape
nb::object perPointResult(std::vector<float> &&values, const Points &p)
{
    if (p.shape.empty())
        return nb::float_(values[0]);
    return arrayOf<float>(std::move(values), p.shape);
}

// Vectors per point (the points' shape with the last axis k)
nb::object vectorResult(std::vector<float> &&values, const Points &p, size_t k)
{
    auto shape = p.shape;
    shape.push_back(k);
    return arrayOf<float>(std::move(values), shape);
}

// f(glm::vec2 / vec3 / vec4) -> float for each point, without the GIL. f is generic and says
// which dimensions it takes through its return type (see IVFPY_AT)
template <typename F> nb::object perPoint(const Points &p, F f)
{
    std::vector<float> values(p.count);
    {
        nb::gil_scoped_release release;
        for (size_t i = 0; i < p.count; ++i)
        {
            const float *x = p.at(i);
            if constexpr (std::is_invocable_v<F, glm::vec2>)
                if (p.dims == 2)
                    values[i] = f(glm::vec2(x[0], x[1]));
            if constexpr (std::is_invocable_v<F, glm::vec3>)
                if (p.dims == 3)
                    values[i] = f(glm::vec3(x[0], x[1], x[2]));
            if constexpr (std::is_invocable_v<F, glm::vec4>)
                if (p.dims == 4)
                    values[i] = f(glm::vec4(x[0], x[1], x[2], x[3]));
        }
    }
    return perPointResult(std::move(values), p);
}

#define IVFPY_AT(expr) [&](auto p) -> decltype(expr) { return expr; }

// Dimensions a generic function takes, for the error message of pointsArg()
template <typename F> std::pair<size_t, size_t> dimsOf()
{
    const size_t low = std::is_invocable_v<F, glm::vec2> ? 2 : 3;
    const size_t high = std::is_invocable_v<F, glm::vec4> ? 4 : (std::is_invocable_v<F, glm::vec3> ? 3 : 2);
    return {low, high};
}

template <typename F> nb::object evaluate(const ArrayLike &points, F f)
{
    const auto [low, high] = dimsOf<F>();
    return perPoint(pointsArg(points, low, high), f);
}

// --- Noise -----------------------------------------------------------------------------------------

void bindNoise(nb::module_ &m)
{
    using T = proc::NoiseType;
    nb::enum_<T>(m, "NoiseType", "The basic noise functions.")
        .value("PERLIN", T::Perlin, "Gradient noise on a cubic lattice, about [-1, 1].")
        .value("SIMPLEX", T::Simplex, "Gradient noise on a simplex lattice: fewer directional artefacts.")
        .value("VALUE", T::Value, "Interpolated random values: blockier.")
        .value("WORLEY", T::Worley, "Cellular: distance to the nearest feature point, mapped to [-1, 1].");

    using N = proc::Noise;
    nb::class_<N>(m, "Noise",
                  "Seeded noise, the same on every platform. The functions take a point or an array of points\n"
                  "(..., d) and return a number or an array (...): noise.fbm(np.stack([x, y, z], axis=-1)).\n"
                  "Fractal sums take type, octaves, frequency, lacunarity and gain as keywords.")
        .def(nb::init<std::uint32_t>(), "seed"_a = 0)
        .def_prop_ro("seed", &N::seed)
        .def(
            "perlin",
            [](const N &self, const ArrayLike &points, bool gradient) -> nb::object {
                if (!gradient)
                    return evaluate(points, IVFPY_AT(self.perlin(p)));
                const Points p = pointsArg(points, 3, 3);
                std::vector<float> values(p.count), gradients(3 * p.count);
                {
                    nb::gil_scoped_release release;
                    for (size_t i = 0; i < p.count; ++i)
                    {
                        glm::vec3 g(0.0f);
                        values[i] = self.perlin(glm::vec3(p.at(i)[0], p.at(i)[1], p.at(i)[2]), g);
                        std::copy_n(&g.x, 3, &gradients[3 * i]);
                    }
                }
                return nb::make_tuple(perPointResult(std::move(values), p), vectorResult(std::move(gradients), p, 3));
            },
            "points"_a, "gradient"_a = false,
            "Gradient noise in 2, 3 or 4 dimensions; with gradient=True (3D) also its gradient: (values, (..., 3)).")
        .def(
            "simplex", [](const N &self, const ArrayLike &points) { return evaluate(points, IVFPY_AT(self.simplex(p))); },
            "points"_a, "Simplex noise in 2, 3 or 4 dimensions.")
        .def(
            "value", [](const N &self, const ArrayLike &points) { return evaluate(points, IVFPY_AT(self.value(p))); },
            "points"_a, "Value noise in 2 or 3 dimensions.")
        .def(
            "worley",
            [](const N &self, const ArrayLike &points) {
                const Points p = pointsArg(points, 2, 3);
                std::vector<float> f1(p.count), f2(p.count);
                std::vector<std::uint32_t> cells(p.count);
                {
                    nb::gil_scoped_release release;
                    for (size_t i = 0; i < p.count; ++i)
                    {
                        const float *x = p.at(i);
                        const auto r = p.dims == 2 ? self.worley(glm::vec2(x[0], x[1]))
                                                   : self.worley(glm::vec3(x[0], x[1], x[2]));
                        f1[i] = r.f1;
                        f2[i] = r.f2;
                        cells[i] = r.cell;
                    }
                }
                if (p.shape.empty())
                    return nb::make_tuple(f1[0], f2[0], cells[0]);
                return nb::make_tuple(arrayOf<float>(std::move(f1), p.shape), arrayOf<float>(std::move(f2), p.shape),
                                      arrayOf<std::uint32_t>(std::move(cells), p.shape));
            },
            "points"_a,
            "Cellular noise in 2 or 3 dimensions: (f1, f2, cell), the distances to the nearest and second\n"
            "nearest feature point and a random id of the nearest one's cell.")
        .def(
            "sample",
            [](const N &self, const ArrayLike &points, const EnumArg<T> &type) {
                const T t = enumValue<T>(type);
                return evaluate(points, IVFPY_AT(self.sample(t, p)));
            },
            "points"_a, "type"_a = T::Simplex, "Noise of the given type in 2 or 3 dimensions.")
        .def(
            "fbm",
            [](const N &self, const ArrayLike &points, IVFPY_FRACTAL_PARAMETERS) {
                const auto s = fractal({}, IVFPY_FRACTAL_ARGS);
                return evaluate(points, IVFPY_AT(self.fbm(p, s)));
            },
            "points"_a, nb::kw_only(), IVFPY_FRACTAL_KEYWORDS,
            "Fractal Brownian motion (2D or 3D): octaves of noise summed, about [-1, 1].")
        .def(
            "ridged",
            [](const N &self, const ArrayLike &points, IVFPY_FRACTAL_PARAMETERS) {
                const auto s = fractal({}, IVFPY_FRACTAL_ARGS);
                return evaluate(points, IVFPY_AT(self.ridged(p, s)));
            },
            "points"_a, nb::kw_only(), IVFPY_FRACTAL_KEYWORDS, "Ridged multifractal (2D or 3D): sharp crests, [0, 1].")
        .def(
            "billow",
            [](const N &self, const ArrayLike &points, IVFPY_FRACTAL_PARAMETERS) {
                const auto s = fractal({}, IVFPY_FRACTAL_ARGS);
                return evaluate(points, IVFPY_AT(self.billow(p, s)));
            },
            "points"_a, nb::kw_only(), IVFPY_FRACTAL_KEYWORDS, "Billowy noise (3D): rounded hills, clouds, [-1, 1].")
        .def(
            "turbulence",
            [](const N &self, const ArrayLike &points, IVFPY_FRACTAL_PARAMETERS) {
                const auto s = fractal({}, IVFPY_FRACTAL_ARGS);
                return evaluate(points, IVFPY_AT(self.turbulence(p, s)));
            },
            "points"_a, nb::kw_only(), IVFPY_FRACTAL_KEYWORDS, "Turbulence (3D): octaves of |noise|, [0, 1].")
        .def(
            "warp",
            [](const N &self, const ArrayLike &points, float amount, IVFPY_FRACTAL_PARAMETERS) {
                const auto s = fractal({}, IVFPY_FRACTAL_ARGS);
                const Points p = pointsArg(points, 2, 3);
                std::vector<float> moved(p.count * p.dims);
                {
                    nb::gil_scoped_release release;
                    for (size_t i = 0; i < p.count; ++i)
                    {
                        const float *x = p.at(i);
                        if (p.dims == 2)
                        {
                            const glm::vec2 w = self.warp(glm::vec2(x[0], x[1]), amount, s);
                            std::copy_n(&w.x, 2, &moved[2 * i]);
                        }
                        else
                        {
                            const glm::vec3 w = self.warp(glm::vec3(x[0], x[1], x[2]), amount, s);
                            std::copy_n(&w.x, 3, &moved[3 * i]);
                        }
                    }
                }
                return vectorResult(std::move(moved), p, p.dims);
            },
            "points"_a, "amount"_a, nb::kw_only(), IVFPY_FRACTAL_KEYWORDS,
            "The points moved by fBm noise times amount (domain warping): sample any noise there for\n"
            "swirling, marbled patterns.")
        .def("__repr__", [](const N &self) { return "Noise(seed=" + std::to_string(self.seed()) + ")"; });
}

// --- Signed distance fields ------------------------------------------------------------------------

void bindSdf(nb::module_ &m)
{
    using proc::Sdf;
    using M = proc::SdfMesher;
    nb::enum_<M>(m, "SdfMesher", "How Sdf.mesh() builds the surface.")
        .value("MARCHING_CUBES", M::MarchingCubes, "Smooth; edges are rounded off at the cell size.")
        .value("DUAL_CONTOURING", M::DualContouring, "Sharp edges and corners stay sharp.");

    nb::class_<Sdf>(m, "Sdf",
                    "A shape as a signed distance field: negative inside, positive outside. Made of primitives\n"
                    "(Sdf.sphere(), Sdf.box(), ...), operators (a | b union, a & b intersection, a - b) and\n"
                    "smooth_union() etc., and transformed copies (translated(), rotated(), ...). Immutable.\n\n"
                    "    shape = proc.smooth_union(proc.Sdf.box((1, 0.5, 0.5)), proc.Sdf.sphere(0.7), 0.2)\n"
                    "    node = ivf2.MeshNode.from_mesh(shape.mesh(resolution=96))")
        .def(nb::init<>(), "The empty shape (no surface).")
        .def_static("sphere", &Sdf::sphere, "radius"_a)
        .def_static("box", &Sdf::box, "half_extents"_a)
        .def_static("rounded_box", &Sdf::roundedBox, "half_extents"_a, "radius"_a,
                    "A box with edges rounded by radius; the outer size stays.")
        .def_static("torus", &Sdf::torus, "major"_a, "minor"_a, "A torus in the xz plane.")
        .def_static("capsule", &Sdf::capsule, "a"_a, "b"_a, "radius"_a, "A capsule from a to b.")
        .def_static("cylinder", &Sdf::cylinder, "radius"_a, "half_height"_a, "A capped cylinder along y.")
        .def_static("cone", &Sdf::cone, "radius"_a, "height"_a, "A capped cone along y, the tip up.")
        .def_static("plane", &Sdf::plane, "normal"_a, "offset"_a = 0.0f,
                    "The half space below the plane dot(normal, p) = offset.")
        .def_static(
            "metaballs",
            [](const ArrayLike &centers, const std::variant<float, ArrayLike> &radii, float threshold) {
                const auto where = toVectors<glm::vec3>(centers, "centers");
                std::vector<float> sizes;
                if (const float *radius = std::get_if<float>(&radii))
                    sizes.assign(where.size(), *radius);
                else
                    sizes = valuesAt(std::get<ArrayLike>(radii), where, "radii");
                std::vector<proc::Metaball> balls(where.size());
                for (size_t i = 0; i < balls.size(); ++i)
                    balls[i] = {where[i], sizes[i]};
                return Sdf::metaballs(std::move(balls), threshold);
            },
            "centers"_a, "radii"_a = 1.0f, "threshold"_a = 0.5f,
            "Blobs around centers (n, 3) that merge: radii is one number or one per center.")
        .def("translated", &Sdf::translated, "offset"_a)
        .def("rotated", &Sdf::rotated, "quaternion"_a, "Turned by a quaternion (x, y, z, w).")
        .def(
            "rotated",
            [](const Sdf &self, glm::vec3 axis, float degrees) {
                if (glm::length(axis) == 0.0f)
                    throw nb::value_error("axis must not be zero");
                return self.rotated(glm::angleAxis(glm::radians(degrees), glm::normalize(axis)));
            },
            "axis"_a, "degrees"_a, "Turned about axis.")
        .def("scaled", &Sdf::scaled, "factor"_a, "Scaled the same in all directions.")
        .def("twisted", &Sdf::twisted, "radians_per_unit"_a, "Twisted about y.")
        .def("bent", &Sdf::bent, "curvature"_a, "Bent in the xy plane: the x axis curves upwards.")
        .def(
            "repeated",
            [](const Sdf &self, glm::vec3 spacing, std::optional<glm::ivec3> count) {
                return count ? self.repeated(spacing, *count) : self.repeated(spacing);
            },
            "spacing"_a, "count"_a = nb::none(),
            "Repeated with period spacing (0: not in that direction); count copies per direction, or forever.")
        .def("shell", &Sdf::shell, "thickness"_a, "A hollow shell around the surface.")
        .def("rounded", &Sdf::rounded, "radius"_a, "The surface moved outwards: rounder and larger.")
        .def(
            "displaced",
            [](const Sdf &self, const NoiseArg &noise, float amplitude, IVFPY_FRACTAL_PARAMETERS) {
                return self.displaced(noiseOf(noise), amplitude, fractal({}, IVFPY_FRACTAL_ARGS));
            },
            "noise"_a, "amplitude"_a, nb::kw_only(), IVFPY_FRACTAL_KEYWORDS,
            "The surface displaced by fBm noise (a Noise or a seed).")
        .def(
            "__call__",
            [](const Sdf &self, const ArrayLike &points) {
                return perPoint(pointsArg(points, 3, 3), [&](glm::vec3 p) { return self(p); });
            },
            "points"_a, "The signed distance at a point or at points (..., 3).")
        .def(
            "gradient",
            [](const Sdf &self, const ArrayLike &points, float h) {
                const Points p = pointsArg(points, 3, 3);
                std::vector<float> result(3 * p.count);
                {
                    nb::gil_scoped_release release;
                    for (size_t i = 0; i < p.count; ++i)
                    {
                        const glm::vec3 g = self.gradient(glm::vec3(p.at(i)[0], p.at(i)[1], p.at(i)[2]), h);
                        std::copy_n(&g.x, 3, &result[3 * i]);
                    }
                }
                return vectorResult(std::move(result), p, 3);
            },
            "points"_a, "h"_a = 1e-3f, "The field's gradient (central differences with step h).")
        .def(
            "normal",
            [](const Sdf &self, const ArrayLike &points) {
                const Points p = pointsArg(points, 3, 3);
                std::vector<float> result(3 * p.count);
                {
                    nb::gil_scoped_release release;
                    for (size_t i = 0; i < p.count; ++i)
                    {
                        const glm::vec3 n = self.normal(glm::vec3(p.at(i)[0], p.at(i)[1], p.at(i)[2]));
                        std::copy_n(&n.x, 3, &result[3 * i]);
                    }
                }
                return vectorResult(std::move(result), p, 3);
            },
            "points"_a, "Unit normals at points (..., 3).")
        .def_prop_ro(
            "bounds",
            [](const Sdf &self) -> std::optional<Box> {
                if (!self.valid())
                    return std::nullopt;
                const auto b = self.bounds();
                return Box(b.min, b.max);
            },
            "(minimum, maximum) of a box around the surface; None for the empty shape.")
        .def_prop_ro("valid", &Sdf::valid, "False for the empty shape.")
        .def_prop_ro("unbounded", &Sdf::unbounded, "Repeats forever: mesh() needs bounds.")
        .def_prop_ro("uses_noise", &Sdf::usesNoise, "Displaced by noise: glsl() needs ivf2.proc.NOISE_GLSL first.")
        .def("glsl", &Sdf::glsl, "name"_a = "ivfSdf", "GLSL of the field: a function float name(vec3 p).")
        .def(
            "mesh",
            [](const Sdf &self, const EnumArg<M> &method, int resolution, std::optional<Box> bounds, float padding,
               float creaseAngle, float tolerance) {
                if (!self.valid())
                    throw nb::value_error("The empty shape has no surface");
                if (self.unbounded() && !bounds)
                    throw nb::value_error("A shape repeated forever needs bounds");
                if (resolution < 2)
                    throw nb::value_error("resolution must be at least 2");
                proc::SdfMeshOptions options{.method = enumValue<M>(method),
                                             .resolution = resolution,
                                             .padding = padding,
                                             .creaseAngle = creaseAngle,
                                             .tolerance = tolerance};
                if (bounds)
                    options.bounds = toBounds(*bounds);
                nb::gil_scoped_release release;
                return proc::meshSdf(self, options);
            },
            nb::kw_only(), "method"_a = M::MarchingCubes, "resolution"_a = 64, "bounds"_a = nb::none(),
            "padding"_a = 0.05f, "crease_angle"_a = 40.0f, "tolerance"_a = 0.0f,
            "A MeshData of the surface. resolution: cells along the longest side; bounds: the region\n"
            "(default: the shape's, grown by padding). Dual contouring: crease_angle splits normals at\n"
            "sharper edges, tolerance > 0 merges cells on flat parts.")
        .def("__or__", [](const Sdf &a, const Sdf &b) { return a | b; }, "other"_a)
        .def("__and__", [](const Sdf &a, const Sdf &b) { return a & b; }, "other"_a)
        .def("__sub__", [](const Sdf &a, const Sdf &b) { return a - b; }, "other"_a)
        .def("__repr__", [](const Sdf &self) {
            if (!self.valid())
                return std::string("Sdf()");
            const auto b = self.bounds();
            const auto text = [](glm::vec3 v) {
                return "(" + std::to_string(v.x) + ", " + std::to_string(v.y) + ", " + std::to_string(v.z) + ")";
            };
            return "Sdf(bounds=" + (self.unbounded() ? std::string("unbounded") : text(b.min) + " to " + text(b.max)) +
                   ")";
        });

    m.def(
        "smooth_union", [](const Sdf &a, const Sdf &b, float k) { return proc::smoothUnion(a, b, k); }, "a"_a, "b"_a,
        "k"_a, "Union blended over a distance of about k.");
    m.def(
        "smooth_intersect", [](const Sdf &a, const Sdf &b, float k) { return proc::smoothIntersect(a, b, k); },
        "a"_a, "b"_a, "k"_a, "Intersection blended over about k.");
    m.def(
        "smooth_subtract", [](const Sdf &a, const Sdf &b, float k) { return proc::smoothSubtract(a, b, k); }, "a"_a,
        "b"_a, "k"_a, "a with b cut away, blended over about k.");
    m.attr("NOISE_GLSL") = std::string(proc::noise_glsl);
}

// --- Fields and operations on meshes -------------------------------------------------------------

ivf::MeshData meshField(nb::handle field, const Box &bounds, const std::optional<Resolution> &resolution,
                        float isoValue)
{
    proc::SampledField sampled;
    if (PyCallable_Check(field.ptr()))
    {
        const glm::ivec3 n = gridSize(bounds, resolution.value_or(Resolution(64)));
        sampled.dimensions = n;
        sampled.origin = bounds.first;
        sampled.spacing = (bounds.second - bounds.first) / glm::vec3(n - 1);
        std::vector<glm::vec3> points;
        points.reserve(static_cast<size_t>(n.x) * static_cast<size_t>(n.y) * static_cast<size_t>(n.z));
        for (int k = 0; k < n.z; ++k)
            for (int j = 0; j < n.y; ++j)
                for (int i = 0; i < n.x; ++i)
                    points.push_back(sampled.origin + sampled.spacing * glm::vec3(i, j, k));
        sampled.values = valuesAt(field, points, "The field");
    }
    else
    {
        auto values = nb::cast<FloatArray>(asarray(field, "float32"));
        if (values.ndim() != 3 || values.shape(0) < 2 || values.shape(1) < 2 || values.shape(2) < 2)
            throw nb::value_error("field must be a function of points (n, 3) or an array (nz, ny, nx), at least 2 x 2 x 2");
        if (resolution)
            throw nb::value_error("resolution is for functions: an array has its own");
        sampled.dimensions = glm::ivec3(values.shape(2), values.shape(1), values.shape(0));
        sampled.origin = bounds.first;
        sampled.spacing = (bounds.second - bounds.first) / glm::vec3(sampled.dimensions - 1);
        sampled.values.assign(values.data(), values.data() + values.size());
    }
    nb::gil_scoped_release release;
    return proc::meshField(sampled, isoValue);
}

void bindMeshOps(nb::module_ &m)
{
    using D = ivf::MeshData;
    m.def("mesh_field", &meshField, "field"_a, "bounds"_a, "resolution"_a = nb::none(), "iso_value"_a = 0.0f,
          "The surface where a field equals iso_value (marching cubes); the field is below it inside.\n"
          "field is a function of points (n, 3) returning n numbers, sampled on a grid with resolution\n"
          "points along the longest side of bounds (default 64; or (nx, ny, nz)), or an array (nz, ny, nx) over bounds.");
    m.def(
        "merge", [](const std::vector<D> &meshes) { return proc::merge(meshes); }, "meshes"_a, "All meshes in one.");
    m.def(
        "transform", [](D &mesh, const glm::mat4 &matrix) { proc::transform(mesh, matrix); }, "mesh"_a, "matrix"_a,
        "Transform the positions and normals by a 4 x 4 matrix (rows), in place.");
    m.def("flip", &proc::flip, "mesh"_a, "Reverse the triangles' winding and the normals, in place.");
    m.def("weld", &proc::weld, "mesh"_a, "tolerance"_a = 1e-5f,
          "Merge vertices closer than tolerance, in place; returns the number removed.");
    m.def("compute_normals", &proc::computeNormals, "mesh"_a, "crease_angle"_a = 180.0f,
          "Smooth vertex normals, in place; edges sharper than crease_angle (degrees) stay sharp.");
    m.def(
        "compute_tangents",
        [](const D &mesh) {
            auto tangents = proc::computeTangents(mesh);
            const size_t n = tangents.size();
            return arrayOf<float>(std::move(tangents), {n, 4});
        },
        "mesh"_a, "Tangents (n, 4) for normal mapping; w is the bitangent's handedness.");
    m.def(
        "subdivide_loop", [](const D &mesh, int levels) { return proc::subdivideLoop(mesh, levels); }, "mesh"_a,
        "levels"_a = 1, "A smoother mesh: each triangle becomes four, levels times (Loop).");
    m.def(
        "subdivide_catmull_clark",
        [](const D &mesh, int levels) { return proc::subdivideCatmullClark(mesh, levels); }, "mesh"_a,
        "levels"_a = 1, "A smoother mesh of quads (Catmull-Clark); flat pairs of triangles count as quads.");
    m.def("project_planar", &proc::projectPlanar, "mesh"_a, "normal"_a, "scale"_a = 1.0f,
          "Texture coordinates from a projection onto a plane, in place.");
    m.def("project_box", &proc::projectBox, "mesh"_a, "scale"_a = 1.0f,
          "Texture coordinates from the plane each vertex faces most, in place.");
    m.def("project_cylindrical", &proc::projectCylindrical, "mesh"_a, "scale"_a = 1.0f,
          "Texture coordinates around the y axis, in place.");
    m.def("project_spherical", &proc::projectSpherical, "mesh"_a,
          "Texture coordinates from the direction from the origin, in place.");
    m.def(
        "displace",
        [](D &mesh, nb::handle height, float amount, bool recomputeNormals) {
            proc::ensureAttributes(mesh);
            const auto values = valuesAt(height, mesh.positions, "height");
            size_t next = 0;
            proc::displace(mesh, [&](glm::vec3) { return values[next++]; }, amount, recomputeNormals);
        },
        "mesh"_a, "height"_a, "amount"_a = 1.0f, "recompute_normals"_a = true,
        "Move each vertex along its normal by height times amount, in place: height is a function of\n"
        "the positions (n, 3) returning n numbers, or the numbers.");
    m.def("surface_area", &proc::surfaceArea, "mesh"_a);
    m.def("volume", &proc::volume, "mesh"_a, "Enclosed volume of a closed mesh.");
    m.def(
        "triangulate",
        [](const ArrayLike &polygon) {
            const auto points = toVectors<glm::vec2>(polygon, "polygon");
            auto triangles = proc::triangulate(points);
            const size_t n = triangles.size();
            return arrayOf<std::uint32_t>(std::move(triangles), {n, 3});
        },
        "polygon"_a, "Triangles (m, 3) of a simple polygon (n, 2), counter-clockwise.");
    m.def(
        "polygon_mesh",
        [](const ArrayLike &polygon, std::optional<glm::vec3> up) {
            const auto points = toVectors<glm::vec3>(polygon, "polygon");
            return proc::polygonMesh(std::span<const glm::vec3>(points), up.value_or(glm::vec3(0.0f)));
        },
        "polygon"_a, "up"_a = nb::none(), "A flat mesh of a planar polygon (n, 3), facing up if given.");
}

// --- Sampling ------------------------------------------------------------------------------------------

nb::object surfaceSamples(std::vector<proc::SurfaceSample> &&samples)
{
    std::vector<glm::vec3> positions(samples.size()), normals(samples.size());
    for (size_t i = 0; i < samples.size(); ++i)
    {
        positions[i] = samples[i].position;
        normals[i] = samples[i].normal;
    }
    return nb::make_tuple(vec3Array(std::move(positions)), vec3Array(std::move(normals)));
}

void bindSampling(nb::module_ &m)
{
    m.def(
        "poisson_disk",
        [](glm::vec2 low, glm::vec2 high, float radius, std::uint32_t seed, int attempts) {
            if (!(radius > 0.0f))
                throw nb::value_error("radius must be positive");
            auto points = proc::poissonDisk(low, high, radius, seed, attempts);
            const size_t n = points.size();
            return arrayOf<float>(std::move(points), {n, 2});
        },
        "low"_a, "high"_a, "radius"_a, "seed"_a = 1, "attempts"_a = 30,
        "Random points in a rectangle or box, no two closer than radius: (n, 2) or (n, 3).");
    m.def(
        "poisson_disk",
        [](glm::vec3 low, glm::vec3 high, float radius, std::uint32_t seed, int attempts) {
            if (!(radius > 0.0f))
                throw nb::value_error("radius must be positive");
            return vec3Array(proc::poissonDisk(low, high, radius, seed, attempts));
        },
        "low"_a, "high"_a, "radius"_a, "seed"_a = 1, "attempts"_a = 30);
    m.def(
        "sample_surface",
        [](const ivf::MeshData &mesh, size_t count, std::uint32_t seed) {
            return surfaceSamples(proc::sampleSurface(mesh, count, seed));
        },
        "mesh"_a, "count"_a, "seed"_a = 1, "count random points on a mesh, uniform by area: (positions, normals).");
    m.def(
        "poisson_sample_surface",
        [](const ivf::MeshData &mesh, float radius, std::uint32_t seed) {
            if (!(radius > 0.0f))
                throw nb::value_error("radius must be positive");
            return surfaceSamples(proc::poissonSampleSurface(mesh, radius, seed));
        },
        "mesh"_a, "radius"_a, "seed"_a = 1, "Points on a mesh no two closer than radius: (positions, normals).");
    m.def(
        "ellipsoid_points",
        [](glm::vec3 center, glm::vec3 radii, size_t count, std::uint32_t seed) {
            return vec3Array(proc::ellipsoidPoints(center, radii, count, seed));
        },
        "center"_a, "radii"_a, "count"_a, "seed"_a = 1, "Random points in an ellipsoid (a crown for colonize()).");
}

// --- Assets --------------------------------------------------------------------------------------------

void bindAssets(nb::module_ &m)
{
    static const proc::RockSettings rock;
    m.def(
        "rock",
        [](std::uint32_t seed, float size, int detail, float roughness, float flatness, bool faceted) {
            return proc::rock(seed, {size, detail, roughness, flatness, faceted});
        },
        "seed"_a = 1, nb::kw_only(), "size"_a = rock.size, "detail"_a = rock.detail, "roughness"_a = rock.roughness,
        "flatness"_a = rock.flatness, "faceted"_a = rock.faceted,
        "A rock with its base at y = 0; each seed gives another.");
    static const proc::GrassSettings grass;
    m.def(
        "grass_tuft",
        [](std::uint32_t seed, int blades, float height, float width, float spread, float bend, int segments) {
            return proc::grassTuft(seed, {blades, height, width, spread, bend, segments});
        },
        "seed"_a = 1, nb::kw_only(), "blades"_a = grass.blades, "height"_a = grass.height, "width"_a = grass.width,
        "spread"_a = grass.spread, "bend"_a = grass.bend, "segments"_a = grass.segments,
        "A tuft of grass blades with colours from base to tip (single sheets: draw both sides).");
    static const proc::BushSettings bush;
    m.def(
        "bush",
        [](std::uint32_t seed, float radius, int lobes, float roughness, int resolution) {
            return proc::bush(seed, {radius, lobes, roughness, resolution});
        },
        "seed"_a = 1, nb::kw_only(), "radius"_a = bush.radius, "lobes"_a = bush.lobes,
        "roughness"_a = bush.roughness, "resolution"_a = bush.resolution, "A bush: blobs blended into one.");
    static const proc::LeafSettings leaf;
    m.def(
        "leaf",
        [](std::uint32_t seed, float length, float width, float fold, float curl, int segments) {
            return proc::leaf(seed, {length, width, fold, curl, segments});
        },
        "seed"_a = 1, nb::kw_only(), "length"_a = leaf.length, "width"_a = leaf.width, "fold"_a = leaf.fold,
        "curl"_a = leaf.curl, "segments"_a = leaf.segments,
        "A leaf along +y facing +z, the stalk at the origin (a single sheet).");
}

// --- Placements --------------------------------------------------------------------------------------

void bindPlacements(nb::module_ &m)
{
    using P = Placements;
    const auto column = [](auto get, size_t k) {
        return [get, k](const P &self) {
            std::vector<float> values;
            values.reserve(self.items.size() * k);
            for (const auto &item : self.items)
                get(item, values);
            if (k == 1)
                return arrayOf<float>(std::move(values), {self.items.size()});
            return arrayOf<float>(std::move(values), {self.items.size(), k});
        };
    };
    const auto push = [](std::vector<float> &to, const auto &v) {
        for (glm::length_t i = 0; i < v.length(); ++i)
            to.push_back(v[i]);
    };
    nb::class_<P>(m, "Placements",
                  "Where copies of a model go (scatter(), a plant's leaves, WFC tiles): positions, rotations,\n"
                  "scales. add_to() puts them into an InstancedMeshNode, bake() into one mesh.")
        .def(nb::init<>())
        .def("__len__", [](const P &self) { return self.items.size(); })
        .def(
            "__getitem__",
            [](const P &self, nb::handle index) {
                // Whatever NumPy takes: a number, a slice, indices or a boolean mask
                nb::object numpy = nb::module_::import_("numpy");
                nb::object chosen = numpy.attr("atleast_1d")(numpy.attr("arange")(self.items.size())[index]);
                auto indices = nb::cast<nb::ndarray<nb::numpy, const std::int64_t, nb::c_contig, nb::device::cpu>>(
                    asarray(chosen, "int64"));
                P result;
                result.items.reserve(indices.size());
                for (size_t i = 0; i < indices.size(); ++i)
                    result.items.push_back(self.items[static_cast<size_t>(indices.data()[i])]);
                return result;
            },
            "index"_a, "Some of the placements, chosen as in NumPy: placements[mask], placements[10:20].")
        .def(
            "__add__",
            [](const P &self, const P &other) {
                P sum{self.items};
                sum.items.insert(sum.items.end(), other.items.begin(), other.items.end());
                return sum;
            },
            "other"_a)
        .def_prop_ro("positions", column([push](const proc::ScatterInstance &s, std::vector<float> &to) { push(to, s.position); }, 3),
                     nb::sig("def positions(self) -> numpy.typing.NDArray"), "(n, 3).")
        .def_prop_ro("normals", column([push](const proc::ScatterInstance &s, std::vector<float> &to) { push(to, s.normal); }, 3),
                     nb::sig("def normals(self) -> numpy.typing.NDArray"), "Surface normals at the positions (n, 3).")
        .def_prop_ro(
            "rotations",
            column(
                [](const proc::ScatterInstance &s, std::vector<float> &to) {
                    to.insert(to.end(), {s.rotation.x, s.rotation.y, s.rotation.z, s.rotation.w});
                },
                4),
            nb::sig("def rotations(self) -> numpy.typing.NDArray"), "Quaternions (n, 4) as (x, y, z, w).")
        .def_prop_ro("scales", column([push](const proc::ScatterInstance &s, std::vector<float> &to) { push(to, s.scale); }, 3),
                     nb::sig("def scales(self) -> numpy.typing.NDArray"), "(n, 3).")
        .def_prop_ro("random", column([](const proc::ScatterInstance &s, std::vector<float> &to) { to.push_back(s.random); }, 1),
                     nb::sig("def random(self) -> numpy.typing.NDArray"), "A random number in [0, 1) per copy (n,).")
        .def_prop_ro(
            "transforms",
            [](const P &self) {
                std::vector<float> values;
                values.reserve(self.items.size() * 16);
                for (const auto &item : self.items)
                {
                    const glm::mat4 rows = glm::transpose(item.transform());
                    values.insert(values.end(), &rows[0][0], &rows[0][0] + 16);
                }
                return arrayOf<float>(std::move(values), {self.items.size(), 4, 4});
            },
            nb::sig("def transforms(self) -> numpy.typing.NDArray"),
            "Matrices (n, 4, 4), for InstancedMeshNode.set_transforms().")
        .def(
            "add_to",
            [](const P &self, ivf::InstancedMeshNode &node, float colorVariation, glm::vec3 tint) {
                proc::addInstances(node, self.items, colorVariation, tint);
            },
            "node"_a, "color_variation"_a = 0.0f, "tint"_a = glm::vec3(1.0f),
            "Add the copies to an InstancedMeshNode, brightness varied by up to color_variation.")
        .def(
            "bake",
            [](const P &self, const ivf::MeshData &model, float colorVariation) {
                return proc::bakeInstances(model, self.items, colorVariation);
            },
            "model"_a, "color_variation"_a = 0.0f, "One mesh with a copy of model at each placement.")
        .def("__repr__", [](const P &self) { return "Placements(" + std::to_string(self.items.size()) + ")"; });
}

// --- Nodes and materials (OpenGL) ------------------------------------------------------------------

template <typename T> T uniformOf(const ivf::ShaderMaterial &material, const char *name)
{
    const auto *value = material.uniform(name);
    const T *typed = value ? std::get_if<T>(value) : nullptr;
    return typed ? *typed : T{};
}

void bindGraphics(nb::module_ &m)
{
    using TM = proc::TerrainMaterial;
#define IVFPY_UNIFORM(T, name, uniform, setter)                                                                        \
    field<TM, T>(name, [](TM &self) { return uniformOf<T>(self, uniform); }, [](TM &self, const T &v) { self.setter(v); })
    const auto fields = std::make_tuple(
        IVFPY_UNIFORM(float, "water_level", "waterLevel", setWaterLevel),
        IVFPY_UNIFORM(float, "sand_band", "sandBand", setSandBand),
        IVFPY_UNIFORM(float, "snow_line", "snowLine", setSnowLine),
        IVFPY_UNIFORM(float, "rock_slope", "rockSlope", setRockSlope),
        IVFPY_UNIFORM(float, "detail_scale", "detailScale", setDetailScale),
        IVFPY_UNIFORM(float, "detail_strength", "detailStrength", setDetailStrength),
        IVFPY_UNIFORM(bool, "use_wetness", "useWetness", setUseWetness),
        IVFPY_UNIFORM(float, "wet_strength", "wetStrength", setWetStrength),
        IVFPY_UNIFORM(glm::vec3, "sky_ambient", "skyAmbient", setSkyAmbient),
        IVFPY_UNIFORM(glm::vec3, "sand_color", "sandColor", setSandColor),
        IVFPY_UNIFORM(glm::vec3, "grass_color", "grassColor", setGrassColor),
        IVFPY_UNIFORM(glm::vec3, "rock_color", "rockColor", setRockColor),
        IVFPY_UNIFORM(glm::vec3, "snow_color", "snowColor", setSnowColor),
        IVFPY_UNIFORM(glm::vec3, "wet_color", "wetColor", setWetColor));
#undef IVFPY_UNIFORM
    nb::class_<TM, ivf::ShaderMaterial> terrain(
        m, "TerrainMaterial",
        "Paints terrain per pixel by height and slope: sand above water_level, grass, rock on slopes\n"
        "steeper than rock_slope, snow above snow_line. With use_wetness the vertex colours' red (the flow\n"
        "of HeightField.erode_hydraulic(), through HeightField.mesh(wetness=...)) darkens wet ground.");
    std::apply(
        [&](const auto &...f) {
            terrain.def(
                nb::new_([f...](std::uint32_t noiseSeed, Keyword<typename std::decay_t<decltype(f)>::Value>... values) {
                    requireOpenGL("TerrainMaterial");
                    auto material = TM::create(noiseSeed);
                    if (!material)
                        throw IvfError(ivf::Error{ivf::ErrorCode::CompileFailed,
                                                  "The terrain shader did not compile; the log has the messages"});
                    (applyField(*material, f, values), ...);
                    return material;
                }),
                "noise_seed"_a = 1, nb::kw_only(), (nb::arg(f.name) = nb::none())...);
        },
        fields);
    defProperties(terrain, fields);

    using SP = proc::SdfPreview;
    nb::class_<SP, ivf::MeshNode> preview(
        m, "SdfPreview",
        "Draws an Sdf by ray marching on the GPU: instant, while a mesh would take a while.");
    preview
        .def(nb::new_([](const proc::Sdf &sdf, std::optional<glm::vec3> color, IVFPY_NODE_PARAMETERS) {
                 requireOpenGL("SdfPreview");
                 auto node = SP::create();
                 unwrap(node->setSdf(sdf));
                 if (color)
                     node->setColor(*color);
                 return withArgs(node, IVFPY_NODE_ARGS);
             }),
             "sdf"_a, "color"_a = nb::none(), IVFPY_NODE_KEYWORDS)
        .def_prop_rw(
            "sdf", [](const SP &self) { return self.sdf(); },
            [](SP &self, const proc::Sdf &sdf) { unwrap(self.setSdf(sdf)); }, "The shape; setting it compiles a shader.")
        .def_prop_rw("color", &SP::color, &SP::setColor)
        .def_prop_rw("max_steps", &SP::maxSteps, &SP::setMaxSteps, "Marching steps per pixel at most.")
        .def_prop_rw("step_scale", &SP::stepScale, &SP::setStepScale,
                     "Fraction of the distance stepped; lower for twisted or displaced shapes.")
        .def_prop_rw("light_direction", &SP::lightDirection, &SP::setLightDirection,
                     "Towards the light, in the node's coordinates.");
}

} // namespace

void bindProc(nb::module_ &m)
{
    nb::module_ sub = m.def_submodule(
        "proc", "Procedural generation: noise, distance fields, terrain, scattering, plants, tilings, growth.");
    bindNoise(sub);
    bindSdf(sub);
    bindMeshOps(sub);
    bindSampling(sub);
    bindAssets(sub);
    bindPlacements(sub);
    bindGraphics(sub);
    bindProcWorld(sub);
}

} // namespace ivfpy
