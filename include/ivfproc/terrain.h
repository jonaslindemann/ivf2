#pragma once

/**
 * @file terrain.h
 * @brief Terrain: height fields from noise, stamps, terraces, thermal and hydraulic erosion,
 * and meshes of them.
 *
 * @code
 * ivfproc::HeightField terrain(257, 257, 0.5f);          // 257 x 257 points, 0.5 apart
 * ivfproc::TerrainNoise shape;
 * shape.height = 25.0f;
 * shape.ridges = 0.6f;
 * ivfproc::addNoise(terrain, ivfproc::Noise(7), shape);
 * ivfproc::HydraulicErosion erosion;
 * erosion.droplets = 80000;
 * std::vector<float> flow;
 * ivfproc::erodeHydraulic(terrain, erosion, &flow);
 * node->createFromMeshData(ivfproc::terrainMesh(terrain, {.wetness = flow}));
 * @endcode
 *
 * Everything is deterministic for a seed and needs no OpenGL.
 */

#include <ivfproc/field.h>
#include <ivfproc/noise.h>

#include <ivf/mesh_data.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

namespace ivfproc {

/**
 * @brief A grid of heights: width x depth points, cellSize apart, centred on the origin in
 * the XZ plane (Y up).
 */
class HeightField {
public:
    HeightField() = default;
    HeightField(int width, int depth, float cellSize = 1.0f, float height = 0.0f);

    [[nodiscard]] int width() const
    {
        return m_width;
    }
    [[nodiscard]] int depth() const
    {
        return m_depth;
    }
    [[nodiscard]] float cellSize() const
    {
        return m_cellSize;
    }

    /** @brief Height of point (i, j); i along x, j along z. */
    [[nodiscard]] float &at(int i, int j)
    {
        return m_heights[static_cast<std::size_t>(j) * static_cast<std::size_t>(m_width) + static_cast<std::size_t>(i)];
    }
    [[nodiscard]] float at(int i, int j) const
    {
        return m_heights[static_cast<std::size_t>(j) * static_cast<std::size_t>(m_width) + static_cast<std::size_t>(i)];
    }

    /** @brief All heights, row by row (i fastest). */
    [[nodiscard]] std::vector<float> &heights()
    {
        return m_heights;
    }
    [[nodiscard]] const std::vector<float> &heights() const
    {
        return m_heights;
    }

    /** @brief World position (x, z) of point (i, j). */
    [[nodiscard]] glm::vec2 position(int i, int j) const;

    /** @brief World position of point (i, j) with its height. */
    [[nodiscard]] glm::vec3 position3(int i, int j) const;

    /** @brief Height at world position (x, z), bilinear (clamped at the edges). */
    [[nodiscard]] float sample(float x, float z) const;

    /** @brief Unit normal at point (i, j) (central differences). */
    [[nodiscard]] glm::vec3 normal(int i, int j) const;

    /** @brief Slope at point (i, j): 0 flat, 1 vertical (1 - normal.y). */
    [[nodiscard]] float slope(int i, int j) const;

    /** @brief Lowest and highest height. */
    [[nodiscard]] glm::vec2 range() const;

