#include <ivfproc/mesh_ops.h>
#include <ivfproc/random.h>
#include <ivfproc/terrain.h>

#include <algorithm>
#include <array>
#include <queue>
#include <cmath>
#include <numbers>

using namespace ivfproc;

// ---------------------------------------------------------------------------------------------
// HeightField

HeightField::HeightField(int width, int depth, float cellSize, float height)
    : m_width(std::max(width, 2)), m_depth(std::max(depth, 2)), m_cellSize(std::max(cellSize, 1e-6f)),
      m_heights(static_cast<std::size_t>(m_width) * static_cast<std::size_t>(m_depth), height)
{}

glm::vec2 HeightField::position(int i, int j) const
{
    return {(static_cast<float>(i) - 0.5f * static_cast<float>(m_width - 1)) * m_cellSize,
            (static_cast<float>(j) - 0.5f * static_cast<float>(m_depth - 1)) * m_cellSize};
}

glm::vec3 HeightField::position3(int i, int j) const
{
    const glm::vec2 p = position(i, j);
    return {p.x, at(i, j), p.y};
}

float HeightField::sample(float x, float z) const
{
    const float fx =
        std::clamp(x / m_cellSize + 0.5f * static_cast<float>(m_width - 1), 0.0f, static_cast<float>(m_width - 1));
    const float fz =
        std::clamp(z / m_cellSize + 0.5f * static_cast<float>(m_depth - 1), 0.0f, static_cast<float>(m_depth - 1));
    const int i = std::min(static_cast<int>(fx), m_width - 2);
    const int j = std::min(static_cast<int>(fz), m_depth - 2);
    const float u = fx - static_cast<float>(i), v = fz - static_cast<float>(j);
    return glm::mix(glm::mix(at(i, j), at(i + 1, j), u), glm::mix(at(i, j + 1), at(i + 1, j + 1), u), v);
}

glm::vec3 HeightField::normal(int i, int j) const
{
    const float l = at(std::max(i - 1, 0), j), r = at(std::min(i + 1, m_width - 1), j);
    const float d = at(i, std::max(j - 1, 0)), u = at(i, std::min(j + 1, m_depth - 1));
    const float dx = static_cast<float>(std::min(i + 1, m_width - 1) - std::max(i - 1, 0)) * m_cellSize;
    const float dz = static_cast<float>(std::min(j + 1, m_depth - 1) - std::max(j - 1, 0)) * m_cellSize;
    return glm::normalize(glm::vec3(-(r - l) / dx, 1.0f, -(u - d) / dz));
}

float HeightField::slope(int i, int j) const
{
    return 1.0f - normal(i, j).y;
}

glm::vec2 HeightField::range() const
{
    const auto [lo, hi] = std::minmax_element(m_heights.begin(), m_heights.end());
    return m_heights.empty() ? glm::vec2(0.0f) : glm::vec2(*lo, *hi);
}

Bounds HeightField::bounds() const
{
    const glm::vec2 r = range();
    const glm::vec2 lo = position(0, 0), hi = position(m_width - 1, m_depth - 1);
    return {glm::vec3(lo.x, r.x, lo.y), glm::vec3(hi.x, r.y, hi.y)};
}

// ---------------------------------------------------------------------------------------------
// Shaping

void ivfproc::addNoise(HeightField &terrain, const Noise &noise, const TerrainNoise &settings)
{
    const glm::vec2 extent =
        glm::vec2(static_cast<float>(terrain.width() - 1), static_cast<float>(terrain.depth() - 1)) *
        (0.5f * terrain.cellSize());
    const float warpAmount = settings.warp / std::max(settings.fractal.frequency, 1e-6f);
    for (int j = 0; j < terrain.depth(); ++j)
        for (int i = 0; i < terrain.width(); ++i)
        {
            const glm::vec2 xz = terrain.position(i, j);
            glm::vec3 p(xz.x, 0.0f, xz.y);
            if (settings.warp > 0.0f)
            {
                FractalSettings warpFractal = settings.fractal;
                warpFractal.octaves = std::min(warpFractal.octaves, 4);
                p = noise.warp(p, warpAmount, warpFractal);
                p.y = 0.0f;
            }
            const float hills = 0.5f + 0.5f * noise.fbm(p, settings.fractal); // [0, 1]
            const float ridges = noise.ridged(p, settings.fractal);           // [0, 1]
            float h = glm::mix(hills, ridges, std::clamp(settings.ridges, 0.0f, 1.0f));
            if (settings.island > 0.0f)
            {
                // Radial falloff towards the edges
                const glm::vec2 q = xz / extent;
                const float r = std::min(glm::length(q), 1.0f);
                const float fall = 1.0f - r * r * (3.0f - 2.0f * r);
                h = glm::mix(h, h * fall - 0.15f, std::clamp(settings.island, 0.0f, 1.0f));
            }
            terrain.at(i, j) += h * settings.height;
        }
}

