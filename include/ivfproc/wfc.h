#pragma once

/**
 * @file wfc.h
 * @brief Wave Function Collapse: grids of tiles that fit their neighbours, in 2D and 3D.
 *
 * Every cell of a grid starts with all tiles possible. The solver repeatedly decides the cell
 * with the fewest options left (ties broken per seed), picks one of its tiles by weight and
 * removes from the neighbours what no longer fits, until every cell has one tile. When a cell
 * runs out of options it undoes its latest decisions (backtracking) and tries something else.
 *
 * Two ways to say what fits:
 *  - **Tiled:** WfcTileSet, tiles with a socket per face; turned copies about +Y are added
 *    automatically. Faces fit when their sockets are equal or connected (WfcTileSet::connect()).
 *  - **Overlapping:** WfcOverlapModel, the patterns of a sample (n x n, or n x n x n): patterns
 *    fit where they overlap with the same values, so the output looks like the sample.
 *
 * @code
 * ivfproc::WfcTileSet tiles;
 * tiles.add({.name = "grass", .sockets = {"g", "g", "up", "down", "g", "g"}});
 * tiles.add({.name = "road", .sockets = {"r", "r", "up", "down", "g", "g"}, .rotations = 2});
 * tiles.add({.name = "bend", .sockets = {"r", "g", "up", "down", "r", "g"}, .rotations = 4});
 * auto grid = ivfproc::solveTiles(tiles, {.size = {20, 1, 20}, .seed = 3});
 * if (grid)
 *     for (const auto &[name, placements] : ivfproc::tileInstances(*grid, tiles, {}, 2.0f))
 *         ivfproc::addInstances(*nodes[name], placements);
 * @endcode
 *
 * The same settings and seed give the same grid on every platform (integer heuristics, the
 * PCG generator of random.h).
 */

#include <ivfproc/scatter.h>

#include <ivf/result.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ivfproc {

/** @brief The faces of a cell, in socket order. */
enum class WfcFace : int {
    PosX = 0,
    NegX = 1,
    PosY = 2,
    NegY = 3,
    PosZ = 4,
    NegZ = 5
};

/** @brief The face on the other side (PosX and NegX, ...). */
[[nodiscard]] WfcFace opposite(WfcFace face);

/** @brief The step from a cell to its neighbour across @p face. */
[[nodiscard]] glm::ivec3 faceOffset(WfcFace face);

/** @brief A tile of a tiled model. */
struct WfcTile {
    std::string name{};                   ///< Name, used for the module placements.
    std::array<std::string, 6> sockets{}; ///< Sockets by WfcFace (+X, -X, +Y, -Y, +Z, -Z).
    /// Copies turned about +Y in steps of 90 degrees (from +X towards +Z): 1, 2 or 4.
    int rotations{1};
    float weight{1.0f}; ///< How often the tile is chosen, relative to the others (per copy).
    /// The +Y socket fits only sockets of copies turned the same way (the foot of a stair).
    bool topTurns{false};
    /// The -Y socket fits only sockets of copies turned the same way (a stair on its foot).
    bool bottomTurns{false};
};

/** @brief A tile as it is placed: which tile, turned how often, with its turned sockets. */
struct WfcVariant {
    int tile{0};     ///< Index of the tile in WfcTileSet::tiles().
    int rotation{0}; ///< Quarter turns from +X towards +Z.
    std::array<std::string, 6> sockets{};
    float weight{1.0f};
};

/**
 * @brief Tiles with sockets: the tiled model.
 *
 * Two faces fit when their sockets are equal or when connect() joined them. The +Y socket of a
 * tile with WfcTile::topTurns (-Y: bottomTurns) fits only turning sockets of copies turned the
 * same way.
 */
class WfcTileSet {
public:
    /** @brief Add a tile (and its turned copies); returns its index. */
    int add(const WfcTile &tile);

    /**
     * @brief Let socket @p positive on a cell's +X, +Y or +Z face fit socket @p negative on the
     * neighbour's -X, -Y or -Z face. With @p bothWays also the other way round (for sides;
     * vertical connections usually go one way: grass below, air above).
     */
    void connect(std::string_view positive, std::string_view negative, bool bothWays = true);

    /** @brief Whether @p positive (on a +face) fits @p negative (on the neighbour's -face). */
    [[nodiscard]] bool fits(const std::string &positive, const std::string &negative) const;

    [[nodiscard]] const std::vector<WfcTile> &tiles() const
    {
        return m_tiles;
    }
    [[nodiscard]] const std::vector<WfcVariant> &variants() const
    {
        return m_variants;
    }

    /** @brief Index of the tile named @p name, or -1. */
    [[nodiscard]] int tileIndex(std::string_view name) const;

private:
    std::vector<WfcTile> m_tiles;
    std::vector<WfcVariant> m_variants;
    std::vector<std::pair<std::string, std::string>> m_connections;
};

/** @brief Grid and solver settings. */
struct WfcSettings {
    glm::ivec3 size{8, 1, 8}; ///< Cells along x, y and z (y = 1 for a 2D grid).
    std::uint32_t seed{1};
    bool periodic{false}; ///< Wrap around in x and z (tiles fit across the edges).
    /// Socket the cells' outer faces must have, by WfcFace ("" for any): tiled model only.
    std::array<std::string, 6> boundary{};
    int maxBacktracks{2000}; ///< Give up after this many undone decisions.
};

/** @brief A solved grid: a variant (tiled) or a value (overlapping) per cell, -1 if undecided. */
struct WfcGrid {
    glm::ivec3 size{0};
    std::vector<int> cells{}; ///< x fastest, then y, then z.

