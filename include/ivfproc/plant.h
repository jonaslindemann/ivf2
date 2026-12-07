#pragma once

/**
 * @file plant.h
 * @brief Plants: branch skeletons from L-systems (a 3D turtle) or space colonisation, meshed as
 * tubes, with leaves to instance.
 *
 * @code
 * auto system = ivfproc::LSystem::parse(rules);
 * auto modules = system->derive(6, seed);
 * ivfproc::PlantSkeleton plant = ivfproc::interpret(*modules, {.angle = 25.0f});
 * ivfproc::pipeModel(plant, 0.01f);                       // radii from the branching (optional)
 * auto wood = ivf::MeshNode::create();
 * wood->createFromMeshData(ivfproc::branchMesh(plant));
 * auto leaves = ivf::InstancedMeshNode::create(leafNode);   // leafNode from ivfproc::leaf()
 * ivfproc::addInstances(*leaves, plant.leaves, 0.2f);
 * @endcode
 */

#include <ivfproc/lsystem.h>
#include <ivfproc/scatter.h>

#include <ivf/mesh_data.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ivfproc {

/** @brief A branch: a polyline with a radius per point, attached to a point of its parent. */
struct Branch {
    std::vector<glm::vec3> points;
    std::vector<float> radii;
    int parent{-1};      ///< Index of the parent branch, -1 for a root.
    int parentPoint{0};  ///< Index of the parent's point this branch starts at.
    int order{0};        ///< Branching order: 0 for the trunk, parent's + 1.
};

/** @brief A plant's branches (parents before their children) and its leaves. */
struct PlantSkeleton {
    std::vector<Branch> branches;
    std::vector<ScatterInstance> leaves; ///< Leaf placements: model's +Y along the leaf, +Z its face.
    std::vector<std::vector<glm::vec3>> polygons; ///< Polygons drawn with `{ }` (leaves, petals).

    /** @brief Number of segments of all branches. */
    [[nodiscard]] std::size_t segmentCount() const;

    /** @brief Bounding box of the branch points: min, max (both zero when empty). */
    [[nodiscard]] std::pair<glm::vec3, glm::vec3> bounds() const;
};

/**
 * @brief How interpret() reads the modules.
 *
 * | Symbol | Turtle command (parameter, default) |
 * |--------|-------------------------------------|
 * | `F`, `drawSymbols` | Move forward drawing a segment (length, `step`) |
 * | `f` | Move forward without drawing (length, `step`) |
 * | `+` `-` | Turn left / right around the up vector (degrees, `angle`) |
 * | `&` `^` | Pitch down / up (degrees, `angle`) |
 * | `\` `/` | Roll left / right around the heading (degrees, `angle`) |
 * | `|` | Turn around (180 degrees) |
 * | `$` | Roll so that the left vector is horizontal |
 * | `[` `]` | Push / pop the turtle's state (start a side branch / return) |
 * | `!` | Set the radius (radius), or multiply it by `radiusFactor` |
 * | `"` | Multiply the step by the parameter (or `stepFactor`) |
 * | `L` | A leaf (size, `leafSize`) |
 * | `{` `}` | Start / end a polygon: inside, `F`, `f`, `G` move without drawing a branch and add a vertex |
 * | `.` | Add the turtle's position to the polygon |
 *
 * Other symbols are ignored. A polygon starts with the turtle's position. The turtle starts at @p origin heading up (+Y) with its up vector
 * towards +Z.
 */
struct TurtleSettings {
    float step{1.0f};          ///< Default length of F and f.
    float angle{25.0f};        ///< Default angle of + - & ^ \ /, degrees.
    float radius{0.05f};       ///< Starting radius.
    float radiusFactor{0.7f};  ///< `!` without a parameter multiplies the radius by this.
    float stepFactor{0.9f};    ///< `"` without a parameter multiplies the step by this.
    float leafSize{0.3f};      ///< Default size of L.
    glm::vec3 tropism{0.0f};   ///< Direction branches bend towards (e.g. gravity (0, -1, 0)).
    float tropismStrength{0.0f}; ///< How strongly, per unit of length.
    std::string drawSymbols{"F"}; ///< Symbols that draw a segment like F.
    glm::vec3 origin{0.0f};
    std::uint32_t seed{1};     ///< For the leaves' random number (ScatterInstance::random).
};

