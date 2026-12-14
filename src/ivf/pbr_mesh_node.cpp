#include <ivf/pbr_mesh_node.h>

using namespace ivf;

PbrMeshNode::PbrMeshNode()
{
    m_pbrMat = PbrMaterial::create();
    setMaterial(m_pbrMat);
}

std::shared_ptr<PbrMeshNode> PbrMeshNode::create()
{
    return std::make_shared<PbrMeshNode>();
}

void PbrMeshNode::setPbrMaterial(PbrMaterialPtr mat)
{
    m_pbrMat = mat;
    setMaterial(mat);
}

PbrMaterialPtr PbrMeshNode::pbrMaterial() const
{
    return m_pbrMat;
}
