#include "test_main.h"

#include <ivf/geometry_builders.h>

#include <cmath>
#include <numbers>

namespace geo = ivf::geometry;
constexpr double Pi = std::numbers::pi;

namespace {

/// Structural checks every builder must pass: consistent arrays, indices in range, unit normals,
/// triangles wound counter-clockwise around their vertex normals.
bool wellFormed(const ivf::MeshData &m, double maxU = 1.0)
{
    bool ok = !m.positions.empty() && !m.indices.empty() && m.normals.size() == m.positions.size() &&
              m.texCoords.size() == m.positions.size();
    for (const auto &n : m.normals)
        ok = ok && std::abs(glm::length(n) - 1.0f) < 1e-4f;
    for (const auto &t : m.texCoords)
        ok = ok && t.x >= -1e-5f && t.x <= maxU + 1e-5f && t.y >= -1e-5f && t.y <= 1.0f + 1e-5f;
    for (const auto &t : m.indices)
    {
        for (int i = 0; i < 3; ++i)
            ok = ok && t[i] < m.positions.size();
        if (!ok)
            break;
        const glm::vec3 g =
            glm::cross(m.positions[t[1]] - m.positions[t[0]], m.positions[t[2]] - m.positions[t[0]]);
        const glm::vec3 n = m.normals[t[0]] + m.normals[t[1]] + m.normals[t[2]];
        ok = ok && glm::dot(g, n) > 0.0f;
    }
    return ok;
}

double area(const ivf::MeshData &m)
{
    double a = 0.0;
    for (const auto &t : m.indices)
        a += 0.5 * glm::length(glm::cross(glm::dvec3(m.positions[t[1]] - m.positions[t[0]]),
                                          glm::dvec3(m.positions[t[2]] - m.positions[t[0]])));
    return a;
}

/// Signed volume (divergence theorem): the enclosed volume for a closed, outward-facing mesh.
double volume(const ivf::MeshData &m)
{
    double v = 0.0;
    for (const auto &t : m.indices)
        v += glm::dot(glm::dvec3(m.positions[t[0]]),
                      glm::cross(glm::dvec3(m.positions[t[1]]), glm::dvec3(m.positions[t[2]])));
    return v / 6.0;
}

glm::vec3 minCorner(const ivf::MeshData &m)
{
    glm::vec3 r(1e30f);
    for (const auto &p : m.positions)
        r = glm::min(r, p);
    return r;
}

glm::vec3 maxCorner(const ivf::MeshData &m)
{
    glm::vec3 r(-1e30f);
    for (const auto &p : m.positions)
        r = glm::max(r, p);
    return r;
}

bool near(const glm::vec3 &a, const glm::vec3 &b, float eps = 1e-5f)
{
    return glm::all(glm::lessThanEqual(glm::abs(a - b), glm::vec3(eps)));
}

/// Relative closeness of a tessellated measure to the exact one.
bool close(double value, double exact, double tolerance)
{
    return std::abs(value - exact) <= tolerance * std::abs(exact);
}

} // namespace

IVF_TEST(box_is_closed_with_its_half_extents)
{
    const auto m = geo::box({1.0, 2.0, 3.0}, {2, 3, 4});
    IVF_CHECK(wellFormed(m));
    IVF_CHECK(near(minCorner(m), {-1, -2, -3}) && near(maxCorner(m), {1, 2, 3}));
    IVF_CHECK(close(area(m), 8.0 * (1 * 2 + 2 * 3 + 1 * 3), 1e-6));
    IVF_CHECK(close(volume(m), 2.0 * 4.0 * 6.0, 1e-6));
    // Faces: (y x z, x x z, x x y) grids of 3x4, 2x4, 2x3 quads, two of each
    IVF_CHECK(m.indices.size() == 2u * 2u * (3 * 4 + 2 * 4 + 2 * 3));
}

IVF_TEST(box_textures_are_upright_seen_from_outside)
{
    const auto m = geo::box({1.0, 1.0, 1.0}, {1, 1, 1});
    for (std::size_t i = 0; i < m.positions.size(); ++i)
    {
        const glm::vec3 &n = m.normals[i];
        const glm::vec3 &p = m.positions[i];
        const glm::vec2 &t = m.texCoords[i];
        // v = 0 is the top of the image (images are loaded top row first)
        if (n.y == 0.0f) // side faces: the image's top at the top
            IVF_CHECK((t.y < 0.5f) == (p.y > 0.0f));
        if (n.z > 0.5f) // front face (+Z): u grows with x
            IVF_CHECK((t.x > 0.5f) == (p.x > 0.0f));
        if (n.x > 0.5f) // right face (+X): seen from +X, right is -Z
            IVF_CHECK((t.x > 0.5f) == (p.z < 0.0f));
        if (n.y > 0.5f) // top face: seen from above, up is -Z
            IVF_CHECK((t.y < 0.5f) == (p.z < 0.0f));
    }
}

