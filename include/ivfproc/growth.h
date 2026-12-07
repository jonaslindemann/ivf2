#pragma once

/**
 * @file growth.h
 * @brief Growth and simulation: reaction-diffusion, differential growth of curves and
 * diffusion-limited aggregation.
 *
 * All three are simulations that run step by step (to watch them grow) and are deterministic
 * per seed:
 *  - ReactionDiffusion: the Gray-Scott model on a wrapping grid; spots, stripes and mazes, as a
 *    texture (toRgba()) or a displacement (sample()).
 *  - DifferentialGrowth: a curve whose points push each other away and split long edges, so it
 *    folds like coral or lettuce; optionally held to a surface. curveMesh() makes a tube.
 *  - Dla: particles walk at random until they touch the cluster and stick: branching corals
 *    and frost. dlaSkeleton() turns the cluster into branches for branchMesh().
 *
 * @code
 * ivfproc::ReactionDiffusion rd(256, 256, ivfproc::grayScottPreset(ivfproc::GrayScottPreset::Coral));
 * rd.seedRandom(12, 6.0f, 1);
 * rd.step(4000);
 * const auto pixels = rd.toRgba(glm::vec4(0.1f, 0.1f, 0.2f, 1.0f), glm::vec4(1.0f, 0.8f, 0.5f, 1.0f));
 * texture->setImage(256, 256, 4, pixels.data());
 * @endcode
 */

#include <ivfproc/plant.h>
#include <ivfproc/random.h>

#include <ivf/mesh_data.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace ivfproc {

// ---------------------------------------------------------------------------------------------
// Reaction-diffusion

/** @brief Parameters of the Gray-Scott model. */
struct GrayScottSettings {
    float feed{0.0545f};      ///< Rate at which A is fed in.
    float kill{0.062f};       ///< Rate at which B is removed.
    float diffusionA{1.0f};   ///< Diffusion of A.
    float diffusionB{0.5f};   ///< Diffusion of B (slower than A gives the patterns).
    float timeStep{1.0f};     ///< Time per step (above about 1.2 the explicit update goes unstable).
};

/** @brief Well-known feed and kill pairs. */
enum class GrayScottPreset {
    Coral,   ///< Branching, fingerprint-like stripes.
    Mitosis, ///< Spots that divide.
    Spots,   ///< Stable spots.
    Maze,    ///< A labyrinth.
    Worms,   ///< Short wriggling stripes.
    Holes,   ///< A layer with round holes.
    Waves    ///< Pulsing waves that never settle.
};

/** @brief Number of GrayScottPreset values. */
inline constexpr int GrayScottPresetCount = 7;

/** @brief The settings of a preset. */
[[nodiscard]] GrayScottSettings grayScottPreset(GrayScottPreset preset);

/** @brief Readable name of a preset. */
[[nodiscard]] const char *grayScottPresetName(GrayScottPreset preset);

/**
 * @brief Two chemicals, A and B, on a grid that wraps around: A is fed in, B consumes A to make
 * more of itself and is removed, both diffuse. Where B is high the patterns appear.
 */
class ReactionDiffusion {
public:
    ReactionDiffusion(int width, int height, const GrayScottSettings &settings = {});

    /** @brief A = 1 and B = 0 everywhere. */
    void reset();

    /** @brief Put B into a disk of @p radius cells around @p center (cell coordinates). */
    void addSpot(glm::vec2 center, float radius, float b = 1.0f);

    /** @brief @p count spots at random places (for the seed). */
    void seedRandom(int count, float radius, std::uint32_t seed);

    void setSettings(const GrayScottSettings &settings);
    [[nodiscard]] const GrayScottSettings &settings() const
    {
        return m_settings;
    }

    /**
     * @brief Feed and kill per cell from @p feedKill(uv) (uv in [0, 1)^2), for patterns that
     * change across the grid; an empty function returns to the settings' values.
     */
    void setVariation(const std::function<glm::vec2(glm::vec2 uv)> &feedKill);

    /** @brief Advance @p iterations time steps. */
    void step(int iterations = 1);

    [[nodiscard]] int width() const
    {
        return m_width;
    }
    [[nodiscard]] int height() const
    {
        return m_height;
    }
    /** @brief Time steps so far. */
    [[nodiscard]] long long iterations() const
    {
        return m_iterations;
    }
    /** @brief A per cell (x fastest). */
    [[nodiscard]] std::span<const float> a() const
    {
        return m_a;
    }
    /** @brief B per cell (x fastest). */
    [[nodiscard]] std::span<const float> b() const
    {
        return m_b;
    }

    /** @brief B at @p uv (bilinear, wrapping; uv in cells / size). */
    [[nodiscard]] float sample(glm::vec2 uv) const;

    /**
     * @brief RGBA pixels (rows from y = 0): @p low where B <= @p lo, @p high where B >= @p hi,
     * smoothly in between. For Texture::setImage().
     */
    [[nodiscard]] std::vector<std::uint8_t> toRgba(glm::vec4 low, glm::vec4 high, float lo = 0.1f,
                                                   float hi = 0.35f) const;

private:
    int m_width{0}, m_height{0};
    GrayScottSettings m_settings;
    std::vector<float> m_a, m_b, m_nextA, m_nextB;
    std::vector<float> m_feed, m_kill; // per cell, empty: uniform
    long long m_iterations{0};
};

