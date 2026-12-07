#include <ivfproc/growth.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

using namespace ivfproc;

namespace {

constexpr float Pi = std::numbers::pi_v<float>;

// Key of a cell of a uniform grid (for the neighbour searches)
std::uint64_t cellKey(glm::ivec3 c)
{
    const auto x = static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.x) & 0x1fffffu);
    const auto y = static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.y) & 0x1fffffu);
    const auto z = static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.z) & 0x1fffffu);
    return x | (y << 21) | (z << 42);
}

glm::ivec3 cellOf(glm::vec3 p, float size)
{
    return glm::ivec3(glm::floor(p / size));
}

// Points by grid cell
class PointGrid {
public:
    explicit PointGrid(float cellSize) : m_size(cellSize)
    {}

    void insert(glm::vec3 p, int index)
    {
        m_cells[cellKey(cellOf(p, m_size))].push_back(index);
    }

    void clear()
    {
        m_cells.clear();
    }

    // Whether the 27 cells around p hold no point (cells exist only once a point is in them)
    bool emptyAround(glm::vec3 p) const
    {
        const glm::ivec3 c = cellOf(p, m_size);
        for (int dz = -1; dz <= 1; ++dz)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (m_cells.contains(cellKey(c + glm::ivec3(dx, dy, dz))))
                        return false;
        return true;
    }

    // Calls f(index) for the points in the 27 cells around p
    template <class F> void near(glm::vec3 p, F &&f) const
    {
        const glm::ivec3 c = cellOf(p, m_size);
        for (int dz = -1; dz <= 1; ++dz)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const auto it = m_cells.find(cellKey(c + glm::ivec3(dx, dy, dz)));
                    if (it != m_cells.end())
                        for (int i : it->second)
                            f(i);
                }
    }

private:
    float m_size;
    std::unordered_map<std::uint64_t, std::vector<int>> m_cells;
};

} // namespace

// ---------------------------------------------------------------------------------------------
// Reaction-diffusion

GrayScottSettings ivfproc::grayScottPreset(GrayScottPreset preset)
{
    GrayScottSettings s;
    switch (preset)
    {
    case GrayScottPreset::Coral:
        s.feed = 0.0545f;
        s.kill = 0.062f;
        break;
    case GrayScottPreset::Mitosis:
        s.feed = 0.0367f;
        s.kill = 0.0649f;
        break;
    case GrayScottPreset::Spots:
        s.feed = 0.035f;
        s.kill = 0.065f;
        break;
    case GrayScottPreset::Maze:
        s.feed = 0.029f;
        s.kill = 0.057f;
        break;
    case GrayScottPreset::Worms:
        s.feed = 0.078f;
        s.kill = 0.061f;
        break;
    case GrayScottPreset::Holes:
        s.feed = 0.039f;
        s.kill = 0.058f;
        break;
    case GrayScottPreset::Waves:
        s.feed = 0.014f;
        s.kill = 0.045f;
        break;
    }
    return s;
}

const char *ivfproc::grayScottPresetName(GrayScottPreset preset)
{
    switch (preset)
    {
    case GrayScottPreset::Coral:
        return "Coral";
    case GrayScottPreset::Mitosis:
        return "Mitosis";
    case GrayScottPreset::Spots:
        return "Spots";
    case GrayScottPreset::Maze:
        return "Maze";
    case GrayScottPreset::Worms:
        return "Worms";
    case GrayScottPreset::Holes:
        return "Holes";
    case GrayScottPreset::Waves:
        return "Waves";
    }
    return "?";
}

ReactionDiffusion::ReactionDiffusion(int width, int height, const GrayScottSettings &settings)
    : m_width(std::max(width, 3)), m_height(std::max(height, 3)), m_settings(settings)
{
    reset();
}

