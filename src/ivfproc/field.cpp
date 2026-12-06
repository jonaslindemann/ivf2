#include <ivfproc/field.h>

#include <algorithm>
#include <cmath>
#include <thread>
#include <vector>

using namespace ivfproc;

SampledField ivfproc::sampleField(const ScalarFunction &field, const Bounds &bounds, glm::ivec3 resolution,
                                  bool parallel)
{
    SampledField sampled;
    sampled.dimensions = glm::max(resolution, glm::ivec3(2));
    sampled.origin = bounds.min;
    sampled.spacing = bounds.size() / glm::vec3(sampled.dimensions - 1);
    const auto nx = static_cast<std::size_t>(sampled.dimensions.x);
    const auto ny = static_cast<std::size_t>(sampled.dimensions.y);
    const auto nz = static_cast<std::size_t>(sampled.dimensions.z);
    sampled.values.resize(nx * ny * nz);

    // Slices of constant z, each written by one thread
    auto sampleSlices = [&](std::size_t kBegin, std::size_t kEnd) {
        for (std::size_t k = kBegin; k < kEnd; ++k)
            for (std::size_t j = 0; j < ny; ++j)
                for (std::size_t i = 0; i < nx; ++i)
                    sampled.values[i + nx * (j + ny * k)] =
                        field(sampled.origin + sampled.spacing * glm::vec3(static_cast<float>(i), static_cast<float>(j),
                                                                           static_cast<float>(k)));
    };

#if defined(__EMSCRIPTEN__)
    static_cast<void>(parallel); // no threads in the browser
    sampleSlices(0, nz);
#else
    const std::size_t threads =
        parallel ? std::min<std::size_t>(std::max(1u, std::thread::hardware_concurrency()), nz) : 1;
    if (threads <= 1)
    {
        sampleSlices(0, nz);
        return sampled;
    }
    std::vector<std::thread> workers;
    for (std::size_t t = 0; t < threads; ++t)
        workers.emplace_back(sampleSlices, nz * t / threads, nz * (t + 1) / threads);
    for (auto &w : workers)
        w.join();
#endif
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
                                 float isoValue, bool parallel)
{
    return meshField(sampleField(field, bounds, resolution, parallel), isoValue);
}
