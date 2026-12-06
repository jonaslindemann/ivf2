#include <ivfproc/mesh_ops.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <numbers>
#include <unordered_map>

using namespace ivfproc;

namespace {

constexpr float Pi = std::numbers::pi_v<float>;

// Key of an exact position (vertices at the same position)
struct PositionKey {
    float x, y, z;
    bool operator==(const PositionKey &) const = default;
};

struct PositionKeyHash {
    std::size_t operator()(const PositionKey &k) const
    {
        auto h = [](float f) {
            std::uint32_t bits;
            static_assert(sizeof(bits) == sizeof(f));
            std::memcpy(&bits, &f, sizeof(f));
            return bits;
        };
        return (static_cast<std::size_t>(h(k.x)) * 73856093u) ^ (static_cast<std::size_t>(h(k.y)) * 19349663u) ^
               (static_cast<std::size_t>(h(k.z)) * 83492791u);
    }
};

// Id per distinct position, for each vertex
std::vector<std::uint32_t> positionIds(const ivf::MeshData &mesh, std::uint32_t &count)
{
    std::unordered_map<PositionKey, std::uint32_t, PositionKeyHash> ids;
    std::vector<std::uint32_t> result(mesh.positions.size());
    count = 0;
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
    {
        const glm::vec3 &p = mesh.positions[i];
        // +0.0f turns -0 into 0, so they share a key
        const PositionKey key{p.x + 0.0f, p.y + 0.0f, p.z + 0.0f};
        auto [it, inserted] = ids.emplace(key, count);
        if (inserted)
            ++count;
        result[i] = it->second;
    }
    return result;
}

glm::vec3 faceNormal(const ivf::MeshData &mesh, const glm::uvec3 &t)
{
    const glm::vec3 n =
        glm::cross(mesh.positions[t.y] - mesh.positions[t.x], mesh.positions[t.z] - mesh.positions[t.x]);
    const float len = glm::length(n);
    return len > 0.0f ? n / len : glm::vec3(0.0f);
}

float cornerAngle(const glm::vec3 &at, const glm::vec3 &a, const glm::vec3 &b)
{
    const glm::vec3 u = a - at, v = b - at;
    const float lu = glm::length(u), lv = glm::length(v);
    if (lu == 0.0f || lv == 0.0f)
        return 0.0f;
    return std::acos(std::clamp(glm::dot(u, v) / (lu * lv), -1.0f, 1.0f));
}

glm::vec2 planarUv(glm::vec3 p, glm::vec3 normal, float scale)
{
    const glm::vec3 n = glm::normalize(normal);
    const glm::vec3 helper = std::abs(n.y) < 0.99f ? glm::vec3(0, 1, 0) : glm::vec3(0, 0, 1);
    const glm::vec3 u = glm::normalize(glm::cross(helper, n));
    const glm::vec3 v = glm::cross(n, u);
    // v grows downwards in the image (v = 0 at the top), so the projection is upright
    return glm::vec2(glm::dot(p, u), -glm::dot(p, v)) * scale;
}

} // namespace

void ivfproc::ensureAttributes(ivf::MeshData &mesh)
{
    const std::size_t n = mesh.positions.size();
    mesh.normals.resize(n, glm::vec3(0.0f, 1.0f, 0.0f));
    mesh.texCoords.resize(n, glm::vec2(0.0f));
    if (!mesh.colors.empty())
        mesh.colors.resize(n, glm::vec4(1.0f));
}

void ivfproc::append(ivf::MeshData &dst, const ivf::MeshData &src)
{
    ivf::MeshData copy = src;
    ensureAttributes(copy);
    ensureAttributes(dst);
    const auto offset = static_cast<std::uint32_t>(dst.positions.size());
    const bool dstColors = !dst.colors.empty(), srcColors = !copy.colors.empty();
    if (dstColors != srcColors)
    {
        // Mixed: give the side without colours white
        if (!dstColors)
            dst.colors.assign(dst.positions.size(), glm::vec4(1.0f));
        if (!srcColors)
            copy.colors.assign(copy.positions.size(), glm::vec4(1.0f));
    }
    dst.positions.insert(dst.positions.end(), copy.positions.begin(), copy.positions.end());
    dst.normals.insert(dst.normals.end(), copy.normals.begin(), copy.normals.end());
    dst.texCoords.insert(dst.texCoords.end(), copy.texCoords.begin(), copy.texCoords.end());
    dst.colors.insert(dst.colors.end(), copy.colors.begin(), copy.colors.end());
    for (const glm::uvec3 &t : copy.indices)
        dst.indices.push_back(t + glm::uvec3(offset));
}

ivf::MeshData ivfproc::merge(std::span<const ivf::MeshData> meshes)
{
    ivf::MeshData result;
    for (const auto &mesh : meshes)
        append(result, mesh);
    return result;
}