void ReactionDiffusion::reset()
{
    const auto n = static_cast<std::size_t>(m_width) * static_cast<std::size_t>(m_height);
    m_a.assign(n, 1.0f);
    m_b.assign(n, 0.0f);
    m_nextA.assign(n, 0.0f);
    m_nextB.assign(n, 0.0f);
    m_iterations = 0;
}

void ReactionDiffusion::addSpot(glm::vec2 center, float radius, float b)
{
    const int r = static_cast<int>(std::ceil(radius));
    const int cx = static_cast<int>(std::floor(center.x)), cy = static_cast<int>(std::floor(center.y));
    for (int y = cy - r; y <= cy + r; ++y)
        for (int x = cx - r; x <= cx + r; ++x)
        {
            const glm::vec2 d = glm::vec2(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f) - center;
            if (glm::dot(d, d) > radius * radius)
                continue;
            const int wx = ((x % m_width) + m_width) % m_width, wy = ((y % m_height) + m_height) % m_height;
            const auto i = static_cast<std::size_t>(wx + m_width * wy);
            m_b[i] = b;
            m_a[i] = 1.0f - 0.5f * b;
        }
}

void ReactionDiffusion::seedRandom(int count, float radius, std::uint32_t seed)
{
    Random rng(seed, 0x72646966ULL); // stream "rdif"
    for (int i = 0; i < count; ++i)
    {
        const glm::vec2 c(rng.uniform() * static_cast<float>(m_width), rng.uniform() * static_cast<float>(m_height));
        addSpot(c, radius * rng.uniform(0.5f, 1.0f));
    }
}

void ReactionDiffusion::setSettings(const GrayScottSettings &settings)
{
    m_settings = settings;
}

void ReactionDiffusion::setVariation(const std::function<glm::vec2(glm::vec2 uv)> &feedKill)
{
    m_feed.clear();
    m_kill.clear();
    if (!feedKill)
        return;
    m_feed.resize(m_a.size());
    m_kill.resize(m_a.size());
    for (int y = 0; y < m_height; ++y)
        for (int x = 0; x < m_width; ++x)
        {
            const glm::vec2 fk = feedKill({(static_cast<float>(x) + 0.5f) / static_cast<float>(m_width),
                                           (static_cast<float>(y) + 0.5f) / static_cast<float>(m_height)});
            m_feed[static_cast<std::size_t>(x + m_width * y)] = fk.x;
            m_kill[static_cast<std::size_t>(x + m_width * y)] = fk.y;
        }
}

void ReactionDiffusion::step(int iterations)
{
    const int w = m_width, h = m_height;
    const float da = m_settings.diffusionA, db = m_settings.diffusionB, dt = m_settings.timeStep;
    const bool varied = !m_feed.empty();
    for (int it = 0; it < iterations; ++it)
    {
        for (int y = 0; y < h; ++y)
        {
            const int ym = (y + h - 1) % h * w, y0 = y * w, yp = (y + 1) % h * w;
            for (int x = 0; x < w; ++x)
            {
                const int xm = (x + w - 1) % w, xp = (x + 1) % w;
                const auto i = static_cast<std::size_t>(y0 + x);
                auto lap = [&](const std::vector<float> &v) {
                    const auto at = [&](int row, int col) { return v[static_cast<std::size_t>(row + col)]; };
                    return -v[i] + 0.2f * (at(y0, xm) + at(y0, xp) + at(ym, x) + at(yp, x)) +
                           0.05f * (at(ym, xm) + at(ym, xp) + at(yp, xm) + at(yp, xp));
                };
                const float a = m_a[i], b = m_b[i];
                const float f = varied ? m_feed[i] : m_settings.feed;
                const float k = varied ? m_kill[i] : m_settings.kill;
                const float abb = a * b * b;
                m_nextA[i] = std::clamp(a + (da * lap(m_a) - abb + f * (1.0f - a)) * dt, 0.0f, 1.0f);
                m_nextB[i] = std::clamp(b + (db * lap(m_b) + abb - (k + f) * b) * dt, 0.0f, 1.0f);
            }
        }
        m_a.swap(m_nextA);
        m_b.swap(m_nextB);
        ++m_iterations;
    }
}

