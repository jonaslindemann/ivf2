#pragma once

#include <ivf/mesh_node.h>
#include <ivf/pbr_material.h>

namespace ivf {

/**
 * @class PbrMeshNode
 * @brief MeshNode with a built-in PbrMaterial for physically-based rendering.
 *
 * Convenience wrapper that keeps a typed PbrMaterialPtr alongside the node.
 * Because PbrMaterial inherits from Material, the PBR apply()/unapply() calls
 * are handled automatically by the Node draw chain — no draw-method overrides
 * are required here.
 *
 * Usage:
 * @code
 * auto node = PbrMeshNode::create();
 * node->createFromMeshData(ivf::geometry::sphere(1.0, 64, 32));
 * node->setPbrMaterial(mat);
 * node->pbrMaterial()->setRoughness(0.3f);
 * node->pbrMaterial()->setMetallic(0.9f);
 * scene->add(node);
 * @endcode
 */
class PbrMeshNode : public MeshNode {
    PbrMaterialPtr m_pbrMat;

public:
    PbrMeshNode();
    ~PbrMeshNode() override = default;

    [[nodiscard]] static std::shared_ptr<PbrMeshNode> create();

    /**
     * @brief Assign a PbrMaterial and register it as the node's material.
     */
    void setPbrMaterial(PbrMaterialPtr mat);
    [[deprecated("Use setPbrMaterial()")]] void setPBRMaterial(PbrMaterialPtr mat) { setPbrMaterial(std::move(mat)); }

    /**
     * @brief Get the node's PbrMaterial (created automatically if none was assigned).
     */
    PbrMaterialPtr pbrMaterial() const;
};

using PbrMeshNodePtr = std::shared_ptr<PbrMeshNode>;

using PBRMeshNode [[deprecated("Use ivf::PbrMeshNode")]] = PbrMeshNode;
using PBRMeshNodePtr [[deprecated("Use ivf::PbrMeshNodePtr")]] = PbrMeshNodePtr;

} // namespace ivf