void ivfproc::terrace(HeightField &terrain, float step, float sharpness)
{
    if (step <= 0.0f)
        return;
    const float s = std::clamp(sharpness, 0.0f, 1.0f);
    for (float &h : terrain.heights())
    {
        const float level = std::floor(h / step);
        const float t = h / step - level; // 0..1 within the step
        // Flat treads with a riser: t mapped through a steep smoothstep around 0.5
        const float width = std::max(1.0f - s, 0.02f);
        const float e = std::clamp((t - 0.5f) / width + 0.5f, 0.0f, 1.0f);
        h = (level + e * e * (3.0f - 2.0f * e)) * step;
    }
}

void ivfproc::stampCrater(HeightField &terrain, glm::vec2 center, float radius, float depth, float rim)
{
    if (radius <= 0.0f)
        return;
    for (int j = 0; j < terrain.depth(); ++j)
        for (int i = 0; i < terrain.width(); ++i)
        {
            const float r = glm::distance(terrain.position(i, j), center) / radius;
            if (r > 2.0f)
                continue;
            float delta = 0.0f;
            if (r < 1.0f)
                delta -= depth * (1.0f - r * r); // the bowl
            const float ring = (r - 1.0f) / 0.35f;
            delta += rim * depth * std::exp(-ring * ring); // the raised rim
            terrain.at(i, j) += delta;
        }
}

void ivfproc::stampPlateau(HeightField &terrain, glm::vec2 center, float radius, float height, float falloff)
{
    for (int j = 0; j < terrain.depth(); ++j)
        for (int i = 0; i < terrain.width(); ++i)
        {
            const float d = glm::distance(terrain.position(i, j), center);
            float w = 1.0f;
            if (d > radius)
            {
                if (falloff <= 0.0f || d > radius + falloff)
                    continue;
                const float t = 1.0f - (d - radius) / falloff;
                w = t * t * (3.0f - 2.0f * t);
            }
            terrain.at(i, j) = glm::mix(terrain.at(i, j), height, w);
        }
}

// ---------------------------------------------------------------------------------------------
// Erosion