void ivfproc::transform(ivf::MeshData &mesh, const glm::mat4 &matrix)
{
    const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(matrix)));
    for (auto &p : mesh.positions)
        p = glm::vec3(matrix * glm::vec4(p, 1.0f));
    for (auto &n : mesh.normals)
    {
        const glm::vec3 t = normalMatrix * n;
        const float len = glm::length(t);
        n = len > 0.0f ? t / len : t;
    }
    // A mirroring transform turns the triangles inside out: keep them counter-clockwise
    if (glm::determinant(glm::mat3(matrix)) < 0.0f)
        for (auto &t : mesh.indices)
            std::swap(t.y, t.z);
}

void ivfproc::flip(ivf::MeshData &mesh)
{
    for (auto &t : mesh.indices)
        std::swap(t.y, t.z);
    for (auto &n : mesh.normals)
        n = -n;
}

std::size_t ivfproc::weld(ivf::MeshData &mesh, float tolerance)
{
    ensureAttributes(mesh);
    const float cell = std::max(tolerance, 1e-12f);
    // Hash grid of cells of size tolerance: a match is in this or a neighbouring cell
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> grid;
    auto cellKey = [](glm::ivec3 c) {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.x) & 0x1fffff) << 42) |
               (static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.y) & 0x1fffff) << 21) |
               static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.z) & 0x1fffff);
    };

    std::vector<std::uint32_t> remap(mesh.positions.size());
    ivf::MeshData out;
    const bool colors = !mesh.colors.empty();
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
    {
        const glm::vec3 &p = mesh.positions[i];
        const glm::ivec3 c(glm::floor(p / cell));
        std::int64_t found = -1;
        for (int dz = -1; dz <= 1 && found < 0; ++dz)
            for (int dy = -1; dy <= 1 && found < 0; ++dy)
                for (int dx = -1; dx <= 1 && found < 0; ++dx)
                    if (auto it = grid.find(cellKey(c + glm::ivec3(dx, dy, dz))); it != grid.end())
                        for (std::uint32_t candidate : it->second)
                            if (glm::distance(out.positions[candidate], p) <= tolerance)
                            {
                                found = candidate;
                                break;
                            }
        if (found >= 0)
        {
            remap[i] = static_cast<std::uint32_t>(found);
            continue;
        }
        const auto index = static_cast<std::uint32_t>(out.positions.size());
        out.positions.push_back(p);
        out.normals.push_back(mesh.normals[i]);
        out.texCoords.push_back(mesh.texCoords[i]);
        if (colors)
            out.colors.push_back(mesh.colors[i]);
        grid[cellKey(c)].push_back(index);
        remap[i] = index;
    }
    for (const auto &t : mesh.indices)
    {
        const glm::uvec3 r(remap[t.x], remap[t.y], remap[t.z]);
        if (r.x != r.y && r.y != r.z && r.x != r.z)
            out.indices.push_back(r);
    }
    const std::size_t removed = mesh.positions.size() - out.positions.size();
    mesh = std::move(out);
    return removed;
}

