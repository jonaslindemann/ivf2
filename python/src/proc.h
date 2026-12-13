#pragma once
// Shared by proc.cpp and proc_world.cpp: arrays in and out, Python functions evaluated on
// arrays, and placements.

#include "vis.h" // Box, Resolution, rowsToNumpy()

#include <ivfproc/ivfproc.h>

#include <nanobind/stl/pair.h>
#include <nanobind/stl/vector.h>

#include <cstdint>
#include <span>
#include <vector>

namespace ivfpy {

namespace proc = ivfproc;

void bindProcWorld(nb::module_ &m); // terrain, scattering, plants, WFC, voxels, growth

template <typename T> constexpr const char *dtypeName()
{
    if constexpr (std::is_same_v<T, float>)
        return "float32";
    else if constexpr (std::is_same_v<T, std::uint8_t>)
        return "uint8";
    else if constexpr (std::is_same_v<T, std::int32_t>)
        return "int32";
    else
    {
        static_assert(std::is_same_v<T, std::uint32_t>);
        return "uint32";
    }
}

// A writable NumPy array of T that owns the values (glm vectors are rows of T)
template <typename T, typename Elem> nb::object arrayOf(std::vector<Elem> &&values, std::vector<size_t> shape)
{
    size_t total = 1;
    for (const size_t s : shape)
        total *= s;
    if (total == 0)
        return nb::module_::import_("numpy").attr("zeros")(nb::cast(shape), "dtype"_a = dtypeName<T>());
    auto *owned = new std::vector<Elem>(std::move(values));
    nb::capsule owner(owned, [](void *p) noexcept { delete static_cast<std::vector<Elem> *>(p); });
    nb::ndarray<nb::numpy, T> array(static_cast<void *>(owned->data()), shape.size(), shape.data(), owner);
    return nb::cast(array, nb::rv_policy::reference);
}

inline nb::object vec3Array(std::vector<glm::vec3> &&values)
{
    const size_t n = values.size();
    return arrayOf<float>(std::move(values), {n, 3});
}

// One number per point from a Python function of the points (n, 3), or from an array of n numbers
std::vector<float> valuesAt(nb::handle function, std::span<const glm::vec3> points, const char *what);

inline proc::Bounds toBounds(const Box &box)
{
    return {box.first, box.second};
}

// Points along each side of a box: the resolution of the longest side, or (nx, ny, nz)
glm::ivec3 gridSize(const Box &bounds, const Resolution &resolution);

// Fractal keywords: type, octaves, frequency, lacunarity, gain (None keeps the base's value)
#define IVFPY_FRACTAL_PARAMETERS                                                                                       \
    std::optional<EnumArg<proc::NoiseType>> type, std::optional<int> octaves, std::optional<float> frequency,         \
        std::optional<float> lacunarity, std::optional<float> gain
#define IVFPY_FRACTAL_ARGS type, octaves, frequency, lacunarity, gain
#define IVFPY_FRACTAL_KEYWORDS                                                                                         \
    "type"_a = nb::none(), "octaves"_a = nb::none(), "frequency"_a = nb::none(), "lacunarity"_a = nb::none(),         \
        "gain"_a = nb::none()

inline proc::FractalSettings fractal(proc::FractalSettings base, IVFPY_FRACTAL_PARAMETERS)
{
    if (type)
        base.type = enumValue<proc::NoiseType>(*type);
    if (octaves)
    {
        if (*octaves < 1)
            throw nb::value_error("octaves must be at least 1");
        base.octaves = *octaves;
    }
    if (frequency)
        base.frequency = *frequency;
    if (lacunarity)
        base.lacunarity = *lacunarity;
    if (gain)
        base.gain = *gain;
    return base;
}

// A Noise, or the seed of one
using NoiseArg = std::variant<proc::Noise, std::uint32_t>;
inline proc::Noise noiseOf(const NoiseArg &noise)
{
    if (const auto *seed = std::get_if<std::uint32_t>(&noise))
        return proc::Noise(*seed);
    return std::get<proc::Noise>(noise);
}

// Results of scatter(), leaves of plants and WFC tiles: where copies of a model go
struct Placements {
    std::vector<proc::ScatterInstance> items;
};

} // namespace ivfpy
