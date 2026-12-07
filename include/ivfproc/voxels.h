#pragma once

/**
 * @file voxels.h
 * @brief Voxel grids: filled from fields or WFC grids, meshed as blocks (greedy meshing) or as a
 * smooth surface (marching cubes).
 *
 * @code
 * // Ground from noise: stone below, grass on top
 * auto ground = ivfproc::voxelize([&](glm::vec3 p) { return p.y - 4.0f * noise.fbm(p * 0.05f); },
 *                                 {{-32, -8, -32}, {32, 8, 32}}, 1.0f);
 * const std::array<glm::vec4, 2> palette{glm::vec4(0.0f), glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)};
 * node->createFromMeshData(ivfproc::greedyMesh(ground, palette));
 * @endcode
 */

#include <ivfproc/field.h>
#include <ivfproc/wfc.h>

#include <ivf/mesh_data.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace ivfproc {

/** @brief A grid of voxels: 0 is empty, other values are materials. */
struct VoxelGrid {
    glm::ivec3 size{0};       ///< Voxels along x, y and z.
    glm::vec3 origin{0.0f};   ///< Corner of voxel (0, 0, 0) with the lowest coordinates.
    float voxelSize{1.0f};    ///< Edge length of a voxel.
    std::vector<std::uint8_t> voxels{}; ///< x fastest, then y, then z.

    VoxelGrid() = default;
    VoxelGrid(glm::ivec3 size, float voxelSize = 1.0f, glm::vec3 origin = glm::vec3(0.0f));

    [[nodiscard]] bool contains(glm::ivec3 v) const
    {
        return v.x >= 0 && v.y >= 0 && v.z >= 0 && v.x < size.x && v.y < size.y && v.z < size.z;
    }
    [[nodiscard]] std::size_t index(glm::ivec3 v) const
    {
        return static_cast<std::size_t>(v.x) +
               static_cast<std::size_t>(size.x) *
                   (static_cast<std::size_t>(v.y) + static_cast<std::size_t>(size.y) * static_cast<std::size_t>(v.z));
    }
    /** @brief The voxel at @p v (0 outside the grid). */
    [[nodiscard]] std::uint8_t at(glm::ivec3 v) const
    {
        return contains(v) ? voxels[index(v)] : std::uint8_t{0};
    }
    void set(glm::ivec3 v, std::uint8_t value)
    {
        if (contains(v))
            voxels[index(v)] = value;
    }
    /** @brief Centre of voxel @p v. */
    [[nodiscard]] glm::vec3 center(glm::ivec3 v) const
    {
        return origin + (glm::vec3(v) + 0.5f) * voxelSize;
    }
    /** @brief Number of filled voxels. */
    [[nodiscard]] std::size_t filled() const;
};

/** @brief A material per position (for voxelize()). */
using MaterialFunction = std::function<std::uint8_t(glm::vec3)>;

/**
 * @brief Fill the voxels whose centres are inside @p field (negative values) over @p bounds;
 * @p material chooses their material (default 1).
 */
[[nodiscard]] VoxelGrid voxelize(const ScalarFunction &field, const Bounds &bounds, float voxelSize,
                                 const MaterialFunction &material = {});

/**
 * @brief Voxels from a solved WFC grid: @p material maps each cell's value (a variant or sample
 * value) to a material (0: empty).
 */
[[nodiscard]] VoxelGrid voxelize(const WfcGrid &grid, const std::function<std::uint8_t(int value)> &material,
                                 float voxelSize = 1.0f, glm::vec3 origin = glm::vec3(0.0f));

/**
 * @brief The faces between filled and empty voxels, merged into as few rectangles as possible
 * (greedy meshing) per material and direction.
 *
 * Flat normals, texture coordinates in voxel units, vertex colours from @p palette by material
 * (white where the palette is too short). Faces on the grid's edges are included, so the mesh
 * is closed.
 */
[[nodiscard]] ivf::MeshData greedyMesh(const VoxelGrid &grid, std::span<const glm::vec4> palette = {});

/** @brief Faces of the voxels one quad per voxel face (what greedyMesh() merges; for comparison). */
[[nodiscard]] std::size_t voxelFaceCount(const VoxelGrid &grid);

/**
 * @brief A smooth surface around the filled voxels: their occupancy, blurred @p smoothing times,
 * meshed by marching cubes at 0.5. Vertex colours from @p palette by the nearest filled voxel's
 * material.
 */
[[nodiscard]] ivf::MeshData smoothVoxelMesh(const VoxelGrid &grid, int smoothing = 1,
                                            std::span<const glm::vec4> palette = {});

} // namespace ivfproc
