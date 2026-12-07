#include <ivfproc/voxels.h>

#include <ivf/marching_cubes.h>

#include <algorithm>
#include <cmath>

using namespace ivfproc;

VoxelGrid::VoxelGrid(glm::ivec3 gridSize, float edge, glm::vec3 corner)
    : size(glm::max(gridSize, glm::ivec3(0))), origin(corner), voxelSize(edge),
      voxels(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * static_cast<std::size_t>(size.z), 0)
{}

std::size_t VoxelGrid::filled() const
{
    return static_cast<std::size_t>(std::count_if(voxels.begin(), voxels.end(), [](std::uint8_t v) { return v != 0; }));
}

VoxelGrid ivfproc::voxelize(const ScalarFunction &field, const Bounds &bounds, float voxelSize,
                            const MaterialFunction &material)
{
    const float edge = std::max(voxelSize, 1e-6f);
    const glm::ivec3 size = glm::max(glm::ivec3(glm::ceil(bounds.size() / edge - 1e-4f)), glm::ivec3(1));
    VoxelGrid grid(size, edge, bounds.min);
    for (int k = 0; k < size.z; ++k)
        for (int j = 0; j < size.y; ++j)
            for (int i = 0; i < size.x; ++i)
            {
                const glm::ivec3 v(i, j, k);
                const glm::vec3 p = grid.center(v);
                if (field(p) < 0.0f)
                    grid.voxels[grid.index(v)] = material ? material(p) : std::uint8_t{1};
            }
    return grid;
}

VoxelGrid ivfproc::voxelize(const WfcGrid &wfc, const std::function<std::uint8_t(int value)> &material, float voxelSize,
                            glm::vec3 origin)
{
    VoxelGrid grid(wfc.size, voxelSize, origin);
    for (std::size_t i = 0; i < wfc.cells.size() && i < grid.voxels.size(); ++i)
        grid.voxels[i] = wfc.cells[i] < 0 ? std::uint8_t{0} : material(wfc.cells[i]);
    return grid;
}

namespace {

glm::vec4 paletteColor(std::span<const glm::vec4> palette, int material)
{
    return material >= 0 && material < static_cast<int>(palette.size()) ? palette[static_cast<std::size_t>(material)]
                                                                         : glm::vec4(1.0f);
}

// The face mask of the plane between layers s - 1 and s along axis d: +material where the voxel
// below is filled (face towards +d), -material where the one above is, 0 where no face
void faceMask(const VoxelGrid &grid, int d, int s, std::vector<int> &mask)
{
    const int u = (d + 1) % 3, v = (d + 2) % 3;
    const int nu = grid.size[u], nv = grid.size[v];
    mask.assign(static_cast<std::size_t>(nu) * static_cast<std::size_t>(nv), 0);
    glm::ivec3 a(0), b(0);
    for (int j = 0; j < nv; ++j)
        for (int i = 0; i < nu; ++i)
        {
            a[d] = s - 1;
            b[d] = s;
            a[u] = b[u] = i;
            a[v] = b[v] = j;
            const int ma = grid.at(a), mb = grid.at(b);
            if ((ma != 0) == (mb != 0))
                continue;
            mask[static_cast<std::size_t>(i + nu * j)] = ma != 0 ? ma : -mb;
        }
}

} // namespace

std::size_t ivfproc::voxelFaceCount(const VoxelGrid &grid)
{
    std::size_t faces = 0;
    std::vector<int> mask;
    for (int d = 0; d < 3; ++d)
        for (int s = 0; s <= grid.size[d]; ++s)
        {
            faceMask(grid, d, s, mask);
            faces += static_cast<std::size_t>(std::count_if(mask.begin(), mask.end(), [](int m) { return m != 0; }));
        }
    return faces;
}