void ivfproc::computeNormals(ivf::MeshData &mesh, float creaseAngleDegrees)
{
    ensureAttributes(mesh);
    const std::size_t triangles = mesh.indices.size();
    std::vector<glm::vec3> faceNormals(triangles);
    for (std::size_t t = 0; t < triangles; ++t)
        faceNormals[t] = faceNormal(mesh, mesh.indices[t]);

    // Corners (triangle, corner) grouped by position
    std::uint32_t positionCount = 0;
    const auto ids = positionIds(mesh, positionCount);
    std::vector<std::vector<std::uint32_t>> cornersAt(positionCount); // corner = 3 * triangle + k
    std::vector<float> angles(triangles * 3);
    for (std::size_t t = 0; t < triangles; ++t)
    {
        const auto &tri = mesh.indices[t];
        for (int k = 0; k < 3; ++k)
        {
            const std::uint32_t v = tri[k];
            angles[t * 3 + static_cast<std::size_t>(k)] =
                cornerAngle(mesh.positions[v], mesh.positions[tri[(k + 1) % 3]], mesh.positions[tri[(k + 2) % 3]]);
            cornersAt[ids[v]].push_back(static_cast<std::uint32_t>(t * 3 + static_cast<std::size_t>(k)));
        }
    }

    const bool smoothAll = creaseAngleDegrees >= 180.0f;
    const float cosCrease = std::cos(glm::radians(std::clamp(creaseAngleDegrees, 0.0f, 180.0f)));

    // A normal per corner: the angle-weighted sum over the corners at the same position whose
    // faces are within the crease angle of this corner's face
    std::vector<glm::vec3> cornerNormals(triangles * 3, glm::vec3(0.0f));
    for (const auto &corners : cornersAt)
    {
        if (smoothAll)
        {
            glm::vec3 sum(0.0f);
            for (std::uint32_t c : corners)
                sum += faceNormals[c / 3] * angles[c];
            const float len = glm::length(sum);
            const glm::vec3 n = len > 0.0f ? sum / len : glm::vec3(0.0f, 1.0f, 0.0f);
            for (std::uint32_t c : corners)
                cornerNormals[c] = n;
            continue;
        }
        for (std::uint32_t c : corners)
        {
            const glm::vec3 &fc = faceNormals[c / 3];
            glm::vec3 sum(0.0f);
            for (std::uint32_t other : corners)
                if (glm::dot(fc, faceNormals[other / 3]) >= cosCrease - 1e-6f)
                    sum += faceNormals[other / 3] * angles[other];
            const float len = glm::length(sum);
            cornerNormals[c] = len > 0.0f ? sum / len : fc;
        }
    }

    // Vertices whose corners got different normals are split
    std::vector<std::vector<std::pair<glm::vec3, std::uint32_t>>> variants(mesh.positions.size());
    ivf::MeshData out;
    out.positions = mesh.positions;
    out.texCoords = mesh.texCoords;
    out.colors = mesh.colors;
    out.normals.assign(mesh.positions.size(), glm::vec3(0.0f, 1.0f, 0.0f));
    std::vector<bool> assigned(mesh.positions.size(), false);
    out.indices.resize(triangles);
    for (std::size_t t = 0; t < triangles; ++t)
        for (int k = 0; k < 3; ++k)
        {
            const std::uint32_t v = mesh.indices[t][k];
            const glm::vec3 &n = cornerNormals[t * 3 + static_cast<std::size_t>(k)];
            std::uint32_t index = v;
            if (!assigned[v])
            {
                assigned[v] = true;
                out.normals[v] = n;
                variants[v].emplace_back(n, v);
            }
            else
            {
                bool found = false;
                for (const auto &[normal, idx] : variants[v])
                    if (glm::dot(normal, n) > 0.9999f)
                    {
                        index = idx;
                        found = true;
                        break;
                    }
                if (!found)
                {
                    index = static_cast<std::uint32_t>(out.positions.size());
                    out.positions.push_back(mesh.positions[v]);
                    out.texCoords.push_back(mesh.texCoords[v]);
                    if (!mesh.colors.empty())
                        out.colors.push_back(mesh.colors[v]);
                    out.normals.push_back(n);
                    variants[v].emplace_back(n, index);
                }
            }
            out.indices[t][k] = index;
        }
    mesh = std::move(out);
}

std::vector<glm::vec4> ivfproc::computeTangents(const ivf::MeshData &mesh)
{
    // E. Lengyel, "Computing Tangent Space Basis Vectors for an Arbitrary Mesh" (2001)
    const std::size_t n = mesh.positions.size();
    std::vector<glm::vec3> tan(n, glm::vec3(0.0f)), bitan(n, glm::vec3(0.0f));
    if (mesh.texCoords.size() < n || mesh.normals.size() < n)
        return std::vector<glm::vec4>(n, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
    for (const auto &t : mesh.indices)
    {
        const glm::vec3 e1 = mesh.positions[t.y] - mesh.positions[t.x];
        const glm::vec3 e2 = mesh.positions[t.z] - mesh.positions[t.x];
        const glm::vec2 d1 = mesh.texCoords[t.y] - mesh.texCoords[t.x];
        const glm::vec2 d2 = mesh.texCoords[t.z] - mesh.texCoords[t.x];
        const float det = d1.x * d2.y - d2.x * d1.y;
        if (std::abs(det) < 1e-12f)
            continue;
        const float r = 1.0f / det;
        const glm::vec3 sdir = (e1 * d2.y - e2 * d1.y) * r;
        const glm::vec3 tdir = (e2 * d1.x - e1 * d2.x) * r;
        for (std::uint32_t v : {t.x, t.y, t.z})
        {
            tan[v] += sdir;
            bitan[v] += tdir;
        }
    }
    std::vector<glm::vec4> result(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const glm::vec3 &nn = mesh.normals[i];
        glm::vec3 t = tan[i] - nn * glm::dot(nn, tan[i]);
        if (glm::length(t) < 1e-12f)
        {
            // No texture gradient: any vector perpendicular to the normal
            t = glm::cross(std::abs(nn.y) < 0.99f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0), nn);
        }
        t = glm::normalize(t);
        const float w = glm::dot(glm::cross(nn, t), bitan[i]) < 0.0f ? -1.0f : 1.0f;
        result[i] = glm::vec4(t, w);
    }
    return result;
}

