#include <ivfproc/mesh_ops.h>
#include <ivfproc/plant.h>
#include <ivfproc/random.h>

#include <ivf/path_frames.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <unordered_map>

using namespace ivfproc;

namespace {

constexpr float Pi = std::numbers::pi_v<float>;

glm::quat rotationBetween(glm::vec3 a, glm::vec3 b)
{
    const float d = glm::dot(a, b);
    if (d < -0.9999f)
    {
        const glm::vec3 axis = std::abs(a.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
        return glm::angleAxis(Pi, glm::normalize(glm::cross(a, axis)));
    }
    const glm::vec3 c = glm::cross(a, b);
    return glm::normalize(glm::quat(1.0f + d, c.x, c.y, c.z));
}

// A unit vector perpendicular to v
glm::vec3 perpendicular(glm::vec3 v)
{
    const glm::vec3 other = std::abs(v.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
    return glm::normalize(glm::cross(v, other));
}

// Orientation of a leaf (model: +Y along the leaf, +Z its face) with its face towards the sky
glm::quat leafRotation(glm::vec3 along, glm::vec3 faceHint)
{
    const glm::vec3 y = glm::normalize(along);
    glm::vec3 z = faceHint - y * glm::dot(faceHint, y);
    if (glm::length(z) < 1e-4f)
        z = perpendicular(y);
    z = glm::normalize(z);
    const glm::vec3 x = glm::cross(y, z);
    return glm::quat_cast(glm::mat3(x, y, z));
}

// Spatial hash of points for radius queries (cells of a fixed size, deterministic order)
class Grid {
public:
    explicit Grid(float cell) : m_cell(cell)
    {}

    void insert(glm::vec3 p, int index)
    {
        m_cells[key(cellOf(p))].push_back(index);
    }

    template <typename F> void near(glm::vec3 p, F &&visit) const
    {
        const glm::ivec3 c = cellOf(p);
        for (int dz = -1; dz <= 1; ++dz)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (const auto it = m_cells.find(key(c + glm::ivec3(dx, dy, dz))); it != m_cells.end())
                        for (int i : it->second)
                            visit(i);
    }

private:
    float m_cell;
    std::unordered_map<std::uint64_t, std::vector<int>> m_cells;

    glm::ivec3 cellOf(glm::vec3 p) const
    {
        return glm::ivec3(glm::floor(p / m_cell));
    }

    static std::uint64_t key(glm::ivec3 c)
    {
        auto part = [](int v) { return static_cast<std::uint64_t>(static_cast<std::uint32_t>(v + (1 << 20))) & 0x1fffff; };
        return part(c.x) | (part(c.y) << 21) | (part(c.z) << 42);
    }
};

} // namespace

std::size_t PlantSkeleton::segmentCount() const
{
    std::size_t n = 0;
    for (const auto &b : branches)
        n += b.points.empty() ? 0 : b.points.size() - 1;
    return n;
}

std::pair<glm::vec3, glm::vec3> PlantSkeleton::bounds() const
{
    glm::vec3 lo(std::numeric_limits<float>::max()), hi(-std::numeric_limits<float>::max());
    bool any = false;
    for (const auto &b : branches)
        for (const auto &p : b.points)
        {
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
            any = true;
        }
    return any ? std::pair{lo, hi} : std::pair{glm::vec3(0.0f), glm::vec3(0.0f)};
}

// ---------------------------------------------------------------------------------------------
// Turtle
// ---------------------------------------------------------------------------------------------

PlantSkeleton ivfproc::interpret(std::span<const Module> modules, const TurtleSettings &s)
{
    struct State {
        glm::vec3 position;
        glm::vec3 heading{0.0f, 1.0f, 0.0f};
        glm::vec3 left{-1.0f, 0.0f, 0.0f};
        glm::vec3 up{0.0f, 0.0f, 1.0f};
        float radius{0.05f};
        float step{1.0f};
        int branch{-1};      // branch being extended, -1: the next segment starts one
        int parent{-1};      // parent of that new branch
        int parentPoint{0};
        int order{0};
    };

    PlantSkeleton plant;
    Random rng(s.seed, 0x7475726cULL); // stream "turl"
    State state;
    state.position = s.origin;
    state.radius = s.radius;
    state.step = s.step;
    std::vector<State> stack;
    std::vector<std::vector<glm::vec3>> polygons; // open polygons, innermost last

    bool draws[256] = {};
    for (char c : s.drawSymbols)
        draws[static_cast<unsigned char>(c)] = true;

    auto rotate = [](glm::vec3 &a, glm::vec3 &b, glm::vec3 axis, float degrees) {
        const glm::quat q = glm::angleAxis(glm::radians(degrees), axis);
        a = glm::normalize(q * a);
        b = glm::normalize(q * b);
    };

    for (const Module &m : modules)
    {
        const unsigned char c = static_cast<unsigned char>(m.symbol);
        if (!polygons.empty() && (draws[c] || m.symbol == 'f' || m.symbol == 'G'))
        {
            // Inside a polygon moves add vertices instead of branches
            state.position += state.heading * m.param(0, state.step);
            polygons.back().push_back(state.position);
            continue;
        }
        if (draws[c])
        {
            const float length = m.param(0, state.step);
            if (state.branch < 0)
            {
                Branch branch;
                branch.points.push_back(state.position);
                branch.radii.push_back(state.radius);
                branch.parent = state.parent;
                branch.parentPoint = state.parentPoint;
                branch.order = state.order;
                state.branch = static_cast<int>(plant.branches.size());
                plant.branches.push_back(std::move(branch));
            }
            state.position += state.heading * length;
            Branch &branch = plant.branches[static_cast<std::size_t>(state.branch)];
            branch.points.push_back(state.position);
            branch.radii.push_back(state.radius);
            if (s.tropismStrength != 0.0f && glm::length(s.tropism) > 0.0f)
            {
                const glm::vec3 bent =
                    glm::normalize(state.heading + glm::normalize(s.tropism) * (s.tropismStrength * length));
                const glm::quat q = rotationBetween(state.heading, bent);
                state.heading = bent;
                state.left = glm::normalize(q * state.left);
                state.up = glm::normalize(q * state.up);
            }
            continue;
        }
        switch (m.symbol)
        {
        case 'f':
            state.position += state.heading * m.param(0, state.step);
            state.branch = -1; // the next segment is not connected
            state.parent = -1;
            break;
        case '+':
            rotate(state.heading, state.left, state.up, m.param(0, s.angle));
            break;
        case '-':
            rotate(state.heading, state.left, state.up, -m.param(0, s.angle));
            break;
        case '&':
            rotate(state.heading, state.up, state.left, m.param(0, s.angle));
            break;
        case '^':
            rotate(state.heading, state.up, state.left, -m.param(0, s.angle));
            break;
        case '\\':
            rotate(state.left, state.up, state.heading, m.param(0, s.angle));
            break;
        case '/':
            rotate(state.left, state.up, state.heading, -m.param(0, s.angle));
            break;
        case '|':
            rotate(state.heading, state.left, state.up, 180.0f);
            break;
        case '$': {
            const glm::vec3 l = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), state.heading);
            if (glm::length(l) > 1e-4f)
            {
                state.left = glm::normalize(l);
                state.up = glm::cross(state.heading, state.left);
            }
            break;
        }
        case '[': {
            stack.push_back(state);
            if (state.branch >= 0)
            {
                state.parent = state.branch;
                state.parentPoint =
                    static_cast<int>(plant.branches[static_cast<std::size_t>(state.branch)].points.size()) - 1;
            }
            state.branch = -1;
            state.order += 1;
            break;
        }
        case ']':
            if (!stack.empty())
            {
                state = stack.back();
                stack.pop_back();
            }
            break;
        case '{':
            polygons.push_back({state.position});
            break;
        case '.':
            if (!polygons.empty())
                polygons.back().push_back(state.position);
            break;
        case '}':
            if (!polygons.empty())
            {
                auto &polygon = polygons.back();
                if (polygon.size() > 1 && glm::distance(polygon.back(), polygon.front()) < 1e-5f)
                    polygon.pop_back(); // closed by returning to the start
                if (polygon.size() >= 3)
                    plant.polygons.push_back(std::move(polygons.back()));
                polygons.pop_back();
            }
            break;
        case '!':
            state.radius = m.count > 0 ? m.params[0] : state.radius * s.radiusFactor;
            break;
        case '"':
            state.step *= m.param(0, s.stepFactor);
            break;
        case 'L': {
            ScatterInstance leaf;
            leaf.position = state.position;
            // Model +X, +Y, +Z = turtle right, heading, up; turned over if that faces the ground
            leaf.rotation = state.up.y >= 0.0f ? glm::quat_cast(glm::mat3(-state.left, state.heading, state.up))
                                               : glm::quat_cast(glm::mat3(state.left, state.heading, -state.up));
            leaf.normal = leaf.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
            leaf.scale = glm::vec3(m.param(0, s.leafSize));
            leaf.random = rng.uniform();
            plant.leaves.push_back(leaf);
            break;
        }
        default:
            break;
        }
    }
    return plant;
}

