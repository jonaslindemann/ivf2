// Poisson-disk sampling after R. Bridson, "Fast Poisson Disk Sampling in Arbitrary Dimensions"
// (SIGGRAPH 2007 sketch), with a variable-radius variant; surface sampling by area-weighted
// random points thinned in random order (dart throwing on a candidate set).

#include <ivfproc/random.h>
#include <ivfproc/sampling.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

using namespace ivfproc;

namespace {

constexpr float Pi = std::numbers::pi_v<float>;

std::uint64_t cellKey3(glm::ivec3 c)
{
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.x) & 0x1fffff) << 42) |
           (static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.y) & 0x1fffff) << 21) |
           static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.z) & 0x1fffff);
}

} // namespace

std::vector<glm::vec2> ivfproc::poissonDisk(glm::vec2 min, glm::vec2 max,
                                            const std::function<float(glm::vec2)> &radiusAt, float minRadius,
                                            float maxRadius, std::uint32_t seed, int attempts)
{
    std::vector<glm::vec2> points;
    if (minRadius <= 0.0f || maxRadius < minRadius || max.x <= min.x || max.y <= min.y)
        return points;

    // Background grid of cells of minRadius / sqrt(2): at most one point per cell
    const float cell = minRadius / std::numbers::sqrt2_v<float>;
    const glm::ivec2 dims(static_cast<int>(std::ceil((max.x - min.x) / cell)),
                          static_cast<int>(std::ceil((max.y - min.y) / cell)));
    std::vector<int> grid(static_cast<std::size_t>(dims.x) * static_cast<std::size_t>(dims.y), -1);
    auto cellOf = [&](glm::vec2 p) {
        return glm::clamp(glm::ivec2(glm::floor((p - min) / cell)), glm::ivec2(0), dims - 1);
    };
    const int reach = static_cast<int>(std::ceil(maxRadius / cell));

    auto fits = [&](glm::vec2 p, float r) {
        const glm::ivec2 c = cellOf(p);
        for (int y = std::max(0, c.y - reach); y <= std::min(dims.y - 1, c.y + reach); ++y)
            for (int x = std::max(0, c.x - reach); x <= std::min(dims.x - 1, c.x + reach); ++x)
            {
                const int other =
                    grid[static_cast<std::size_t>(y) * static_cast<std::size_t>(dims.x) + static_cast<std::size_t>(x)];
                if (other < 0)
                    continue;
                const glm::vec2 q = points[static_cast<std::size_t>(other)];
                // Two points keep the larger of their radii apart
                const float need = std::max(r, std::clamp(radiusAt(q), minRadius, maxRadius));
                if (glm::distance(p, q) < need)
                    return false;
            }
        return true;
    };
    auto add = [&](glm::vec2 p) {
        const glm::ivec2 c = cellOf(p);
        grid[static_cast<std::size_t>(c.y) * static_cast<std::size_t>(dims.x) + static_cast<std::size_t>(c.x)] =
            static_cast<int>(points.size());
        points.push_back(p);
    };

    Random rng(seed, 0x706f6973ULL); // stream "pois"
    std::vector<std::size_t> active;
    add(glm::vec2(rng.uniform(min.x, max.x), rng.uniform(min.y, max.y)));
    active.push_back(0);
    while (!active.empty())
    {
        const auto pick = static_cast<std::size_t>(rng.range(0, static_cast<int>(active.size())));
        const glm::vec2 p = points[active[pick]];
        const float r = std::clamp(radiusAt(p), minRadius, maxRadius);
        bool placed = false;
        for (int k = 0; k < attempts && !placed; ++k)
        {
            // Uniform in the annulus [r, 2r]
            const float a = 2.0f * Pi * rng.uniform();
            const float d = std::sqrt(rng.uniform(r * r, 4.0f * r * r));
            const glm::vec2 q = p + d * glm::vec2(std::cos(a), std::sin(a));
            if (q.x < min.x || q.y < min.y || q.x >= max.x || q.y >= max.y)
                continue;
            const float rq = std::clamp(radiusAt(q), minRadius, maxRadius);
            if (fits(q, rq))
            {
                active.push_back(points.size());
                add(q);
                placed = true;
            }
        }
        if (!placed)
        {
            active[pick] = active.back();
            active.pop_back();
        }
    }
    return points;
}