// ---------------------------------------------------------------------------------------------
// Differential growth

/** @brief Parameters of DifferentialGrowth (lengths in world units). */
struct DifferentialGrowthSettings {
    float splitLength{0.5f};      ///< Edges longer than this are split in two.
    float repulsionRadius{1.0f};  ///< Points closer than this push each other away.
    float repulsion{0.5f};        ///< Strength of the push (neighbours along the curve do not push).
    float attraction{0.5f};       ///< Spring between neighbours, towards half the split length.
    float smoothing{0.3f};        ///< Pull towards the neighbours' midpoint (keeps the curve smooth).
    float maxMove{0.1f};          ///< Largest move of a point per step.
    float jitter{0.02f};          ///< Random push per point and step (breaks symmetry).
    std::size_t maxPoints{6000};  ///< No more splits after this many points.
    std::uint32_t seed{1};
};

/** @brief Moves a point back onto a surface (a plane, a sphere) after each step. */
using PointConstraint = std::function<glm::vec3(glm::vec3)>;

/**
 * @brief A curve that grows: its points repel the points within a radius that are not their
 * neighbours, springs hold neighbours together, and edges stretched past the split length split,
 * so the curve lengthens and folds without crossing itself (Hoff's differential line).
 */
class DifferentialGrowth {
public:
    DifferentialGrowth(std::vector<glm::vec3> points, bool closed, const DifferentialGrowthSettings &settings = {});

    /** @brief Hold the points on a surface (e.g. `[](glm::vec3 p) { return glm::normalize(p) * 5.0f; }`). */
    void setConstraint(PointConstraint constraint);

    /**
     * @brief How fast each region grows, 0 to 1 (default 1 everywhere): edges split only where a
     * random number is below it, so a gradient makes one side fold more.
     */
    void setGrowthRate(std::function<float(glm::vec3)> rate);

    void setSettings(const DifferentialGrowthSettings &settings);
    [[nodiscard]] const DifferentialGrowthSettings &settings() const
    {
        return m_settings;
    }

    /** @brief Advance @p iterations steps. */
    void step(int iterations = 1);

    [[nodiscard]] const std::vector<glm::vec3> &points() const
    {
        return m_points;
    }
    [[nodiscard]] bool closed() const
    {
        return m_closed;
    }
    /** @brief Steps so far. */
    [[nodiscard]] int iterations() const
    {
        return m_iterations;
    }
    /** @brief Length of the curve. */
    [[nodiscard]] float length() const;

private:
    std::vector<glm::vec3> m_points;
    bool m_closed{true};
    DifferentialGrowthSettings m_settings;
    PointConstraint m_constraint;
    std::function<float(glm::vec3)> m_rate;
    Random m_rng;
    int m_iterations{0};
};

/**
 * @brief A tube of @p radius around a curve (rotation-minimising frames; a closed curve's twist
 * is spread over its length so the tube closes without a seam). Texture u around, v along.
 */
[[nodiscard]] ivf::MeshData curveMesh(std::span<const glm::vec3> points, bool closed, float radius, int sides = 8);

// ---------------------------------------------------------------------------------------------
// Diffusion-limited aggregation

/** @brief Parameters of Dla. */
struct DlaSettings {
    float radius{0.5f};          ///< Radius of a particle.
    float stickiness{1.0f};      ///< Chance to stick at a contact (lower: denser clusters).
    glm::vec3 drift{0.0f};       ///< Bias of the walk, added to each step's direction.
    bool planar{false};          ///< Walk in the XZ plane only (a 2D cluster).
    bool aboveGround{false};     ///< Walkers that reach the floor (y = 0) start again (corals on a floor).
    int maxWalk{200000};         ///< Steps of one walker before it starts again.
    std::uint32_t seed{1};
};

/** @brief The particles of a cluster in the order they stuck, with the particle each touched. */
struct DlaCluster {
    std::vector<glm::vec3> points;
    std::vector<int> parents; ///< -1 for the seeds.
};

/**
 * @brief Diffusion-limited aggregation: particles start around the cluster, walk at random and
 * stick where they touch it, which grows thin branches (the tips catch the walkers first).
 */
class Dla {
public:
    /** @brief A cluster grown from @p seeds (at least one). */
    Dla(std::span<const glm::vec3> seeds, const DlaSettings &settings = {});
    ~Dla();
    Dla(Dla &&) noexcept;
    Dla &operator=(Dla &&) noexcept;

    /**
     * @brief Add @p particles particles (each walks until it sticks). Stops early if walkers no
     * longer find the cluster (stalled(), e.g. a drift away from it).
     */
    void grow(int particles);

    /** @brief Whether growing stopped because 10000 walkers in a row did not stick. */
    [[nodiscard]] bool stalled() const;

    [[nodiscard]] const DlaCluster &cluster() const;
    /** @brief Distance of the farthest particle from the seeds' centre. */
    [[nodiscard]] float extent() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

/**
 * @brief The cluster as branches: from each seed along the child with the most particles behind
 * it, other children starting new branches. Radii by pipeModel() from @p tipRadius.
 */
[[nodiscard]] PlantSkeleton dlaSkeleton(const DlaCluster &cluster, float tipRadius);

} // namespace ivfproc
