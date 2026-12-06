#pragma once

/**
 * @file sampling.h
 * @brief Evenly spread random points: Poisson-disk sampling in 2D, 3D and on mesh surfaces.
 *
 * Poisson-disk points are random but never closer than a radius, so they look natural without
 * clumps or gaps: places for trees, rocks, stars or particles. All functions are deterministic
 * for a seed.
 *
 * @code
 * auto points = ivfproc::poissonDisk({-10.0f, -10.0f}, {10.0f, 10.0f}, 0.8f, 42);
 * auto onRock = ivfproc::poissonSampleSurface(rockMesh, 0.05f, 7);
 * @endcode
 */

#include <ivf/mesh_data.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace ivfproc {

/**
 * @brief Points in the rectangle [@p min, @p max], no two closer than @p radius (Bridson's
 * algorithm: about as many as fit, in random order of discovery).
 *
 * @param attempts Candidates tried around each point before it is retired (30 is the usual).
 */
[[nodiscard]] std::vector<glm::vec2> poissonDisk(glm::vec2 min, glm::vec2 max, float radius, std::uint32_t seed,
                                                 int attempts = 30);

/**
 * @brief Like poissonDisk(), with a radius that varies over the rectangle: @p radiusAt gives
 * the spacing at a point and must stay within [@p minRadius, @p maxRadius]. Small radii give
 * dense regions.
 */
[[nodiscard]] std::vector<glm::vec2> poissonDisk(glm::vec2 min, glm::vec2 max,
                                                 const std::function<float(glm::vec2)> &radiusAt, float minRadius,
                                                 float maxRadius, std::uint32_t seed, int attempts = 30);

/** @brief Points in the box [@p min, @p max], no two closer than @p radius. */
[[nodiscard]] std::vector<glm::vec3> poissonDisk(glm::vec3 min, glm::vec3 max, float radius, std::uint32_t seed,
                                                 int attempts = 30);

/** @brief A point on a mesh surface. */
struct SurfaceSample {
    glm::vec3 position{0.0f};    ///< Position.
    glm::vec3 normal{0.0f};      ///< Interpolated vertex normal (face normal without normals).
    std::uint32_t triangle{0};   ///< Triangle the point is on.
    glm::vec2 barycentric{0.0f}; ///< Weights of the triangle's second and third vertex.
};

/** @brief @p count random points on the surface, uniform by area (they may clump). */
[[nodiscard]] std::vector<SurfaceSample> sampleSurface(const ivf::MeshData &mesh, std::size_t count,
                                                       std::uint32_t seed);

/**
 * @brief Points on the surface no two closer than @p radius (straight-line distance), evenly
 * spread: many random candidates thinned out.
 */
[[nodiscard]] std::vector<SurfaceSample> poissonSampleSurface(const ivf::MeshData &mesh, float radius,
                                                              std::uint32_t seed);

} // namespace ivfproc
