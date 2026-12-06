#include <ivfproc/terrain_lod.h>

#include <algorithm>
#include <cmath>

using namespace ivfproc;

TerrainLodNode::TerrainLodNode()
{
    setName("TerrainLodNode");
}

std::shared_ptr<TerrainLodNode> TerrainLodNode::create()
{
    return std::make_shared<TerrainLodNode>();
}

void TerrainLodNode::setChunks(std::vector<TerrainChunk> chunks)
{
    clear();
    m_chunks.clear();
    m_chunks.reserve(chunks.size());
    for (auto &source : chunks)
    {
        Chunk chunk;
        chunk.center = source.center;
        chunk.radius = source.radius;
        for (auto &mesh : source.levels)
        {
            auto node = ivf::MeshNode::create();
            node->createFromMeshData(mesh);
            node->setVisible(chunk.levels.empty()); // level 0 until update()
            chunk.triangles.push_back(mesh.indices.size());
            chunk.levels.push_back(node);
            add(node);
        }
        chunk.shown = chunk.levels.empty() ? -1 : 0;
        m_chunks.push_back(std::move(chunk));
    }
}

void TerrainLodNode::setLodDistance(float distance)
{
    m_lodDistance = std::max(distance, 1e-3f);
}

void TerrainLodNode::update(glm::vec3 eye)
{
    for (auto &chunk : m_chunks)
    {
        if (chunk.levels.empty())
            continue;
        const float distance = std::max(glm::distance(eye, chunk.center) - chunk.radius, 0.0f);
        const int wanted = distance <= m_lodDistance
                               ? 0
                               : 1 + static_cast<int>(std::floor(std::log2(distance / m_lodDistance)));
        const int level = std::clamp(wanted, 0, static_cast<int>(chunk.levels.size()) - 1);
        if (level == chunk.shown)
            continue;
        if (chunk.shown >= 0)
            chunk.levels[static_cast<std::size_t>(chunk.shown)]->setVisible(false);
        chunk.levels[static_cast<std::size_t>(level)]->setVisible(true);
        chunk.shown = level;
    }
}

int TerrainLodNode::level(std::size_t i) const
{
    return i < m_chunks.size() ? m_chunks[i].shown : -1;
}

std::size_t TerrainLodNode::triangles() const
{
    std::size_t n = 0;
    for (const auto &chunk : m_chunks)
        if (chunk.shown >= 0)
            n += chunk.triangles[static_cast<std::size_t>(chunk.shown)];
    return n;
}