ivf::MeshData ivfproc::subdivideLoop(const ivf::MeshData &input, int levels)
{
    // C. Loop, "Smooth Subdivision Surfaces Based on Triangles" (1987), with Warren's weights
    ivf::MeshData mesh = input;
    ensureAttributes(mesh);
    for (int level = 0; level < levels; ++level)
    {
        std::uint32_t positionCount = 0;
        const auto pid = positionIds(mesh, positionCount);

        // Topological edges (between positions) and their opposite positions
        auto edgeKey = [](std::uint32_t a, std::uint32_t b) {
            return a < b ? (static_cast<std::uint64_t>(a) << 32) | b : (static_cast<std::uint64_t>(b) << 32) | a;
        };
        std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> opposite;
        for (const auto &t : mesh.indices)
            for (int k = 0; k < 3; ++k)
            {
                const std::uint32_t a = pid[t[k]], b = pid[t[(k + 1) % 3]], c = pid[t[(k + 2) % 3]];
                opposite[edgeKey(a, b)].push_back(c);
            }

        // Position of each topological vertex (any vertex with that id)
        std::vector<glm::vec3> position(positionCount);
        for (std::size_t v = 0; v < mesh.positions.size(); ++v)
            position[pid[v]] = mesh.positions[v];

        // Neighbours, and boundary neighbours, per topological vertex
        std::vector<std::vector<std::uint32_t>> neighbours(positionCount), boundary(positionCount);
        for (const auto &[key, opp] : opposite)
        {
            const auto a = static_cast<std::uint32_t>(key >> 32), b = static_cast<std::uint32_t>(key & 0xffffffffu);
            neighbours[a].push_back(b);
            neighbours[b].push_back(a);
            if (opp.size() == 1)
            {
                boundary[a].push_back(b);
                boundary[b].push_back(a);
            }
        }

        // Even vertices: smoothed old positions
        std::vector<glm::vec3> even(positionCount);
        for (std::uint32_t v = 0; v < positionCount; ++v)
        {
            if (boundary[v].size() >= 2)
            {
                even[v] = 0.75f * position[v] + 0.125f * (position[boundary[v][0]] + position[boundary[v][1]]);
                continue;
            }
            const auto n = static_cast<float>(neighbours[v].size());
            if (n < 2.0f)
            {
                even[v] = position[v];
                continue;
            }
            const float beta = n > 3.0f ? 3.0f / (8.0f * n) : 3.0f / 16.0f;
            glm::vec3 sum(0.0f);
            for (std::uint32_t u : neighbours[v])
                sum += position[u];
            even[v] = (1.0f - n * beta) * position[v] + beta * sum;
        }

        // Output: old vertices (moved), then one new vertex per (attribute) edge
        ivf::MeshData out;
        const bool colors = !mesh.colors.empty();
        out.positions.resize(mesh.positions.size());
        for (std::size_t v = 0; v < mesh.positions.size(); ++v)
            out.positions[v] = even[pid[v]];
        out.texCoords = mesh.texCoords;
        out.colors = mesh.colors;

        std::unordered_map<std::uint64_t, std::uint32_t> edgeVertex; // by vertex (not position) pair
        auto midpoint = [&](std::uint32_t va, std::uint32_t vb) {
            const std::uint64_t key = edgeKey(va, vb);
            if (auto it = edgeVertex.find(key); it != edgeVertex.end())
                return it->second;
            const std::uint32_t a = pid[va], b = pid[vb];
            const auto &opp = opposite[edgeKey(a, b)];
            glm::vec3 p;
            if (opp.size() == 2)
                p = 0.375f * (position[a] + position[b]) + 0.125f * (position[opp[0]] + position[opp[1]]);
            else
                p = 0.5f * (position[a] + position[b]);
            const auto index = static_cast<std::uint32_t>(out.positions.size());
            out.positions.push_back(p);
            out.texCoords.push_back(0.5f * (mesh.texCoords[va] + mesh.texCoords[vb]));
            if (colors)
                out.colors.push_back(0.5f * (mesh.colors[va] + mesh.colors[vb]));
            edgeVertex.emplace(key, index);
            return index;
        };

        for (const auto &t : mesh.indices)
        {
            const std::uint32_t ab = midpoint(t.x, t.y), bc = midpoint(t.y, t.z), ca = midpoint(t.z, t.x);
            out.indices.emplace_back(t.x, ab, ca);
            out.indices.emplace_back(t.y, bc, ab);
            out.indices.emplace_back(t.z, ca, bc);
            out.indices.emplace_back(ab, bc, ca);
        }
        out.normals.assign(out.positions.size(), glm::vec3(0.0f));
        mesh = std::move(out);
        computeNormals(mesh);
    }
    return mesh;
}

void ivfproc::projectPlanar(ivf::MeshData &mesh, glm::vec3 normal, float scale)
{
    ensureAttributes(mesh);
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
        mesh.texCoords[i] = planarUv(mesh.positions[i], normal, scale);
}