ivf::MeshData ivfproc::polygonMesh(const PlantSkeleton &plant)
{
    ivf::MeshData mesh;
    for (const auto &polygon : plant.polygons)
        append(mesh, ivfproc::polygonMesh(std::span<const glm::vec3>(polygon), glm::vec3(0.0f, 1.0f, 0.0f)));
    return mesh;
}

// ---------------------------------------------------------------------------------------------
// Space colonisation
// ---------------------------------------------------------------------------------------------

std::vector<glm::vec3> ivfproc::ellipsoidPoints(glm::vec3 center, glm::vec3 radii, std::size_t count,
                                                std::uint32_t seed)
{
    Random rng(seed, 0x63726f77ULL); // stream "crow"
    std::vector<glm::vec3> points;
    points.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        points.push_back(center + rng.inSphere() * radii);
    return points;
}

PlantSkeleton ivfproc::colonize(std::span<const glm::vec3> attractionPoints, const ColonizationSettings &s)
{
    struct TreeNode {
        glm::vec3 position;
        int parent;
    };
    std::vector<TreeNode> nodes;
    const float influence = std::max(s.influenceRadius, 1e-3f);
    const float kill = std::clamp(s.killRadius, 1e-4f, influence);
    const float segment = std::max(s.segmentLength, 1e-4f);
    Grid nodeGrid(influence);
    auto addNode = [&](glm::vec3 p, int parent) {
        nodes.push_back({p, parent});
        nodeGrid.insert(p, static_cast<int>(nodes.size()) - 1);
    };

    std::vector<glm::vec3> points(attractionPoints.begin(), attractionPoints.end());
    std::vector<char> alive(points.size(), 1);
    Grid pointGrid(influence);
    for (std::size_t i = 0; i < points.size(); ++i)
        pointGrid.insert(points[i], static_cast<int>(i));

    // Trunk: straight up until an attraction point is within reach
    addNode(s.root, -1);
    const glm::vec3 trunk = glm::length(s.trunkDirection) > 0.0f ? glm::normalize(s.trunkDirection) : glm::vec3(0, 1, 0);
    auto reached = [&](glm::vec3 p) {
        bool found = false;
        pointGrid.near(p, [&](int i) {
            if (glm::distance(points[static_cast<std::size_t>(i)], p) < influence)
                found = true;
        });
        return found;
    };
    for (int i = 0; i < s.maxIterations && !points.empty() && !reached(nodes.back().position); ++i)
        addNode(nodes.back().position + trunk * segment, static_cast<int>(nodes.size()) - 1);

    std::vector<glm::vec3> pull;
    std::vector<int> pulls;
    for (int iteration = 0; iteration < s.maxIterations; ++iteration)
    {
        pull.assign(nodes.size(), glm::vec3(0.0f));
        pulls.assign(nodes.size(), 0);
        bool any = false;
        for (std::size_t i = 0; i < points.size(); ++i)
        {
            if (!alive[i])
                continue;
            int best = -1;
            float bestDistance = influence;
            nodeGrid.near(points[i], [&](int n) {
                const float d = glm::distance(points[i], nodes[static_cast<std::size_t>(n)].position);
                if (d < bestDistance || (d == bestDistance && best >= 0 && n < best))
                {
                    bestDistance = d;
                    best = n;
                }
            });
            if (best < 0 || bestDistance <= 0.0f)
                continue;
            pull[static_cast<std::size_t>(best)] +=
                (points[i] - nodes[static_cast<std::size_t>(best)].position) / bestDistance;
            ++pulls[static_cast<std::size_t>(best)];
            any = true;
        }
        if (!any)
            break;

        const std::size_t before = nodes.size();
        for (std::size_t n = 0; n < before; ++n)
        {
            if (pulls[n] == 0)
                continue;
            glm::vec3 direction = pull[n] / static_cast<float>(pulls[n]) + s.tropism;
            if (glm::length(direction) < 1e-4f)
                continue; // pulled equally both ways
            direction = glm::normalize(direction);
            const glm::vec3 p = nodes[n].position + direction * segment;
            bool duplicate = false; // the same step taken before (points it cannot reach)
            nodeGrid.near(p, [&](int other) {
                if (glm::distance(nodes[static_cast<std::size_t>(other)].position, p) < segment * 0.25f)
                    duplicate = true;
            });
            if (!duplicate)
                addNode(p, static_cast<int>(n));
        }
        if (nodes.size() == before)
            break;

        // Points reached by the new nodes are used up
        for (std::size_t n = before; n < nodes.size(); ++n)
            pointGrid.near(nodes[n].position, [&](int i) {
                if (alive[static_cast<std::size_t>(i)] &&
                    glm::distance(points[static_cast<std::size_t>(i)], nodes[n].position) < kill)
                    alive[static_cast<std::size_t>(i)] = 0;
            });
    }

    // Nodes to branches: each chain follows the child with the largest subtree
    std::vector<std::vector<int>> children(nodes.size());
    for (std::size_t n = 1; n < nodes.size(); ++n)
        children[static_cast<std::size_t>(nodes[n].parent)].push_back(static_cast<int>(n));
    std::vector<int> size(nodes.size(), 1);
    for (std::size_t n = nodes.size(); n-- > 1;)
        size[static_cast<std::size_t>(nodes[n].parent)] += size[n];

    PlantSkeleton plant;
    struct Start {
        int node;
        int parentBranch;
        int parentPoint;
        int order;
    };
    std::vector<Start> starts{{0, -1, 0, 0}};
    while (!starts.empty())
    {
        const Start start = starts.back();
        starts.pop_back();
        const int index = static_cast<int>(plant.branches.size());
        Branch branch;
        branch.parent = start.parentBranch;
        branch.parentPoint = start.parentPoint;
        branch.order = start.order;
        if (start.parentBranch >= 0)
            branch.points.push_back(nodes[static_cast<std::size_t>(nodes[static_cast<std::size_t>(start.node)].parent)].position);
        int current = start.node;
        while (current >= 0)
        {
            branch.points.push_back(nodes[static_cast<std::size_t>(current)].position);
            const auto &kids = children[static_cast<std::size_t>(current)];
            int primary = -1;
            for (int k : kids)
                if (primary < 0 || size[static_cast<std::size_t>(k)] > size[static_cast<std::size_t>(primary)])
                    primary = k;
            for (auto it = kids.rbegin(); it != kids.rend(); ++it)
                if (*it != primary)
                    starts.push_back({*it, index, static_cast<int>(branch.points.size()) - 1, start.order + 1});
            current = primary;
        }
        branch.radii.assign(branch.points.size(), s.tipRadius);
        plant.branches.push_back(std::move(branch));
    }
    pipeModel(plant, s.tipRadius, s.pipeExponent);
    return plant;
}

