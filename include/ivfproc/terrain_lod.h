#pragma once

/**
 * @file terrain_lod.h
 * @brief Level of detail for terrains: chunks at several resolutions, chosen by distance.
 *
 * @code
 * auto terrainNode = ivfproc::TerrainLodNode::create();
 * terrainNode->setMaterial(material);
 * terrainNode->setChunks(ivfproc::terrainLodChunks(terrain, 32, 4)); // 4 levels per chunk
 * add(terrainNode);
 * // every frame (onUpdate):
 * terrainNode->update(cameraManipulator()->cameraPosition());
 * @endcode
 */

#include <ivfproc/terrain.h>

#include <ivf/composite_node.h>
#include <ivf/mesh_node.h>

#include <glm/glm.hpp>

#include <memory>
#include <vector>

namespace ivfproc {

/**
 * @brief A terrain as chunks (terrainLodChunks()), each drawn at the level its distance from
 * the camera asks for: level 0 nearer than lodDistance(), then one level coarser for every
 * doubling of the distance. The chunks' skirts hide the cracks between levels. Materials and
 * textures set on this node apply to all chunks.
 */
class TerrainLodNode : public ivf::CompositeNode {
public:
    TerrainLodNode();

    [[nodiscard]] static std::shared_ptr<TerrainLodNode> create();

    /** @brief Replace the chunks (meshes are uploaded when first drawn). */
    void setChunks(std::vector<TerrainChunk> chunks);

    /** @brief Distance (from a chunk's bounding sphere) up to which chunks use level 0. */
    void setLodDistance(float distance);
    [[nodiscard]] float lodDistance() const
    {
        return m_lodDistance;
    }

    /** @brief Choose each chunk's level for a camera at @p eye (in this node's coordinates). */
    void update(glm::vec3 eye);

    /** @brief Number of chunks. */
    [[nodiscard]] std::size_t chunkCount() const
    {
        return m_chunks.size();
    }

    /** @brief Level chunk @p i shows (-1 before update()). */
    [[nodiscard]] int level(std::size_t i) const;

    /** @brief Triangles of the levels shown. */
    [[nodiscard]] std::size_t triangles() const;

private:
    struct Chunk {
        std::vector<ivf::MeshNodePtr> levels;
        std::vector<std::size_t> triangles;
        glm::vec3 center{0.0f};
        float radius{0.0f};
        int shown{-1};
    };
    std::vector<Chunk> m_chunks;
    float m_lodDistance{40.0f};
};

using TerrainLodNodePtr = std::shared_ptr<TerrainLodNode>;

} // namespace ivfproc
