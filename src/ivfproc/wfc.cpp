#include <ivfproc/wfc.h>

#include <ivfproc/random.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <bit>
#include <format>
#include <limits>
#include <numbers>

using namespace ivfproc;

WfcFace ivfproc::opposite(WfcFace face)
{
    return static_cast<WfcFace>(static_cast<int>(face) ^ 1);
}

glm::ivec3 ivfproc::faceOffset(WfcFace face)
{
    switch (face)
    {
    case WfcFace::PosX:
        return {1, 0, 0};
    case WfcFace::NegX:
        return {-1, 0, 0};
    case WfcFace::PosY:
        return {0, 1, 0};
    case WfcFace::NegY:
        return {0, -1, 0};
    case WfcFace::PosZ:
        return {0, 0, 1};
    case WfcFace::NegZ:
        return {0, 0, -1};
    }
    return {0, 0, 0};
}

namespace {

constexpr int PosX = 0, NegX = 1, PosY = 2, NegY = 3, PosZ = 4, NegZ = 5;

// A socket's name without the turn suffix ("stair#2" -> "stair"), and the suffix
std::string_view socketBase(std::string_view socket)
{
    const auto hash = socket.find('#');
    return hash == std::string_view::npos ? socket : socket.substr(0, hash);
}

std::string_view socketTurn(std::string_view socket)
{
    const auto hash = socket.find('#');
    return hash == std::string_view::npos ? std::string_view{} : socket.substr(hash);
}

// The sockets turned a quarter from +X towards +Z: the +X face becomes the +Z face, ...
std::array<std::string, 6> turned(const std::array<std::string, 6> &s)
{
    std::array<std::string, 6> t = s;
    t[PosZ] = s[PosX];
    t[NegX] = s[PosZ];
    t[NegZ] = s[NegX];
    t[PosX] = s[NegZ];
    return t;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Tile set

int WfcTileSet::add(const WfcTile &tile)
{
    const int index = static_cast<int>(m_tiles.size());
    m_tiles.push_back(tile);
    const int turns = tile.rotations >= 4 ? 4 : (tile.rotations >= 2 ? 2 : 1);
    std::array<std::string, 6> sockets = tile.sockets;
    for (int r = 0; r < turns; ++r)
    {
        WfcVariant variant{index, r, sockets, tile.weight};
        if (tile.topTurns)
            variant.sockets[PosY] += std::format("#{}", r);
        if (tile.bottomTurns)
            variant.sockets[NegY] += std::format("#{}", r);
        m_variants.push_back(std::move(variant));
        sockets = turned(sockets);
    }
    return index;
}

void WfcTileSet::connect(std::string_view positive, std::string_view negative, bool bothWays)
{
    m_connections.emplace_back(std::string(positive), std::string(negative));
    if (bothWays)
        m_connections.emplace_back(std::string(negative), std::string(positive));
}

bool WfcTileSet::fits(const std::string &positive, const std::string &negative) const
{
    if (socketTurn(positive) != socketTurn(negative))
        return false;
    const std::string_view a = socketBase(positive), b = socketBase(negative);
    if (a == b)
        return true;
    return std::any_of(m_connections.begin(), m_connections.end(),
                       [&](const auto &c) { return c.first == a && c.second == b; });
}

int WfcTileSet::tileIndex(std::string_view name) const
{
    for (std::size_t i = 0; i < m_tiles.size(); ++i)
        if (m_tiles[i].name == name)
            return static_cast<int>(i);
    return -1;
}

// ---------------------------------------------------------------------------------------------
// Solver

struct WfcSolver::Impl {
    glm::ivec3 size{1};
    bool periodic{false};
    int maxBacktracks{0};
    Random rng;
    int options{0};
    int words{1};
    std::vector<float> weights;
    std::vector<std::uint64_t> compat; // [option][face][word]: options allowed across the face
    std::vector<std::uint64_t> wave;   // [cell][word]
    std::vector<int> count;            // options left per cell
    std::vector<std::uint32_t> tieBreak;
    std::size_t cells{0};
    std::size_t decided{0};
    Status status{Status::Running};
    int backtracks{0};

    // Undo log: the cell and its bits before a change
    std::vector<int> trailCells;
    std::vector<std::uint64_t> trailBits;
    struct Decision {
        int cell;
        int option;
        std::size_t mark;
    };
    std::vector<Decision> decisions;

    std::vector<int> queue;
    std::vector<std::uint8_t> queued;
    std::vector<std::uint64_t> scratch;

    void init(glm::ivec3 gridSize, int optionCount, const WfcSettings &settings)
    {
        size = glm::max(gridSize, glm::ivec3(1));
        periodic = settings.periodic;
        maxBacktracks = settings.maxBacktracks;
        rng = Random(settings.seed, 0x9e3779b9u);
        options = optionCount;
        words = std::max(1, (options + 63) / 64);
        cells = static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * static_cast<std::size_t>(size.z);
        compat.assign(static_cast<std::size_t>(options) * 6 * static_cast<std::size_t>(words), 0);
        wave.assign(cells * static_cast<std::size_t>(words), 0);
        for (std::size_t c = 0; c < cells; ++c)
            for (int o = 0; o < options; ++o)
                wave[c * static_cast<std::size_t>(words) + static_cast<std::size_t>(o / 64)] |= std::uint64_t{1} << (o % 64);
        count.assign(cells, options);
        decided = options == 1 ? cells : 0;
        tieBreak.resize(cells);
        for (std::size_t c = 0; c < cells; ++c)
            tieBreak[c] = hashCombine(settings.seed, static_cast<std::uint32_t>(c));
        queued.assign(cells, 0);
        scratch.assign(static_cast<std::size_t>(words), 0);
        status = options == 0 ? Status::Failed : Status::Running;
    }

    std::uint64_t *bits(std::size_t cell)
    {
        return wave.data() + cell * static_cast<std::size_t>(words);
    }
    std::uint64_t *allowed(int option, int face)
    {
        return compat.data() + (static_cast<std::size_t>(option) * 6 + static_cast<std::size_t>(face)) * static_cast<std::size_t>(words);
    }
    void allow(int a, int face, int b)
    {
        allowed(a, face)[b / 64] |= std::uint64_t{1} << (b % 64);
    }

    glm::ivec3 cellOf(std::size_t c) const
    {
        const int i = static_cast<int>(c);
        return {i % size.x, (i / size.x) % size.y, i / (size.x * size.y)};
    }
    std::size_t indexOf(glm::ivec3 p) const
    {
        return static_cast<std::size_t>(p.x + size.x * (p.y + size.y * p.z));
    }

    int neighbour(std::size_t c, int face) const
    {
        glm::ivec3 p = cellOf(c) + faceOffset(static_cast<WfcFace>(face));
        if (periodic)
        {
            p.x = (p.x + size.x) % size.x;
            p.z = (p.z + size.z) % size.z;
        }
        if (p.x < 0 || p.y < 0 || p.z < 0 || p.x >= size.x || p.y >= size.y || p.z >= size.z)
            return -1;
        return static_cast<int>(indexOf(p));
    }

    int popcount(const std::uint64_t *b) const
    {
        int n = 0;
        for (int w = 0; w < words; ++w)
            n += std::popcount(b[w]);
        return n;
    }

    // Replace a cell's options (logged for undo); returns the number left
    int set(std::size_t cell, const std::uint64_t *next)
    {
        std::uint64_t *b = bits(cell);
        trailCells.push_back(static_cast<int>(cell));
        trailBits.insert(trailBits.end(), b, b + words);
        const int before = count[cell];
        std::copy(next, next + words, b);
        const int after = popcount(b);
        count[cell] = after;
        if (before == 1 && after != 1)
            --decided;
        else if (before != 1 && after == 1)
            ++decided;
        return after;
    }

    void enqueue(std::size_t cell)
    {
        if (!queued[cell])
        {
            queued[cell] = 1;
            queue.push_back(static_cast<int>(cell));
        }
    }

    void clearQueue()
    {
        for (int c : queue)
            queued[static_cast<std::size_t>(c)] = 0;
        queue.clear();
    }

    // Remove from the neighbours what does not fit; false on a contradiction
    bool propagate()
    {
        std::vector<std::uint64_t> union_(static_cast<std::size_t>(words));
        while (!queue.empty())
        {
            const auto c = static_cast<std::size_t>(queue.back());
            queue.pop_back();
            queued[c] = 0;
            for (int face = 0; face < 6; ++face)
            {
                const int n = neighbour(c, face);
                if (n < 0)
                    continue;
                std::fill(union_.begin(), union_.end(), 0);
                const std::uint64_t *b = bits(c);
                for (int w = 0; w < words; ++w)
                    for (std::uint64_t word = b[w]; word != 0; word &= word - 1)
                    {
                        const int o = w * 64 + std::countr_zero(word);
                        const std::uint64_t *a = allowed(o, face);
                        for (int k = 0; k < words; ++k)
                            union_[static_cast<std::size_t>(k)] |= a[k];
                    }
                std::uint64_t *nb = bits(static_cast<std::size_t>(n));
                bool changed = false;
                for (int w = 0; w < words; ++w)
                {
                    scratch[static_cast<std::size_t>(w)] = nb[w] & union_[static_cast<std::size_t>(w)];
                    changed = changed || scratch[static_cast<std::size_t>(w)] != nb[w];
                }
                if (!changed)
                    continue;
                if (set(static_cast<std::size_t>(n), scratch.data()) == 0)
                {
                    clearQueue();
                    return false;
                }
                enqueue(static_cast<std::size_t>(n));
            }
        }
        return true;
    }

    // Set a cell's options and propagate
    bool apply(std::size_t cell, const std::uint64_t *next)
    {
        if (set(cell, next) == 0)
            return false;
        enqueue(cell);
        return propagate();
    }

    void undo(std::size_t mark)
    {
        const std::size_t entries = trailCells.size();
        for (std::size_t e = entries; e-- > mark;)
        {
            const auto cell = static_cast<std::size_t>(trailCells[e]);
            const std::uint64_t *old = trailBits.data() + e * static_cast<std::size_t>(words);
            std::uint64_t *b = bits(cell);
            const int before = count[cell];
            std::copy(old, old + words, b);
            const int after = popcount(b);
            count[cell] = after;
            if (before == 1 && after != 1)
                --decided;
            else if (before != 1 && after == 1)
                ++decided;
        }
        trailCells.resize(mark);
        trailBits.resize(mark * static_cast<std::size_t>(words));
    }

    // The undecided cell with the fewest options (ties broken by a hash of the seed)
    int pickCell() const
    {
        int best = -1;
        int bestCount = std::numeric_limits<int>::max();
        std::uint32_t bestTie = 0;
        for (std::size_t c = 0; c < cells; ++c)
        {
            const int n = count[c];
            if (n <= 1)
                continue;
            if (n < bestCount || (n == bestCount && tieBreak[c] < bestTie))
            {
                best = static_cast<int>(c);
                bestCount = n;
                bestTie = tieBreak[c];
            }
        }
        return best;
    }

    int pickOption(std::size_t cell)
    {
        const std::uint64_t *b = bits(cell);
        float total = 0.0f;
        int last = -1;
        for (int w = 0; w < words; ++w)
            for (std::uint64_t word = b[w]; word != 0; word &= word - 1)
            {
                last = w * 64 + std::countr_zero(word);
                total += weights[static_cast<std::size_t>(last)];
            }
        float r = rng.uniform() * total;
        for (int w = 0; w < words; ++w)
            for (std::uint64_t word = b[w]; word != 0; word &= word - 1)
            {
                const int o = w * 64 + std::countr_zero(word);
                r -= weights[static_cast<std::size_t>(o)];
                if (r < 0.0f)
                    return o;
            }
        return last;
    }

    void finish()
    {
        if (status == Status::Running && decided == cells)
            status = Status::Done;
    }

    Status step()
    {
        if (status != Status::Running)
            return status;
        const int cell = pickCell();
        if (cell < 0)
        {
            finish();
            if (status == Status::Running) // cells with no option cannot happen here
                status = Status::Failed;
            return status;
        }
        const int option = pickOption(static_cast<std::size_t>(cell));
        decisions.push_back({cell, option, trailCells.size()});
        std::fill(scratch.begin(), scratch.end(), 0);
        scratch[static_cast<std::size_t>(option / 64)] = std::uint64_t{1} << (option % 64);
        std::vector<std::uint64_t> next = scratch;
        bool ok = apply(static_cast<std::size_t>(cell), next.data());
        while (!ok)
        {
            if (decisions.empty() || backtracks >= maxBacktracks)
            {
                status = Status::Failed;
                return status;
            }
            const Decision d = decisions.back();
            decisions.pop_back();
            undo(d.mark);
            ++backtracks;
            // That option does not work there: remove it (under the previous decision)
            const std::uint64_t *b = bits(static_cast<std::size_t>(d.cell));
            next.assign(b, b + words);
            next[static_cast<std::size_t>(d.option / 64)] &= ~(std::uint64_t{1} << (d.option % 64));
            ok = apply(static_cast<std::size_t>(d.cell), next.data());
        }
        finish();
        return status;
    }

    void start()
    {
        for (std::size_t c = 0; c < cells; ++c)
            enqueue(c);
        if (!propagate())
            status = Status::Failed;
        finish();
    }
};

WfcSolver::WfcSolver(const WfcTileSet &tiles, const WfcSettings &settings) : m(std::make_unique<Impl>())
{
    const auto &variants = tiles.variants();
    const int n = static_cast<int>(variants.size());
    m->init(settings.size, n, settings);
    m->weights.reserve(variants.size());
    for (const auto &v : variants)
        m->weights.push_back(std::max(v.weight, 0.0f));
    for (int a = 0; a < n; ++a)
        for (int b = 0; b < n; ++b)
            for (int face : {PosX, PosY, PosZ})
                if (tiles.fits(variants[static_cast<std::size_t>(a)].sockets[static_cast<std::size_t>(face)],
                               variants[static_cast<std::size_t>(b)].sockets[static_cast<std::size_t>(face + 1)]))
                {
                    m->allow(a, face, b);
                    m->allow(b, face + 1, a);
                }

    // Outer faces must have the boundary's sockets
    for (int face = 0; face < 6; ++face)
    {
        const std::string &socket = settings.boundary[static_cast<std::size_t>(face)];
        if (socket.empty() || (m->periodic && face != PosY && face != NegY))
            continue;
        for (std::size_t c = 0; c < m->cells; ++c)
        {
            if (m->neighbour(c, face) >= 0)
                continue;
            std::uint64_t *b = m->bits(c);
            for (int o = 0; o < n; ++o)
                if (socketBase(variants[static_cast<std::size_t>(o)].sockets[static_cast<std::size_t>(face)]) != socket)
                    b[o / 64] &= ~(std::uint64_t{1} << (o % 64));
            m->count[c] = m->popcount(b);
        }
    }
    m->decided = static_cast<std::size_t>(std::count(m->count.begin(), m->count.end(), 1));
    if (std::find(m->count.begin(), m->count.end(), 0) != m->count.end())
        m->status = Status::Failed;
    else
        m->start();
}

WfcSolver::WfcSolver(std::span<const float> weights, const std::vector<std::array<std::vector<int>, 6>> &allowed,
                     const WfcSettings &settings)
    : m(std::make_unique<Impl>())
{
    const int n = static_cast<int>(weights.size());
    m->init(settings.size, n, settings);
    m->weights.assign(weights.begin(), weights.end());
    for (int a = 0; a < n && a < static_cast<int>(allowed.size()); ++a)
        for (int face = 0; face < 6; ++face)
            for (int b : allowed[static_cast<std::size_t>(a)][static_cast<std::size_t>(face)])
                if (b >= 0 && b < n)
                    m->allow(a, face, b);
    if (m->status == Status::Running)
        m->start();
}

WfcSolver::~WfcSolver() = default;
WfcSolver::WfcSolver(WfcSolver &&) noexcept = default;
WfcSolver &WfcSolver::operator=(WfcSolver &&) noexcept = default;

bool WfcSolver::restrict(glm::ivec3 cell, const std::function<bool(int option)> &keep)
{
    if (m->status == Status::Failed)
        return false;
    if (glm::any(glm::lessThan(cell, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(cell, m->size)))
        return true;
    const std::size_t c = m->indexOf(cell);
    std::vector<std::uint64_t> next(m->bits(c), m->bits(c) + m->words);
    bool changed = false;
    for (int o = 0; o < m->options; ++o)
    {
        const std::uint64_t bit = std::uint64_t{1} << (o % 64);
        if ((next[static_cast<std::size_t>(o / 64)] & bit) != 0 && !keep(o))
        {
            next[static_cast<std::size_t>(o / 64)] &= ~bit;
            changed = true;
        }
    }
    if (!changed)
        return true;
    if (!m->apply(c, next.data()))
    {
        m->status = Status::Failed;
        return false;
    }
    m->status = Status::Running;
    m->finish();
    return true;
}

WfcSolver::Status WfcSolver::step()
{
    return m->step();
}

WfcSolver::Status WfcSolver::run(int maxSteps)
{
    for (int i = 0; (maxSteps < 0 || i < maxSteps) && m->status == Status::Running; ++i)
        m->step();
    return m->status;
}

WfcSolver::Status WfcSolver::status() const
{
    return m->status;
}

glm::ivec3 WfcSolver::size() const
{
    return m->size;
}

std::size_t WfcSolver::cellCount() const
{
    return m->cells;
}

std::size_t WfcSolver::decidedCount() const
{
    return m->decided;
}

int WfcSolver::backtracks() const
{
    return m->backtracks;
}

int WfcSolver::optionCount(glm::ivec3 cell) const
{
    return m->count[m->indexOf(cell)];
}

int WfcSolver::value(glm::ivec3 cell) const
{
    const std::size_t c = m->indexOf(cell);
    if (m->count[c] != 1)
        return -1;
    const std::uint64_t *b = m->wave.data() + c * static_cast<std::size_t>(m->words);
    for (int w = 0; w < m->words; ++w)
        if (b[w] != 0)
            return w * 64 + std::countr_zero(b[w]);
    return -1;
}

WfcGrid WfcSolver::grid() const
{
    WfcGrid grid;
    grid.size = m->size;
    grid.cells.resize(m->cells);
    for (std::size_t c = 0; c < m->cells; ++c)
        grid.cells[c] = value(m->cellOf(c));
    return grid;
}

ivf::Result<WfcGrid> ivfproc::solveTiles(const WfcTileSet &tiles, const WfcSettings &settings)
{
    if (tiles.variants().empty())
        return ivf::makeError(ivf::ErrorCode::InvalidArgument, "the tile set is empty", "Wfc");
    WfcSolver solver(tiles, settings);
    if (solver.run() != WfcSolver::Status::Done)
        return ivf::makeError(ivf::ErrorCode::InvalidData,
                              std::format("no tiling of {} x {} x {} cells found (seed {}, {} backtracks)", settings.size.x,
                                          settings.size.y, settings.size.z, settings.seed, solver.backtracks()),
                              "Wfc");
    return solver.grid();
}

std::map<std::string, std::vector<ScatterInstance>> ivfproc::tileInstances(const WfcGrid &grid, const WfcTileSet &tiles,
                                                                         glm::vec3 origin, float cellSize)
{
    std::map<std::string, std::vector<ScatterInstance>> result;
    const auto &variants = tiles.variants();
    for (int k = 0; k < grid.size.z; ++k)
        for (int j = 0; j < grid.size.y; ++j)
            for (int i = 0; i < grid.size.x; ++i)
            {
                const glm::ivec3 cell(i, j, k);
                const std::size_t index = grid.index(cell);
                const int v = grid.cells[index];
                if (v < 0 || v >= static_cast<int>(variants.size()))
                    continue;
                const WfcVariant &variant = variants[static_cast<std::size_t>(v)];
                ScatterInstance instance;
                instance.position = origin + (glm::vec3(cell) + 0.5f) * cellSize;
                // Quarter turns from +X towards +Z are negative angles about +Y
                instance.rotation = glm::angleAxis(-static_cast<float>(variant.rotation) * 0.5f * std::numbers::pi_v<float>,
                                                   glm::vec3(0.0f, 1.0f, 0.0f));
                instance.scale = glm::vec3(cellSize);
                instance.random = toUnitFloat(hash32(static_cast<std::uint32_t>(index)));
                result[tiles.tiles()[static_cast<std::size_t>(variant.tile)].name].push_back(instance);
            }
    return result;
}

// ---------------------------------------------------------------------------------------------
// Overlapping model

namespace {

int cellVolume(glm::ivec3 s)
{
    return s.x * s.y * s.z;
}

// Pattern turned a quarter about +Y (n x n in x and z)
std::vector<int> turnPattern(const std::vector<int> &p, glm::ivec3 n)
{
    std::vector<int> t(p.size());
    for (int z = 0; z < n.z; ++z)
        for (int y = 0; y < n.y; ++y)
            for (int x = 0; x < n.x; ++x)
                t[static_cast<std::size_t>(x + n.x * (y + n.y * z))] =
                    p[static_cast<std::size_t>(z + n.x * (y + n.y * (n.x - 1 - x)))];
    return t;
}

std::vector<int> mirrorPattern(const std::vector<int> &p, glm::ivec3 n)
{
    std::vector<int> t(p.size());
    for (int z = 0; z < n.z; ++z)
        for (int y = 0; y < n.y; ++y)
            for (int x = 0; x < n.x; ++x)
                t[static_cast<std::size_t>(x + n.x * (y + n.y * z))] =
                    p[static_cast<std::size_t>((n.x - 1 - x) + n.x * (y + n.y * z))];
    return t;
}

} // namespace

ivf::Result<WfcOverlapModel> WfcOverlapModel::fromSample(std::span<const int> sample, glm::ivec3 sampleSize,
                                                         const WfcOverlapOptions &options)
{
    if (glm::any(glm::lessThan(sampleSize, glm::ivec3(1))) ||
        sample.size() != static_cast<std::size_t>(cellVolume(sampleSize)))
        return ivf::makeError(ivf::ErrorCode::InvalidArgument,
                              std::format("the sample has {} values, not {} x {} x {}", sample.size(), sampleSize.x,
                                          sampleSize.y, sampleSize.z),
                              "Wfc");
    if (options.n < 1)
        return ivf::makeError(ivf::ErrorCode::InvalidArgument, "the pattern size must be at least 1", "Wfc");

    WfcOverlapModel model;
    const glm::ivec3 n(options.n, sampleSize.y > 1 ? options.n : 1, options.n);
    model.m_patternSize = n;
    if (!options.periodicSample && glm::any(glm::lessThan(sampleSize, n)))
        return ivf::makeError(ivf::ErrorCode::InvalidArgument, "the sample is smaller than a pattern", "Wfc");

    std::map<std::vector<int>, int> found; // pattern -> index
    std::vector<std::vector<int>> patterns;
    auto addPattern = [&](const std::vector<int> &p) {
        const auto [it, inserted] = found.emplace(p, static_cast<int>(patterns.size()));
        if (inserted)
        {
            patterns.push_back(p);
            model.m_weights.push_back(0.0f);
        }
        model.m_weights[static_cast<std::size_t>(it->second)] += 1.0f;
    };

    const glm::ivec3 last = options.periodicSample ? sampleSize : sampleSize - n + 1;
    std::vector<int> p(static_cast<std::size_t>(cellVolume(n)));
    for (int z0 = 0; z0 < last.z; ++z0)
        for (int y0 = 0; y0 < last.y; ++y0)
            for (int x0 = 0; x0 < last.x; ++x0)
            {
                for (int z = 0; z < n.z; ++z)
                    for (int y = 0; y < n.y; ++y)
                        for (int x = 0; x < n.x; ++x)
                        {
                            const int sx = (x0 + x) % sampleSize.x, sy = (y0 + y) % sampleSize.y,
                                      sz = (z0 + z) % sampleSize.z;
                            p[static_cast<std::size_t>(x + n.x * (y + n.y * z))] =
                                sample[static_cast<std::size_t>(sx + sampleSize.x * (sy + sampleSize.y * sz))];
                        }
                std::vector<int> q = p;
                const int turns = options.rotations ? 4 : 1;
                for (int r = 0; r < turns; ++r)
                {
                    addPattern(q);
                    if (options.reflections)
                        addPattern(mirrorPattern(q, n));
                    q = turnPattern(q, n);
                }
            }

    // Patterns fit across a face where they overlap with the same values
    const std::size_t count = patterns.size();
    model.m_allowed.assign(count, {});
    for (std::size_t a = 0; a < count; ++a)
        for (std::size_t b = 0; b < count; ++b)
            for (int face = 0; face < 6; ++face)
            {
                const glm::ivec3 d = faceOffset(static_cast<WfcFace>(face));
                bool agree = true;
                for (int z = 0; z < n.z && agree; ++z)
                    for (int y = 0; y < n.y && agree; ++y)
                        for (int x = 0; x < n.x && agree; ++x)
                        {
                            const glm::ivec3 q = glm::ivec3(x, y, z) - d; // in b
                            if (glm::any(glm::lessThan(q, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(q, n)))
                                continue;
                            agree = patterns[a][static_cast<std::size_t>(x + n.x * (y + n.y * z))] ==
                                    patterns[b][static_cast<std::size_t>(q.x + n.x * (q.y + n.y * q.z))];
                        }
                if (agree)
                    model.m_allowed[a][static_cast<std::size_t>(face)].push_back(static_cast<int>(b));
            }

    model.m_patterns.reserve(count * p.size());
    for (const auto &pattern : patterns)
        model.m_patterns.insert(model.m_patterns.end(), pattern.begin(), pattern.end());
    return model;
}

WfcSolver WfcOverlapModel::solver(const WfcSettings &settings) const
{
    return WfcSolver(m_weights, m_allowed, settings);
}

std::span<const int> WfcOverlapModel::pattern(int i) const
{
    const auto size = static_cast<std::size_t>(cellVolume(m_patternSize));
    return std::span<const int>(m_patterns).subspan(static_cast<std::size_t>(i) * size, size);
}

WfcGrid WfcOverlapModel::values(const WfcSolver &solver) const
{
    WfcGrid grid = solver.grid();
    for (int &v : grid.cells)
        if (v >= 0)
            v = pattern(v)[0];
    return grid;
}

ivf::Result<WfcGrid> ivfproc::solveOverlapping(std::span<const int> sample, glm::ivec3 sampleSize,
                                               const WfcSettings &settings, const WfcOverlapOptions &options)
{
    auto model = WfcOverlapModel::fromSample(sample, sampleSize, options);
    if (!model)
        return std::unexpected(model.error());
    WfcSolver solver = model->solver(settings);
    if (solver.run() != WfcSolver::Status::Done)
        return ivf::makeError(ivf::ErrorCode::InvalidData,
                              std::format("no output of {} x {} x {} cells found (seed {}, {} backtracks)", settings.size.x,
                                          settings.size.y, settings.size.z, settings.seed, solver.backtracks()),
                              "Wfc");
    return model->values(solver);
}