void ivfproc::pipeModel(PlantSkeleton &plant, float tipRadius, float exponent)
{
    const float e = std::max(exponent, 1.0f);
    std::vector<std::vector<float>> incoming(plant.branches.size());
    for (std::size_t b = 0; b < plant.branches.size(); ++b)
        incoming[b].assign(plant.branches[b].points.size(), 0.0f);
    // Children come after their parents: walking backwards, a branch's children are done first
    for (std::size_t b = plant.branches.size(); b-- > 0;)
    {
        Branch &branch = plant.branches[b];
        const std::size_t n = branch.points.size();
        if (n == 0)
            continue;
        branch.radii.resize(n);
        float area = incoming[b][n - 1] > 0.0f ? incoming[b][n - 1] : std::pow(tipRadius, e);
        branch.radii[n - 1] = std::pow(area, 1.0f / e);
        for (std::size_t i = n - 1; i-- > 0;)
        {
            area += incoming[b][i];
            branch.radii[i] = std::pow(area, 1.0f / e);
        }
        if (branch.parent >= 0 && static_cast<std::size_t>(branch.parent) < b)
        {
            auto &target = incoming[static_cast<std::size_t>(branch.parent)];
            const auto at = static_cast<std::size_t>(std::clamp(branch.parentPoint, 0, static_cast<int>(target.size()) - 1));
            target[at] += area;
        }
    }
}