std::vector<glm::vec2> ivfproc::poissonDisk(glm::vec2 min, glm::vec2 max, float radius, std::uint32_t seed,
                                            int attempts)
{
    return poissonDisk(min, max, [radius](glm::vec2) { return radius; }, radius, radius, seed, attempts);
}

std::vector<glm::vec3> ivfproc::poissonDisk(glm::vec3 min, glm::vec3 max, float radius, std::uint32_t seed,
                                            int attempts)
{
    std::vector<glm::vec3> points;
    if (radius <= 0.0f || max.x <= min.x || max.y <= min.y || max.z <= min.z)
        return points;

    const float cell = radius / std::sqrt(3.0f);
    const glm::ivec3 dims(glm::ceil((max - min) / cell));
    std::vector<int> grid(
        static_cast<std::size_t>(dims.x) * static_cast<std::size_t>(dims.y) * static_cast<std::size_t>(dims.z), -1);
    auto cellOf = [&](glm::vec3 p) {
        return glm::clamp(glm::ivec3(glm::floor((p - min) / cell)), glm::ivec3(0), dims - 1);
    };
    auto slot = [&](glm::ivec3 c) {
        return (static_cast<std::size_t>(c.z) * static_cast<std::size_t>(dims.y) + static_cast<std::size_t>(c.y)) *
                   static_cast<std::size_t>(dims.x) +
               static_cast<std::size_t>(c.x);
    };
    auto fits = [&](glm::vec3 p) {
        const glm::ivec3 c = cellOf(p);
        for (int z = std::max(0, c.z - 2); z <= std::min(dims.z - 1, c.z + 2); ++z)
            for (int y = std::max(0, c.y - 2); y <= std::min(dims.y - 1, c.y + 2); ++y)
                for (int x = std::max(0, c.x - 2); x <= std::min(dims.x - 1, c.x + 2); ++x)
                {
                    const int other = grid[slot({x, y, z})];
                    if (other >= 0 && glm::distance(p, points[static_cast<std::size_t>(other)]) < radius)
                        return false;
                }
        return true;
    };
    auto add = [&](glm::vec3 p) {
        grid[slot(cellOf(p))] = static_cast<int>(points.size());
        points.push_back(p);
    };

    Random rng(seed, 0x706f6973ULL);
    std::vector<std::size_t> active;
    add(glm::vec3(rng.uniform(min.x, max.x), rng.uniform(min.y, max.y), rng.uniform(min.z, max.z)));
    active.push_back(0);
    while (!active.empty())
    {
        const auto pick = static_cast<std::size_t>(rng.range(0, static_cast<int>(active.size())));
        const glm::vec3 p = points[active[pick]];
        bool placed = false;
        for (int k = 0; k < attempts && !placed; ++k)
        {
            // Uniform in the spherical shell [r, 2r]
            const float d = std::cbrt(rng.uniform(radius * radius * radius, 8.0f * radius * radius * radius));
            const glm::vec3 q = p + d * rng.onSphere();
            if (glm::any(glm::lessThan(q, min)) || glm::any(glm::greaterThanEqual(q, max)))
                continue;
            if (fits(q))
            {
                active.push_back(points.size());
                add(q);
                placed = true;
            }
        }
        if (!placed)
        {
            active[pick] = active.back();
            active.pop_back();
        }
    }
    return points;
}

