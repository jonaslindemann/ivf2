#include <ivfvis/surface_data.h>

#include <ivf/marching_cubes.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>

using namespace ivfvis;

float SurfaceData::area() const
{
    float sum = 0.0f;
    for (const glm::uvec3 &t : indices)
        sum += 0.5f * glm::length(glm::cross(positions[t.y] - positions[t.x], positions[t.z] - positions[t.x]));
    return sum;
}

namespace {

// ---------------------------------------------------------------------------------------
// Slices: polygon clipping against the grid's box
// ---------------------------------------------------------------------------------------

/** Keep the part of @p polygon with p[axis] * sign >= limit * sign */
std::vector<glm::vec3> clip(const std::vector<glm::vec3> &polygon, int axis, float limit, float sign)
{
    std::vector<glm::vec3> out;
    const std::size_t n = polygon.size();
    for (std::size_t i = 0; i < n; ++i)
    {
        const glm::vec3 &a = polygon[i], &b = polygon[(i + 1) % n];
        const float da = (a[axis] - limit) * sign, db = (b[axis] - limit) * sign;
        if (da >= 0.0f)
            out.push_back(a);
        if ((da >= 0.0f) != (db >= 0.0f))
            out.push_back(a + (b - a) * (da / (da - db)));
    }
    return out;
}

} // namespace

SurfaceData ivfvis::extractIsosurface(const UniformGrid &grid, std::string_view scalars, float isoValue,
                                      std::string_view colorBy)
{
    // Marching cubes lives in the core (ivf/marching_cubes.h), shared with ivfproc
    const ivf::ScalarGridView view{grid.dimensions(), grid.origin(), grid.spacing(), grid.scalars(scalars)};
    const std::span<const float> colors = colorBy.empty() ? std::span<const float>() : grid.scalars(colorBy);
    ivf::IsosurfaceMesh mesh = ivf::marchingCubes(view, isoValue, colors);

    SurfaceData surface;
    surface.positions = std::move(mesh.positions);
    surface.normals = std::move(mesh.normals);
    surface.values = std::move(mesh.values);
    surface.indices = std::move(mesh.indices);
    return surface;
}

