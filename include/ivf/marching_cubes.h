#pragma once

/**
 * @file marching_cubes.h
 * @brief Isosurfaces of scalar grids (marching cubes), without OpenGL.
 *
 * Used by ivfvis (isosurfaces of data sets) and ivfproc (meshes of procedural fields), and by
 * applications that sample a function on a grid themselves:
 *
 * @code
 * std::vector<float> values(n * n * n);           // x fastest, then y, then z
 * ...                                             // fill: > iso is inside
 * ivf::ScalarGridView grid{{n, n, n}, {-1.0f, -1.0f, -1.0f}, glm::vec3(2.0f / (n - 1)), values};
 * auto node = ivf::MeshNode::create();
 * node->createFromMeshData(ivf::marchingCubes(grid, 0.5f).toMeshData());
 * @endcode
 */

#include <ivf/mesh_data.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <span>
#include <vector>

namespace ivf {

/**
 * @brief A regular grid of scalar values, borrowed (the values are not copied).
 *
 * Point (i, j, k) is at origin + spacing * (i, j, k); its value is
 * values[i + nx * (j + ny * k)].
 */
struct ScalarGridView {
    glm::ivec3 dimensions{0};      ///< Points along x, y and z.
    glm::vec3 origin{0.0f};        ///< Position of point (0, 0, 0).
    glm::vec3 spacing{1.0f};       ///< Distance between neighbouring points.
    std::span<const float> values; ///< dimensions.x * dimensions.y * dimensions.z values.

    /** @brief Index of point (i, j, k) in values. */
    [[nodiscard]] std::size_t index(int i, int j, int k) const
    {
        return static_cast<std::size_t>(i) +
               static_cast<std::size_t>(dimensions.x) *
                   (static_cast<std::size_t>(j) + static_cast<std::size_t>(dimensions.y) * static_cast<std::size_t>(k));
    }

    /** @brief Position of point (i, j, k). */
    [[nodiscard]] glm::vec3 position(int i, int j, int k) const
    {
        return origin + spacing * glm::vec3(static_cast<float>(i), static_cast<float>(j), static_cast<float>(k));
    }
};

/**
 * @brief An indexed triangle surface with a value per vertex (CPU data).
 */
struct IsosurfaceMesh {
    std::vector<glm::vec3> positions; ///< Vertex positions.
    std::vector<glm::vec3> normals;   ///< Unit vertex normals.
    std::vector<float> values;        ///< A value per vertex (the attribute, or the iso value).
    std::vector<glm::uvec3> indices;  ///< Triangles, counter-clockwise seen from the normals' side.

    /** @brief Number of triangles. */
    [[nodiscard]] std::size_t triangleCount() const
    {
        return indices.size();
    }

    /** @brief Total area of the triangles. */
    [[nodiscard]] float area() const;

    /**
     * @brief The surface as MeshData for MeshNode::createFromMeshData() (texture coordinates
     * are zero; no colours).
     */
    [[nodiscard]] MeshData toMeshData() const;
};

/**
 * @brief The isosurface where the grid's values equal @p isoValue (marching cubes).
 *
 * Points with a value above @p isoValue are inside. Vertices are shared between neighbouring
 * cells, so the surface is a connected mesh; inside the grid it is closed. Normals come from
 * the field's gradient and point towards lower values (outwards). Ambiguous cell faces are
 * split the same way in both cells that share them, so the surface has no cracks.
 *
 * For a signed distance field (negative inside) pass the negated distances and an iso value
 * of 0, or use ivfproc's field meshing, which does that.
 *
 * @param attribute Optional values per grid point (same layout as the grid's values),
 *        interpolated to the vertices into IsosurfaceMesh::values; empty: the values are
 *        the iso value.
 */
[[nodiscard]] IsosurfaceMesh marchingCubes(const ScalarGridView &grid, float isoValue,
                                           std::span<const float> attribute = {});

} // namespace ivf