std::vector<SurfaceSample> ivfproc::sampleSurface(const ivf::MeshData &mesh, std::size_t count, std::uint32_t seed)
{
    std::vector<SurfaceSample> samples;
    if (mesh.indices.empty() || count == 0)
        return samples;

    // Cumulative triangle areas for area-weighted picking
    std::vector<float> cumulative(mesh.indices.size());
    float total = 0.0f;
    for (std::size_t t = 0; t < mesh.indices.size(); ++t)
    {
        const auto &tri = mesh.indices[t];
        total += 0.5f * glm::length(glm::cross(mesh.positions[tri.y] - mesh.positions[tri.x],
                                               mesh.positions[tri.z] - mesh.positions[tri.x]));
        cumulative[t] = total;
    }
    if (total <= 0.0f)
        return samples;

    const bool normals = mesh.normals.size() >= mesh.positions.size();
    Random rng(seed, 0x73757266ULL); // stream "surf"
    samples.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const float target = rng.uniform() * total;
        const auto t = static_cast<std::size_t>(std::lower_bound(cumulative.begin(), cumulative.end(), target) -
                                                cumulative.begin());
        const auto &tri = mesh.indices[std::min(t, mesh.indices.size() - 1)];
        // Uniform in the triangle
        float u = rng.uniform(), v = rng.uniform();
        if (u + v > 1.0f)
        {
            u = 1.0f - u;
            v = 1.0f - v;
        }
        SurfaceSample s;
        s.triangle = static_cast<std::uint32_t>(std::min(t, mesh.indices.size() - 1));
        s.barycentric = {u, v};
        const float w = 1.0f - u - v;
        s.position = w * mesh.positions[tri.x] + u * mesh.positions[tri.y] + v * mesh.positions[tri.z];
        glm::vec3 n = normals ? w * mesh.normals[tri.x] + u * mesh.normals[tri.y] + v * mesh.normals[tri.z]
                              : glm::cross(mesh.positions[tri.y] - mesh.positions[tri.x],
                                           mesh.positions[tri.z] - mesh.positions[tri.x]);
        const float len = glm::length(n);
        s.normal = len > 0.0f ? n / len : glm::vec3(0.0f, 1.0f, 0.0f);
        samples.push_back(s);
    }
    return samples;
}

std::vector<SurfaceSample> ivfproc::poissonSampleSurface(const ivf::MeshData &mesh, float radius, std::uint32_t seed)
{
    std::vector<SurfaceSample> result;
    if (radius <= 0.0f)
        return result;

    // Candidates: enough random points that thinning to the radius leaves the surface covered
    const float area = [&] {
        float sum = 0.0f;
        for (const auto &t : mesh.indices)
            sum += 0.5f * glm::length(glm::cross(mesh.positions[t.y] - mesh.positions[t.x],
                                                 mesh.positions[t.z] - mesh.positions[t.x]));
        return sum;
    }();
    const double perDisk = static_cast<double>(radius) * static_cast<double>(radius) * 0.5 * std::numbers::pi;
    const auto candidateCount =
        static_cast<std::size_t>(std::min(8.0e6, 12.0 * static_cast<double>(area) / perDisk + 1.0));
    const auto candidates = sampleSurface(mesh, candidateCount, seed);

    // Accept in order (the candidates are in random order already), rejecting those too close
    const float cell = radius;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> grid;
    for (const SurfaceSample &s : candidates)
    {
        const glm::ivec3 c(glm::floor(s.position / cell));
        bool ok = true;
        for (int dz = -1; dz <= 1 && ok; ++dz)
            for (int dy = -1; dy <= 1 && ok; ++dy)
                for (int dx = -1; dx <= 1 && ok; ++dx)
                    if (auto it = grid.find(cellKey3(c + glm::ivec3(dx, dy, dz))); it != grid.end())
                        for (std::uint32_t other : it->second)
                            if (glm::distance(s.position, result[other].position) < radius)
                            {
                                ok = false;
                                break;
                            }
        if (!ok)
            continue;
        grid[cellKey3(c)].push_back(static_cast<std::uint32_t>(result.size()));
        result.push_back(s);
    }
    return result;
}
