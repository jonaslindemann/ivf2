#include <ivfproc/field.h>

#include <algorithm>
#include <cmath>

using namespace ivfproc;

SampledField ivfproc::sampleField(const ScalarFunction &field, const Bounds &bounds, glm::ivec3 resolution)
{
    SampledField sampled;
    sampled.dimensions = glm::max(resolution, glm::ivec3(2));
    sampled.origin = bounds.min;
    sampled.spacing = bounds.size() / glm::vec3(sampled.dimensions - 1);
    const auto nx = static_cast<std::size_t>(sampled.dimensions.x);
    const auto ny = static_cast<std::size_t>(sampled.dimensions.y);
    const auto nz = static_cast<std::size_t>(sampled.dimensions.z);
    sampled.values.resize(nx * ny * nz);
    std::size_t index = 0;
    for (std::size_t k = 0; k < nz; ++k)
        for (std::size_t j = 0; j < ny; ++j)
            for (std::size_t i = 0; i < nx; ++i)
                sampled.values[index++] =
                    field(sampled.origin + sampled.spacing * glm::vec3(static_cast<float>(i), static_cast<float>(j),
                                                                       static_cast<float>(k)));
    return sampled;
}

SampledField ivfproc::sampleField(const ScalarFunction &field, const Bounds &bounds, float cellSize)
{
    const glm::vec3 cells = bounds.size() / std::max(cellSize, 1e-6f);
    const glm::ivec3 resolution(glm::ceil(cells) + 1.0f);
    return sampleField(field, bounds, resolution);
}

ivf::MeshData ivfproc::meshField(const SampledField &field, float isoValue)
{
    // ivf::marchingCubes() treats values above the iso value as inside: negate (inside is below)
    std::vector<float> negated(field.values.size());
    std::transform(field.values.begin(), field.values.end(), negated.begin(), [](float v) { return -v; });
    const ivf::ScalarGridView view{field.dimensions, field.origin, field.spacing, negated};
    ivf::MeshData mesh = ivf::marchingCubes(view, -isoValue).toMeshData();
    ensureAttributes(mesh);
    return mesh;
}

ivf::MeshData ivfproc::meshField(const ScalarFunction &field, const Bounds &bounds, glm::ivec3 resolution,
                                 float isoValue)
{
    return meshField(sampleField(field, bounds, resolution), isoValue);
}