SurfaceData ivfvis::extractSlice(const UniformGrid &grid, std::string_view scalars, const glm::vec3 &origin,
                                 const glm::vec3 &planeNormal, int resolution)
{
    SurfaceData surface;
    static_cast<void>(grid.scalars(scalars)); // throws for a missing array
    if (glm::length(planeNormal) == 0.0f)
        return surface;
    const glm::vec3 n = glm::normalize(planeNormal);
    const ivf::BoundingBox box = grid.bounds();
    const glm::vec3 lo = box.min(), hi = box.max();

    // Basis of the plane, and the rectangle covering the box's projection
    const glm::vec3 helper = std::abs(n.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    const glm::vec3 u = glm::normalize(glm::cross(helper, n));
    const glm::vec3 v = glm::cross(n, u);
    const glm::vec3 o = origin;
    float umin = 1e30f, umax = -1e30f, vmin = 1e30f, vmax = -1e30f;
    for (int c = 0; c < 8; ++c)
    {
        const glm::vec3 corner(c & 1 ? hi.x : lo.x, c & 2 ? hi.y : lo.y, c & 4 ? hi.z : lo.z);
        const float cu = glm::dot(corner - o, u), cv = glm::dot(corner - o, v);
        umin = std::min(umin, cu);
        umax = std::max(umax, cu);
        vmin = std::min(vmin, cv);
        vmax = std::max(vmax, cv);
    }
    const float step = std::max(umax - umin, vmax - vmin) / static_cast<float>(std::max(resolution, 1));
    if (!(step > 0.0f))
        return surface;
    const int nu = std::max(1, static_cast<int>(std::ceil((umax - umin) / step)));
    const int nv = std::max(1, static_cast<int>(std::ceil((vmax - vmin) / step)));

    // Squares fully inside the box share vertices; squares on its border are clipped
    const float eps = 1e-5f * glm::length(hi - lo);
    auto insideBox = [&](const glm::vec3 &p) {
        return p.x >= lo.x - eps && p.y >= lo.y - eps && p.z >= lo.z - eps && p.x <= hi.x + eps &&
               p.y <= hi.y + eps && p.z <= hi.z + eps;
    };
    auto at = [&](int i, int j) {
        return o + u * (umin + static_cast<float>(i) * step) + v * (vmin + static_cast<float>(j) * step);
    };
    std::vector<std::int64_t> shared(static_cast<std::size_t>((nu + 1) * (nv + 1)), -1);
    auto addVertex = [&](const glm::vec3 &p) {
        surface.positions.push_back(p);
        surface.normals.push_back(n);
        surface.values.push_back(grid.sample(scalars, p));
        return static_cast<std::uint32_t>(surface.positions.size() - 1);
    };
    auto sharedVertex = [&](int i, int j) {
        auto &slot = shared[static_cast<std::size_t>(j * (nu + 1) + i)];
        if (slot < 0)
            slot = addVertex(at(i, j));
        return static_cast<std::uint32_t>(slot);
    };

    for (int j = 0; j < nv; ++j)
        for (int i = 0; i < nu; ++i)
        {
            const glm::vec3 corners[4] = {at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)};
            const bool all = insideBox(corners[0]) && insideBox(corners[1]) && insideBox(corners[2]) &&
                             insideBox(corners[3]);
            if (all)
            {
                const std::uint32_t a = sharedVertex(i, j), b = sharedVertex(i + 1, j), c = sharedVertex(i + 1, j + 1),
                                    d = sharedVertex(i, j + 1);
                surface.indices.emplace_back(a, b, c);
                surface.indices.emplace_back(a, c, d);
                continue;
            }
            std::vector<glm::vec3> polygon(corners, corners + 4);
            for (int axis = 0; axis < 3 && polygon.size() >= 3; ++axis)
            {
                polygon = clip(polygon, axis, lo[axis], 1.0f);
                if (polygon.size() >= 3)
                    polygon = clip(polygon, axis, hi[axis], -1.0f);
            }
            if (polygon.size() < 3)
                continue;
            const std::uint32_t first = addVertex(polygon[0]);
            std::uint32_t previous = addVertex(polygon[1]);
            for (std::size_t p = 2; p < polygon.size(); ++p)
            {
                const std::uint32_t next = addVertex(polygon[p]);
                surface.indices.emplace_back(first, previous, next);
                previous = next;
            }
        }
    // Drop slivers left by clipping
    std::erase_if(surface.indices, [&](const glm::uvec3 &t) {
        return glm::length(glm::cross(surface.positions[t.y] - surface.positions[t.x],
                                      surface.positions[t.z] - surface.positions[t.x])) <= eps * eps;
    });
    return surface;
}

std::vector<glm::vec3> ivfvis::contourLines(const SurfaceData &surface, std::span<const float> levels)
{
    std::vector<glm::vec3> lines;
    if (surface.values.size() != surface.positions.size())
        return lines;
    for (float level : levels)
        for (const glm::uvec3 &t : surface.indices)
        {
            const unsigned idx[3] = {t.x, t.y, t.z};
            glm::vec3 points[2];
            int found = 0;
            for (int e = 0; e < 3 && found < 2; ++e)
            {
                const unsigned a = idx[e], b = idx[(e + 1) % 3];
                const float va = surface.values[a], vb = surface.values[b];
                if ((va > level) == (vb > level))
                    continue;
                const float s = (level - va) / (vb - va);
                points[found++] = glm::mix(surface.positions[a], surface.positions[b], s);
            }
            if (found == 2)
            {
                lines.push_back(points[0]);
                lines.push_back(points[1]);
            }
        }
    return lines;
}