float ReactionDiffusion::sample(glm::vec2 uv) const
{
    const float fx = uv.x * static_cast<float>(m_width) - 0.5f, fy = uv.y * static_cast<float>(m_height) - 0.5f;
    const float x0f = std::floor(fx), y0f = std::floor(fy);
    const float tx = fx - x0f, ty = fy - y0f;
    auto wrap = [](int v, int n) { return ((v % n) + n) % n; };
    const int x0 = wrap(static_cast<int>(x0f), m_width), x1 = wrap(static_cast<int>(x0f) + 1, m_width);
    const int y0 = wrap(static_cast<int>(y0f), m_height), y1 = wrap(static_cast<int>(y0f) + 1, m_height);
    auto at = [&](int x, int y) { return m_b[static_cast<std::size_t>(x + m_width * y)]; };
    return (at(x0, y0) * (1.0f - tx) + at(x1, y0) * tx) * (1.0f - ty) + (at(x0, y1) * (1.0f - tx) + at(x1, y1) * tx) * ty;
}

std::vector<std::uint8_t> ReactionDiffusion::toRgba(glm::vec4 low, glm::vec4 high, float lo, float hi) const
{
    std::vector<std::uint8_t> pixels(m_b.size() * 4);
    for (std::size_t i = 0; i < m_b.size(); ++i)
    {
        const float t = glm::smoothstep(lo, std::max(hi, lo + 1e-6f), m_b[i]);
        const glm::vec4 c = glm::clamp(glm::mix(low, high, t), 0.0f, 1.0f);
        for (int k = 0; k < 4; ++k)
            pixels[i * 4 + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(std::lround(c[k] * 255.0f));
    }
    return pixels;
}

// ---------------------------------------------------------------------------------------------
// Differential growth

DifferentialGrowth::DifferentialGrowth(std::vector<glm::vec3> points, bool closed,
                                       const DifferentialGrowthSettings &settings)
    : m_points(std::move(points)), m_closed(closed), m_settings(settings), m_rng(settings.seed, 0x64676877ULL)
{}

void DifferentialGrowth::setConstraint(PointConstraint constraint)
{
    m_constraint = std::move(constraint);
    if (m_constraint)
        for (auto &p : m_points)
            p = m_constraint(p);
}

void DifferentialGrowth::setGrowthRate(std::function<float(glm::vec3)> rate)
{
    m_rate = std::move(rate);
}

void DifferentialGrowth::setSettings(const DifferentialGrowthSettings &settings)
{
    m_settings = settings;
}

float DifferentialGrowth::length() const
{
    float total = 0.0f;
    for (std::size_t i = 0; i + 1 < m_points.size(); ++i)
        total += glm::distance(m_points[i], m_points[i + 1]);
    if (m_closed && m_points.size() > 2)
        total += glm::distance(m_points.back(), m_points.front());
    return total;
}

void DifferentialGrowth::step(int iterations)
{
    const DifferentialGrowthSettings &s = m_settings;
    const float radius = std::max(s.repulsionRadius, 1e-4f);
    PointGrid grid(radius);
    std::vector<glm::vec3> moved;
    for (int it = 0; it < iterations; ++it)
    {
        const std::size_t n = m_points.size();
        if (n < 2)
            return;
        grid.clear();
        for (std::size_t i = 0; i < n; ++i)
            grid.insert(m_points[i], static_cast<int>(i));

        moved.resize(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            const glm::vec3 p = m_points[i];
            glm::vec3 force(0.0f);
            const bool hasPrev = m_closed || i > 0, hasNext = m_closed || i + 1 < n;
            const std::size_t iPrev = (i + n - 1) % n, iNext = (i + 1) % n;
            // Springs to the neighbours, and towards their midpoint
            const float rest = 0.5f * s.splitLength;
            for (const std::size_t j : {iPrev, iNext})
            {
                if ((j == iPrev && !hasPrev) || (j == iNext && !hasNext))
                    continue;
                const glm::vec3 d = m_points[j] - p;
                const float dist = glm::length(d);
                if (dist > 1e-9f)
                    force += s.attraction * (dist - rest) * (d / dist);
            }
            if (hasPrev && hasNext)
                force += s.smoothing * (0.5f * (m_points[iPrev] + m_points[iNext]) - p);
            // Away from the other points within the radius
            grid.near(p, [&](int j) {
                const auto k = static_cast<std::size_t>(j);
                if (k == i || (hasPrev && k == iPrev) || (hasNext && k == iNext))
                    return;
                const glm::vec3 d = p - m_points[static_cast<std::size_t>(j)];
                const float d2 = glm::dot(d, d);
                if (d2 >= radius * radius || d2 < 1e-12f)
                    return;
                const float dist = std::sqrt(d2);
                force += d / dist * ((radius - dist) / radius) * s.repulsion;
            });
            if (s.jitter > 0.0f)
                force += m_rng.inSphere() * s.jitter;
            const float len = glm::length(force);
            if (len > s.maxMove)
                force *= s.maxMove / len;
            moved[i] = m_constraint ? m_constraint(p + force) : p + force;
        }

        // Split the long edges
        m_points.clear();
        const std::size_t edges = m_closed ? n : n - 1;
        for (std::size_t i = 0; i < n; ++i)
        {
            m_points.push_back(moved[i]);
            if (i >= edges)
                continue;
            const glm::vec3 a = moved[i], b = moved[(i + 1) % n];
            if (glm::distance(a, b) <= s.splitLength || m_points.size() + (n - i) >= s.maxPoints)
                continue;
            const glm::vec3 mid = 0.5f * (a + b);
            if (m_rate && m_rng.uniform() >= m_rate(mid))
                continue;
            m_points.push_back(m_constraint ? m_constraint(mid) : mid);
        }
        ++m_iterations;
    }
}

ivf::MeshData ivfproc::curveMesh(std::span<const glm::vec3> points, bool closed, float radius, int sides)
{
    ivf::MeshData mesh;
    const std::size_t n = points.size();
    if (n < 2)
        return mesh;
    const int S = std::max(sides, 3);
    closed = closed && n > 2;

    // Tangents and arc length
    std::vector<glm::vec3> t(n);
    std::vector<float> s(n + 1, 0.0f);
    for (std::size_t i = 0; i < n; ++i)
    {
        const glm::vec3 prev = (i > 0 || closed) ? points[(i + n - 1) % n] : points[i];
        const glm::vec3 next = (i + 1 < n || closed) ? points[(i + 1) % n] : points[i];
        glm::vec3 d = next - prev;
        t[i] = glm::length(d) > 1e-12f ? glm::normalize(d) : glm::vec3(1.0f, 0.0f, 0.0f);
        if (i + 1 < n)
            s[i + 1] = s[i] + glm::distance(points[i], points[i + 1]);
    }
    s[n] = s[n - 1] + (closed ? glm::distance(points[n - 1], points[0]) : 0.0f);

    // Rotation-minimising frames by double reflection (Wang et al. 2008)
    auto transport = [&](glm::vec3 r, glm::vec3 x0, glm::vec3 x1, glm::vec3 t0, glm::vec3 t1) {
        const glm::vec3 v1 = x1 - x0;
        const float c1 = glm::dot(v1, v1);
        if (c1 < 1e-20f)
            return r;
        const glm::vec3 rL = r - (2.0f / c1) * glm::dot(v1, r) * v1;
        const glm::vec3 tL = t0 - (2.0f / c1) * glm::dot(v1, t0) * v1;
        const glm::vec3 v2 = t1 - tL;
        const float c2 = glm::dot(v2, v2);
        return c2 < 1e-20f ? rL : rL - (2.0f / c2) * glm::dot(v2, rL) * v2;
    };
    std::vector<glm::vec3> r(n);
    {
        const glm::vec3 helper = std::fabs(t[0].y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
        r[0] = glm::normalize(glm::cross(glm::cross(t[0], helper), t[0]));
    }
    for (std::size_t i = 0; i + 1 < n; ++i)
        r[i + 1] = glm::normalize(transport(r[i], points[i], points[i + 1], t[i], t[i + 1]));
    if (closed)
    {
        // Spread the twist left after going around once
        const glm::vec3 end = transport(r[n - 1], points[n - 1], points[0], t[n - 1], t[0]);
        const float twist = std::atan2(glm::dot(glm::cross(end, r[0]), t[0]), glm::dot(end, r[0]));
        for (std::size_t i = 1; i < n; ++i)
        {
            const float angle = twist * s[i] / s[n];
            const glm::vec3 b = glm::cross(t[i], r[i]);
            r[i] = glm::normalize(std::cos(angle) * r[i] + std::sin(angle) * b);
        }
    }

    const float vScale = 1.0f / (2.0f * Pi * std::max(radius, 1e-6f));
    const std::size_t rings = closed ? n + 1 : n;
    for (std::size_t ring = 0; ring < rings; ++ring)
    {
        const std::size_t i = ring % n;
        const glm::vec3 b = glm::cross(t[i], r[i]);
        for (int k = 0; k <= S; ++k)
        {
            const float angle = 2.0f * Pi * static_cast<float>(k) / static_cast<float>(S);
            const glm::vec3 normal = std::cos(angle) * r[i] + std::sin(angle) * b;
            mesh.positions.push_back(points[i] + radius * normal);
            mesh.normals.push_back(normal);
            mesh.texCoords.emplace_back(static_cast<float>(k) / static_cast<float>(S), s[ring] * vScale);
        }
    }
    const auto row = static_cast<unsigned>(S + 1);
    for (std::size_t ring = 0; ring + 1 < rings; ++ring)
        for (int k = 0; k < S; ++k)
        {
            const auto a = static_cast<unsigned>(ring) * row + static_cast<unsigned>(k);
            const unsigned bb = a + 1, c = a + row, d = c + 1;
            mesh.indices.emplace_back(a, bb, c);
            mesh.indices.emplace_back(bb, d, c);
        }

    if (!closed)
    {
        // Flat caps
        for (int cap = 0; cap < 2; ++cap)
        {
            const std::size_t i = cap == 0 ? 0 : n - 1;
            const glm::vec3 normal = cap == 0 ? -t[i] : t[i];
            const auto center = static_cast<unsigned>(mesh.positions.size());
            mesh.positions.push_back(points[i]);
            mesh.normals.push_back(normal);
            mesh.texCoords.emplace_back(0.5f, s[i] * vScale);
            const glm::vec3 b = glm::cross(t[i], r[i]);
            for (int k = 0; k < S; ++k)
            {
                const float angle = 2.0f * Pi * static_cast<float>(k) / static_cast<float>(S);
                mesh.positions.push_back(points[i] + radius * (std::cos(angle) * r[i] + std::sin(angle) * b));
                mesh.normals.push_back(normal);
                mesh.texCoords.emplace_back(0.5f + 0.5f * std::cos(angle), 0.5f + 0.5f * std::sin(angle));
            }
            for (int k = 0; k < S; ++k)
            {
                const unsigned a = center + 1 + static_cast<unsigned>(k);
                const unsigned b2 = center + 1 + static_cast<unsigned>((k + 1) % S);
                if (cap == 0)
                    mesh.indices.emplace_back(center, b2, a);
                else
                    mesh.indices.emplace_back(center, a, b2);
            }
        }
    }
    return mesh;
}

// ---------------------------------------------------------------------------------------------
// Diffusion-limited aggregation

struct Dla::Impl {
    DlaSettings settings;
    Random rng;
    DlaCluster cluster;
    glm::vec3 center{0.0f};
    float extent{0.0f};
    PointGrid grid;   // cells of the contact distance: who is touched
    PointGrid coarse; // cells of eight contact distances: where big steps are safe
    bool stalled{false};

    Impl(std::span<const glm::vec3> seeds, const DlaSettings &s)
        : settings(s), rng(s.seed, 0x646c6161ULL), grid(2.0f * std::max(s.radius, 1e-4f)),
          coarse(16.0f * std::max(s.radius, 1e-4f))
    {
        if (seeds.empty())
        {
            cluster.points.push_back(glm::vec3(0.0f));
            cluster.parents.push_back(-1);
        }
        for (const glm::vec3 &p : seeds)
        {
            cluster.points.push_back(p);
            cluster.parents.push_back(-1);
        }
        for (const glm::vec3 &p : cluster.points)
            center += p;
        center /= static_cast<float>(cluster.points.size());
        for (std::size_t i = 0; i < cluster.points.size(); ++i)
        {
            extent = std::max(extent, glm::distance(cluster.points[i], center));
            grid.insert(cluster.points[i], static_cast<int>(i));
            coarse.insert(cluster.points[i], static_cast<int>(i));
        }
    }

    glm::vec3 direction()
    {
        glm::vec3 d;
        if (settings.planar)
        {
            const glm::vec2 v = rng.inDisk();
            d = glm::vec3(v.x, 0.0f, v.y);
        }
        else
            d = rng.onSphere();
        d += settings.drift;
        if (settings.planar)
            d.y = 0.0f;
        const float len = glm::length(d);
        return len > 1e-6f ? d / len : glm::vec3(1.0f, 0.0f, 0.0f);
    }

    glm::vec3 spawn(float spawnRadius)
    {
        glm::vec3 d = direction();
        if (settings.aboveGround)
            d.y = std::fabs(d.y);
        return center + d * spawnRadius;
    }

    // Returns false if no walker stuck after many tries (e.g. drifting away from the cluster)
    bool addParticle()
    {
        const float r = std::max(settings.radius, 1e-4f);
        const float contact = 2.0f * r;
        const float coarseStep = 16.0f * r - contact; // no point in the 27 coarse cells: this far is safe
        for (int attempt = 0; attempt < 10000; ++attempt)
        {
            const float spawnRadius = extent + 4.0f * contact;
            const float killRadius = 3.0f * spawnRadius + 10.0f * contact;
            glm::vec3 p = spawn(spawnRadius);
            for (int steps = 0; steps < settings.maxWalk; ++steps)
            {
                const float fromCenter = glm::distance(p, center);
                if (fromCenter > killRadius)
                    break;
                // Far from the cluster: jump as far as is safe; inside its sphere, as far as the
                // coarse grid allows; near particles, small steps
                const float free = fromCenter - extent - contact;
                float stepLength = 0.5f * r;
                if (free > contact)
                    stepLength = free;
                else if (coarse.emptyAround(p))
                    stepLength = coarseStep;
                p += direction() * stepLength;
                if (settings.aboveGround && p.y < 0.0f)
                    break; // reached the floor: start again
                if (settings.planar)
                    p.y = center.y;
                if (stepLength > contact)
                    continue;

                int touched = -1;
                float best = contact * contact;
                grid.near(p, [&](int j) {
                    const glm::vec3 d = p - cluster.points[static_cast<std::size_t>(j)];
                    const float d2 = glm::dot(d, d);
                    if (d2 < best)
                    {
                        best = d2;
                        touched = j;
                    }
                });
                if (touched < 0 || rng.uniform() >= settings.stickiness)
                    continue;
                const glm::vec3 q = cluster.points[static_cast<std::size_t>(touched)];
                glm::vec3 d = p - q;
                const float len = glm::length(d);
                d = len > 1e-6f ? d / len : direction();
                glm::vec3 placed = q + d * contact;
                if (settings.aboveGround)
                    placed.y = std::max(placed.y, 0.0f);
                const int index = static_cast<int>(cluster.points.size());
                cluster.points.push_back(placed);
                cluster.parents.push_back(touched);
                grid.insert(placed, index);
                coarse.insert(placed, index);
                extent = std::max(extent, glm::distance(placed, center));
                return true;
            }
        }
        stalled = true;
        return false;
    }
};

Dla::Dla(std::span<const glm::vec3> seeds, const DlaSettings &settings) : m(std::make_unique<Impl>(seeds, settings))
{}

Dla::~Dla() = default;
Dla::Dla(Dla &&) noexcept = default;
Dla &Dla::operator=(Dla &&) noexcept = default;

void Dla::grow(int particles)
{
    for (int i = 0; i < particles && !m->stalled; ++i)
        static_cast<void>(m->addParticle()); // stops growing when stalled
}

const DlaCluster &Dla::cluster() const
{
    return m->cluster;
}

bool Dla::stalled() const
{
    return m->stalled;
}

float Dla::extent() const
{
    return m->extent;
}

PlantSkeleton ivfproc::dlaSkeleton(const DlaCluster &cluster, float tipRadius)
{
    PlantSkeleton plant;
    const std::size_t n = cluster.points.size();
    std::vector<std::vector<int>> children(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const int p = cluster.parents[i];
        if (p >= 0 && static_cast<std::size_t>(p) < n)
            children[static_cast<std::size_t>(p)].push_back(static_cast<int>(i));
    }
    // Particles behind each one (children stick after their parents: walk backwards)
    std::vector<int> behind(n, 1);
    for (std::size_t i = n; i-- > 0;)
    {
        const int p = cluster.parents[i];
        if (p >= 0 && static_cast<std::size_t>(p) < n)
            behind[static_cast<std::size_t>(p)] += behind[i];
    }
    for (auto &c : children) // the largest subtree first (ties: the earlier particle)
        std::stable_sort(c.begin(), c.end(), [&](int a, int b) {
            return behind[static_cast<std::size_t>(a)] > behind[static_cast<std::size_t>(b)];
        });

    struct Start {
        int from;        // particle the branch starts at (on its parent)
        int first;       // its first particle of its own (-1 for a root: from is its own)
        int parent;      // branch index
        int parentPoint; // index of "from" in the parent branch
        int order;
    };
    std::vector<Start> stack;
    for (std::size_t i = n; i-- > 0;)
        if (cluster.parents[i] < 0)
            stack.push_back({static_cast<int>(i), -1, -1, 0, 0});
    while (!stack.empty())
    {
        const Start start = stack.back();
        stack.pop_back();
        Branch branch;
        branch.parent = start.parent;
        branch.parentPoint = start.parentPoint;
        branch.order = start.order;
        branch.points.push_back(cluster.points[static_cast<std::size_t>(start.from)]);
        int node = start.first >= 0 ? start.first : start.from;
        if (start.first >= 0)
            branch.points.push_back(cluster.points[static_cast<std::size_t>(node)]);
        const int index = static_cast<int>(plant.branches.size());
        std::vector<Start> sides;
        for (;;)
        {
            const auto &c = children[static_cast<std::size_t>(node)];
            if (c.empty())
                break;
            const int at = static_cast<int>(branch.points.size()) - 1;
            for (std::size_t k = c.size(); k-- > 1;)
                sides.push_back({node, c[k], index, at, start.order + 1});
            node = c[0];
            branch.points.push_back(cluster.points[static_cast<std::size_t>(node)]);
        }
        if (branch.points.size() < 2)
            continue; // a lone seed
        branch.radii.assign(branch.points.size(), tipRadius);
        plant.branches.push_back(std::move(branch));
        stack.insert(stack.end(), sides.begin(), sides.end());
    }
    pipeModel(plant, tipRadius);
    return plant;
}