void ivfproc::projectBox(ivf::MeshData &mesh, float scale)
{
    ensureAttributes(mesh);
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
    {
        const glm::vec3 n = mesh.normals[i];
        const glm::vec3 a = glm::abs(n);
        glm::vec3 axis(0.0f);
        if (a.x >= a.y && a.x >= a.z)
            axis.x = n.x < 0.0f ? -1.0f : 1.0f;
        else if (a.y >= a.z)
            axis.y = n.y < 0.0f ? -1.0f : 1.0f;
        else
            axis.z = n.z < 0.0f ? -1.0f : 1.0f;
        mesh.texCoords[i] = planarUv(mesh.positions[i], axis, scale);
    }
}

void ivfproc::projectCylindrical(ivf::MeshData &mesh, float scale)
{
    ensureAttributes(mesh);
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
    {
        const glm::vec3 &p = mesh.positions[i];
        const float u = std::atan2(p.z, p.x) / (2.0f * Pi) + 0.5f;
        mesh.texCoords[i] = glm::vec2(u, -p.y * scale);
    }
}

void ivfproc::projectSpherical(ivf::MeshData &mesh)
{
    ensureAttributes(mesh);
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
    {
        const glm::vec3 &p = mesh.positions[i];
        const float r = glm::length(p);
        if (r == 0.0f)
        {
            mesh.texCoords[i] = glm::vec2(0.5f);
            continue;
        }
        const float u = std::atan2(p.z, p.x) / (2.0f * Pi) + 0.5f;
        const float v = std::acos(std::clamp(p.y / r, -1.0f, 1.0f)) / Pi; // 0 at the top
        mesh.texCoords[i] = glm::vec2(u, v);
    }
}

void ivfproc::displace(ivf::MeshData &mesh, const ScalarFunction &height, float amount, bool recomputeNormals)
{
    ensureAttributes(mesh);
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
        mesh.positions[i] += mesh.normals[i] * (height(mesh.positions[i]) * amount);
    if (recomputeNormals)
        computeNormals(mesh);
}

float ivfproc::surfaceArea(const ivf::MeshData &mesh)
{
    float sum = 0.0f;
    for (const auto &t : mesh.indices)
        sum += 0.5f * glm::length(glm::cross(mesh.positions[t.y] - mesh.positions[t.x],
                                             mesh.positions[t.z] - mesh.positions[t.x]));
    return sum;
}

float ivfproc::volume(const ivf::MeshData &mesh)
{
    float sum = 0.0f;
    for (const auto &t : mesh.indices)
        sum += glm::dot(mesh.positions[t.x], glm::cross(mesh.positions[t.y], mesh.positions[t.z]));
    return sum / 6.0f;
}