IVF_TEST(rounded_box_reaches_extent_plus_radius)
{
    const auto m = geo::roundedBox({0.75, 0.5, 0.25}, 0.25, 8, {2, 2, 2});
    IVF_CHECK(wellFormed(m));
    IVF_CHECK(near(minCorner(m), {-1.0f, -0.75f, -0.5f}) && near(maxCorner(m), {1.0f, 0.75f, 0.5f}));
    // Flat faces + quarter cylinders on the edges + a sphere at the corners
    const double a = 1.5, b = 1.0, c = 0.5, r = 0.25;
    const double exactArea = 2 * (a * b + b * c + a * c) + 2 * Pi * r * (a + b + c) + 4 * Pi * r * r;
    const double exactVolume = a * b * c + 2 * r * (a * b + b * c + a * c) + Pi * r * r * (a + b + c) +
                               4.0 / 3.0 * Pi * r * r * r;
    IVF_CHECK(close(area(m), exactArea, 5e-3));
    IVF_CHECK(close(volume(m), exactVolume, 5e-3));
    IVF_CHECK(wellFormed(geo::roundedBox({1, 1, 1}, 0.0, 4, {1, 1, 1}))); // radius 0: plain box
}

IVF_TEST(sphere_is_closed_and_textured_like_a_globe)
{
    const auto m = geo::sphere(2.0, 64, 32);
    IVF_CHECK(wellFormed(m));
    for (const auto &p : m.positions)
        IVF_CHECK(std::abs(glm::length(p) - 2.0f) < 1e-5f);
    IVF_CHECK(close(area(m), 4 * Pi * 4, 5e-3));
    IVF_CHECK(close(volume(m), 4.0 / 3.0 * Pi * 8, 1e-2));
    for (std::size_t i = 0; i < m.positions.size(); ++i) // v = 0 at the top (first image row), 1 at the bottom
        IVF_CHECK(std::abs(m.texCoords[i].y - (0.5f - std::asin(m.positions[i].y / 2.0f) / float(Pi))) < 1e-4f);
}

IVF_TEST(partial_sphere_starts_at_x_towards_z)
{
    const auto m = geo::sphere(1.0, 8, 4, 0.0, Pi); // half: z >= 0
    IVF_CHECK(wellFormed(m));
    IVF_CHECK(minCorner(m).z > -1e-6f && maxCorner(m).z > 0.99f);
    const auto top = geo::sphere(1.0, 8, 4, 0.0, 2 * Pi, 0.0, Pi / 2); // upper hemisphere
    IVF_CHECK(minCorner(top).y > -1e-6f);
}

IVF_TEST(capsule_dimensions)
{
    const auto m = geo::capsule(0.5, 1.0, 48, 4, 16);
    IVF_CHECK(wellFormed(m));
    IVF_CHECK(near(minCorner(m), {-0.5f, -1.5f, -0.5f}, 1e-4f) && near(maxCorner(m), {0.5f, 1.5f, 0.5f}, 1e-4f));
    IVF_CHECK(close(area(m), 2 * Pi * 0.5 * 2.0 + 4 * Pi * 0.25, 5e-3));
    IVF_CHECK(close(volume(m), Pi * 0.25 * 2.0 + 4.0 / 3.0 * Pi * 0.125, 1e-2));
}

IVF_TEST(cylinders_open_and_capped)
{
    const auto open = geo::cylinder(1.0, 0.5, 64, 2);
    IVF_CHECK(wellFormed(open));
    IVF_CHECK(close(area(open), 2 * Pi * 1.0, 5e-3));
    const auto capped = geo::cylinder(1.0, 0.5, 64, 2, 0.0, 2 * Pi, true, 3);
    IVF_CHECK(wellFormed(capped));
    IVF_CHECK(close(area(capped), 2 * Pi + 2 * Pi, 5e-3));
    IVF_CHECK(close(volume(capped), Pi, 5e-3));
    IVF_CHECK(near(minCorner(capped), {-1, -0.5f, -1}) && near(maxCorner(capped), {1, 0.5f, 1}));
}

IVF_TEST(cone_apex_on_top)
{
    const auto m = geo::cone(1.0, 1.0, 64, 4, 0.0, 2 * Pi, true, 2);
    IVF_CHECK(wellFormed(m));
    IVF_CHECK(std::abs(maxCorner(m).y - 1.0f) < 1e-6f && std::abs(minCorner(m).y + 1.0f) < 1e-6f);
    const double slant = std::sqrt(1.0 + 4.0);
    IVF_CHECK(close(area(m), Pi * slant + Pi, 5e-3));
    IVF_CHECK(close(volume(m), Pi * 2.0 / 3.0, 5e-3));
}