void ivfproc::addLeaves(PlantSkeleton &plant, const LeafRules &rules)
{
    Random rng(rules.seed, 0x6c656176ULL); // stream "leav"
    const float spacing = std::max(rules.spacing, 1e-3f);
    const glm::vec3 sky(0.0f, 1.0f, 0.0f);
    auto place = [&](glm::vec3 position, glm::vec3 along) {
        // Random angle around the branch, leaning out by up to "spread"
        const float around = rng.uniform(0.0f, 2.0f * Pi);
        const float out = glm::radians(rules.spread) * rng.uniform(0.4f, 1.0f);
        const float size = rng.uniform(rules.sizeRange.x, rules.sizeRange.y);
        const float random = rng.uniform();
        const glm::vec3 side = glm::angleAxis(around, along) * perpendicular(along);
        glm::vec3 direction = glm::normalize(along * std::cos(out) + side * std::sin(out));
        if (rules.droop > 0.0f)
        {
            const glm::vec3 drooped = direction + glm::vec3(0.0f, -2.0f * rules.droop, 0.0f);
            if (glm::length(drooped) > 1e-3f)
                direction = glm::normalize(drooped);
        }
        ScatterInstance leaf;
        leaf.position = position;
        leaf.rotation = leafRotation(direction, sky);
        leaf.normal = leaf.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
        leaf.scale = glm::vec3(size);
        leaf.random = random;
        plant.leaves.push_back(leaf);
    };
    for (const auto &branch : plant.branches)
    {
        float carry = rng.uniform(0.0f, spacing); // distance to the first leaf
        for (std::size_t i = 0; i + 1 < branch.points.size(); ++i)
        {
            const glm::vec3 a = branch.points[i], b = branch.points[i + 1];
            const float length = glm::distance(a, b);
            if (length <= 0.0f)
                continue;
            if (branch.radii[i + 1] > rules.maxRadius)
            {
                carry = rng.uniform(0.0f, spacing);
                continue;
            }
            const glm::vec3 along = (b - a) / length;
            float d = carry;
            for (; d < length; d += spacing)
                place(a + along * d, along);
            carry = d - length;
        }
        // One at each thin tip, pointing on
        const std::size_t n = branch.points.size();
        if (n >= 2 && branch.radii[n - 1] <= rules.maxRadius)
        {
            const glm::vec3 along = branch.points[n - 1] - branch.points[n - 2];
            if (glm::length(along) > 0.0f)
                place(branch.points[n - 1], glm::normalize(along));
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Tubes
// ---------------------------------------------------------------------------------------------

ivf::MeshData ivfproc::branchMesh(const PlantSkeleton &plant, const BranchMeshSettings &s)
{
    ivf::MeshData mesh;
    float thickest = 0.0f;
    for (const auto &b : plant.branches)
        if (!b.radii.empty())
            thickest = std::max(thickest, b.radii.front());
    if (thickest <= 0.0f)
        return mesh;

    const float straight = std::cos(glm::radians(std::max(s.straightness, 0.0f)));
    std::vector<glm::vec3> points;
    std::vector<float> radii;
    std::vector<ivf::PathFrame> frames;
    for (const auto &branch : plant.branches)
    {
        if (branch.points.size() < 2 || branch.radii.size() != branch.points.size() || branch.radii.front() < s.minRadius)
            continue;

        // Merge points on nearly straight stretches with nearly equal radii
        points.clear();
        radii.clear();
        points.push_back(branch.points.front());
        radii.push_back(branch.radii.front());
        for (std::size_t i = 1; i + 1 < branch.points.size(); ++i)
        {
            const glm::vec3 in = branch.points[i] - points.back(), out = branch.points[i + 1] - branch.points[i];
            const float li = glm::length(in), lo = glm::length(out);
            if (li <= 1e-6f)
                continue;
            const bool turns = lo > 1e-6f && glm::dot(in / li, out / lo) < straight;
            const bool thins = std::abs(branch.radii[i] - radii.back()) > 0.04f * radii.back();
            if (turns || thins)
            {
                points.push_back(branch.points[i]);
                radii.push_back(branch.radii[i]);
            }
        }
        if (glm::distance(branch.points.back(), points.back()) <= 1e-6f)
        {
            if (points.size() < 2)
                continue;
            points.pop_back();
            radii.pop_back();
        }
        points.push_back(branch.points.back());
        radii.push_back(branch.radii.back());

        // Smoothing: Catmull-Rom between the points
        if (s.smoothing > 0 && points.size() > 2)
        {
            std::vector<glm::vec3> smooth;
            std::vector<float> smoothRadii;
            const int n = static_cast<int>(points.size());
            for (int i = 0; i + 1 < n; ++i)
            {
                const glm::vec3 p0 = points[static_cast<std::size_t>(std::max(i - 1, 0))];
                const glm::vec3 p1 = points[static_cast<std::size_t>(i)];
                const glm::vec3 p2 = points[static_cast<std::size_t>(i + 1)];
                const glm::vec3 p3 = points[static_cast<std::size_t>(std::min(i + 2, n - 1))];
                for (int k = 0; k <= s.smoothing; ++k)
                {
                    const float t = static_cast<float>(k) / static_cast<float>(s.smoothing + 1);
                    const float t2 = t * t, t3 = t2 * t;
                    smooth.push_back(0.5f * (2.0f * p1 + (p2 - p0) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                                             (3.0f * p1 - p0 - 3.0f * p2 + p3) * t3));
                    smoothRadii.push_back(glm::mix(radii[static_cast<std::size_t>(i)], radii[static_cast<std::size_t>(i + 1)], t));
                }
            }
            smooth.push_back(points.back());
            smoothRadii.push_back(radii.back());
            points.swap(smooth);
            radii.swap(smoothRadii);
        }

        // Rotation-minimising frames along the branch
        const std::size_t n = points.size();
        frames.assign(n, ivf::PathFrame{});
        float length = 0.0f;
        for (std::size_t i = 0; i < n; ++i)
        {
            const glm::vec3 next = points[std::min(i + 1, n - 1)], prev = points[i > 0 ? i - 1 : 0];
            glm::vec3 tangent = next - prev;
            frames[i].position = points[i];
            frames[i].tangent = glm::length(tangent) > 1e-8f ? glm::normalize(tangent) : glm::vec3(0, 1, 0);
            if (i > 0)
                length += glm::distance(points[i], points[i - 1]);
            frames[i].v = length;
        }
        ivf::assignFrameOrientations(frames, ivf::FrameMethod::RotationMinimizing, glm::vec3(0.0f), false);

        const int sides = std::clamp(
            static_cast<int>(std::lround(static_cast<float>(s.sides) * std::sqrt(radii.front() / thickest))),
            std::max(s.minSides, 3), std::max(s.sides, 3));
        const auto ring = static_cast<std::uint32_t>(sides + 1);
        const auto first = static_cast<std::uint32_t>(mesh.positions.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            const glm::vec3 t = frames[i].tangent;
            glm::vec3 normal = frames[i].normal - t * glm::dot(frames[i].normal, t);
            normal = glm::length(normal) > 1e-6f ? glm::normalize(normal) : perpendicular(t);
            const glm::vec3 binormal = glm::cross(t, normal);
            for (int k = 0; k <= sides; ++k)
            {
                const float angle = 2.0f * Pi * static_cast<float>(k) / static_cast<float>(sides);
                const glm::vec3 dir = normal * std::cos(angle) + binormal * std::sin(angle);
                mesh.positions.push_back(points[i] + dir * radii[i]);
                mesh.normals.push_back(dir);
                mesh.texCoords.emplace_back(static_cast<float>(k) / static_cast<float>(sides), frames[i].v * s.textureScale);
            }
        }
        for (std::uint32_t i = 0; i + 1 < n; ++i)
            for (std::uint32_t k = 0; k < static_cast<std::uint32_t>(sides); ++k)
            {
                const std::uint32_t a = first + i * ring + k, b = a + ring;
                mesh.indices.emplace_back(a, a + 1, b);
                mesh.indices.emplace_back(a + 1, b + 1, b);
            }

        // Close the tip with a short point, and a root's base with a flat cap
        auto cap = [&](std::size_t i, glm::vec3 centre, glm::vec3 normal, bool forward) {
            const auto c = static_cast<std::uint32_t>(mesh.positions.size());
            mesh.positions.push_back(centre);
            mesh.normals.push_back(normal);
            mesh.texCoords.emplace_back(0.5f, frames[i].v * s.textureScale);
            const std::uint32_t base = first + static_cast<std::uint32_t>(i) * ring;
            for (std::uint32_t k = 0; k < static_cast<std::uint32_t>(sides); ++k)
            {
                if (forward)
                    mesh.indices.emplace_back(base + k, base + k + 1, c);
                else
                    mesh.indices.emplace_back(base + k + 1, base + k, c);
            }
        };
        if (radii.back() > 1e-6f)
            cap(n - 1, points.back() + frames[n - 1].tangent * (radii.back() * 0.6f), frames[n - 1].tangent, true);
        if (branch.parent < 0 && radii.front() > 1e-6f)
            cap(0, points.front(), -frames[0].tangent, false);
    }
    return mesh;
}