ivf::MeshData ivfproc::greedyMesh(const VoxelGrid &grid, std::span<const glm::vec4> palette)
{
    ivf::MeshData mesh;
    std::vector<int> mask;
    for (int d = 0; d < 3; ++d)
    {
        const int u = (d + 1) % 3, v = (d + 2) % 3;
        const int nu = grid.size[u], nv = grid.size[v];
        for (int s = 0; s <= grid.size[d]; ++s)
        {
            faceMask(grid, d, s, mask);
            for (int j = 0; j < nv; ++j)
                for (int i = 0; i < nu;)
                {
                    const int c = mask[static_cast<std::size_t>(i + nu * j)];
                    if (c == 0)
                    {
                        ++i;
                        continue;
                    }
                    // Widest run along u, then as many rows along v as match it
                    int w = 1;
                    while (i + w < nu && mask[static_cast<std::size_t>(i + w + nu * j)] == c)
                        ++w;
                    int h = 1;
                    for (bool rowMatches = true; j + h < nv; ++h)
                    {
                        for (int k = 0; k < w && rowMatches; ++k)
                            rowMatches = mask[static_cast<std::size_t>(i + k + nu * (j + h))] == c;
                        if (!rowMatches)
                            break;
                    }
                    for (int y = 0; y < h; ++y)
                        for (int x = 0; x < w; ++x)
                            mask[static_cast<std::size_t>(i + x + nu * (j + y))] = 0;

                    glm::vec3 corner(0.0f), du(0.0f), dv(0.0f), normal(0.0f);
                    corner[d] = static_cast<float>(s);
                    corner[u] = static_cast<float>(i);
                    corner[v] = static_cast<float>(j);
                    du[u] = static_cast<float>(w);
                    dv[v] = static_cast<float>(h);
                    normal[d] = c > 0 ? 1.0f : -1.0f;
                    const auto base = static_cast<unsigned>(mesh.positions.size());
                    const glm::vec3 q[4] = {corner, corner + du, corner + du + dv, corner + dv};
                    const glm::vec4 color = paletteColor(palette, std::abs(c));
                    for (const glm::vec3 &p : q)
                    {
                        mesh.positions.push_back(grid.origin + p * grid.voxelSize);
                        mesh.normals.push_back(normal);
                        mesh.texCoords.emplace_back(p[u], p[v]);
                        mesh.colors.push_back(color);
                    }
                    if (c > 0)
                    {
                        mesh.indices.emplace_back(base, base + 1, base + 2);
                        mesh.indices.emplace_back(base, base + 2, base + 3);
                    }
                    else
                    {
                        mesh.indices.emplace_back(base, base + 2, base + 1);
                        mesh.indices.emplace_back(base, base + 3, base + 2);
                    }
                    i += w;
                }
        }
    }
    return mesh;
}

ivf::MeshData ivfproc::smoothVoxelMesh(const VoxelGrid &grid, int smoothing, std::span<const glm::vec4> palette)
{
    const int passes = std::max(smoothing, 0);
    const int pad = passes + 1; // empty layers around the voxels, so the surface closes
    const glm::ivec3 dims = grid.size + 2 * pad;
    auto at = [&](int i, int j, int k) {
        return static_cast<std::size_t>(i) +
               static_cast<std::size_t>(dims.x) * (static_cast<std::size_t>(j) + static_cast<std::size_t>(dims.y) * static_cast<std::size_t>(k));
    };
    std::vector<float> values(static_cast<std::size_t>(dims.x) * static_cast<std::size_t>(dims.y) * static_cast<std::size_t>(dims.z),
                              0.0f);
    for (int k = 0; k < grid.size.z; ++k)
        for (int j = 0; j < grid.size.y; ++j)
            for (int i = 0; i < grid.size.x; ++i)
                if (grid.voxels[grid.index({i, j, k})] != 0)
                    values[at(i + pad, j + pad, k + pad)] = 1.0f;

    // Blur with (1/4, 1/2, 1/4) along each axis
    std::vector<float> tmp(values.size());
    for (int pass = 0; pass < passes; ++pass)
        for (int axis = 0; axis < 3; ++axis)
        {
            for (int k = 0; k < dims.z; ++k)
                for (int j = 0; j < dims.y; ++j)
                    for (int i = 0; i < dims.x; ++i)
                    {
                        glm::ivec3 p(i, j, k);
                        auto sample = [&](int offset) {
                            glm::ivec3 q = p;
                            q[axis] += offset;
                            if (q[axis] < 0 || q[axis] >= dims[axis])
                                return 0.0f;
                            return values[at(q.x, q.y, q.z)];
                        };
                        tmp[at(i, j, k)] = 0.25f * sample(-1) + 0.5f * sample(0) + 0.25f * sample(1);
                    }
            values.swap(tmp);
        }

    const glm::vec3 origin = grid.origin + (0.5f - static_cast<float>(pad)) * grid.voxelSize;
    const ivf::ScalarGridView view{dims, origin, glm::vec3(grid.voxelSize), values};
    ivf::MeshData mesh = ivf::marchingCubes(view, 0.5f).toMeshData();

    // Colours of the nearest filled voxel, looked up a little inside the surface
    mesh.colors.resize(mesh.positions.size());
    for (std::size_t n = 0; n < mesh.positions.size(); ++n)
    {
        const glm::vec3 inside = mesh.positions[n] - mesh.normals[n] * (0.5f * grid.voxelSize);
        const glm::ivec3 v(glm::floor((inside - grid.origin) / grid.voxelSize));
        int material = grid.at(v);
        float best = 1e30f;
        if (material == 0)
            for (int dz = -1; dz <= 1; ++dz)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        const glm::ivec3 w = v + glm::ivec3(dx, dy, dz);
                        const int m = grid.at(w);
                        if (m == 0)
                            continue;
                        const glm::vec3 d = grid.center(w) - mesh.positions[n];
                        if (glm::dot(d, d) < best)
                        {
                            best = glm::dot(d, d);
                            material = m;
                        }
                    }
        mesh.colors[n] = paletteColor(palette, material);
    }
    return mesh;
}
