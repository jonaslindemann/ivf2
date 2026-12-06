#include <ivfproc/mesh_ops.h>

#include <algorithm>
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