std::vector<glm::uvec3> ivfproc::triangulate(std::span<const glm::vec2> polygon)
{
    std::vector<glm::uvec3> triangles;
    const std::size_t n = polygon.size();
    if (n < 3)
        return triangles;
    float area = 0.0f;
    for (std::size_t i = 0; i < n; ++i)
    {
        const glm::vec2 a = polygon[i], b = polygon[(i + 1) % n];
        area += a.x * b.y - b.x * a.y;
    }
    // Work on a counter-clockwise list of indices
    std::vector<std::uint32_t> ring(n);
    for (std::size_t i = 0; i < n; ++i)
        ring[i] = static_cast<std::uint32_t>(area >= 0.0f ? i : n - 1 - i);

    auto cross = [](glm::vec2 a, glm::vec2 b, glm::vec2 c) {
        return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    };
    auto inside = [&](glm::vec2 p, glm::vec2 a, glm::vec2 b, glm::vec2 c) {
        return cross(a, b, p) >= 0.0f && cross(b, c, p) >= 0.0f && cross(c, a, p) >= 0.0f;
    };
    std::size_t guard = 0;
    while (ring.size() > 3 && guard < n * n)
    {
        bool clipped = false;
        const std::size_t m = ring.size();
        for (std::size_t i = 0; i < m; ++i)
        {
            const std::uint32_t ia = ring[(i + m - 1) % m], ib = ring[i], ic = ring[(i + 1) % m];
            const glm::vec2 a = polygon[ia], b = polygon[ib], c = polygon[ic];
            if (cross(a, b, c) <= 0.0f)
                continue; // reflex or degenerate corner
            bool ear = true;
            for (std::uint32_t k : ring)
                if (k != ia && k != ib && k != ic && polygon[k] != a && polygon[k] != b && polygon[k] != c &&
                    inside(polygon[k], a, b, c))
                {
                    ear = false;
                    break;
                }
            if (!ear)
                continue;
            triangles.emplace_back(ia, ib, ic);
            ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
        if (!clipped)
        {
            // Degenerate input (collinear points, self-touching): clip the first corner anyway
            triangles.emplace_back(ring[ring.size() - 1], ring[0], ring[1]);
            ring.erase(ring.begin());
        }
        ++guard;
    }
    if (ring.size() == 3)
        triangles.emplace_back(ring[0], ring[1], ring[2]);
    return triangles;
}

ivf::MeshData ivfproc::polygonMesh(std::span<const glm::vec3> polygon, glm::vec3 up)
{
    ivf::MeshData mesh;
    const std::size_t n = polygon.size();
    if (n < 3)
        return mesh;
    // Newell's normal: the polygon's orientation, robust for concave polygons
    glm::vec3 normal(0.0f);
    for (std::size_t i = 0; i < n; ++i)
    {
        const glm::vec3 a = polygon[i], b = polygon[(i + 1) % n];
        normal += glm::vec3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
    }
    if (glm::length(normal) < 1e-12f)
        return mesh;
    normal = glm::normalize(normal);
    const bool flip = glm::length(up) > 0.0f && glm::dot(normal, up) < 0.0f;
    if (flip)
        normal = -normal;
    // A frame in the plane, u along the first edge
    glm::vec3 u = polygon[1] - polygon[0];
    u = u - normal * glm::dot(u, normal);
    if (glm::length(u) < 1e-8f)
        u = std::abs(normal.x) < 0.9f ? glm::cross(normal, glm::vec3(1, 0, 0)) : glm::cross(normal, glm::vec3(0, 1, 0));
    u = glm::normalize(u);
    const glm::vec3 v = glm::cross(normal, u);
    std::vector<glm::vec2> flat(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const glm::vec3 d = polygon[i] - polygon[0];
        flat[i] = glm::vec2(glm::dot(d, u), glm::dot(d, v));
        mesh.positions.push_back(polygon[i]);
        mesh.normals.push_back(normal);
        mesh.texCoords.push_back(flat[i]);
    }
    mesh.indices = triangulate(flat); // counter-clockwise in (u, v), so facing +normal
    return mesh;
}

// ---------------------------------------------------------------------------------------------
// Polygon meshes and Catmull-Clark subdivision

namespace {

std::uint64_t edgeKey64(std::uint32_t a, std::uint32_t b)
{
    return a < b ? (static_cast<std::uint64_t>(a) << 32) | b : (static_cast<std::uint64_t>(b) << 32) | a;
}

} // namespace

ivfproc::PolyMesh ivfproc::PolyMesh::fromMeshData(const ivf::MeshData &mesh, float tolerance, float flatDegrees)
{
    PolyMesh out;
    // Positions joined on a grid of the tolerance
    std::unordered_map<PositionKey, std::uint32_t, PositionKeyHash> ids;
    std::vector<std::uint32_t> pid(mesh.positions.size());
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
    {
        const glm::vec3 &p = mesh.positions[i];
        const glm::vec3 q = tolerance > 0.0f ? glm::round(p / tolerance) * tolerance : p;
        const PositionKey key{q.x + 0.0f, q.y + 0.0f, q.z + 0.0f};
        const auto [it, inserted] = ids.emplace(key, static_cast<std::uint32_t>(out.positions.size()));
        if (inserted)
            out.positions.push_back(p);
        pid[i] = it->second;
    }
    const bool uv = mesh.texCoords.size() >= mesh.positions.size();

    // Triangles on the joined positions (degenerate ones dropped), edges to triangle corners
    std::vector<glm::uvec3> tris; // original vertex indices
    std::vector<glm::vec3> normals;
    for (const auto &t : mesh.indices)
    {
        if (pid[t.x] == pid[t.y] || pid[t.y] == pid[t.z] || pid[t.z] == pid[t.x])
            continue;
        const glm::vec3 n = glm::cross(mesh.positions[t.y] - mesh.positions[t.x], mesh.positions[t.z] - mesh.positions[t.x]);
        tris.push_back(t);
        normals.push_back(glm::length(n) > 0.0f ? glm::normalize(n) : n);
    }
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> edgeCorners; // 3 * triangle + k: edge k -> k+1
    for (std::uint32_t t = 0; t < tris.size(); ++t)
        for (std::uint32_t k = 0; k < 3; ++k)
            edgeCorners[edgeKey64(pid[tris[t][k]], pid[tris[t][(k + 1) % 3]])].push_back(3 * t + k);
    auto longest = [&](std::uint32_t t) {
        std::uint32_t best = 0;
        float bestLength = -1.0f;
        for (std::uint32_t k = 0; k < 3; ++k)
        {
            const float l = glm::distance(mesh.positions[tris[t][k]], mesh.positions[tris[t][(k + 1) % 3]]);
            if (l > bestLength * (1.0f + 1e-5f))
            {
                best = k;
                bestLength = l;
            }
        }
        return best;
    };

    // Pair triangles across their longest edge into flat, convex quads
    const float flat = std::cos(glm::radians(flatDegrees));
    std::vector<std::int64_t> partner(tris.size(), -1);
    std::vector<std::vector<std::uint32_t>> faceVertices; // original vertex indices per face
    for (std::uint32_t t = 0; t < tris.size(); ++t)
    {
        if (partner[t] >= 0)
            continue;
        const std::uint32_t k = longest(t);
        const auto &corners = edgeCorners[edgeKey64(pid[tris[t][k]], pid[tris[t][(k + 1) % 3]])];
        if (corners.size() != 2)
            continue;
        const std::uint32_t other = corners[0] / 3 == t ? corners[1] : corners[0];
        const std::uint32_t o = other / 3, ko = other % 3;
        if (o == t || partner[o] >= 0 || longest(o) != ko || glm::dot(normals[t], normals[o]) < flat)
            continue;
        // Same orientation: t has a -> b, o has b -> a
        if (pid[tris[o][ko]] != pid[tris[t][(k + 1) % 3]])
            continue;
        const std::array<std::uint32_t, 4> quad = {tris[t][k], tris[o][(ko + 2) % 3], tris[t][(k + 1) % 3],
                                                   tris[t][(k + 2) % 3]};
        bool convex = true;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const glm::vec3 &p0 = mesh.positions[quad[i]], &p1 = mesh.positions[quad[(i + 1) % 4]],
                            &p2 = mesh.positions[quad[(i + 2) % 4]];
            convex = convex && glm::dot(glm::cross(p1 - p0, p2 - p1), normals[t]) > 0.0f;
        }
        if (!convex)
            continue;
        partner[t] = o;
        partner[o] = t;
        faceVertices.push_back({quad.begin(), quad.end()});
    }
    for (std::uint32_t t = 0; t < tris.size(); ++t)
        if (partner[t] < 0)
            faceVertices.push_back({tris[t].x, tris[t].y, tris[t].z});

    out.faces.reserve(faceVertices.size());
    if (uv)
        out.texCoords.reserve(faceVertices.size());
    for (const auto &face : faceVertices)
    {
        std::vector<std::uint32_t> f;
        std::vector<glm::vec2> t;
        for (const std::uint32_t v : face)
        {
            f.push_back(pid[v]);
            if (uv)
                t.push_back(mesh.texCoords[v]);
        }
        out.faces.push_back(std::move(f));
        if (uv)
            out.texCoords.push_back(std::move(t));
    }
    return out;
}

