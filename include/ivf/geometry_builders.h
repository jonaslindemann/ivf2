#pragma once

#include <ivf/mesh_data.h>

#include <glm/glm.hpp>

#include <functional>
#include <numbers>
#include <vector>

/**
 * @file geometry_builders.h
 * @brief Procedural meshes as MeshData: the geometry behind ivf2's primitives.
 *
 * Every function returns an indexed triangle mesh (positions, normals, texture coordinates) in
 * ivf2's axes (Y up), centred on the origin. They need no OpenGL context. Turn the result into a
 * scene node with MeshNode::createFromMeshData():
 *
 * @code
 * auto node = ivf::MeshNode::create();
 * node->createFromMeshData(ivf::geometry::torus(0.25, 1.0, 16, 48));
 * @endcode
 *
 * Conventions:
 * - Triangles are wound counter-clockwise seen from the side their normals point to.
 * - Surfaces of revolution turn around the Y axis. Angles are in radians; `start` is measured
 *   from +X towards +Z and `sweep` is how far the surface goes from there. Partial sweeps are
 *   open (no side walls).
 * - Texture coordinates span [0, 1] over the generated surface, and images appear upright and
 *   unmirrored seen from outside: u runs from left to right (around the surface for shapes of
 *   revolution), v from the top (v = 0, the first image row: ivf2 loads images top row first)
 *   to the bottom. Caps and disks use a planar mapping seen from the side their normal points
 *   to; the top cap and Plane are upright seen from above with -Z as up.
 * - Segment counts below 1 are treated as 1.
 */