    /** @brief The world box (x, z extent and height range). */
    [[nodiscard]] Bounds bounds() const;

private:
    int m_width{0};
    int m_depth{0};
    float m_cellSize{1.0f};
    std::vector<float> m_heights;
};

/** @brief Fractal noise for a terrain (addNoise()). */
struct TerrainNoise {
    FractalSettings fractal{NoiseType::Simplex, 6, 0.02f, 2.0f, 0.5f}; ///< Frequency in 1 / world units.
    float height{20.0f}; ///< Height of the noise's peaks above its valleys.
    float ridges{0.0f};  ///< 0: rolling hills (fBm) ... 1: sharp ridges (ridged multifractal).
    float warp{0.0f};    ///< Domain warping (in units of 1 / frequency): bent, flowing shapes.
    float island{0.0f};  ///< 0: none ... 1: the edges sink below the lowest point (an island).
};

/** @brief Add noise-generated relief to @p terrain. */
void addNoise(HeightField &terrain, const Noise &noise, const TerrainNoise &settings);

/**
 * @brief Steps of height @p step; @p sharpness 0 (smooth) to 1 (vertical risers).
 */
void terrace(HeightField &terrain, float step, float sharpness = 0.8f);

/** @brief A crater at (x, z): a bowl @p depth deep, radius @p radius, with a raised rim. */
void stampCrater(HeightField &terrain, glm::vec2 center, float radius, float depth, float rim = 0.3f);

/**
 * @brief A plateau at (x, z): the terrain within @p radius levelled towards @p height, blended
 * into the surroundings over @p falloff.
 */
void stampPlateau(HeightField &terrain, glm::vec2 center, float radius, float height, float falloff);

/**
 * @brief Thermal erosion: material slides down slopes steeper than @p talusAngleDegrees,
 * @p iterations times (screes, softened cliffs).
 * @param rate Fraction of the excess moved per iteration (0 to 0.5).
 */
void erodeThermal(HeightField &terrain, int iterations, float talusAngleDegrees = 35.0f, float rate = 0.25f);

/** @brief Parameters of erodeHydraulic() (droplet simulation). */
struct HydraulicErosion {
    int droplets{50000};      ///< Number of raindrops.
    int lifetime{40};         ///< Most steps per drop.
    float inertia{0.05f};     ///< 0: flows straight downhill ... 1: keeps its direction.
    float capacity{4.0f};     ///< Sediment a drop can carry per speed and water.
    float minCapacity{0.01f}; ///< Capacity on flat ground.
    float erosion{0.3f};      ///< Fraction of the free capacity eroded per step.
    float deposition{0.3f};   ///< Fraction of the excess sediment deposited per step.
    float evaporation{0.02f}; ///< Water lost per step.
    float gravity{4.0f};      ///< Speed gained per unit of height lost.
    int radius{3};            ///< Erosion brush radius in cells.
    std::uint32_t seed{1};    ///< Where the drops fall.
};

/**
 * @brief Hydraulic erosion by simulated raindrops that carve valleys and deposit sediment
 * (after H. T. Beyer, "Implementation of a method for hydraulic erosion", 2015).
 *
 * @param flow Optional: water flow per point (the drops' passages, normalised to [0, 1]):
 *        rivers and gullies, e.g. TerrainMeshOptions::wetness.
 */
void erodeHydraulic(HeightField &terrain, const HydraulicErosion &settings, std::vector<float> *flow = nullptr);

/** @brief Options of terrainMesh(). */
struct TerrainMeshOptions {
    float skirt{0.0f};                ///< Depth of a skirt along the edges (hides gaps between chunks).
    std::span<const float> wetness{}; ///< Per point (e.g. the flow map), stored in the vertex colour's red.
};

/**
 * @brief A mesh of the height field: one vertex per point, normals from the heights, texture
 * coordinates 0..1 over the field. With wetness the vertex colours are (wetness, 0, 0, 1) for
 * TerrainMaterial.
 */
[[nodiscard]] ivf::MeshData terrainMesh(const HeightField &terrain, const TerrainMeshOptions &options = {});

/**
 * @brief The height field as square chunks of @p chunkCells cells (sharing their border
 * points), each with a skirt of @p skirt (for culling and level of detail).
 */
[[nodiscard]] std::vector<ivf::MeshData> terrainChunks(const HeightField &terrain, int chunkCells, float skirt = 0.5f,
                                                       std::span<const float> wetness = {});

/** @brief A chunk of a terrain at several resolutions (terrainLodChunks()). */
struct TerrainChunk {
    std::vector<ivf::MeshData> levels; ///< levels[k] uses every 2^k-th point (level 0: all).
    glm::vec3 center{0.0f};            ///< Centre of the chunk's bounds.
    float radius{0.0f};                ///< Radius of a sphere around the bounds.
};

/**
 * @brief The height field as square chunks of @p chunkCells cells, each at @p levels
 * resolutions (halved per level) for level of detail (TerrainLodNode). Skirts of @p skirt times
 * the level's point spacing hide the cracks between chunks of different levels. @p chunkCells
 * should be a multiple of 2^(levels - 1).
 */
[[nodiscard]] std::vector<TerrainChunk> terrainLodChunks(const HeightField &terrain, int chunkCells, int levels,
                                                         float skirt = 0.5f, std::span<const float> wetness = {});

/**
 * @brief A drainage network: depressions are filled (priority flood), each point drains to its
 * steepest lower neighbour (of eight), and the area draining through each point is accumulated.
 * Points below @p seaLevel and on the edges are outlets. Returned per point as sqrt(area /
 * largest area) in [0, 1]: connected river channels that end at the sea (for riverMesh()).
 */
[[nodiscard]] std::vector<float> flowAccumulation(const HeightField &terrain, float seaLevel = -1e9f);

/** @brief Settings of riverMesh(). */
struct RiverSettings {
    float threshold{0.8f};  ///< Points with more flow than this carry water (flow from erodeHydraulic()).
    float coverage{0.0f};   ///< If > 0: the threshold is chosen so that this share of the land carries water.
    float depth{0.35f};     ///< Water depth at full flow.
    float minDepth{0.08f};  ///< Water depth at the threshold.
    float seaLevel{-1e9f};  ///< No rivers below this height (where they meet the sea).
    int smoothing{2};       ///< Passes smoothing the water level.
    float width{0.0f};      ///< Extra width (in points, each side) at full flow.
};

/**
 * @brief Water surfaces of the rivers in a flow map: points with flow above the threshold get
 * water a little above the ground; the surface reaches one point into the banks (below the
 * ground there, so the terrain cuts its edges). Normals up-ish from the surface; texture
 * coordinates are world x, z; vertex colours (flow, 0, 0, 1).
 */
[[nodiscard]] ivf::MeshData riverMesh(const HeightField &terrain, std::span<const float> flow,
                                      const RiverSettings &settings = {});

/** @brief A colour rule for colorizeTerrain(): applies within a height and slope range. */
struct TerrainLayer {
    glm::vec3 color{1.0f};
    float minHeight{-1e9f};
    float maxHeight{1e9f};
    float minSlope{0.0f}; ///< 0 flat ... 1 vertical.
    float maxSlope{1.0f};
    float blend{0.5f}; ///< Width of the blend at the height range's edges (slopes blend over 0.06).
};

/**
 * @brief Vertex colours of a terrain mesh from layers (later layers paint over earlier ones);
 * with no layers, a default of sand, grass, rock and snow by height and slope.
 */
void colorizeTerrain(ivf::MeshData &mesh, std::span<const TerrainLayer> layers = {});

} // namespace ivfproc
