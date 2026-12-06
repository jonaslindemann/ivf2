#pragma once

/**
 * @file scatter.h
 * @brief Scattering: evenly spread placements on terrain or meshes, filtered by rules, for
 * instancing.
 *
 * @code
 * ivfproc::ScatterRules rocks;
 * rocks.spacing = 2.5f;
 * rocks.slopeRange = {0.15f, 0.7f};      // on slopes, not on flat ground
 * rocks.scaleRange = {0.4f, 1.2f};
 * rocks.alignToNormal = 0.7f;            // lean with the ground
 * auto placements = ivfproc::scatter(terrain, rocks);
 *
 * auto node = ivf::InstancedMeshNode::create(rockMesh);
 * ivfproc::addInstances(*node, placements, 0.15f); // slight colour variation
 * @endcode
 */

#include <ivfproc/sampling.h>
#include <ivfproc/terrain.h>

#include <ivf/instanced_mesh_node.h>
#include <ivf/mesh_data.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <vector>

namespace ivfproc {

/** @brief One placement: where an instance goes and how it is turned and sized. */
struct ScatterInstance {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f}; ///< Surface normal at the position.
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};
    float random{0.0f}; ///< A random number in [0, 1) per instance (for variation).

    /** @brief The instance's model matrix. */
    [[nodiscard]] glm::mat4 transform() const;
};

/** @brief A circle (in x, z) where nothing is placed. */
struct ScatterExclusion {
    glm::vec2 center{0.0f};
    float radius{1.0f};
};

/** @brief Rules for scatter(). */
struct ScatterRules {
    float spacing{1.0f}; ///< Smallest distance between two placements (Poisson-disk radius).
    /** @brief Optional: probability in [0, 1] to keep a placement at a position (thins it out). */
    std::function<float(glm::vec3 position, glm::vec3 normal)> density;
    glm::vec2 heightRange{-std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()};
    glm::vec2 slopeRange{0.0f, 1.0f}; ///< Allowed slopes: 0 flat ... 1 vertical.
    std::vector<ScatterExclusion> exclusions;
    float alignToNormal{0.0f};        ///< 0: upright ... 1: along the surface normal.
    glm::vec2 yawRange{0.0f, 360.0f}; ///< Random turn around the up axis, degrees.
    float tilt{0.0f};                 ///< Random lean, up to this many degrees.
    glm::vec2 scaleRange{1.0f, 1.0f}; ///< Uniform scale, random in this range.
    float squash{0.0f};               ///< Random extra variation of the height (y) scale, 0..1.
    float sink{0.0f};                 ///< Moved down by this fraction of the scale (bury rocks).
    std::uint32_t seed{1};
};

/** @brief Placements on a height field (the whole field). */
[[nodiscard]] std::vector<ScatterInstance> scatter(const HeightField &terrain, const ScatterRules &rules);

/** @brief Placements on a mesh's surface (spacing measured in 3D). */
[[nodiscard]] std::vector<ScatterInstance> scatter(const ivf::MeshData &surface, const ScatterRules &rules);

/**
 * @brief Add the placements to an instanced node; colours vary in brightness by up to
 * @p colorVariation (per instance, from ScatterInstance::random). The instance data's x holds the
 * random number.
 */
void addInstances(ivf::InstancedMeshNode &node, std::span<const ScatterInstance> instances, float colorVariation = 0.0f,
                  glm::vec3 tint = glm::vec3(1.0f));

/**
 * @brief One mesh with a copy of @p model per placement (colours varied like addInstances()):
 * to draw a few copies as one mesh, or to make a group (a tree's leaves) a model for instancing.
 */
[[nodiscard]] ivf::MeshData bakeInstances(const ivf::MeshData &model, std::span<const ScatterInstance> instances,
                                          float colorVariation = 0.0f);

} // namespace ivfproc
