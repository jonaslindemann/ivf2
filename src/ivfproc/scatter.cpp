#include <ivfproc/random.h>
#include <ivfproc/scatter.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace ivfproc;

glm::mat4 ScatterInstance::transform() const
{
    return glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), scale);
}

namespace {

// Shortest rotation taking unit vector a to unit vector b
glm::quat rotationBetween(glm::vec3 a, glm::vec3 b)
{
    const float d = glm::dot(a, b);
    if (d < -0.9999f)
    {
        const glm::vec3 axis = std::abs(a.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
        return glm::angleAxis(std::numbers::pi_v<float>, glm::normalize(glm::cross(a, axis)));
    }
    const glm::vec3 c = glm::cross(a, b);
    return glm::normalize(glm::quat(1.0f + d, c.x, c.y, c.z));
}

// The rules' filters and the instance's orientation and size; false if rejected
bool place(const ScatterRules &rules, Random &rng, glm::vec3 position, glm::vec3 normal, ScatterInstance &out)
{
    // Every candidate takes the same random numbers, kept or not, so changing a filter does not
    // shuffle the placements that remain
    const float keep = rng.uniform();
    const float yaw = rng.uniform(), tiltAngle = rng.uniform(), tiltDirection = rng.uniform();
    const float scaleT = rng.uniform(), squashT = rng.uniform(), random = rng.uniform();

    if (position.y < rules.heightRange.x || position.y > rules.heightRange.y)
        return false;
    const float slope = 1.0f - normal.y;
    if (slope < rules.slopeRange.x || slope > rules.slopeRange.y)
        return false;
    for (const auto &ex : rules.exclusions)
        if (glm::distance(glm::vec2(position.x, position.z), ex.center) < ex.radius)
            return false;
    if (rules.density && keep >= std::clamp(rules.density(position, normal), 0.0f, 1.0f))
        return false;

    // Up: between the world's and the surface's, then a random lean, then a random turn
    const glm::vec3 up = glm::normalize(glm::mix(glm::vec3(0.0f, 1.0f, 0.0f), normal, rules.alignToNormal));
    glm::quat align = rotationBetween(glm::vec3(0.0f, 1.0f, 0.0f), up);
    if (rules.tilt > 0.0f)
    {
        const float a = 2.0f * std::numbers::pi_v<float> * tiltDirection;
        const glm::vec3 axis(std::cos(a), 0.0f, std::sin(a));
        align = align * glm::angleAxis(glm::radians(rules.tilt) * tiltAngle, axis);
    }
    const float turn = glm::radians(glm::mix(rules.yawRange.x, rules.yawRange.y, yaw));
    out.rotation = align * glm::angleAxis(turn, glm::vec3(0.0f, 1.0f, 0.0f));

    const float s = glm::mix(rules.scaleRange.x, rules.scaleRange.y, scaleT);
    out.scale = glm::vec3(s, s * (1.0f + rules.squash * (2.0f * squashT - 1.0f)), s);
    out.position = position - up * (rules.sink * out.scale.y);
    out.normal = normal;
    out.random = random;
    return true;
}

} // namespace

std::vector<ScatterInstance> ivfproc::scatter(const HeightField &terrain, const ScatterRules &rules)
{
    std::vector<ScatterInstance> result;
    const glm::vec2 lo = terrain.position(0, 0), hi = terrain.position(terrain.width() - 1, terrain.depth() - 1);
    const auto points = poissonDisk(lo, hi, std::max(rules.spacing, 1e-3f), rules.seed);
    Random rng(rules.seed, 0x73636174ULL); // stream "scat"
    const float h = terrain.cellSize();
    for (const glm::vec2 &p : points)
    {
        const float y = terrain.sample(p.x, p.y);
        // Normal from the interpolated heights (smooth between the points; one-sided at the edges)
        const float x0 = std::max(p.x - h, lo.x), x1 = std::min(p.x + h, hi.x);
        const float z0 = std::max(p.y - h, lo.y), z1 = std::min(p.y + h, hi.y);
        const float dx = (terrain.sample(x1, p.y) - terrain.sample(x0, p.y)) / std::max(x1 - x0, 1e-6f);
        const float dz = (terrain.sample(p.x, z1) - terrain.sample(p.x, z0)) / std::max(z1 - z0, 1e-6f);
        const glm::vec3 normal = glm::normalize(glm::vec3(-dx, 1.0f, -dz));
        ScatterInstance instance;
        if (place(rules, rng, glm::vec3(p.x, y, p.y), normal, instance))
            result.push_back(instance);
    }
    return result;
}

std::vector<ScatterInstance> ivfproc::scatter(const ivf::MeshData &surface, const ScatterRules &rules)
{
    std::vector<ScatterInstance> result;
    const auto samples = poissonSampleSurface(surface, std::max(rules.spacing, 1e-3f), rules.seed);
    Random rng(rules.seed, 0x73636174ULL);
    for (const auto &s : samples)
    {
        ScatterInstance instance;
        if (place(rules, rng, s.position, s.normal, instance))
            result.push_back(instance);
    }
    return result;
}

void ivfproc::addInstances(ivf::InstancedMeshNode &node, std::span<const ScatterInstance> instances,
                           float colorVariation, glm::vec3 tint)
{
    for (const auto &instance : instances)
    {
        const float brightness = 1.0f + colorVariation * (2.0f * instance.random - 1.0f);
        node.addInstance(instance.transform(), glm::vec4(tint * brightness, 1.0f),
                         glm::vec4(instance.random, 0.0f, 0.0f, 0.0f));
    }
}

ivf::MeshData ivfproc::bakeInstances(const ivf::MeshData &model, std::span<const ScatterInstance> instances,
                                     float colorVariation)
{
    ivf::MeshData mesh;
    const std::size_t n = model.positions.size();
    mesh.positions.reserve(n * instances.size());
    mesh.normals.reserve(n * instances.size());
    mesh.texCoords.reserve(n * instances.size());
    mesh.indices.reserve(model.indices.size() * instances.size());
    for (const auto &instance : instances)
    {
        const glm::mat4 m = instance.transform();
        const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(m)));
        const float brightness = 1.0f + colorVariation * (2.0f * instance.random - 1.0f);
        const auto first = static_cast<std::uint32_t>(mesh.positions.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            mesh.positions.emplace_back(m * glm::vec4(model.positions[i], 1.0f));
            const glm::vec3 normal = i < model.normals.size() ? normalMatrix * model.normals[i] : glm::vec3(0, 1, 0);
            mesh.normals.push_back(glm::length(normal) > 0.0f ? glm::normalize(normal) : normal);
            mesh.texCoords.push_back(i < model.texCoords.size() ? model.texCoords[i] : glm::vec2(0.0f));
            const glm::vec4 color = i < model.colors.size() ? model.colors[i] : glm::vec4(1.0f);
            mesh.colors.emplace_back(glm::vec3(color) * brightness, color.a);
        }
        for (const auto &t : model.indices)
            mesh.indices.emplace_back(t + glm::uvec3(first));
    }
    return mesh;
}
