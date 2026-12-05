#include "test_main.h"

#include <ivf/geometry_builders.h>
#include <ivfgenerator/generator_mesh.h>

#include <generator/generator.hpp>

#include <cmath>
#include <numbers>

// The optional generator library (IVF2_BUILD_GENERATOR): the converted meshes are in ivf2's axes,
// wound counter-clockwise, and match the shapes of ivf2's own builders.

namespace geo = ivf::geometry;
using ivfgenerator::toMeshData;
constexpr double Pi = std::numbers::pi;

namespace {

/// Non-degenerate triangles wound counter-clockwise around their vertex normals.
bool woundOutwards(const ivf::MeshData &m)
{
    for (const auto &t : m.indices)
    {
        const glm::vec3 e1 = m.positions[t[1]] - m.positions[t[0]];
        const glm::vec3 e2 = m.positions[t[2]] - m.positions[t[0]];
        const glm::vec3 g = glm::cross(e1, e2);
        // generator keeps degenerate triangles at poles; skip them (relative test: with fused
        // multiply-add their cross product is not exactly zero)
        if (glm::length(g) <= 1e-6f * glm::length(e1) * glm::length(e2))
            continue;
        if (glm::dot(g, m.normals[t[0]] + m.normals[t[1]] + m.normals[t[2]]) <= 0.0f)
            return false;
    }
    return true;
}

double area(const ivf::MeshData &m)
{
    double a = 0.0;
    for (const auto &t : m.indices)
        a += 0.5 * glm::length(glm::cross(glm::dvec3(m.positions[t[1]] - m.positions[t[0]]),
                                          glm::dvec3(m.positions[t[2]] - m.positions[t[0]])));
    return a;
}

double volume(const ivf::MeshData &m)
{
    double v = 0.0;
    for (const auto &t : m.indices)
        v += glm::dot(glm::dvec3(m.positions[t[0]]),
                      glm::cross(glm::dvec3(m.positions[t[1]]), glm::dvec3(m.positions[t[2]])));
    return v / 6.0;
}

std::pair<glm::vec3, glm::vec3> bounds(const ivf::MeshData &m)
{
    glm::vec3 lo(1e30f), hi(-1e30f);
    for (const auto &p : m.positions)
    {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    return {lo, hi};
}

/// Same shape: equal bounds, area and enclosed volume (to tessellation accuracy).
bool sameShape(const ivf::MeshData &a, const ivf::MeshData &b, bool closed)
{
    const auto [alo, ahi] = bounds(a);
    const auto [blo, bhi] = bounds(b);
    const bool box = glm::all(glm::lessThan(glm::abs(alo - blo), glm::vec3(1e-3f))) &&
                     glm::all(glm::lessThan(glm::abs(ahi - bhi), glm::vec3(1e-3f)));
    const bool sameArea = std::abs(area(a) - area(b)) < 0.02 * area(b);
    const bool sameVolume = !closed || std::abs(volume(a) - volume(b)) < 0.02 * std::abs(volume(b));
    return box && sameArea && sameVolume;
}

} // namespace

IVF_TEST(conversion_swaps_to_y_up_and_keeps_winding)
{
    const auto m = toMeshData(generator::CylinderMesh(1.0, 2.0, 16, 2)); // along generator's Z
    const auto [lo, hi] = bounds(m);
    IVF_CHECK(std::abs(lo.y + 2.0f) < 1e-5f && std::abs(hi.y - 2.0f) < 1e-5f);
    IVF_CHECK(woundOutwards(m));
    IVF_CHECK(m.normals.size() == m.positions.size() && m.texCoords.size() == m.positions.size());
}

IVF_TEST(generator_meshes_match_the_builders)
{
    IVF_CHECK(sameShape(toMeshData(generator::SphereMesh(1.0, 48, 24)), geo::sphere(1.0, 48, 24), true));
    IVF_CHECK(sameShape(toMeshData(generator::BoxMesh(gml::dvec3(1.0, 3.0, 2.0), gml::ivec3(2, 3, 4))),
                        geo::box({1.0, 2.0, 3.0}, {2, 4, 3}), true));
    IVF_CHECK(sameShape(toMeshData(generator::RoundedBoxMesh(0.25, gml::dvec3(0.75, 0.5, 0.25), 8, gml::ivec3(1, 1, 1))),
                        geo::roundedBox({0.75, 0.25, 0.5}, 0.25, 8), true));
    IVF_CHECK(sameShape(toMeshData(generator::CapsuleMesh(0.5, 1.0, 48, 4, 16)), geo::capsule(0.5, 1.0, 48, 4, 16),
                        true));
    IVF_CHECK(sameShape(toMeshData(generator::CylinderMesh(1.0, 0.5, 48, 4)), geo::cylinder(1.0, 0.5, 48, 4), false));
    IVF_CHECK(sameShape(toMeshData(generator::CappedCylinderMesh(1.0, 0.5, 48, 4, 2)),
                        geo::cylinder(1.0, 0.5, 48, 4, 0.0, 2 * Pi, true, 2), true));
    IVF_CHECK(sameShape(toMeshData(generator::ConeMesh(1.0, 0.5, 48, 4)), geo::cone(1.0, 0.5, 48, 4), false));
    IVF_CHECK(sameShape(toMeshData(generator::CappedConeMesh(1.0, 0.5, 48, 4, 2)),
                        geo::cone(1.0, 0.5, 48, 4, 0.0, 2 * Pi, true, 2), true));
    IVF_CHECK(sameShape(toMeshData(generator::TubeMesh(1.0, 0.75, 1.0, 48, 4)), geo::tube(1.0, 0.75, 1.0, 48, 4),
                        false));
    IVF_CHECK(sameShape(toMeshData(generator::CappedTubeMesh(1.0, 0.75, 0.5, 48, 4, 1)),
                        geo::tube(1.0, 0.75, 0.5, 48, 4, 0.0, 2 * Pi, true, 1), true));
    IVF_CHECK(sameShape(toMeshData(generator::DiskMesh(1.0, 0.25, 48, 2)), geo::disk(1.0, 0.25, 48, 2), false));
    IVF_CHECK(sameShape(toMeshData(generator::PlaneMesh(gml::dvec2(2.0, 3.0), gml::ivec2(4, 6))),
                        geo::plane(2.0, 3.0, 4, 6), false));
    IVF_CHECK(sameShape(toMeshData(generator::DodecahedronMesh(1.0, 2, 2)), geo::dodecahedron(1.0, 2, 2), true));
    IVF_CHECK(sameShape(toMeshData(generator::TorusMesh(0.25, 1.0, 24, 48)), geo::torus(0.25, 1.0, 24, 48), true));
}

IVF_TEST(partial_sweeps_cover_the_same_side)
{
    // start/sweep are measured from +X towards +Z in both
    IVF_CHECK(sameShape(toMeshData(generator::SphereMesh(1.0, 24, 12, 0.0, Pi)), geo::sphere(1.0, 24, 12, 0.0, Pi),
                        false));
    IVF_CHECK(sameShape(toMeshData(generator::CylinderMesh(1.0, 0.5, 24, 1, Pi / 4, Pi / 2)),
                        geo::cylinder(1.0, 0.5, 24, 1, Pi / 4, Pi / 2), false));
}

IVF_TEST(generator_mesh_node_is_built)
{
    auto node = ivfgenerator::GeneratorMesh::create(generator::TorusKnotMesh(2, 3, 8, 64));
    IVF_CHECK(node->meshes().size() == 1);
}

IVF_TEST_MAIN()