ivf::MeshData ivfproc::PolyMesh::toMeshData(float creaseAngleDegrees) const
{
    ivf::MeshData out;
    const bool uv = texCoords.size() == faces.size();
    // One vertex per position and texture coordinate
    std::vector<std::vector<std::pair<glm::vec2, std::uint32_t>>> vertices(positions.size());
    auto vertex = [&](std::uint32_t p, glm::vec2 t) {
        for (const auto &[coord, index] : vertices[p])
            if (coord == t)
                return index;
        const auto index = static_cast<std::uint32_t>(out.positions.size());
        out.positions.push_back(positions[p]);
        out.texCoords.push_back(t);
        out.normals.emplace_back(0.0f);
        vertices[p].emplace_back(t, index);
        return index;
    };
    for (std::size_t f = 0; f < faces.size(); ++f)
    {
        const auto &face = faces[f];
        if (face.size() < 3)
            continue;
        std::vector<std::uint32_t> corners(face.size());
        for (std::size_t i = 0; i < face.size(); ++i)
            corners[i] = vertex(face[i], uv ? texCoords[f][i] : glm::vec2(0.0f));
        for (std::size_t i = 1; i + 1 < corners.size(); ++i)
            out.indices.emplace_back(corners[0], corners[i], corners[i + 1]);
    }
    computeNormals(out, creaseAngleDegrees);
    return out;
}

std::size_t ivfproc::PolyMesh::faceCount(std::size_t corners) const
{
    return static_cast<std::size_t>(
        std::count_if(faces.begin(), faces.end(), [corners](const auto &f) { return f.size() == corners; }));
}

