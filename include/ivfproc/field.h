#pragma once

/**
 * @file field.h
 * @brief Scalar fields: functions of position sampled on grids and meshed (marching cubes).
 *
 * A field is any function of position. A signed distance field is negative inside a shape and
 * positive outside; meshField() turns one into a triangle mesh:
 *
 * @code
 * auto blob = [&](glm::vec3 p) { return glm::length(p) - 1.0f + 0.2f * noise.simplex(p * 3.0f); };
 * auto mesh = ivfproc::meshField(blob, {glm::vec3(-1.5f), glm::vec3(1.5f)}, glm::ivec3(96));
 * @endcode
 */

#include <ivfproc/mesh_ops.h>

#include <ivf/marching_cubes.h>
#include <ivf/mesh_data.h>

#include <glm/glm.hpp>

#include <vector>

namespace ivfproc {

/** @brief An axis-aligned box. */
struct Bounds {
    glm::vec3 min{-1.0f}; ///< Lower corner.
    glm::vec3 max{1.0f};  ///< Upper corner.

    [[nodiscard]] glm::vec3 size() const
    {
        return max - min;
    }
    [[nodiscard]] glm::vec3 center() const
    {
        return 0.5f * (min + max);
    }
};

/** @brief A field sampled on a regular grid (owns its values). */
struct SampledField {
    glm::ivec3 dimensions{0};  ///< Points along x, y and z.
    glm::vec3 origin{0.0f};    ///< Position of point (0, 0, 0).
    glm::vec3 spacing{1.0f};   ///< Distance between points.
    std::vector<float> values; ///< x fastest, then y, then z.

    /** @brief A view for ivf::marchingCubes(). */
    [[nodiscard]] ivf::ScalarGridView view() const
    {
        return {dimensions, origin, spacing, values};
    }
};

/**
 * @brief Sample @p field at the points of a grid of @p resolution points covering @p bounds.
 *
 * With @p parallel the grid is split between the processor's cores (not in web builds); the
 * field must then be safe to call from several threads at once (Sdf is).
 */
[[nodiscard]] SampledField sampleField(const ScalarFunction &field, const Bounds &bounds, glm::ivec3 resolution,
                                       bool parallel = false);

/** @brief Sample @p field on a grid with points about @p cellSize apart covering @p bounds. */
[[nodiscard]] SampledField sampleField(const ScalarFunction &field, const Bounds &bounds, float cellSize);

/**
 * @brief The surface where a sampled field equals @p isoValue, for fields that are below it
 * inside (signed distances): normals point outwards.
 */
[[nodiscard]] ivf::MeshData meshField(const SampledField &field, float isoValue = 0.0f);

/**
 * @brief Sample @p field (negative inside) on a grid of @p resolution points over @p bounds and
 * mesh its zero set (or @p isoValue).
 *
 * The surface is cut open where it leaves the bounds: give the shape some room.
 */
[[nodiscard]] ivf::MeshData meshField(const ScalarFunction &field, const Bounds &bounds, glm::ivec3 resolution,
                                      float isoValue = 0.0f, bool parallel = false);

} // namespace ivfproc
