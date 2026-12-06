#pragma once

/**
 * @file mesh_ops.h
 * @brief Operations on ivf::MeshData: merging, welding, normals, subdivision, UVs, displacement.
 *
 * All functions work on CPU data and need no OpenGL. Results go to a node with
 * MeshNode::createFromMeshData() (or ProceduralNode).
 *
 * @code
 * auto mesh = ivf::geometry::icoSphere(1.0, 3);
 * ivfproc::displace(mesh, [&](glm::vec3 p) { return noise.fbm(p * 2.0f); }, 0.2f);
 * node->createFromMeshData(mesh);
 * @endcode
 */

#include <ivf/mesh_data.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace ivfproc {

/** @brief A function of position, e.g. a height or a noise. */
using ScalarFunction = std::function<float(glm::vec3)>;

/**
 * @brief Give every vertex a normal and a texture coordinate (zero where missing) and make the
 * colours either complete or empty, as MeshNode::createFromMeshData() expects.
 */
void ensureAttributes(ivf::MeshData &mesh);

/** @brief Append @p src to @p dst (indices offset). */
void append(ivf::MeshData &dst, const ivf::MeshData &src);

/** @brief All meshes in one. */
[[nodiscard]] ivf::MeshData merge(std::span<const ivf::MeshData> meshes);

/** @brief Transform positions by @p matrix and normals by its inverse transpose. */
void transform(ivf::MeshData &mesh, const glm::mat4 &matrix);

/** @brief Reverse the winding of all triangles and negate the normals. */
void flip(ivf::MeshData &mesh);

/**
 * @brief Merge vertices closer than @p tolerance (keeping the first vertex's attributes) and
 * remove triangles that become degenerate.
 *
 * Joins the seams of meshes built in pieces. Note that it also joins vertices that only share a
 * position on purpose (hard edges, texture seams).
 *
 * @return Number of vertices removed.
 */
std::size_t weld(ivf::MeshData &mesh, float tolerance = 1e-5f);

/**
 * @brief Vertex normals from the triangles, weighted by the corner angles.
 *
 * Vertices at the same position share a normal (so texture seams stay smooth), except where the
 * triangles meet at more than @p creaseAngleDegrees: there the vertex is split and the edge
 * stays sharp. 180 (the default) smooths everything.
 */
void computeNormals(ivf::MeshData &mesh, float creaseAngleDegrees = 180.0f);

/**
 * @brief Tangents for normal mapping (xyz, w = handedness of the bitangent), one per vertex,
 * from the positions, normals and texture coordinates.
 */
[[nodiscard]] std::vector<glm::vec4> computeTangents(const ivf::MeshData &mesh);

/**
 * @brief Loop subdivision, @p levels times: each triangle becomes four and the surface is
 * smoothed (boundaries stay boundaries).
 *
 * Connectivity comes from the positions, so meshes built with texture seams are smoothed across
 * them; texture coordinates and colours are interpolated linearly. Normals are recomputed
 * (smooth).
 */
[[nodiscard]] ivf::MeshData subdivideLoop(const ivf::MeshData &mesh, int levels = 1);

/**
 * @brief A polygon mesh: faces of any number of corners (counter-clockwise seen from outside)
 * on shared positions, with a texture coordinate per corner. Used by Catmull-Clark subdivision.
 */
struct PolyMesh {
    std::vector<glm::vec3> positions;
    std::vector<std::vector<std::uint32_t>> faces; ///< Indices into positions.
    std::vector<std::vector<glm::vec2>> texCoords; ///< Per face corner (same shape as faces), or empty.

    /**
     * @brief From triangles: positions within @p tolerance are joined, and pairs of triangles
     * that form a flat (within @p flatDegrees), convex quad across their longest edge become one
     * quad (the builders' quads, a grid's cells).
     */
    [[nodiscard]] static PolyMesh fromMeshData(const ivf::MeshData &mesh, float tolerance = 1e-5f,
                                               float flatDegrees = 1.0f);

    /** @brief Triangulated (fans), with smooth normals (or hard edges beyond @p creaseAngleDegrees). */
    [[nodiscard]] ivf::MeshData toMeshData(float creaseAngleDegrees = 180.0f) const;

    /** @brief Number of faces with @p corners corners. */
    [[nodiscard]] std::size_t faceCount(std::size_t corners) const;
};

/**
 * @brief Catmull-Clark subdivision, @p levels times: every face of n corners becomes n quads,
 * and the surface is smoothed (boundaries stay boundaries, smoothed as curves; texture
 * coordinates are interpolated linearly per face).
 */
[[nodiscard]] PolyMesh subdivideCatmullClark(const PolyMesh &mesh, int levels = 1);

/**
 * @brief Catmull-Clark of a triangle mesh: PolyMesh::fromMeshData(), subdivide, toMeshData()
 * (smooth normals; vertex colours are not kept).
 */
[[nodiscard]] ivf::MeshData subdivideCatmullClark(const ivf::MeshData &mesh, int levels = 1);

/** @brief Texture coordinates from a projection onto the plane with normal @p normal. */
void projectPlanar(ivf::MeshData &mesh, glm::vec3 normal, float scale = 1.0f);

/**
 * @brief Texture coordinates from the plane each vertex faces most (box or triplanar mapping).
 * Best for meshes whose faces have their own vertices (boxes, hard-edged meshes).
 */
void projectBox(ivf::MeshData &mesh, float scale = 1.0f);

/** @brief Texture coordinates around the Y axis: u by angle, v by height times @p scale. */
void projectCylindrical(ivf::MeshData &mesh, float scale = 1.0f);

/** @brief Texture coordinates from the direction from the origin: u by longitude, v by latitude. */
void projectSpherical(ivf::MeshData &mesh);

/**
 * @brief Move each vertex along its normal by @p height at its position times @p amount.
 *
 * Vertices at the same position with different normals (hard edges) move apart; displace a
 * smooth mesh (or weld first). With @p recomputeNormals the normals are rebuilt afterwards.
 */
void displace(ivf::MeshData &mesh, const ScalarFunction &height, float amount = 1.0f, bool recomputeNormals = true);

/** @brief Total area of the triangles. */
[[nodiscard]] float surfaceArea(const ivf::MeshData &mesh);

/** @brief Enclosed volume of a closed mesh (positive for outward-facing triangles). */
[[nodiscard]] float volume(const ivf::MeshData &mesh);

/**
 * @brief Triangles of a simple polygon (convex or not, either winding) by ear clipping:
 * indices into @p polygon, counter-clockwise. Empty for fewer than three points.
 */
[[nodiscard]] std::vector<glm::uvec3> triangulate(std::span<const glm::vec2> polygon);

/**
 * @brief A flat mesh of a planar polygon in 3D: triangulated, facing the side from which the
 * points run counter-clockwise (or @p up if given and the polygon faces away from it), texture
 * coordinates in units in the polygon's plane.
 */
[[nodiscard]] ivf::MeshData polygonMesh(std::span<const glm::vec3> polygon, glm::vec3 up = glm::vec3(0.0f));

} // namespace ivfproc
