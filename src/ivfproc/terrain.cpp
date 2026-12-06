#include <ivfproc/mesh_ops.h>
#include <ivfproc/random.h>
#include <ivfproc/terrain.h>

#include <algorithm>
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

// Vertices and triangles of points [i0, i1] x [j0, j1], with an optional skirt
ivf::MeshData gridMesh(const HeightField &t, int i0, int i1, int j0, int j1, float skirt,
                       std::span<const float> wetness)
{
    ivf::MeshData mesh;
    const int nx = i1 - i0 + 1;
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
    for (int j = j0; j <= j1; ++j)
        for (int i = i0; i <= i1; ++i)
            addVertex(i, j, 0.0f);
    auto id = [&](int i, int j) { return static_cast<std::uint32_t>((j - j0) * nx + (i - i0)); };
    for (int j = j0; j < j1; ++j)
        for (int i = i0; i < i1; ++i)
        {
            // Counter-clockwise seen from above (+Y)
            mesh.indices.emplace_back(id(i, j), id(i, j + 1), id(i + 1, j));
            mesh.indices.emplace_back(id(i + 1, j), id(i, j + 1), id(i + 1, j + 1));
        }

    if (skirt > 0.0f)
    {
        // A strip hanging down from each edge, facing outwards
        auto edge = [&](std::vector<glm::ivec2> points) {
            const auto first = static_cast<std::uint32_t>(mesh.positions.size());
            for (const auto &p : points)
                addVertex(p.x, p.y, skirt);
            for (std::size_t k = 0; k + 1 < points.size(); ++k)
            {
                const std::uint32_t a = id(points[k].x, points[k].y), b = id(points[k + 1].x, points[k + 1].y);
                const std::uint32_t la = first + static_cast<std::uint32_t>(k), lb = la + 1;
                mesh.indices.emplace_back(a, la, b);
                mesh.indices.emplace_back(b, la, lb);
            }
        };
        std::vector<glm::ivec2> south, east, north, west;
        for (int i = i0; i <= i1; ++i)
            south.emplace_back(i, j0); // -z edge, walked +x: outwards is -z
        for (int j = j0; j <= j1; ++j)
            east.emplace_back(i1, j); // +x edge, walked +z
        for (int i = i1; i >= i0; --i)
            north.emplace_back(i, j1); // +z edge, walked -x
        for (int j = j1; j >= j0; --j)
            west.emplace_back(i0, j); // -x edge, walked -z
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