ivfproc::PolyMesh ivfproc::subdivideCatmullClark(const PolyMesh &input, int levels)
{
    // E. Catmull, J. Clark, "Recursively generated B-spline surfaces on arbitrary topological
    // meshes" (1978); boundaries as cubic B-spline curves
    PolyMesh mesh = input;
    for (int level = 0; level < levels; ++level)
    {
        const std::size_t vertexCount = mesh.positions.size(), faceCount = mesh.faces.size();
        const bool uv = mesh.texCoords.size() == faceCount;

        struct Edge {
            std::uint32_t a, b;
            int faces{0};
            glm::vec3 faceSum{0.0f};
        };
        std::vector<Edge> edges;
        std::unordered_map<std::uint64_t, std::uint32_t> edgeIndex;
        std::vector<std::vector<std::uint32_t>> faceEdges(faceCount); // edge i: corner i -> i + 1
        std::vector<glm::vec3> facePoints(faceCount, glm::vec3(0.0f));
        for (std::size_t f = 0; f < faceCount; ++f)
        {
            const auto &face = mesh.faces[f];
            for (const std::uint32_t v : face)
                facePoints[f] += mesh.positions[v];
            facePoints[f] /= static_cast<float>(std::max<std::size_t>(face.size(), 1));
            for (std::size_t i = 0; i < face.size(); ++i)
            {
                const std::uint32_t a = face[i], b = face[(i + 1) % face.size()];
                const auto [it, inserted] = edgeIndex.emplace(edgeKey64(a, b), static_cast<std::uint32_t>(edges.size()));
                if (inserted)
                    edges.push_back({a, b});
                Edge &e = edges[it->second];
                ++e.faces;
                e.faceSum += facePoints[f];
                faceEdges[f].push_back(it->second);
            }
        }

        // Per vertex: sums of the adjacent face points and edge midpoints, boundary neighbours
        std::vector<glm::vec3> faceSum(vertexCount, glm::vec3(0.0f)), midSum(vertexCount, glm::vec3(0.0f));
        std::vector<int> faceN(vertexCount, 0), edgeN(vertexCount, 0);
        std::vector<std::vector<std::uint32_t>> boundary(vertexCount);
        std::vector<bool> corner(vertexCount, false);
        for (std::size_t f = 0; f < faceCount; ++f)
            for (const std::uint32_t v : mesh.faces[f])
            {
                faceSum[v] += facePoints[f];
                ++faceN[v];
            }
        for (const Edge &e : edges)
        {
            const glm::vec3 mid = 0.5f * (mesh.positions[e.a] + mesh.positions[e.b]);
            for (const std::uint32_t v : {e.a, e.b})
            {
                midSum[v] += mid;
                ++edgeN[v];
            }
            if (e.faces == 1)
            {
                boundary[e.a].push_back(e.b);
                boundary[e.b].push_back(e.a);
            }
            else if (e.faces > 2)
                corner[e.a] = corner[e.b] = true; // non-manifold: kept in place
        }

        PolyMesh out;
        out.positions.resize(vertexCount + edges.size() + faceCount);
        for (std::size_t v = 0; v < vertexCount; ++v)
        {
            const glm::vec3 &p = mesh.positions[v];
            glm::vec3 q = p;
            if (!corner[v] && boundary[v].size() == 2)
                q = 0.75f * p + 0.125f * (mesh.positions[boundary[v][0]] + mesh.positions[boundary[v][1]]);
            else if (!corner[v] && boundary[v].empty() && edgeN[v] >= 3 && faceN[v] > 0)
            {
                const auto n = static_cast<float>(edgeN[v]);
                q = (faceSum[v] / static_cast<float>(faceN[v]) + 2.0f * midSum[v] / n + (n - 3.0f) * p) / n;
            }
            out.positions[v] = q;
        }
        for (std::size_t e = 0; e < edges.size(); ++e)
        {
            const Edge &edge = edges[e];
            const glm::vec3 mid = 0.5f * (mesh.positions[edge.a] + mesh.positions[edge.b]);
            out.positions[vertexCount + e] = edge.faces == 2 ? 0.5f * mid + 0.25f * edge.faceSum : mid;
        }
        for (std::size_t f = 0; f < faceCount; ++f)
            out.positions[vertexCount + edges.size() + f] = facePoints[f];

        // Each face of n corners: n quads (corner, next edge point, face point, previous edge point)
        out.faces.reserve(faceCount * 4);
        if (uv)
            out.texCoords.reserve(faceCount * 4);
        for (std::size_t f = 0; f < faceCount; ++f)
        {
            const auto &face = mesh.faces[f];
            const std::size_t n = face.size();
            const auto center = static_cast<std::uint32_t>(vertexCount + edges.size() + f);
            glm::vec2 centerUv(0.0f);
            if (uv)
            {
                for (const auto &t : mesh.texCoords[f])
                    centerUv += t;
                centerUv /= static_cast<float>(std::max<std::size_t>(n, 1));
            }
            for (std::size_t i = 0; i < n; ++i)
            {
                const std::size_t prev = (i + n - 1) % n;
                out.faces.push_back({face[i], static_cast<std::uint32_t>(vertexCount + faceEdges[f][i]), center,
                                     static_cast<std::uint32_t>(vertexCount + faceEdges[f][prev])});
                if (uv)
                {
                    const auto &t = mesh.texCoords[f];
                    out.texCoords.push_back(
                        {t[i], 0.5f * (t[i] + t[(i + 1) % n]), centerUv, 0.5f * (t[prev] + t[i])});
                }
            }
        }
        mesh = std::move(out);
    }
    return mesh;
}

ivf::MeshData ivfproc::subdivideCatmullClark(const ivf::MeshData &mesh, int levels)
{
    return subdivideCatmullClark(PolyMesh::fromMeshData(mesh), levels).toMeshData();
}
