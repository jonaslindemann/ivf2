#pragma once

#include <glm/glm.hpp>

#include <vector>

namespace ivf {

/**
 * @struct MeshData
 * @brief Plain CPU-side indexed triangle mesh.
 *
 * Positions, normals, texCoords and colors are parallel arrays (one entry per vertex); indices
 * are triangle index triples into them. It has no OpenGL or scene graph types, so geometry can be
 * built and tested without a GL context. Produced by the builders in `ivf/geometry.h` and by
 * ExtrusionBuilder, consumed by MeshNode::createFromMeshData().
 *
 * `colors` may be empty (the mesh then keeps its default vertex colour); the other arrays have
 * one entry per position.
 */
struct MeshData {
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> normals;
    std::vector<glm::vec2> texCoords;
    std::vector<glm::vec4> colors;
    std::vector<glm::uvec3> indices;
};

} // namespace ivf