    [[nodiscard]] std::size_t index(glm::ivec3 cell) const
    {
        return static_cast<std::size_t>(cell.x) +
               static_cast<std::size_t>(size.x) *
                   (static_cast<std::size_t>(cell.y) + static_cast<std::size_t>(size.y) * static_cast<std::size_t>(cell.z));
    }
    [[nodiscard]] int at(glm::ivec3 cell) const
    {
        return cells[index(cell)];
    }
};

/**
 * @brief The solver: the cells' options, decided step by step (to watch a grid being filled) or
 * all at once.
 */
class WfcSolver {
public:
    enum class Status {
        Running, ///< Cells are undecided.
        Done,    ///< Every cell has one option.
        Failed   ///< No solution within WfcSettings::maxBacktracks (or none at all).
    };

    /** @brief A solver for a tiled model; options are indices into tiles.variants(). */
    WfcSolver(const WfcTileSet &tiles, const WfcSettings &settings);

    /**
     * @brief A solver for any model: @p weights per option and, per option and face, the options
     * allowed in the neighbour across that face (must be symmetric: b in allowed[a][f] exactly
     * when a in allowed[b][opposite(f)]). WfcSettings::boundary does not apply.
     */
    WfcSolver(std::span<const float> weights, const std::vector<std::array<std::vector<int>, 6>> &allowed,
              const WfcSettings &settings);

    ~WfcSolver();
    WfcSolver(WfcSolver &&) noexcept;
    WfcSolver &operator=(WfcSolver &&) noexcept;

    /**
     * @brief Keep only the options of @p cell for which @p keep is true (before or between
     * steps; e.g. a road at the entrance). Returns false if that leaves no solution.
     */
    bool restrict(glm::ivec3 cell, const std::function<bool(int option)> &keep);

    /** @brief Decide one cell and propagate (backtracking when needed). */
    Status step();

    /** @brief Step until done or failed, at most @p maxSteps steps (-1: no limit). */
    Status run(int maxSteps = -1);

    [[nodiscard]] Status status() const;
    [[nodiscard]] glm::ivec3 size() const;
    [[nodiscard]] std::size_t cellCount() const;
    /** @brief Cells with one option left. */
    [[nodiscard]] std::size_t decidedCount() const;
    /** @brief Undone decisions so far. */
    [[nodiscard]] int backtracks() const;
    /** @brief Number of options left in @p cell. */
    [[nodiscard]] int optionCount(glm::ivec3 cell) const;
    /** @brief The option of @p cell, or -1 while it has several. */
    [[nodiscard]] int value(glm::ivec3 cell) const;
    /** @brief The options of all cells (-1 where undecided). */
    [[nodiscard]] WfcGrid grid() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

/** @brief Solve a tiled model: a variant index per cell. */
[[nodiscard]] ivf::Result<WfcGrid> solveTiles(const WfcTileSet &tiles, const WfcSettings &settings);

/**
 * @brief Placements of the decided cells' tiles by tile name: cell (i, j, k) is centred at
 * @p origin + (i + 0.5, j + 0.5, k + 0.5) * @p cellSize, scaled by @p cellSize and turned by the
 * variant's rotation. Model the tiles' meshes centred on the origin in a unit cube.
 */
[[nodiscard]] std::map<std::string, std::vector<ScatterInstance>> tileInstances(const WfcGrid &grid,
                                                                               const WfcTileSet &tiles,
                                                                               glm::vec3 origin, float cellSize);

/** @brief Options of the overlapping model. */
struct WfcOverlapOptions {
    int n{3};                 ///< Pattern size (n x n, or n x n x n for a 3D sample).
    bool rotations{true};     ///< Add the patterns turned about +Y.
    bool reflections{true};   ///< Add the patterns mirrored in x.
    bool periodicSample{true}; ///< Patterns wrap around the sample's edges.
};

/**
 * @brief The overlapping model: the n x n (x n) patterns of a sample of integer values (colours,
 * materials), with weights from how often they occur.
 */
class WfcOverlapModel {
public:
    /**
     * @brief The patterns of @p sample (@p sampleSize values, x fastest, then y, then z; a 2D
     * sample has size.y = 1).
     */
    [[nodiscard]] static ivf::Result<WfcOverlapModel> fromSample(std::span<const int> sample, glm::ivec3 sampleSize,
                                                                const WfcOverlapOptions &options = {});

    /** @brief A solver for a grid of @p settings.size cells (one pattern per cell). */
    [[nodiscard]] WfcSolver solver(const WfcSettings &settings) const;

    /** @brief The values of the solver's cells (the patterns' first value; -1 where undecided). */
    [[nodiscard]] WfcGrid values(const WfcSolver &solver) const;

    [[nodiscard]] std::size_t patternCount() const
    {
        return m_weights.size();
    }
    /** @brief The values of pattern @p i (x fastest). */
    [[nodiscard]] std::span<const int> pattern(int i) const;
    [[nodiscard]] glm::ivec3 patternSize() const
    {
        return m_patternSize;
    }

private:
    glm::ivec3 m_patternSize{1};
    std::vector<int> m_patterns; // patternCount * patternSize volume
    std::vector<float> m_weights;
    std::vector<std::array<std::vector<int>, 6>> m_allowed;
};

/** @brief Solve the overlapping model of a sample: a sample value per cell. */
[[nodiscard]] ivf::Result<WfcGrid> solveOverlapping(std::span<const int> sample, glm::ivec3 sampleSize,
                                                   const WfcSettings &settings, const WfcOverlapOptions &options = {});

} // namespace ivfproc