IVF_TEST(tube_has_inner_wall_facing_inwards)
{
    const auto m = geo::tube(1.0, 0.5, 1.0, 64, 2, 0.0, 2 * Pi, true, 2);
    IVF_CHECK(wellFormed(m));
    IVF_CHECK(close(volume(m), Pi * (1.0 - 0.25) * 2.0, 5e-3));
    const auto open = geo::tube(1.0, 0.5, 1.0, 64, 2);
    IVF_CHECK(wellFormed(open));
    IVF_CHECK(close(area(open), 2 * Pi * 2.0 * 1.5, 5e-3));
}

IVF_TEST(disk_and_plane_face_up)
{
    const auto d = geo::disk(1.0, 0.25, 64, 3);
    IVF_CHECK(wellFormed(d));
    IVF_CHECK(close(area(d), Pi * (1.0 - 0.0625), 5e-3));
    for (const auto &n : d.normals)
        IVF_CHECK(n.y > 0.999f);
    const auto p = geo::plane(2.0, 3.0, 4, 6);
    IVF_CHECK(wellFormed(p));
    IVF_CHECK(close(area(p), 24.0, 1e-6));
    IVF_CHECK(p.indices.size() == 2u * 4u * 6u);
    IVF_CHECK(near(minCorner(p), {-2, 0, -3}) && near(maxCorner(p), {2, 0, 3}));
}

IVF_TEST(dodecahedron_is_regular)
{
    for (int s = 1; s <= 2; ++s)
    {
        const auto m = geo::dodecahedron(1.0, s, s);
        IVF_CHECK(wellFormed(m));
        // Edge a = 4 / (sqrt(3) (1 + sqrt(5))) for circumradius 1
        const double a = 4.0 / (std::sqrt(3.0) * (1.0 + std::sqrt(5.0)));
        IVF_CHECK(close(area(m), 3.0 * std::sqrt(25.0 + 10.0 * std::sqrt(5.0)) * a * a, 1e-5));
        IVF_CHECK(close(volume(m), (15.0 + 7.0 * std::sqrt(5.0)) / 4.0 * a * a * a, 1e-5));
        for (const auto &p : m.positions)
            IVF_CHECK(glm::length(p) <= 1.0f + 1e-5f);
    }
}

IVF_TEST(torus_and_icosphere)
{
    const auto t = geo::torus(0.25, 1.0, 32, 96);
    IVF_CHECK(wellFormed(t));
    IVF_CHECK(close(area(t), 4 * Pi * Pi * 0.25 * 1.0, 5e-3));
    IVF_CHECK(close(volume(t), 2 * Pi * Pi * 0.0625 * 1.0, 1e-2));

    const auto ico0 = geo::icoSphere(1.0, 0);
    IVF_CHECK(ico0.indices.size() == 20u);
    const auto ico = geo::icoSphere(1.0, 4);
    IVF_CHECK(wellFormed(ico, 2.0)); // seam copies have u up to 1 + a bit
    IVF_CHECK(ico.indices.size() == 20u * 256u);
    IVF_CHECK(close(volume(ico), 4.0 / 3.0 * Pi, 1e-2));
}

IVF_TEST(lathe_and_parametric)
{
    // A lathe of a straight vertical profile is a cylinder; bottom to top faces outwards.
    const auto l = geo::lathe({{1.0, -0.5}, {1.0, 0.0}, {1.0, 0.5}}, 64);
    IVF_CHECK(wellFormed(l));
    IVF_CHECK(close(area(l), 2 * Pi, 5e-3));
    for (std::size_t i = 0; i < l.positions.size(); ++i)
        IVF_CHECK(glm::dot(l.normals[i], glm::vec3(l.positions[i].x, 0.0f, l.positions[i].z)) > 0.0f);

    // A unit square as a parametric surface in the XZ plane, facing -Y for (u along x, v along z)
    const auto p = geo::parametric([](double u, double v) { return glm::dvec3(u, 0.0, v); }, 4, 4);
    IVF_CHECK(wellFormed(p));
    IVF_CHECK(close(area(p), 1.0, 1e-6));
    IVF_CHECK(p.normals[0].y < -0.999f);
}

IVF_TEST(degenerate_parameters_do_not_crash)
{
    IVF_CHECK(!geo::sphere(1.0, 0, 0).positions.empty());
    IVF_CHECK(!geo::box({1, 1, 1}, {0, -1, 0}).indices.empty());
    IVF_CHECK(geo::lathe({{1.0, 0.0}}).positions.empty());
    IVF_CHECK(geo::cylinder(0.0, 0.0).indices.empty()); // all triangles degenerate
}

IVF_TEST_MAIN()