namespace ivf::geometry {

/**
 * @brief Box with the given half extents.
 * @param halfExtents Half the size along x, y and z.
 * @param segments Subdivisions along x, y and z.
 */
[[nodiscard]] MeshData box(const glm::dvec3 &halfExtents = {1.0, 1.0, 1.0}, const glm::ivec3 &segments = {1, 1, 1});

/**
 * @brief Box with rounded edges and corners.
 * @param halfExtents Half extents of the flat part; the box reaches `halfExtents + radius`.
 * @param radius Rounding radius (0: a plain box).
 * @param slices Subdivisions of each rounded edge (a quarter circle).
 * @param segments Subdivisions of the flat parts along x, y and z.
 */
[[nodiscard]] MeshData roundedBox(const glm::dvec3 &halfExtents = {0.75, 0.75, 0.75}, double radius = 0.25,
                                  int slices = 4, const glm::ivec3 &segments = {1, 1, 1});

/**
 * @brief UV sphere.
 * @param radius Radius.
 * @param slices Subdivisions around the Y axis.
 * @param segments Subdivisions from the top pole to the bottom pole.
 * @param sliceStart Start angle around the Y axis.
 * @param sliceSweep Angle covered around the Y axis.
 * @param segmentStart Start angle measured from +Y (0: the top pole).
 * @param segmentSweep Angle covered from there (pi: down to the bottom pole).
 */
[[nodiscard]] MeshData sphere(double radius = 1.0, int slices = 32, int segments = 16, double sliceStart = 0.0,
                              double sliceSweep = 2.0 * std::numbers::pi, double segmentStart = 0.0,
                              double segmentSweep = std::numbers::pi);

/**
 * @brief Capsule: a cylinder with hemispherical ends, along the Y axis.
 * @param radius Radius of the cylinder and the hemispheres.
 * @param halfLength Half the length of the cylindrical part (the capsule is `2 * (halfLength + radius)` long).
 * @param slices Subdivisions around the Y axis.
 * @param segments Subdivisions along the cylindrical part.
 * @param rings Subdivisions of each hemisphere from pole to equator.
 * @param start Start angle around the Y axis.
 * @param sweep Angle covered around the Y axis.
 */
[[nodiscard]] MeshData capsule(double radius = 1.0, double halfLength = 0.5, int slices = 32, int segments = 4,
                               int rings = 8, double start = 0.0, double sweep = 2.0 * std::numbers::pi);

/**
 * @brief Cylinder along the Y axis, open or with end caps.
 * @param radius Radius.
 * @param halfHeight Half the height (the cylinder spans y = -halfHeight..halfHeight).
 * @param slices Subdivisions around the Y axis.
 * @param segments Subdivisions along the height.
 * @param start Start angle around the Y axis.
 * @param sweep Angle covered around the Y axis.
 * @param capped True to close both ends with disks.
 * @param rings Radial subdivisions of the caps.
 */
[[nodiscard]] MeshData cylinder(double radius = 1.0, double halfHeight = 0.5, int slices = 32, int segments = 8,
                                double start = 0.0, double sweep = 2.0 * std::numbers::pi, bool capped = false,
                                int rings = 4);

/**
 * @brief Cone along the Y axis with its apex at y = halfHeight, open or with a base cap.
 * @param radius Base radius.
 * @param halfHeight Half the height (base at -halfHeight, apex at +halfHeight).
 * @param slices Subdivisions around the Y axis.
 * @param segments Subdivisions from apex to base.
 * @param start Start angle around the Y axis.
 * @param sweep Angle covered around the Y axis.
 * @param capped True to close the base with a disk.
 * @param rings Radial subdivisions of the cap.
 */
[[nodiscard]] MeshData cone(double radius = 1.0, double halfHeight = 0.5, int slices = 32, int segments = 8,
                            double start = 0.0, double sweep = 2.0 * std::numbers::pi, bool capped = false,
                            int rings = 4);

/**
 * @brief Tube (a thick-walled cylinder) along the Y axis, open or with ring-shaped end caps.
 * @param radius Outer radius.
 * @param innerRadius Inner radius.
 * @param halfHeight Half the height.
 * @param slices Subdivisions around the Y axis.
 * @param segments Subdivisions along the height.
 * @param start Start angle around the Y axis.
 * @param sweep Angle covered around the Y axis.
 * @param capped True to close both ends with rings.
 * @param rings Radial subdivisions of the caps.
 */
[[nodiscard]] MeshData tube(double radius = 1.0, double innerRadius = 0.75, double halfHeight = 0.5,
                            int slices = 32, int segments = 8, double start = 0.0,
                            double sweep = 2.0 * std::numbers::pi, bool capped = false, int rings = 1);

/**
 * @brief Flat disk or ring in the XZ plane, facing +Y.
 * @param radius Outer radius.
 * @param innerRadius Inner radius (0: a full disk).
 * @param slices Subdivisions around the Y axis.
 * @param rings Radial subdivisions.
 * @param start Start angle around the Y axis.
 * @param sweep Angle covered around the Y axis.
 */
[[nodiscard]] MeshData disk(double radius = 1.0, double innerRadius = 0.0, int slices = 32, int rings = 4,
                            double start = 0.0, double sweep = 2.0 * std::numbers::pi);

/**
 * @brief Flat rectangle in the XZ plane, facing +Y.
 * @param halfWidth Half the size along x.
 * @param halfDepth Half the size along z.
 * @param xSegments Subdivisions along x.
 * @param zSegments Subdivisions along z.
 */
[[nodiscard]] MeshData plane(double halfWidth = 1.0, double halfDepth = 1.0, int xSegments = 8, int zSegments = 8);

/**
 * @brief Regular dodecahedron with flat faces.
 * @param radius Circumradius (distance from the centre to the corners).
 * @param segments Subdivisions of each pentagon edge.
 * @param rings Subdivisions from the centre of each pentagon to its edges.
 */
[[nodiscard]] MeshData dodecahedron(double radius = 1.0, int segments = 1, int rings = 1);

/**
 * @brief Torus around the Y axis.
 * @param minorRadius Radius of the tube.
 * @param majorRadius Distance from the centre to the middle of the tube.
 * @param slices Subdivisions around the tube.
 * @param segments Subdivisions around the Y axis.
 */
[[nodiscard]] MeshData torus(double minorRadius = 0.25, double majorRadius = 1.0, int slices = 16,
                             int segments = 32);

/**
 * @brief Sphere made by subdividing an icosahedron: evenly sized triangles, good for deforming.
 * @param radius Radius.
 * @param subdivisions Times each triangle is split into four (0: the icosahedron, 20 faces).
 */
[[nodiscard]] MeshData icoSphere(double radius = 1.0, int subdivisions = 3);

/**
 * @brief Surface of revolution: a profile curve turned around the Y axis.
 *
 * Normals point to the right of the profile's direction: list the points from bottom to top for
 * an outward-facing surface.
 * @param profile Points (distance from the Y axis, y), at least two.
 * @param slices Subdivisions around the Y axis.
 * @param start Start angle around the Y axis.
 * @param sweep Angle covered around the Y axis.
 */
[[nodiscard]] MeshData lathe(const std::vector<glm::dvec2> &profile, int slices = 32, double start = 0.0,
                             double sweep = 2.0 * std::numbers::pi);

/**
 * @brief Parametric surface sampled on a grid.
 *
 * `surface(u, v)` is called for u and v in [0, 1]; the texture coordinates are (u, v). Normals
 * are cross(d/du, d/dv) from finite differences, so the surface faces the side that makes
 * (u, v) counter-clockwise.
 * @param surface Point on the surface for (u, v).
 * @param uSegments Subdivisions along u.
 * @param vSegments Subdivisions along v.
 */
[[nodiscard]] MeshData parametric(const std::function<glm::dvec3(double u, double v)> &surface, int uSegments = 32,
                                  int vSegments = 32);

} // namespace ivf::geometry
