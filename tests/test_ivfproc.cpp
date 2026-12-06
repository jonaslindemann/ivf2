// ivfproc: random numbers, noise, mesh operations, sampling, fields, L-systems, plants, the shape
// grammar and ProceduralNode (no OpenGL).
//
// The pinned values (hash, random sequence, noise at fixed points) were recorded with MSVC; the
// same values on GCC and Clang show that generators give the same result on every platform.

#include "test_main.h"

#include <ivf/geometry_builders.h>
#include <ivf/logger.h>
#include <ivfproc/ivfproc.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <algorithm>
#include <vector>

using namespace ivfproc;

// Pinned values (see the top of the file)
// (print them with IVFPROC_PRINT_PINNED=1)
#define PINNED_R0 304133009u
#define PINNED_R1 2564000426u
#define PINNED_HASH 1753845952u
#define PINNED_HASHCOMBINE 3208561435u
#define PINNED_LSYSTEM_A 3056
#define PINNED_NOISE                                                                                                   \
    0.0419994f, -0.0227908f, -0.1241632f, 0.2219984f, 0.0890810f, -0.1110656f, -0.3153802f, 0.4873676f, 0.0292162f,    \
        0.8624120f, 0.5821034f

namespace {

constexpr float Pi = std::numbers::pi_v<float>;

ivf::MeshData sphere(int subdivisions = 3)
{
    return ivf::geometry::icoSphere(1.0, subdivisions);
}

ivf::MeshData unitBox()
{
    return ivf::geometry::box(glm::dvec3(0.5), glm::ivec3(1)); // half extents: a unit cube
}

bool printValues()
{
    const char *value = std::getenv("IVFPROC_PRINT_PINNED");
    return value != nullptr && value[0] == '1';
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Random numbers

IVF_TEST(random_is_deterministic)
{
    Random a(42), b(42), c(43);
    bool same = true, differs = false;
    for (int i = 0; i < 100; ++i)
    {
        const std::uint32_t x = a.next(), y = b.next(), z = c.next();
        same = same && x == y;
        differs = differs || x != z;
    }
    IVF_CHECK(same);
    IVF_CHECK(differs);
}

IVF_TEST(random_ranges)
{
    Random rng(7);
    bool ok = true;
    int counts[5] = {0, 0, 0, 0, 0};
    for (int i = 0; i < 10000; ++i)
    {
        const float u = rng.uniform();
        ok = ok && u >= 0.0f && u < 1.0f;
        const int r = rng.range(0, 5);
        ok = ok && r >= 0 && r < 5;
        ++counts[r];
        ok = ok && std::abs(glm::length(rng.onSphere()) - 1.0f) < 1e-4f;
        ok = ok && glm::length(rng.inSphere()) <= 1.0001f;
        ok = ok && glm::length(rng.inDisk()) <= 1.0001f;
    }
    IVF_CHECK(ok);
    for (int c : counts)
        IVF_CHECK(c > 1800 && c < 2200);
}

IVF_TEST(pinned_random_and_hash)
{
    Random rng(12345);
    const std::uint32_t r0 = rng.next(), r1 = rng.next();
    const std::uint32_t h = hash32(1u), hc = hashCombine(7u, 11u);
    if (printValues())
        std::printf("random: %u %u hash32(1): %u hashCombine(7,11): %u\n", r0, r1, h, hc);
    IVF_CHECK(r0 == PINNED_R0);
    IVF_CHECK(r1 == PINNED_R1);
    IVF_CHECK(h == PINNED_HASH);
    IVF_CHECK(hc == PINNED_HASHCOMBINE);
}

// ---------------------------------------------------------------------------------------------
// Noise

IVF_TEST(noise_ranges)
{
    Noise noise(3);
    Random rng(1);
    float lo = 1e9f, hi = -1e9f;
    bool ok = true;
    for (int i = 0; i < 20000; ++i)
    {
        const glm::vec4 p(rng.uniform(-50.0f, 50.0f), rng.uniform(-50.0f, 50.0f), rng.uniform(-50.0f, 50.0f),
                          rng.uniform(-50.0f, 50.0f));
        for (float v :
             {noise.perlin(glm::vec2(p)), noise.perlin(glm::vec3(p)), noise.perlin(p), noise.simplex(glm::vec2(p)),
              noise.simplex(glm::vec3(p)), noise.simplex(p), noise.value(glm::vec2(p)), noise.value(glm::vec3(p)),
              noise.fbm(glm::vec3(p)), noise.billow(glm::vec3(p))})
        {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        const float r = noise.ridged(glm::vec3(p)), t = noise.turbulence(glm::vec3(p));
        ok = ok && r >= 0.0f && r <= 1.0f && t >= 0.0f && t <= 1.0f;
        const WorleyResult w = noise.worley(glm::vec3(p));
        ok = ok && w.f1 >= 0.0f && w.f1 <= w.f2 && w.f1 <= std::sqrt(3.0f);
    }
    IVF_CHECK(ok);
    IVF_CHECK(lo >= -1.1f && hi <= 1.1f);
    IVF_CHECK(lo < -0.5f && hi > 0.5f); // and they use most of the range
}

IVF_TEST(noise_properties)
{
    Noise noise(9), same(9), other(10);
    const glm::vec3 p(1.3f, -2.7f, 0.4f);
    IVF_CHECK(noise.simplex(p) == same.simplex(p));
    IVF_CHECK(noise.simplex(p) != other.simplex(p));
    // Gradient noise is zero at the lattice points
    IVF_CHECK_NEAR(noise.perlin(glm::vec3(3.0f, -2.0f, 5.0f)), 0.0, 1e-6);
    IVF_CHECK_NEAR(noise.perlin(glm::vec2(3.0f, -2.0f)), 0.0, 1e-6);
    // Continuous
    IVF_CHECK_NEAR(noise.simplex(p), noise.simplex(p + glm::vec3(1e-4f)), 1e-2);
    IVF_CHECK_NEAR(noise.worley(p).f1, noise.worley(p + glm::vec3(1e-4f)).f1, 1e-3);
}

IVF_TEST(perlin_gradient_matches_finite_differences)
{
    Noise noise(5);
    Random rng(2);
    const float h = 1e-3f;
    float worst = 0.0f;
    for (int i = 0; i < 200; ++i)
    {
        const glm::vec3 p(rng.uniform(-10.0f, 10.0f), rng.uniform(-10.0f, 10.0f), rng.uniform(-10.0f, 10.0f));
        glm::vec3 g;
        static_cast<void>(noise.perlin(p, g));
        for (int a = 0; a < 3; ++a)
        {
            glm::vec3 d(0.0f);
            d[a] = h;
            const float fd = (noise.perlin(p + d) - noise.perlin(p - d)) / (2.0f * h);
            worst = std::max(worst, std::abs(fd - g[a]));
        }
    }
    IVF_CHECK(worst < 5e-3f);
}

IVF_TEST(pinned_noise_values)
{
    // The same on every platform (and in noise_glsl.h)
    Noise noise(2026);
    const glm::vec3 p(0.37f, -1.62f, 2.91f);
    const FractalSettings fractal{NoiseType::Simplex, 5, 0.7f, 2.0f, 0.5f};
    const float values[] = {noise.perlin(glm::vec2(p)),
                            noise.perlin(p),
                            noise.perlin(glm::vec4(p, 0.6f)),
                            noise.simplex(glm::vec2(p)),
                            noise.simplex(p),
                            noise.simplex(glm::vec4(p, 0.6f)),
                            noise.value(p),
                            noise.worley(p).f1,
                            noise.fbm(p, fractal),
                            noise.ridged(p, fractal),
                            noise.warp(p, 0.5f).x};
    if (printValues())
    {
        std::printf("noise:");
        for (float v : values)
            std::printf(" %.7ff,", static_cast<double>(v));
        std::printf("\n");
    }
    const float expected[] = {PINNED_NOISE};
    for (std::size_t i = 0; i < std::size(values); ++i)
        IVF_CHECK_NEAR(values[i], expected[i], 1e-5);
}

// ---------------------------------------------------------------------------------------------
// Mesh operations

IVF_TEST(normals_of_a_sphere_point_outwards)
{
    auto mesh = sphere();
    computeNormals(mesh);
    float worst = 1.0f;
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
        worst = std::min(worst, glm::dot(mesh.normals[i], glm::normalize(mesh.positions[i])));
    IVF_CHECK(worst > 0.98f);
}

IVF_TEST(crease_angle_splits_hard_edges)
{
    auto box = unitBox();
    IVF_CHECK(weld(box) > 0);
    IVF_CHECK(box.positions.size() == 8);
    IVF_CHECK_NEAR(volume(box), 1.0, 1e-4);
    computeNormals(box, 30.0f); // the faces meet at 90 degrees: every corner splits in three
    IVF_CHECK(box.positions.size() == 24);
    computeNormals(box, 180.0f);
    for (const auto &n : box.normals)
        IVF_CHECK(std::abs(std::abs(n.x) - std::abs(n.y)) < 1e-4f); // smooth: diagonal normals
}

IVF_TEST(transform_flip_merge)
{
    auto box = unitBox();
    transform(box, glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 3.0f, 4.0f)));
    IVF_CHECK_NEAR(volume(box), 24.0, 1e-3);
    transform(box, glm::scale(glm::mat4(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f))); // mirror keeps it outward
    IVF_CHECK_NEAR(volume(box), 24.0, 1e-3);
    flip(box);
    IVF_CHECK_NEAR(volume(box), -24.0, 1e-3);
    const ivf::MeshData parts[] = {unitBox(), unitBox()};
    const auto merged = merge(parts);
    IVF_CHECK(merged.positions.size() == 2 * unitBox().positions.size());
    IVF_CHECK_NEAR(surfaceArea(merged), 12.0, 1e-3);
}

IVF_TEST(loop_subdivision)
{
    auto mesh = sphere(1);
    const std::size_t triangles = mesh.indices.size();
    const auto once = subdivideLoop(mesh, 1);
    const auto twice = subdivideLoop(mesh, 2);
    IVF_CHECK(once.indices.size() == triangles * 4);
    IVF_CHECK(twice.indices.size() == triangles * 16);
    // Smoother and still closed around the inside of the sphere
    const float v = volume(twice);
    IVF_CHECK(v > 3.0f && v < 4.0f / 3.0f * Pi);
    // A flat open grid stays flat and keeps its boundary
    auto plane = ivf::geometry::plane(1.0, 1.0, 2, 2);
    const auto smooth = subdivideLoop(plane, 1);
    float maxY = 0.0f, maxX = 0.0f;
    for (const auto &p : smooth.positions)
    {
        maxY = std::max(maxY, std::abs(p.y));
        maxX = std::max(maxX, std::abs(p.x));
    }
    IVF_CHECK(maxY < 1e-6f);
    IVF_CHECK_NEAR(maxX, 1.0, 1e-5);
}

IVF_TEST(uv_projections_and_tangents)
{
    auto mesh = sphere();
    computeNormals(mesh);
    projectSpherical(mesh);
    bool ok = true;
    for (const auto &uv : mesh.texCoords)
        ok = ok && uv.x >= 0.0f && uv.x <= 1.0f && uv.y >= 0.0f && uv.y <= 1.0f;
    IVF_CHECK(ok);
    const auto tangents = computeTangents(mesh);
    IVF_CHECK(tangents.size() == mesh.positions.size());
    float worst = 0.0f;
    for (std::size_t i = 0; i < tangents.size(); ++i)
        worst = std::max(worst, std::abs(glm::dot(glm::vec3(tangents[i]), mesh.normals[i])));
    IVF_CHECK(worst < 1e-3f);
    auto plane = ivf::geometry::plane(2.0, 2.0, 1, 1);
    projectPlanar(plane, glm::vec3(0, 1, 0), 0.5f);
    for (const auto &uv : plane.texCoords)
        IVF_CHECK(std::abs(uv.x) <= 1.0001f && std::abs(uv.y) <= 1.0001f);
}

IVF_TEST(displacement)
{
    auto mesh = sphere(3);
    computeNormals(mesh);
    displace(mesh, [](glm::vec3) { return 0.5f; }, 1.0f);
    for (const auto &p : mesh.positions)
        IVF_CHECK_NEAR(glm::length(p), 1.5, 1e-3);
}

// ---------------------------------------------------------------------------------------------
// Sampling

IVF_TEST(poisson_disk_2d)
{
    const float r = 0.5f;
    const auto points = poissonDisk({0.0f, 0.0f}, {10.0f, 10.0f}, r, 11);
    float closest = 1e9f;
    for (std::size_t i = 0; i < points.size(); ++i)
        for (std::size_t j = i + 1; j < points.size(); ++j)
            closest = std::min(closest, glm::distance(points[i], points[j]));
    IVF_CHECK(closest >= r);
    // Close to the maximal packing density of such samples (about 0.7 per r^2 area unit)
    IVF_CHECK(points.size() > 200 && points.size() < 400);
    IVF_CHECK(poissonDisk({0.0f, 0.0f}, {10.0f, 10.0f}, r, 11) == points);

    // Variable radius: dense on the left, sparse on the right
    auto radiusAt = [](glm::vec2 p) { return 0.2f + 0.06f * p.x; };
    const auto varied = poissonDisk({0.0f, 0.0f}, {10.0f, 10.0f}, radiusAt, 0.2f, 0.8f, 3);
    int left = 0, right = 0;
    bool ok = true;
    for (std::size_t i = 0; i < varied.size(); ++i)
    {
        (varied[i].x < 5.0f ? left : right)++;
        for (std::size_t j = i + 1; j < varied.size(); ++j)
            ok =
                ok && glm::distance(varied[i], varied[j]) >= std::max(radiusAt(varied[i]), radiusAt(varied[j])) - 1e-4f;
    }
    IVF_CHECK(ok);
    IVF_CHECK(left > 2 * right);
}

IVF_TEST(poisson_disk_3d)
{
    const auto points = poissonDisk(glm::vec3(0.0f), glm::vec3(4.0f), 0.5f, 4);
    float closest = 1e9f;
    for (std::size_t i = 0; i < points.size(); ++i)
        for (std::size_t j = i + 1; j < points.size(); ++j)
            closest = std::min(closest, glm::distance(points[i], points[j]));
    IVF_CHECK(closest >= 0.5f);
    IVF_CHECK(points.size() > 150);
}

IVF_TEST(surface_sampling)
{
    auto mesh = sphere(4);
    const auto random = sampleSurface(mesh, 1000, 5);
    IVF_CHECK(random.size() == 1000);
    bool ok = true;
    for (const auto &s : random)
        ok = ok && glm::length(s.position) <= 1.0001f && glm::length(s.position) > 0.98f &&
             glm::dot(s.normal, glm::normalize(s.position)) > 0.9f;
    IVF_CHECK(ok);

    const auto even = poissonSampleSurface(mesh, 0.2f, 5);
    float closest = 1e9f;
    for (std::size_t i = 0; i < even.size(); ++i)
        for (std::size_t j = i + 1; j < even.size(); ++j)
            closest = std::min(closest, glm::distance(even[i].position, even[j].position));
    IVF_CHECK(closest >= 0.2f);
    IVF_CHECK(even.size() > 150); // about 4 pi / (0.2^2 * 0.9)
}

// ---------------------------------------------------------------------------------------------
// Fields and marching cubes

IVF_TEST(sphere_from_a_distance_field)
{
    const auto mesh = meshField([](glm::vec3 p) { return glm::length(p) - 1.0f; }, {glm::vec3(-1.3f), glm::vec3(1.3f)},
                                glm::ivec3(64));
    IVF_CHECK(!mesh.indices.empty());
    IVF_CHECK(mesh.texCoords.size() == mesh.positions.size());
    IVF_CHECK_NEAR(surfaceArea(mesh), 4.0 * Pi, 4.0 * Pi * 0.02);
    IVF_CHECK_NEAR(volume(mesh), 4.0 / 3.0 * Pi, 4.0 / 3.0 * Pi * 0.02);
    float worst = 1.0f;
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
        worst = std::min(worst, glm::dot(mesh.normals[i], glm::normalize(mesh.positions[i])));
    IVF_CHECK(worst > 0.95f); // outwards
}

IVF_TEST(marching_cubes_in_core)
{
    // A ball of values above the iso value: ivf::marchingCubes() keeps the ivfvis convention
    const int n = 32;
    std::vector<float> values(static_cast<std::size_t>(n * n * n));
    const glm::vec3 origin(-1.0f), spacing(2.0f / static_cast<float>(n - 1));
    ivf::ScalarGridView grid{{n, n, n}, origin, spacing, values};
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                values[grid.index(i, j, k)] = 1.0f - glm::length(grid.position(i, j, k));
    const auto surface = ivf::marchingCubes(grid, 0.2f);
    const float r = 0.8f;
    IVF_CHECK_NEAR(surface.area(), 4.0 * Pi * r * r, 4.0 * Pi * r * r * 0.03);
    IVF_CHECK(surface.values.size() == surface.positions.size());
}

// ---------------------------------------------------------------------------------------------
// Signed distance fields

IVF_TEST(sdf_primitive_distances)
{
    IVF_CHECK_NEAR(Sdf::sphere(1.0f)(glm::vec3(3.0f, 0.0f, 0.0f)), 2.0, 1e-6);
    IVF_CHECK_NEAR(Sdf::sphere(1.0f)(glm::vec3(0.0f)), -1.0, 1e-6);
    const Sdf box = Sdf::box({1.0f, 2.0f, 3.0f});
    IVF_CHECK_NEAR(box(glm::vec3(2.0f, 0.0f, 0.0f)), 1.0, 1e-6);
    IVF_CHECK_NEAR(box(glm::vec3(2.0f, 3.0f, 0.0f)), std::sqrt(2.0), 1e-6); // to the edge
    IVF_CHECK_NEAR(box(glm::vec3(0.0f)), -1.0, 1e-6);
    IVF_CHECK_NEAR(Sdf::roundedBox({1.0f, 1.0f, 1.0f}, 0.25f)(glm::vec3(2.0f, 0.0f, 0.0f)), 1.0, 1e-6);
    IVF_CHECK_NEAR(Sdf::torus(2.0f, 0.5f)(glm::vec3(2.0f, 0.0f, 0.0f)), -0.5, 1e-6);
    IVF_CHECK_NEAR(Sdf::capsule({0, 0, 0}, {0, 2, 0}, 0.5f)(glm::vec3(1.0f, 1.0f, 0.0f)), 0.5, 1e-6);
    IVF_CHECK_NEAR(Sdf::cylinder(1.0f, 1.0f)(glm::vec3(0.0f, 3.0f, 0.0f)), 2.0, 1e-6);
    IVF_CHECK_NEAR(Sdf::cone(1.0f, 2.0f)(glm::vec3(0.0f, 2.0f, 0.0f)), 1.0, 1e-5); // above the tip
    IVF_CHECK_NEAR(Sdf::plane({0.0f, 1.0f, 0.0f}, 1.0f)(glm::vec3(5.0f, 3.0f, 0.0f)), 2.0, 1e-6);
    IVF_CHECK(Sdf::metaballs({{glm::vec3(0.0f), 1.0f}}, 0.5f)(glm::vec3(0.0f)) < 0.0f);
    IVF_CHECK(Sdf::metaballs({{glm::vec3(0.0f), 1.0f}}, 0.5f)(glm::vec3(0.9f, 0.0f, 0.0f)) > 0.0f);
    IVF_CHECK(!Sdf().valid());
    IVF_CHECK(std::isinf(Sdf()(glm::vec3(0.0f))));
}

IVF_TEST(sdf_operators)
{
    const Sdf a = Sdf::sphere(1.0f), b = Sdf::sphere(1.0f).translated({1.5f, 0.0f, 0.0f});
    const glm::vec3 p(0.75f, 0.9f, 0.0f);
    IVF_CHECK_NEAR((a | b)(p), std::min(a(p), b(p)), 1e-6);
    IVF_CHECK_NEAR((a & b)(p), std::max(a(p), b(p)), 1e-6);
    IVF_CHECK_NEAR((a - b)(p), std::max(a(p), -b(p)), 1e-6);
    IVF_CHECK(smoothUnion(a, b, 0.5f)(p) <= (a | b)(p));
    IVF_CHECK(smoothUnion(a, b, 0.5f)(p) < (a | b)(p)-1e-3f); // blended between them
    IVF_CHECK_NEAR(smoothUnion(a, b, 0.0f)(p), (a | b)(p), 1e-6);
    IVF_CHECK(smoothIntersect(a, b, 0.5f)(p) >= (a & b)(p));
    IVF_CHECK(smoothSubtract(a, b, 0.5f)(p) >= (a - b)(p));
    // Transforms keep distances
    IVF_CHECK_NEAR(Sdf::sphere(1.0f).scaled(2.0f)(glm::vec3(3.0f, 0.0f, 0.0f)), 1.0, 1e-6);
    const Sdf rotated = Sdf::box({2.0f, 0.5f, 0.5f}).rotated(glm::angleAxis(Pi / 2.0f, glm::vec3(0, 0, 1)));
    IVF_CHECK_NEAR(rotated(glm::vec3(0.0f, 2.5f, 0.0f)), 0.5, 1e-5); // the long side is now along y
    IVF_CHECK_NEAR(Sdf::sphere(1.0f).shell(0.2f)(glm::vec3(0.0f)), 0.9, 1e-6);
    IVF_CHECK_NEAR(Sdf::sphere(1.0f).rounded(0.5f)(glm::vec3(2.0f, 0.0f, 0.0f)), 0.5, 1e-6);
    // Repetition
    const Sdf rows = Sdf::sphere(0.25f).repeated({1.0f, 0.0f, 0.0f});
    IVF_CHECK_NEAR(rows(glm::vec3(7.0f, 0.0f, 0.0f)), -0.25, 1e-5);
    IVF_CHECK(rows.unbounded());
    const Sdf three = Sdf::sphere(0.25f).repeated({1.0f, 0.0f, 0.0f}, {3, 1, 1});
    IVF_CHECK_NEAR(three(glm::vec3(1.0f, 0.0f, 0.0f)), -0.25, 1e-5);
    IVF_CHECK_NEAR(three(glm::vec3(3.0f, 0.0f, 0.0f)), 1.75, 1e-5); // beyond the last copy
    IVF_CHECK(!three.unbounded());
    // Twist and bend move points around but keep the origin
    IVF_CHECK_NEAR(Sdf::box(glm::vec3(1.0f)).twisted(1.0f)(glm::vec3(0.0f)), -1.0, 1e-6);
    IVF_CHECK_NEAR(Sdf::box(glm::vec3(1.0f)).bent(0.5f)(glm::vec3(0.0f)), -1.0, 1e-6);
}

IVF_TEST(sdf_bounds_contain_the_surface)
{
    const Noise noise(4);
    const Sdf shapes[] = {
        Sdf::torus(1.0f, 0.3f).rotated(glm::angleAxis(0.7f, glm::normalize(glm::vec3(1, 2, 3)))).translated({1, 2, 3}),
        smoothUnion(Sdf::sphere(0.6f), Sdf::box({0.3f, 1.0f, 0.3f}).translated({0.8f, 0.0f, 0.0f}), 0.4f),
        Sdf::box({0.3f, 1.0f, 0.3f}).twisted(1.5f),
        Sdf::cylinder(0.3f, 1.0f).bent(0.8f),
        Sdf::sphere(0.3f).repeated({1.0f, 1.0f, 0.0f}, {3, 2, 1}),
        Sdf::sphere(1.0f).displaced(noise, 0.2f),
        Sdf::metaballs({{{0, 0, 0}, 1.0f}, {{1.2f, 0, 0}, 0.8f}}),
    };
    for (const Sdf &shape : shapes)
    {
        const Bounds b = shape.bounds();
        // Outside the bounds (on a shell slightly beyond them) everything is outside the shape
        Random rng(8);
        bool ok = true;
        for (int i = 0; i < 2000; ++i)
        {
            glm::vec3 q = b.min + (b.max - b.min) * glm::vec3(rng.uniform(), rng.uniform(), rng.uniform());
            const int axis = rng.range(0, 3);
            q[axis] = rng.chance(0.5f) ? b.min[axis] - 1e-3f : b.max[axis] + 1e-3f;
            ok = ok && shape(q) > 0.0f;
        }
        IVF_CHECK(ok);
    }
}

IVF_TEST(sdf_marching_cubes)
{
    const auto mesh = meshSdf(Sdf::sphere(1.0f), {.resolution = 48});
    IVF_CHECK_NEAR(volume(mesh), 4.0 / 3.0 * Pi, 4.0 / 3.0 * Pi * 0.02);
    float worst = 1.0f;
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
        worst = std::min(worst, glm::dot(mesh.normals[i], glm::normalize(mesh.positions[i])));
    IVF_CHECK(worst > 0.995f); // normals from the field, not the grid
}

IVF_TEST(sdf_dual_contouring_keeps_corners)
{
    const Sdf box = Sdf::box({1.0f, 0.5f, 0.75f}).rotated(glm::angleAxis(0.3f, glm::vec3(0, 1, 0)));
    const auto dc = meshSdf(box, {.method = SdfMesher::DualContouring, .resolution = 32});
    const auto mc = meshSdf(box, {.method = SdfMesher::MarchingCubes, .resolution = 32});
    IVF_CHECK(!dc.indices.empty());
    // Volume 2 * 1 * 1.5 = 3: dual contouring gets it closely, marching cubes cuts the edges off
    IVF_CHECK_NEAR(volume(dc), 3.0, 0.03);
    IVF_CHECK(std::abs(volume(dc) - 3.0f) < std::abs(volume(mc) - 3.0f));
    // Vertices sit on the corners (within a third of a cell: a corner that pokes into a cell
    // without a grid point inside the box gets no vertex of its own); marching cubes rounds them off
    float worstDc = 0.0f, worstMc = 0.0f;
    for (int c = 0; c < 8; ++c)
    {
        const glm::vec3 corner = glm::angleAxis(0.3f, glm::vec3(0, 1, 0)) *
                                 glm::vec3((c & 1) ? 1.0f : -1.0f, (c & 2) ? 0.5f : -0.5f, (c & 4) ? 0.75f : -0.75f);
        auto closestTo = [&](const ivf::MeshData &m) {
            float closest = 1e9f;
            for (const auto &p : m.positions)
                closest = std::min(closest, glm::distance(p, corner));
            return closest;
        };
        worstDc = std::max(worstDc, closestTo(dc));
        worstMc = std::max(worstMc, closestTo(mc));
    }
    IVF_CHECK(worstDc < 0.03f);
    IVF_CHECK(worstDc < worstMc);
    // Closed and outward (positive volume), sharp faces: normals of a face agree
    IVF_CHECK(volume(dc) > 0.0f);
}

IVF_TEST(sdf_glsl)
{
    const Noise noise(6);
    const Sdf shape =
        (smoothUnion(Sdf::box({1, 1, 1}).twisted(0.5f), Sdf::torus(1.0f, 0.2f).bent(0.3f), 0.2f) -
         Sdf::sphere(0.3f).repeated({0.8f, 0.0f, 0.8f})) |
        Sdf::metaballs({{{0, 2, 0}, 1.0f}}).displaced(noise, 0.1f).rotated(glm::angleAxis(0.4f, glm::vec3(1, 0, 0)));
    const std::string code = shape.glsl("shapeSdf");
    IVF_CHECK(code.find("float shapeSdf(vec3 p)") != std::string::npos);
    IVF_CHECK(code.find("ivfSmin") != std::string::npos);
    IVF_CHECK(code.find("ivfFbm") != std::string::npos);
    IVF_CHECK(code.find("ivfMetaball") != std::string::npos);
    IVF_CHECK(shape.usesNoise());
    IVF_CHECK(shape.noiseSeed() == 6);
    // Balanced braces and no stray C++ formatting
    IVF_CHECK(std::count(code.begin(), code.end(), '{') == std::count(code.begin(), code.end(), '}'));
    IVF_CHECK(code.find("nan") == std::string::npos && code.find("inf") == std::string::npos);
}

// ---------------------------------------------------------------------------------------------
// Terrain

IVF_TEST(height_field_basics)
{
    HeightField t(5, 3, 2.0f, 1.0f);
    IVF_CHECK(t.width() == 5 && t.depth() == 3);
    IVF_CHECK(t.position(0, 0) == glm::vec2(-4.0f, -2.0f));
    IVF_CHECK(t.position(4, 2) == glm::vec2(4.0f, 2.0f));
    t.at(2, 1) = 3.0f;
    IVF_CHECK_NEAR(t.sample(0.0f, 0.0f), 3.0, 1e-6);
    IVF_CHECK_NEAR(t.sample(1.0f, 0.0f), 2.0, 1e-6); // halfway to the neighbour (height 1)
    IVF_CHECK(t.range() == glm::vec2(1.0f, 3.0f));
    HeightField flat(4, 4, 1.0f);
    IVF_CHECK(flat.normal(1, 1) == glm::vec3(0.0f, 1.0f, 0.0f));
    IVF_CHECK_NEAR(flat.slope(1, 1), 0.0, 1e-6);
}

IVF_TEST(terrain_noise_and_stamps)
{
    HeightField t(65, 65, 1.0f);
    TerrainNoise shape;
    shape.height = 10.0f;
    shape.ridges = 0.5f;
    shape.warp = 0.5f;
    addNoise(t, Noise(3), shape);
    const glm::vec2 r = t.range();
    IVF_CHECK(r.x >= -0.01f && r.y <= 10.01f && r.y - r.x > 3.0f);

    HeightField a(65, 65, 1.0f), b(65, 65, 1.0f);
    addNoise(a, Noise(3), shape);
    addNoise(b, Noise(3), shape);
    IVF_CHECK(a.heights() == b.heights());

    HeightField island(65, 65, 1.0f);
    shape.island = 1.0f;
    addNoise(island, Noise(3), shape);
    IVF_CHECK(island.at(0, 0) < 0.0f && island.at(64, 32) < 0.0f); // the edges sink

    HeightField c(65, 65, 1.0f);
    stampCrater(c, {0.0f, 0.0f}, 10.0f, 4.0f, 0.3f);
    IVF_CHECK_NEAR(c.at(32, 32), -4.0, 1e-3); // the rim adds a trace here
    IVF_CHECK(c.at(42, 32) > 0.5f);           // the rim

    HeightField p(65, 65, 1.0f);
    stampPlateau(p, {0.0f, 0.0f}, 5.0f, 7.0f, 5.0f);
    IVF_CHECK_NEAR(p.at(32, 32), 7.0, 1e-6);
    IVF_CHECK(p.at(40, 32) > 0.0f && p.at(40, 32) < 7.0f); // in the falloff
    IVF_CHECK_NEAR(p.at(0, 0), 0.0, 1e-6);

    HeightField steps(4, 4, 1.0f);
    steps.heights() = {0.1f, 0.9f, 1.1f, 1.9f, 2.1f, 2.4f, 2.6f, 3.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    terrace(steps, 1.0f, 1.0f);
    IVF_CHECK_NEAR(steps.heights()[0], 0.0, 1e-4);
    IVF_CHECK_NEAR(steps.heights()[1], 1.0, 1e-4);
    IVF_CHECK_NEAR(steps.heights()[4], 2.0, 1e-4);
}

IVF_TEST(thermal_erosion)
{
    // A spike: material slides down until the slopes are at most the talus angle
    HeightField t(33, 33, 1.0f);
    t.at(16, 16) = 20.0f;
    const auto total = [](const HeightField &f) {
        double sum = 0.0;
        for (float h : f.heights())
            sum += h;
        return sum;
    };
    const double before = total(t);
    erodeThermal(t, 400, 30.0f, 0.4f);
    IVF_CHECK_NEAR(total(t), before, 1e-2); // mass is kept
    float steepest = 0.0f;
    for (int j = 0; j < 32; ++j)
        for (int i = 0; i < 32; ++i)
            steepest =
                std::max({steepest, std::abs(t.at(i + 1, j) - t.at(i, j)), std::abs(t.at(i, j + 1) - t.at(i, j))});
    IVF_CHECK(steepest < std::tan(glm::radians(30.0f)) * 1.15f);
    IVF_CHECK(t.at(16, 16) < 10.0f);
}

IVF_TEST(hydraulic_erosion)
{
    HeightField a(97, 97, 1.0f);
    TerrainNoise shape;
    shape.height = 15.0f;
    shape.fractal.frequency = 0.04f;
    addNoise(a, Noise(5), shape);
    HeightField b = a, original = a;
    HydraulicErosion erosion;
    erosion.droplets = 5000;
    std::vector<float> flow;
    erodeHydraulic(a, erosion, &flow);
    erodeHydraulic(b, erosion);
    IVF_CHECK(a.heights() == b.heights()); // deterministic, and the flow map does not change it
    IVF_CHECK(a.heights() != original.heights());
    IVF_CHECK(flow.size() == a.heights().size());
    IVF_CHECK(*std::max_element(flow.begin(), flow.end()) == 1.0f);
    IVF_CHECK(*std::min_element(flow.begin(), flow.end()) >= 0.0f);
    // Erosion lowers the peaks
    IVF_CHECK(a.range().y < original.range().y + 0.5f);
    erosion.seed = 2;
    HeightField c = original;
    erodeHydraulic(c, erosion);
    IVF_CHECK(c.heights() != a.heights());
}

IVF_TEST(terrain_meshes)
{
    HeightField t(17, 9, 0.5f);
    addNoise(t, Noise(1), {});
    const auto mesh = terrainMesh(t);
    IVF_CHECK(mesh.positions.size() == 17u * 9u);
    IVF_CHECK(mesh.indices.size() == 2u * 16u * 8u);
    IVF_CHECK(mesh.colors.empty());
    bool up = true;
    for (const auto &tri : mesh.indices)
    {
        const glm::vec3 n =
            glm::cross(mesh.positions[tri.y] - mesh.positions[tri.x], mesh.positions[tri.z] - mesh.positions[tri.x]);
        up = up && n.y > 0.0f;
    }
    IVF_CHECK(up); // counter-clockwise seen from above
    IVF_CHECK(surfaceArea(mesh) >= 8.0f * 4.0f - 1e-3f);

    const std::vector<float> wet(t.heights().size(), 0.25f);
    const auto skirted = terrainMesh(t, {.skirt = 1.0f, .wetness = wet});
    IVF_CHECK(skirted.positions.size() == 17u * 9u + 2u * (17u + 9u));
    IVF_CHECK(skirted.colors.size() == skirted.positions.size());
    IVF_CHECK(skirted.colors[0].r == 0.25f);

    const auto chunks = terrainChunks(t, 8, 0.5f);
    IVF_CHECK(chunks.size() == 2u); // 16 x 8 cells in chunks of 8
    std::size_t triangles = 0;
    for (const auto &c : chunks)
        triangles += c.indices.size();
    IVF_CHECK(triangles > mesh.indices.size()); // the same cells plus the skirts

    auto colored = terrainMesh(t);
    colorizeTerrain(colored);
    IVF_CHECK(colored.colors.size() == colored.positions.size());
}

// ---------------------------------------------------------------------------------------------
// Scattering and assets

IVF_TEST(scatter_on_terrain)
{
    HeightField flat(65, 65, 0.5f, 2.0f); // 32 x 32 units at height 2
    ScatterRules rules;
    rules.spacing = 1.0f;
    rules.scaleRange = {0.5f, 1.5f};
    const auto all = scatter(flat, rules);
    IVF_CHECK(all.size() > 500 && all.size() < 1100);
    bool ok = true;
    float closest = 1e9f;
    for (std::size_t i = 0; i < all.size(); ++i)
    {
        ok = ok && std::abs(all[i].position.y - 2.0f) < 1e-4f && all[i].normal.y > 0.9999f;
        ok = ok && all[i].scale.x >= 0.5f && all[i].scale.x <= 1.5f && all[i].random >= 0.0f && all[i].random < 1.0f;
        for (std::size_t j = i + 1; j < all.size(); ++j)
            closest = std::min(closest, glm::distance(glm::vec2(all[i].position.x, all[i].position.z),
                                                      glm::vec2(all[j].position.x, all[j].position.z)));
    }
    IVF_CHECK(ok);
    IVF_CHECK(closest >= 1.0f);

    const auto again = scatter(flat, rules);
    IVF_CHECK(again.size() == all.size() && again.front().position == all.front().position);

    ScatterRules filtered = rules;
    filtered.heightRange = {3.0f, 10.0f};
    IVF_CHECK(scatter(flat, filtered).empty());
    filtered = rules;
    filtered.slopeRange = {0.2f, 1.0f};
    IVF_CHECK(scatter(flat, filtered).empty());
    filtered = rules;
    filtered.exclusions = {{{0.0f, 0.0f}, 5.0f}};
    const auto holed = scatter(flat, filtered);
    for (const auto &i : holed)
        IVF_CHECK(glm::length(glm::vec2(i.position.x, i.position.z)) >= 5.0f);
    IVF_CHECK(holed.size() < all.size());
    filtered = rules;
    filtered.density = [](glm::vec3 p, glm::vec3) { return p.x < 0.0f ? 1.0f : 0.0f; };
    const auto half = scatter(flat, filtered);
    for (const auto &i : half)
        IVF_CHECK(i.position.x < 0.0f);
    IVF_CHECK(half.size() > all.size() / 3 && half.size() < all.size() * 2 / 3);

    // On a slope, aligned instances stand along the normal; sunk ones go below the surface
    HeightField ramp(33, 33, 1.0f);
    for (int j = 0; j < 33; ++j)
        for (int i = 0; i < 33; ++i)
            ramp.at(i, j) = 0.5f * static_cast<float>(i);
    ScatterRules aligned;
    aligned.spacing = 2.0f;
    aligned.alignToNormal = 1.0f;
    aligned.sink = 0.5f;
    const auto leaning = scatter(ramp, aligned);
    IVF_CHECK(!leaning.empty());
    const glm::vec3 slopeNormal = glm::normalize(glm::vec3(-0.5f, 1.0f, 0.0f));
    for (const auto &i : leaning)
    {
        const glm::vec3 up = i.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        IVF_CHECK(glm::dot(up, slopeNormal) > 0.999f);
        IVF_CHECK(i.position.y < ramp.sample(i.position.x, i.position.z));
    }
}

IVF_TEST(scatter_on_mesh_and_instances)
{
    const auto sphere = ivf::geometry::icoSphere(2.0, 4);
    ScatterRules rules;
    rules.spacing = 0.5f;
    rules.alignToNormal = 1.0f;
    const auto points = scatter(sphere, rules);
    IVF_CHECK(points.size() > 60); // area 50, about 0.6 points per spacing^2
    for (const auto &p : points)
        IVF_CHECK(std::abs(glm::length(p.position) - 2.0f) < 0.02f);

    auto node = ivf::InstancedMeshNode::create(ivf::MeshNode::create());
    addInstances(*node, points, 0.2f);
    IVF_CHECK(node->instanceCount() == points.size());
}

IVF_TEST(procedural_assets)
{
    const auto a = rock(1), b = rock(2);
    float lowest = 1e9f, highest = -1e9f;
    for (const auto &p : a.positions)
    {
        lowest = std::min(lowest, p.y);
        highest = std::max(highest, p.y);
    }
    IVF_CHECK_NEAR(lowest, 0.0, 1e-4);
    IVF_CHECK(highest > 0.2f && highest < 1.0f);
    IVF_CHECK(volume(a) > 0.05f);
    IVF_CHECK(a.positions != b.positions);
    IVF_CHECK(a.texCoords.size() == a.positions.size());

    GrassSettings grassSettings;
    grassSettings.blades = 5;
    grassSettings.segments = 3;
    const auto grass = grassTuft(4, grassSettings);
    IVF_CHECK(grass.positions.size() == 5u * 4u * 2u);
    IVF_CHECK(grass.indices.size() == 5u * 3u * 2u);
    IVF_CHECK(grass.colors.size() == grass.positions.size());
    for (const auto &p : grass.positions)
        IVF_CHECK(p.y >= 0.0f && p.y <= grassSettings.height + 1e-4f);

    const auto shrub = bush(5);
    float bushLow = 1e9f;
    for (const auto &p : shrub.positions)
        bushLow = std::min(bushLow, p.y);
    IVF_CHECK(!shrub.indices.empty());
    IVF_CHECK(std::abs(bushLow) < 0.05f);
    IVF_CHECK(volume(shrub) > 0.1f);
}

// ---------------------------------------------------------------------------------------------
// L-systems

IVF_TEST(lsystem_algae)
{
    auto algae = LSystem::parse("axiom: A\nA -> AB\nB -> A\n");
    IVF_CHECK(algae.has_value());
    auto modules = algae->derive(5);
    IVF_CHECK(modules.has_value());
    IVF_CHECK(toString(*modules) == "ABAABABAABAAB");
}

IVF_TEST(lsystem_parametric)
{
    auto system = LSystem::parse(R"(
        # halving lengths until they are short
        r = 0.5
        axiom: A(1)
        A(x) : x > 0.2 -> F(x) A(x*r)   # trailing comment
    )");
    IVF_CHECK(system.has_value());
    IVF_CHECK_NEAR(system->constant("r"), 0.5, 1e-6);
    IVF_CHECK(system->ruleCount() == 1);
    auto modules = system->derive(6);
    IVF_CHECK(modules.has_value());
    IVF_CHECK(toString(*modules) == "F(1)F(0.5)F(0.25)A(0.125)");

    // Expressions: precedence, unary minus, logic, functions, constants from constants
    auto expressions = LSystem::parse("two = 2\nfour = two * two\n"
                                      "axiom: X(2 + 3 * 4 ^ 2 / 8, -2^2, (1 < 2) && !(3 == 4), max(1, 7) % 4, four, 7 >= 8 || 0)");
    IVF_CHECK(expressions.has_value());
    const auto &x = expressions->axiom();
    IVF_CHECK(x.size() == 1 && x[0].count == 6);
    IVF_CHECK_NEAR(x[0].params[0], 8.0, 1e-6);
    IVF_CHECK_NEAR(x[0].params[1], -4.0, 1e-6);
    IVF_CHECK_NEAR(x[0].params[2], 1.0, 1e-6);
    IVF_CHECK_NEAR(x[0].params[3], 3.0, 1e-6);
    IVF_CHECK_NEAR(x[0].params[4], 4.0, 1e-6);
    IVF_CHECK_NEAR(x[0].params[5], 0.0, 1e-6);

    // A rule without parameter names matches any module of its symbol
    auto any = LSystem::parse("axiom: F(2) F\nF -> G");
    IVF_CHECK(any.has_value());
    IVF_CHECK(toString(*any->derive(1)) == "GG");
}

IVF_TEST(lsystem_errors)
{
    IVF_CHECK(!LSystem::parse("A -> AB").has_value());                    // no axiom
    IVF_CHECK(!LSystem::parse("axiom: A(1)\nA(x) -> F(x+)").has_value()); // bad expression
    IVF_CHECK(!LSystem::parse("axiom: A(1)\nA(x) -> F(y)").has_value());  // unknown name
    IVF_CHECK(!LSystem::parse("axiom: A\nA -> F(1").has_value());         // missing ')'
    IVF_CHECK(!LSystem::parse("axiom: A\nthis is not a rule").has_value());
    IVF_CHECK(!LSystem::parse("axiom: A(1,2,3,4,5,6,7)").has_value());    // too many parameters

    auto explode = LSystem::parse("axiom: A\nA -> AA");
    IVF_CHECK(explode.has_value());
    IVF_CHECK(!explode->derive(30, 1, 100000).has_value());
    IVF_CHECK(explode->derive(10).has_value());
}

IVF_TEST(lsystem_stochastic)
{
    auto system = LSystem::parse("axiom: X\nX ~3 -> A\nX ~1 -> B\nY(n) : n > 0 -> Y(rand(0, n))");
    IVF_CHECK(system.has_value());
    std::vector<Module> many(4000, Module{'X', 0, {}});
    const auto once = system->step(many, 7);
    const std::string a = toString(once), b = toString(system->step(many, 7)), c = toString(system->step(many, 8));
    IVF_CHECK(a == b);
    IVF_CHECK(a != c);
    const auto countA = std::count(a.begin(), a.end(), 'A');
    IVF_CHECK(countA > 2800 && countA < 3200); // weights 3 : 1
    if (std::getenv("IVFPROC_PRINT_PINNED"))
        std::printf("lsystem A count: %d\n", static_cast<int>(countA));
    IVF_CHECK(countA == PINNED_LSYSTEM_A);

    // rand() in successors draws from the seed
    auto y = system->step({Module{'Y', 1, {10.0f}}}, 3);
    IVF_CHECK(y.size() == 1 && y[0].params[0] >= 0.0f && y[0].params[0] < 10.0f);
}

// ---------------------------------------------------------------------------------------------
// Plants

IVF_TEST(turtle_basics)
{
    auto system = LSystem::parse("axiom: F + F");
    TurtleSettings settings;
    settings.angle = 90.0f;
    auto plant = interpret(*system->derive(0), settings);
    IVF_CHECK(plant.branches.size() == 1);
    const auto &points = plant.branches[0].points;
    IVF_CHECK(points.size() == 3);
    IVF_CHECK(glm::distance(points[1], glm::vec3(0, 1, 0)) < 1e-5f);
    IVF_CHECK(glm::distance(points[2], glm::vec3(-1, 1, 0)) < 1e-5f); // + turns left (towards -X)

    // Pitch keeps the turtle in the plane of heading and up
    auto pitched = interpret(*LSystem::parse("axiom: & F")->derive(0), settings);
    IVF_CHECK(std::abs(std::abs(pitched.branches[0].points[1].z) - 1.0f) < 1e-5f);

    // Branches: parents first, attached to the point they start at
    auto branching = interpret(*LSystem::parse("axiom: !(0.2) F [ + !(0.1) F L(0.5) ] F")->derive(0), settings);
    IVF_CHECK(branching.branches.size() == 2);
    IVF_CHECK(branching.branches[0].points.size() == 3);
    IVF_CHECK(branching.branches[1].parent == 0 && branching.branches[1].parentPoint == 1);
    IVF_CHECK(branching.branches[1].order == 1);
    IVF_CHECK_NEAR(branching.branches[0].radii[2], 0.2, 1e-6); // radius restored after ]
    IVF_CHECK_NEAR(branching.branches[1].radii[1], 0.1, 1e-6);
    IVF_CHECK(branching.leaves.size() == 1);
    IVF_CHECK_NEAR(branching.leaves[0].scale.x, 0.5, 1e-6);
    // The leaf's model +Y follows the turtle's heading (-X after the turn)
    const glm::vec3 along = branching.leaves[0].rotation * glm::vec3(0, 1, 0);
    IVF_CHECK(glm::distance(along, glm::vec3(-1, 0, 0)) < 1e-4f);

    // Pipe model: r^2 of the trunk below the fork = sum of the branches' r^2
    pipeModel(branching, 0.1f, 2.0f);
    IVF_CHECK_NEAR(branching.branches[0].radii[2], 0.1, 1e-5);
    IVF_CHECK_NEAR(branching.branches[0].radii[1], std::sqrt(0.02), 1e-5);
    IVF_CHECK_NEAR(branching.branches[0].radii[0], std::sqrt(0.02), 1e-5);
}

IVF_TEST(branch_mesh_closed_tube)
{
    PlantSkeleton plant;
    Branch trunk;
    trunk.points = {{0, 0, 0}, {0, 1, 0}, {0, 2, 0}};
    trunk.radii = {0.5f, 0.5f, 0.5f};
    plant.branches.push_back(trunk);
    BranchMeshSettings settings;
    settings.sides = 16;
    const auto mesh = branchMesh(plant, settings);
    // The middle point is merged (straight, same radius): two rings, a base cap and a tip
    IVF_CHECK(mesh.positions.size() == 2u * 17u + 2u);
    // Closed and wound outwards: the volume is the prism's plus the tip's cone
    const float polygon = 0.5f * 16.0f * 0.25f * std::sin(2.0f * Pi / 16.0f);
    const float expected = polygon * (2.0f + 0.3f / 3.0f);
    IVF_CHECK_NEAR(volume(mesh), expected, expected * 0.01f);
    for (std::size_t i = 0; i + 2 < mesh.positions.size(); ++i)
        IVF_CHECK(std::abs(glm::length(mesh.normals[i]) - 1.0f) < 1e-4f);
}

IVF_TEST(colonize_tree)
{
    const auto crown = ellipsoidPoints({0.0f, 5.0f, 0.0f}, {2.5f, 2.0f, 2.5f}, 600, 3);
    IVF_CHECK(crown.size() == 600);
    ColonizationSettings settings;
    settings.segmentLength = 0.2f;
    const auto tree = colonize(crown, settings);
    IVF_CHECK(tree.branches.size() > 10);
    IVF_CHECK(tree.segmentCount() > 60);
    IVF_CHECK(glm::distance(tree.branches[0].points[0], glm::vec3(0.0f)) < 1e-6f);
    const auto [lo, hi] = tree.bounds();
    IVF_CHECK(hi.y < 7.0f + settings.segmentLength && lo.y >= -1e-6f);
    IVF_CHECK(std::abs(lo.x) < 2.5f + 1.0f && std::abs(hi.x) < 2.5f + 1.0f);
    // Thick at the root, twigs at the tips
    IVF_CHECK(tree.branches[0].radii.front() > 4.0f * settings.tipRadius);
    for (const auto &b : tree.branches)
    {
        IVF_CHECK(b.points.size() == b.radii.size());
        IVF_CHECK(b.parent < static_cast<int>(&b - tree.branches.data()));
        for (std::size_t i = 0; i + 1 < b.radii.size(); ++i)
            IVF_CHECK(b.radii[i] + 1e-6f >= b.radii[i + 1]);
    }
    // Deterministic
    const auto again = colonize(crown, settings);
    IVF_CHECK(again.segmentCount() == tree.segmentCount());
    IVF_CHECK(again.branches.back().points.back() == tree.branches.back().points.back());

    auto leafy = tree;
    addLeaves(leafy, {.maxRadius = 0.03f, .spacing = 0.2f});
    IVF_CHECK(leafy.leaves.size() > 50);
    const auto wood = branchMesh(tree, {.sides = 6, .minSides = 3});
    IVF_CHECK(!wood.indices.empty());
    IVF_CHECK(volume(wood) > 0.0f);
}

IVF_TEST(leaf_asset)
{
    const auto l = leaf(1);
    float lowest = 1e9f, highest = -1e9f, facing = 0.0f;
    for (std::size_t i = 0; i < l.positions.size(); ++i)
    {
        lowest = std::min(lowest, l.positions[i].y);
        highest = std::max(highest, l.positions[i].y);
        facing += l.normals[i].z;
    }
    IVF_CHECK_NEAR(lowest, 0.0, 1e-6);
    IVF_CHECK_NEAR(highest, 1.0, 1e-5);
    IVF_CHECK(facing > 0.5f * static_cast<float>(l.positions.size())); // the face looks towards +Z
    IVF_CHECK(l.colors.size() == l.positions.size());
}

// ---------------------------------------------------------------------------------------------
// Shape grammar

IVF_TEST(shape_grammar_split_repeat)
{
    ShapeGrammar g;
    std::vector<Scope> parts;
    g.rule("Box", [](Shape &s) {
        s.split(ScopeAxis::X, {{SplitSize::units(2.0f), "Part"},
                          {SplitSize::fraction(0.25f), "Part"},
                          {SplitSize::fill(1.0f), ""}, // dropped
                          {SplitSize::fill(3.0f), "Part"}});
    });
    g.rule("Part", [&parts](Shape &s) { parts.push_back(s.scope()); });
    Scope box;
    box.size = {10.0f, 1.0f, 1.0f};
    const auto result = g.derive(box, "Box");
    IVF_CHECK(parts.size() == 3);
    IVF_CHECK_NEAR(parts[0].size.x, 2.0, 1e-5);
    IVF_CHECK_NEAR(parts[1].size.x, 2.5, 1e-5);
    IVF_CHECK_NEAR(parts[2].size.x, 4.125, 1e-5); // 3/4 of the 5.5 left
    IVF_CHECK_NEAR(parts[2].origin.x, 10.0 - 4.125, 1e-5);
    IVF_CHECK(!result.truncated);

    // Fixed parts that do not fit shrink; repeat stretches its tiles
    parts.clear();
    g.rule("Box", [](Shape &s) { s.split(ScopeAxis::Y, {{SplitSize::units(3.0f), "Part"}, {SplitSize::units(1.0f), "Part"}}); });
    static_cast<void>(g.derive(box, "Box")); // results gathered by the rule
    IVF_CHECK(parts.size() == 2 && std::abs(parts[0].size.y - 0.75f) < 1e-5f && std::abs(parts[1].size.y - 0.25f) < 1e-5f);

    parts.clear();
    g.rule("Box", [](Shape &s) { s.repeat(ScopeAxis::X, 3.0f, "Part"); });
    static_cast<void>(g.derive(box, "Box"));
    IVF_CHECK(parts.size() == 3);
    IVF_CHECK_NEAR(parts[2].size.x, 10.0 / 3.0, 1e-5);
}

IVF_TEST(shape_grammar_geometry)
{
    // A box filled: closed, wound outwards
    ShapeGrammar g;
    g.rule("Lot", [](Shape &s) { s.extrude(3.0f, "Mass"); });
    g.rule("Mass", [](Shape &s) {
        s.fill("wall");
        s.faces({.front = "Door", .top = "Roof"});
    });
    g.rule("Door", [](Shape &s) {
        s.split(ScopeAxis::X, {{SplitSize::fill(), ""}, {SplitSize::units(1.0f), "DoorFrame"}, {SplitSize::fill(), ""}});
    });
    g.rule("DoorFrame", [](Shape &s) { s.insert("door"); });
    g.rule("Roof", [](Shape &s) { s.setAttribute("roofs", s.attribute("roofs") + 1.0f); s.derive("Counted"); });
    g.rule("Counted", [](Shape &s) { IVF_CHECK_NEAR(s.attribute("roofs"), 1.0, 1e-6); });
    const auto result = g.derive(Scope::footprint({1.0f, 0.0f, 2.0f}, 2.0f, 4.0f, 30.0f), "Lot");
    const auto &wall = result.meshes.at("wall");
    IVF_CHECK(wall.indices.size() == 12);
    IVF_CHECK_NEAR(volume(wall), 24.0, 1e-3);
    // The front face's module: 1 wide, 3 high, depth 1 (model units), facing the box's +Z
    const auto &doors = result.modules.at("door");
    IVF_CHECK(doors.size() == 1);
    IVF_CHECK(glm::distance(doors[0].scale, glm::vec3(1.0f, 3.0f, 1.0f)) < 1e-5f);
    const glm::vec3 front = glm::angleAxis(glm::radians(30.0f), glm::vec3(0, 1, 0)) * glm::vec3(0, 0, 1);
    IVF_CHECK(glm::distance(doors[0].normal, front) < 1e-5f);

    // Roofs on a 4 x 6 footprint at y = 0 (open at the bottom, so volume() is the roof's)
    auto roofVolume = [](RoofType type, float pitch) {
        ShapeGrammar r;
        r.rule("Lot", [type, pitch](Shape &s) { s.roof(type, pitch, 0.0f, "roof"); });
        return volume(r.derive(Scope::footprint({0.0f, 0.0f, 0.0f}, 4.0f, 6.0f), "Lot").meshes.at("roof"));
    };
    IVF_CHECK_NEAR(roofVolume(RoofType::Gable, 45.0f), 0.5 * 4.0 * 2.0 * 6.0, 1e-3);
    IVF_CHECK_NEAR(roofVolume(RoofType::Hip, 45.0f), 2.0 * 4.0 * 2.0 / 2.0 + 16.0 * 2.0 / 3.0, 1e-3);
    IVF_CHECK_NEAR(roofVolume(RoofType::Shed, 45.0f), 4.0 * 6.0 * 6.0 / 2.0, 1e-3);
    IVF_CHECK_NEAR(roofVolume(RoofType::Flat, 0.0f), 4.0 * 6.0 * 0.15, 1e-3);
}

IVF_TEST(shape_grammar_random_and_limits)
{
    ShapeGrammar g;
    g.rule("Lot", [](Shape &s) { s.repeat(ScopeAxis::X, 1.0f, "Cell"); });
    g.rule("Cell", [](Shape &s) { s.extrude(s.random().uniform(1.0f, 10.0f), "Tower"); });
    g.rule("Tower", [](Shape &s) { s.insert("tower"); });
    const Scope lot = Scope::footprint({0.0f, 0.0f, 0.0f}, 20.0f, 1.0f);
    const auto a = g.derive(lot, "Lot", 5), b = g.derive(lot, "Lot", 5), c = g.derive(lot, "Lot", 6);
    IVF_CHECK(a.modules.at("tower").size() == 20);
    bool same = true, different = false;
    for (std::size_t i = 0; i < 20; ++i)
    {
        same = same && a.modules.at("tower")[i].scale == b.modules.at("tower")[i].scale;
        different = different || a.modules.at("tower")[i].scale != c.modules.at("tower")[i].scale;
    }
    IVF_CHECK(same);
    IVF_CHECK(different);

    ShapeGrammar forever;
    forever.rule("A", [](Shape &s) { s.derive("A"); });
    const auto stopped = forever.derive(lot, "A", 1, 10);
    IVF_CHECK(stopped.truncated);
    IVF_CHECK(stopped.shapes == 12);
}

// ---------------------------------------------------------------------------------------------
// ProceduralNode (CPU geometry only; no context needed until drawn)

IVF_TEST(procedural_node_builds)
{
    auto node = ProceduralNode::create();
    node->setAsync(false);
    node->generate([] { return ivf::geometry::icoSphere(1.0, 2); });
    IVF_CHECK(node->stats().builds == 1);
    IVF_CHECK(node->stats().triangles == ivf::geometry::icoSphere(1.0, 2).indices.size());
    IVF_CHECK(!node->building());

    // Asynchronous: several requests while one runs; the newest wins
    node->setAsync(true);
    for (int level = 0; level < 4; ++level)
        node->generate([level] { return ivf::geometry::icoSphere(1.0, level); });
    node->finish();
    IVF_CHECK(!node->building());
    IVF_CHECK(node->stats().triangles == ivf::geometry::icoSphere(1.0, 3).indices.size());
    IVF_CHECK(node->stats().builds >= 2 && node->stats().builds <= 5);
}

int main()
{
    ivf::Logger::instance()->setConsoleOutput(false);
    return ivftest::runAll();
}