/** @brief Read L-system modules as turtle commands (see TurtleSettings). */
[[nodiscard]] PlantSkeleton interpret(std::span<const Module> modules, const TurtleSettings &settings = {});

/**
 * @brief The polygons drawn with `{ }` as one mesh (triangulated, facing the sky; single sheets,
 * so leave culling off).
 */
[[nodiscard]] ivf::MeshData polygonMesh(const PlantSkeleton &plant);

/** @brief Settings of colonize(). */
struct ColonizationSettings {
    float influenceRadius{2.0f}; ///< Attraction points this close to a branch node pull on it.
    float killRadius{0.4f};      ///< Attraction points this close to a node are used up.
    float segmentLength{0.15f};  ///< Length of a growth step.
    int maxIterations{400};      ///< Growth steps at most.
    glm::vec3 root{0.0f};        ///< Where the trunk starts.
    glm::vec3 trunkDirection{0.0f, 1.0f, 0.0f}; ///< The trunk grows this way until it reaches the points.
    glm::vec3 tropism{0.0f};     ///< Added to every growth direction (e.g. (0, 0.3, 0): upwards).
    float tipRadius{0.012f};     ///< Radius of the twigs (pipeModel() gives the others).
    float pipeExponent{2.4f};    ///< pipeModel()'s exponent.
};

/**
 * @brief A tree grown by space colonisation (Runions et al. 2007): branches grow towards the
 * attraction points, which are used up as branches reach them. Radii from pipeModel().
 */
[[nodiscard]] PlantSkeleton colonize(std::span<const glm::vec3> attractionPoints,
                                     const ColonizationSettings &settings = {});

/** @brief @p count random points in an ellipsoid (a crown for colonize()). */
[[nodiscard]] std::vector<glm::vec3> ellipsoidPoints(glm::vec3 center, glm::vec3 radii, std::size_t count,
                                                     std::uint32_t seed);

/**
 * @brief Radii from the branching ("pipe model"): a tip has @p tipRadius and where branches meet
 * r^e = sum of the children's r^e, so branches thicken towards the trunk.
 */
void pipeModel(PlantSkeleton &plant, float tipRadius, float exponent = 2.4f);

/** @brief Rules for addLeaves(). */
struct LeafRules {
    float maxRadius{0.03f};   ///< Leaves on branch segments thinner than this.
    float spacing{0.15f};     ///< Distance between leaves along a branch.
    glm::vec2 sizeRange{0.2f, 0.35f};
    float spread{50.0f};      ///< Angle between leaf and branch, degrees (random up to this).
    float droop{0.0f};        ///< 0..1: leaves turn towards hanging down.
    std::uint32_t seed{1};
};

/** @brief Add leaves along the thin branches (e.g. after colonize()). */
void addLeaves(PlantSkeleton &plant, const LeafRules &rules);

/** @brief Settings of branchMesh(). */
struct BranchMeshSettings {
    int sides{8};              ///< Sides of the thickest branches.
    int minSides{3};           ///< Sides of the thinnest.
    int smoothing{0};          ///< Extra rings per segment (Catmull-Rom between points).
    float minRadius{0.0f};     ///< Branches thinner than this at their base are left out.
    float textureScale{1.0f};  ///< Texture v per unit of length (u goes once around).
    float straightness{0.5f};  ///< Points turning less than this many degrees are merged (fewer rings).
};

/**
 * @brief The branches as tubes (rotation-minimising frames along each branch, tips closed, a
 * child starting inside its parent so the joints have no gaps).
 */
[[nodiscard]] ivf::MeshData branchMesh(const PlantSkeleton &plant, const BranchMeshSettings &settings = {});

} // namespace ivfproc