void ivfproc::erodeThermal(HeightField &terrain, int iterations, float talusAngleDegrees, float rate)
{
    const int w = terrain.width(), d = terrain.depth();
    const float talus = std::tan(glm::radians(std::clamp(talusAngleDegrees, 1.0f, 89.0f))) * terrain.cellSize();
    const float moveRate = std::clamp(rate, 0.0f, 0.5f);
    static constexpr int offsets[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
    std::vector<float> delta(terrain.heights().size());
    for (int it = 0; it < iterations; ++it)
    {
        std::fill(delta.begin(), delta.end(), 0.0f);
        for (int j = 0; j < d; ++j)
            for (int i = 0; i < w; ++i)
            {
                const float h = terrain.at(i, j);
                float excess[8];
                float total = 0.0f, largest = 0.0f;
                for (int n = 0; n < 8; ++n)
                {
                    excess[n] = 0.0f;
                    const int ni = i + offsets[n][0], nj = j + offsets[n][1];
                    if (ni < 0 || nj < 0 || ni >= w || nj >= d)
                        continue;
                    const float limit = n < 4 ? talus : talus * std::numbers::sqrt2_v<float>;
                    const float diff = h - terrain.at(ni, nj) - limit;
                    if (diff > 0.0f)
                    {
                        excess[n] = diff;
                        total += diff;
                        largest = std::max(largest, diff);
                    }
                }
                if (total <= 0.0f)
                    continue;
                // Move part of the largest excess, shared by the neighbours in proportion
                const float amount = moveRate * largest;
                const std::size_t self =
                    static_cast<std::size_t>(j) * static_cast<std::size_t>(w) + static_cast<std::size_t>(i);
                delta[self] -= amount;
                for (int n = 0; n < 8; ++n)
                    if (excess[n] > 0.0f)
                    {
                        const int ni = i + offsets[n][0], nj = j + offsets[n][1];
                        delta[static_cast<std::size_t>(nj) * static_cast<std::size_t>(w) +
                              static_cast<std::size_t>(ni)] += amount * excess[n] / total;
                    }
            }
        auto &heights = terrain.heights();
        for (std::size_t k = 0; k < heights.size(); ++k)
            heights[k] += delta[k];
    }
}

void ivfproc::erodeHydraulic(HeightField &terrain, const HydraulicErosion &s, std::vector<float> *flow)
{
    const int w = terrain.width(), d = terrain.depth();
    auto &heights = terrain.heights();
    // The simulation works on heights normalised to [0, 1] over the grid (as the published
    // parameters assume): its strength does not depend on the terrain's height or cell size.
    // In world units a steep terrain gives slopes near 1, where capacities explode and drops dig
    // pits.
    const glm::vec2 range = terrain.range();
    const float span = range.y - range.x;
    if (span <= 1e-6f || s.droplets <= 0)
    {
        if (flow)
            flow->assign(heights.size(), 0.0f);
        return;
    }
    for (float &h : heights)
        h = (h - range.x) / span;

    auto index = [w](int i, int j) {
        return static_cast<std::size_t>(j) * static_cast<std::size_t>(w) + static_cast<std::size_t>(i);
    };
    // Height and gradient at (x, z) in cells (bilinear)
    auto heightAndGradient = [&](float x, float z, glm::vec2 &gradient) {
        const int i = static_cast<int>(x), j = static_cast<int>(z);
        const float u = x - static_cast<float>(i), v = z - static_cast<float>(j);
        const float h00 = heights[index(i, j)], h10 = heights[index(i + 1, j)];
        const float h01 = heights[index(i, j + 1)], h11 = heights[index(i + 1, j + 1)];
        gradient = {(h10 - h00) * (1.0f - v) + (h11 - h01) * v, (h01 - h00) * (1.0f - u) + (h11 - h10) * u};
        return h00 * (1.0f - u) * (1.0f - v) + h10 * u * (1.0f - v) + h01 * (1.0f - u) * v + h11 * u * v;
    };

    // Erosion brush: weights falling off with distance
    const int radius = std::max(s.radius, 1);
    std::vector<glm::ivec2> brushOffsets;
    std::vector<float> brushWeights;
    float weightSum = 0.0f;
    for (int dj = -radius; dj <= radius; ++dj)
        for (int di = -radius; di <= radius; ++di)
        {
            const float dist = std::sqrt(static_cast<float>(di * di + dj * dj));
            if (dist <= static_cast<float>(radius))
            {
                brushOffsets.emplace_back(di, dj);
                brushWeights.push_back(1.0f - dist / static_cast<float>(radius));
                weightSum += brushWeights.back();
            }
        }
    for (float &weight : brushWeights)
        weight /= weightSum;

    std::vector<float> passages;
    if (flow)
        passages.assign(heights.size(), 0.0f);

    Random rng(s.seed, 0x7261696eULL); // stream "rain"
    for (int drop = 0; drop < s.droplets; ++drop)
    {
        float x = rng.uniform(0.0f, static_cast<float>(w - 1) - 1e-3f);
        float z = rng.uniform(0.0f, static_cast<float>(d - 1) - 1e-3f);
        glm::vec2 dir(0.0f);
        float speed = 1.0f, water = 1.0f, sediment = 0.0f;

        for (int step = 0; step < s.lifetime; ++step)
        {
            const int ci = static_cast<int>(x), cj = static_cast<int>(z);
            const float u = x - static_cast<float>(ci), v = z - static_cast<float>(cj);
            glm::vec2 gradient;
            const float h = heightAndGradient(x, z, gradient);
            if (flow)
                passages[index(ci, cj)] += water;

            dir = dir * s.inertia - gradient * (1.0f - s.inertia);
            const float len = glm::length(dir);
            if (len < 1e-6f)
                break;
            dir /= len;
            const float nx = x + dir.x, nz = z + dir.y;
            if (nx < 0.0f || nz < 0.0f || nx >= static_cast<float>(w - 1) || nz >= static_cast<float>(d - 1))
                break;

            glm::vec2 unused;
            const float deltaH = heightAndGradient(nx, nz, unused) - h;
            const float capacity = std::max(-deltaH * speed * water * s.capacity, s.minCapacity);

            if (sediment > capacity || deltaH > 0.0f)
            {
                // Deposit at the old position (filling a pit up to the drop's height when uphill)
                const float amount = deltaH > 0.0f ? std::min(deltaH, sediment) : (sediment - capacity) * s.deposition;
                sediment -= amount;
                heights[index(ci, cj)] += amount * (1.0f - u) * (1.0f - v);
                heights[index(ci + 1, cj)] += amount * u * (1.0f - v);
                heights[index(ci, cj + 1)] += amount * (1.0f - u) * v;
                heights[index(ci + 1, cj + 1)] += amount * u * v;
            }
            else
            {
                // Erode around the old position, never deeper than the height difference
                const float amount = std::min((capacity - sediment) * s.erosion, -deltaH);
                for (std::size_t b = 0; b < brushOffsets.size(); ++b)
                {
                    const int bi = ci + brushOffsets[b].x, bj = cj + brushOffsets[b].y;
                    if (bi < 0 || bj < 0 || bi >= w || bj >= d)
                        continue;
                    // Never below the lowest point (S. Lague's guard against pits)
                    float &target = heights[index(bi, bj)];
                    const float removed = std::min(amount * brushWeights[b], std::max(target, 0.0f));
                    target -= removed;
                    sediment += removed;
                }
            }
            speed = std::sqrt(std::max(0.0f, speed * speed - deltaH * s.gravity));
            water *= 1.0f - s.evaporation;
            x = nx;
            z = nz;
        }
    }

    for (float &h : heights)
        h = h * span + range.x;

    if (flow)
    {
        // Normalised with a soft curve: a few rivers carry most drops
        const float peak = *std::max_element(passages.begin(), passages.end());
        flow->resize(passages.size());
        for (std::size_t k = 0; k < passages.size(); ++k)
            (*flow)[k] = peak > 0.0f ? std::sqrt(passages[k] / peak) : 0.0f;
    }
}

// ---------------------------------------------------------------------------------------------
// Meshes

namespace {

// The points from a to b (inclusive) every stride-th, always ending with b
std::vector<int> strided(int a, int b, int stride)
{
    std::vector<int> points;
    for (int i = a; i < b; i += std::max(stride, 1))
        points.push_back(i);
    points.push_back(b);
    return points;
}

// Vertices and triangles of points [i0, i1] x [j0, j1] (every stride-th), with an optional skirt
ivf::MeshData gridMesh(const HeightField &t, int i0, int i1, int j0, int j1, float skirt,
                       std::span<const float> wetness, int stride = 1)
{
    ivf::MeshData mesh;
    const std::vector<int> xs = strided(i0, i1, stride), zs = strided(j0, j1, stride);
    const auto nx = static_cast<int>(xs.size()), nz = static_cast<int>(zs.size());
    const bool wet = wetness.size() >= t.heights().size();
    auto addVertex = [&](int i, int j, float drop) {
        glm::vec3 p = t.position3(i, j);
        p.y -= drop;
        mesh.positions.push_back(p);
        mesh.normals.push_back(t.normal(i, j));
        mesh.texCoords.emplace_back(static_cast<float>(i) / static_cast<float>(t.width() - 1),
                                    static_cast<float>(j) / static_cast<float>(t.depth() - 1));
        if (wet)
        {
            const float value = wetness[static_cast<std::size_t>(j) * static_cast<std::size_t>(t.width()) +
                                        static_cast<std::size_t>(i)];
            mesh.colors.emplace_back(value, 0.0f, 0.0f, 1.0f);
        }
    };
    for (int b = 0; b < nz; ++b)
        for (int a = 0; a < nx; ++a)
            addVertex(xs[static_cast<std::size_t>(a)], zs[static_cast<std::size_t>(b)], 0.0f);
    auto id = [&](int a, int b) { return static_cast<std::uint32_t>(b * nx + a); };
    for (int b = 0; b + 1 < nz; ++b)
        for (int a = 0; a + 1 < nx; ++a)
        {
            // Counter-clockwise seen from above (+Y)
            mesh.indices.emplace_back(id(a, b), id(a, b + 1), id(a + 1, b));
            mesh.indices.emplace_back(id(a + 1, b), id(a, b + 1), id(a + 1, b + 1));
        }

    if (skirt > 0.0f)
    {
        // A strip hanging down from each edge, facing outwards (grid indices a, b)
        auto edge = [&](const std::vector<glm::ivec2> &points) {
            const auto first = static_cast<std::uint32_t>(mesh.positions.size());
            for (const auto &p : points)
                addVertex(xs[static_cast<std::size_t>(p.x)], zs[static_cast<std::size_t>(p.y)], skirt);
            for (std::size_t k = 0; k + 1 < points.size(); ++k)
            {
                const std::uint32_t a = id(points[k].x, points[k].y), b = id(points[k + 1].x, points[k + 1].y);
                const std::uint32_t la = first + static_cast<std::uint32_t>(k), lb = la + 1;
                mesh.indices.emplace_back(a, la, b);
                mesh.indices.emplace_back(b, la, lb);
            }
        };
        std::vector<glm::ivec2> south, east, north, west;
        for (int a = 0; a < nx; ++a)
            south.emplace_back(a, 0); // -z edge, walked +x: outwards is -z
        for (int b = 0; b < nz; ++b)
            east.emplace_back(nx - 1, b); // +x edge, walked +z
        for (int a = nx - 1; a >= 0; --a)
            north.emplace_back(a, nz - 1); // +z edge, walked -x
        for (int b = nz - 1; b >= 0; --b)
            west.emplace_back(0, b); // -x edge, walked -z
        edge(south);
        edge(east);
        edge(north);
        edge(west);
    }
    return mesh;
}

} // namespace

ivf::MeshData ivfproc::terrainMesh(const HeightField &terrain, const TerrainMeshOptions &options)
{
    return gridMesh(terrain, 0, terrain.width() - 1, 0, terrain.depth() - 1, options.skirt, options.wetness);
}

std::vector<ivf::MeshData> ivfproc::terrainChunks(const HeightField &terrain, int chunkCells, float skirt,
                                                  std::span<const float> wetness)
{
    std::vector<ivf::MeshData> chunks;
    const int step = std::max(chunkCells, 1);
    for (int j0 = 0; j0 < terrain.depth() - 1; j0 += step)
        for (int i0 = 0; i0 < terrain.width() - 1; i0 += step)
            chunks.push_back(gridMesh(terrain, i0, std::min(i0 + step, terrain.width() - 1), j0,
                                      std::min(j0 + step, terrain.depth() - 1), skirt, wetness));
    return chunks;
}

std::vector<ivfproc::TerrainChunk> ivfproc::terrainLodChunks(const HeightField &terrain, int chunkCells, int levels,
                                                             float skirt, std::span<const float> wetness)
{
    std::vector<TerrainChunk> chunks;
    const int step = std::max(chunkCells, 1);
    levels = std::max(levels, 1);
    for (int j0 = 0; j0 < terrain.depth() - 1; j0 += step)
        for (int i0 = 0; i0 < terrain.width() - 1; i0 += step)
        {
            const int i1 = std::min(i0 + step, terrain.width() - 1), j1 = std::min(j0 + step, terrain.depth() - 1);
            TerrainChunk chunk;
            for (int level = 0; level < levels; ++level)
            {
                const int stride = 1 << level;
                chunk.levels.push_back(gridMesh(terrain, i0, i1, j0, j1, skirt * static_cast<float>(stride), wetness, stride));
            }
            glm::vec3 lo(1e30f), hi(-1e30f);
            for (int j = j0; j <= j1; ++j)
                for (int i = i0; i <= i1; ++i)
                {
                    const glm::vec3 p = terrain.position3(i, j);
                    lo = glm::min(lo, p);
                    hi = glm::max(hi, p);
                }
            chunk.center = 0.5f * (lo + hi);
            chunk.radius = 0.5f * glm::length(hi - lo);
            chunks.push_back(std::move(chunk));
        }
    return chunks;
}

std::vector<float> ivfproc::flowAccumulation(const HeightField &terrain, float seaLevel)
{
    const int w = terrain.width(), d = terrain.depth();
    const auto count = static_cast<std::size_t>(w) * static_cast<std::size_t>(d);
    std::vector<float> result(count, 0.0f);
    if (w < 2 || d < 2)
        return result;
    auto index = [w](int i, int j) { return static_cast<std::size_t>(j) * static_cast<std::size_t>(w) + static_cast<std::size_t>(i); };
    constexpr std::array<int, 8> di = {1, 1, 0, -1, -1, -1, 0, 1}, dj = {0, 1, 1, 1, 0, -1, -1, -1};

    // Priority flood (R. Barnes et al. 2014, with a small rise so every point drains): from the
    // outlets inwards, lowest first; a point lower than the one it is reached from is raised
    std::vector<double> filled(terrain.heights().begin(), terrain.heights().end());
    std::vector<std::uint8_t> done(count, 0);
    using Entry = std::pair<double, std::size_t>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    std::vector<std::size_t> order; // points from low to high (filled)
    order.reserve(count);
    for (int j = 0; j < d; ++j)
        for (int i = 0; i < w; ++i)
            if (i == 0 || j == 0 || i == w - 1 || j == d - 1 || terrain.at(i, j) < seaLevel)
            {
                done[index(i, j)] = 1;
                open.emplace(filled[index(i, j)], index(i, j));
            }
    const double rise = 1e-5 * static_cast<double>(terrain.cellSize());
    while (!open.empty())
    {
        const auto [h, k] = open.top();
        open.pop();
        order.push_back(k);
        const int i = static_cast<int>(k % static_cast<std::size_t>(w)), j = static_cast<int>(k / static_cast<std::size_t>(w));
        for (std::size_t n = 0; n < 8; ++n)
        {
            const int x = i + di[n], z = j + dj[n];
            if (x < 0 || z < 0 || x >= w || z >= d || done[index(x, z)])
                continue;
            const std::size_t m = index(x, z);
            done[m] = 1;
            filled[m] = std::max(filled[m], h + rise);
            open.emplace(filled[m], m);
        }
    }

    // Steepest descent on the filled surface; area accumulated from the top down
    std::vector<double> area(count, 1.0);
    const double diagonal = std::sqrt(2.0);
    for (auto it = order.rbegin(); it != order.rend(); ++it)
    {
        const std::size_t k = *it;
        const int i = static_cast<int>(k % static_cast<std::size_t>(w)), j = static_cast<int>(k / static_cast<std::size_t>(w));
        if (i == 0 || j == 0 || i == w - 1 || j == d - 1 || terrain.at(i, j) < seaLevel)
            continue; // an outlet
        double steepest = 0.0;
        std::size_t receiver = k;
        for (std::size_t n = 0; n < 8; ++n)
        {
            const std::size_t m = index(i + di[n], j + dj[n]);
            const double drop = (filled[k] - filled[m]) / ((n % 2 == 1) ? diagonal : 1.0);
            if (drop > steepest)
            {
                steepest = drop;
                receiver = m;
            }
        }
        if (receiver != k)
            area[receiver] += area[k];
    }
    double largest = 1.0;
    for (std::size_t k = 0; k < count; ++k)
        if (terrain.heights()[k] >= seaLevel)
            largest = std::max(largest, area[k]);
    for (std::size_t k = 0; k < count; ++k)
        result[k] = static_cast<float>(std::sqrt(std::min(area[k] / largest, 1.0)));
    return result;
}

ivf::MeshData ivfproc::riverMesh(const HeightField &terrain, std::span<const float> flow, const RiverSettings &settings)
{
    ivf::MeshData mesh;
    const int w = terrain.width(), d = terrain.depth();
    const auto count = static_cast<std::size_t>(w) * static_cast<std::size_t>(d);
    if (flow.size() < count || w < 2 || d < 2)
        return mesh;
    auto index = [w](int i, int j) { return static_cast<std::size_t>(j) * static_cast<std::size_t>(w) + static_cast<std::size_t>(i); };

    // The threshold: given, or the flow above which the wanted share of the land lies
    float threshold = settings.threshold;
    if (settings.coverage > 0.0f)
    {
        std::vector<float> land;
        for (std::size_t k = 0; k < count; ++k)
            if (terrain.heights()[k] >= settings.seaLevel)
                land.push_back(flow[k]);
        if (land.empty())
            return mesh;
        const auto n = static_cast<std::size_t>((1.0f - std::min(settings.coverage, 1.0f)) * static_cast<float>(land.size() - 1));
        std::nth_element(land.begin(), land.begin() + static_cast<std::ptrdiff_t>(n), land.end());
        threshold = land[n];
    }

    // Water level where the flow is strong enough (and above the sea)
    std::vector<std::uint8_t> state(count, 0); // 0 dry, 1 bank (the surface reaches it), 2 water
    std::vector<float> level(count, 0.0f);
    const float span = std::max(1.0f - threshold, 1e-4f);
    for (int j = 0; j < d; ++j)
        for (int i = 0; i < w; ++i)
        {
            const std::size_t k = index(i, j);
            const float h = terrain.at(i, j);
            if (flow[k] <= threshold || h < settings.seaLevel)
                continue;
            const float f = std::sqrt(std::clamp((flow[k] - threshold) / span, 0.0f, 1.0f));
            state[k] = 2;
            level[k] = h + settings.minDepth + (settings.depth - settings.minDepth) * f;
        }
    // Wider where more water flows: points around a river point get its level where it is above the ground
    if (settings.width > 0.0f)
    {
        std::vector<std::uint8_t> wide = state;
        std::vector<float> wideLevel = level;
        for (int j = 0; j < d; ++j)
            for (int i = 0; i < w; ++i)
            {
                const std::size_t k = index(i, j);
                if (state[k] != 2)
                    continue;
                const float f = std::sqrt(std::clamp((flow[k] - threshold) / span, 0.0f, 1.0f));
                const float radius = settings.width * f;
                const int r = static_cast<int>(std::ceil(radius));
                for (int dj = -r; dj <= r; ++dj)
                    for (int di = -r; di <= r; ++di)
                    {
                        const int x = i + di, z = j + dj;
                        if (x < 0 || z < 0 || x >= w || z >= d ||
                            static_cast<float>(di * di + dj * dj) > radius * radius + 1e-3f)
                            continue;
                        const std::size_t n = index(x, z);
                        if (terrain.at(x, z) + 0.5f * settings.minDepth < level[k] && terrain.at(x, z) >= settings.seaLevel &&
                            (wide[n] != 2 || wideLevel[n] < level[k]))
                        {
                            wide[n] = 2;
                            wideLevel[n] = level[k];
                        }
                    }
            }
        state = std::move(wide);
        level = std::move(wideLevel);
    }

    // Smoothed along the river (water points only, averaging water neighbours)
    for (int pass = 0; pass < settings.smoothing; ++pass)
    {
        std::vector<float> next = level;
        for (int j = 0; j < d; ++j)
            for (int i = 0; i < w; ++i)
            {
                if (state[index(i, j)] != 2)
                    continue;
                float sum = 0.0f;
                int n = 0;
                for (int dj = -1; dj <= 1; ++dj)
                    for (int di = -1; di <= 1; ++di)
                    {
                        const int x = i + di, z = j + dj;
                        if (x >= 0 && z >= 0 && x < w && z < d && state[index(x, z)] == 2)
                        {
                            sum += level[index(x, z)];
                            ++n;
                        }
                    }
                // Never below the ground plus the minimum depth
                next[index(i, j)] = std::max(sum / static_cast<float>(n), terrain.at(i, j) + settings.minDepth);
            }
        level = std::move(next);
    }
    // Banks: one point around the water, at the neighbouring water's level (under the ground there)
    for (int j = 0; j < d; ++j)
        for (int i = 0; i < w; ++i)
        {
            if (state[index(i, j)] != 0)
                continue;
            float sum = 0.0f;
            int n = 0;
            for (int dj = -1; dj <= 1; ++dj)
                for (int di = -1; di <= 1; ++di)
                {
                    const int x = i + di, z = j + dj;
                    if (x >= 0 && z >= 0 && x < w && z < d && state[index(x, z)] == 2)
                    {
                        sum += level[index(x, z)];
                        ++n;
                    }
                }
            if (n > 0)
            {
                state[index(i, j)] = 1;
                level[index(i, j)] = std::min(sum / static_cast<float>(n), terrain.at(i, j) - 0.02f);
            }
        }

    // Cells with water at all four corners (banks included) and at least one water point
    std::vector<std::uint32_t> vertex(count, ~0u);
    auto at = [&](int i, int j) {
        const std::size_t k = index(i, j);
        if (vertex[k] == ~0u)
        {
            vertex[k] = static_cast<std::uint32_t>(mesh.positions.size());
            const glm::vec2 xz = terrain.position(i, j);
            mesh.positions.emplace_back(xz.x, level[k], xz.y);
            mesh.normals.emplace_back(0.0f, 1.0f, 0.0f);
            mesh.texCoords.push_back(xz);
            mesh.colors.emplace_back(state[k] == 2 ? flow[k] : 0.0f, 0.0f, 0.0f, 1.0f);
        }
        return vertex[k];
    };
    for (int j = 0; j + 1 < d; ++j)
        for (int i = 0; i + 1 < w; ++i)
        {
            const std::uint8_t s00 = state[index(i, j)], s10 = state[index(i + 1, j)], s01 = state[index(i, j + 1)],
                               s11 = state[index(i + 1, j + 1)];
            if (s00 == 0 || s10 == 0 || s01 == 0 || s11 == 0 || (s00 != 2 && s10 != 2 && s01 != 2 && s11 != 2))
                continue;
            const std::uint32_t a = at(i, j), b = at(i + 1, j), c = at(i, j + 1), e = at(i + 1, j + 1);
            mesh.indices.emplace_back(a, c, b); // counter-clockwise seen from above
            mesh.indices.emplace_back(b, c, e);
        }
    // Normals from the surface
    std::vector<glm::vec3> normals(mesh.positions.size(), glm::vec3(0.0f));
    for (const auto &t : mesh.indices)
    {
        const glm::vec3 n = glm::cross(mesh.positions[t.y] - mesh.positions[t.x], mesh.positions[t.z] - mesh.positions[t.x]);
        normals[t.x] += n;
        normals[t.y] += n;
        normals[t.z] += n;
    }
    for (std::size_t v = 0; v < normals.size(); ++v)
        mesh.normals[v] = glm::length(normals[v]) > 0.0f ? glm::normalize(normals[v]) : glm::vec3(0.0f, 1.0f, 0.0f);
    return mesh;
}

void ivfproc::colorizeTerrain(ivf::MeshData &mesh, std::span<const TerrainLayer> layers)
{
    ensureAttributes(mesh);
    float lo = 1e9f, hi = -1e9f;
    for (const auto &p : mesh.positions)
    {
        lo = std::min(lo, p.y);
        hi = std::max(hi, p.y);
    }
    const float span = std::max(hi - lo, 1e-6f);
    std::vector<TerrainLayer> defaults;
    if (layers.empty())
    {
        // Sand at the bottom, grass, rock on steep slopes, snow at the top
        defaults = {{{0.76f, 0.70f, 0.52f}, -1e9f, 1e9f, 0.0f, 1.0f, 0.0f},
                    {{0.30f, 0.48f, 0.20f}, lo + 0.12f * span, 1e9f, 0.0f, 1.0f, 0.04f * span},
                    {{0.42f, 0.38f, 0.34f}, -1e9f, 1e9f, 0.22f, 1.0f, 0.04f * span},
                    {{0.95f, 0.95f, 0.97f}, lo + 0.78f * span, 1e9f, 0.0f, 0.45f, 0.05f * span}};
        layers = defaults;
    }
    mesh.colors.assign(mesh.positions.size(), glm::vec4(1.0f));
    for (std::size_t v = 0; v < mesh.positions.size(); ++v)
    {
        const float h = mesh.positions[v].y;
        const float slope = 1.0f - mesh.normals[v].y;
        glm::vec3 color = layers.front().color;
        for (const auto &layer : layers)
        {
            auto inside = [](float x, float a, float b, float blend) {
                if (blend <= 0.0f)
                    return (x >= a && x <= b) ? 1.0f : 0.0f;
                return std::clamp((x - a) / blend + 0.5f, 0.0f, 1.0f) * std::clamp((b - x) / blend + 0.5f, 0.0f, 1.0f);
            };
            const float w = inside(h, layer.minHeight, layer.maxHeight, layer.blend) *
                            inside(slope, layer.minSlope, layer.maxSlope, 0.06f);
            color = glm::mix(color, layer.color, w);
        }
        mesh.colors[v] = glm::vec4(color, 1.0f);
    }
}
