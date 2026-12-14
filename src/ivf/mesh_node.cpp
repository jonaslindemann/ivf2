#include <ivf/mesh_node.h>

#include <ivf/mesh_manager.h>
#include <ivf/light_manager.h>
#include <ivf/draw_context.h>
#include <ivf/render_context.h>
#include <ivf/render_queue.h>
#include <ivf/transform_manager.h>


#include <iostream>

using namespace std;
using namespace ivf;

MeshNode::MeshNode() : TransformNode() // Initialize the base class TransformNode
{
    this->setName("Mesh");
}

std::shared_ptr<MeshNode> ivf::MeshNode::create()
{
    return std::make_shared<MeshNode>();
}

void MeshNode::addMesh(std::shared_ptr<Mesh> mesh)
{
    m_meshes.push_back(mesh);
}

std::vector<std::shared_ptr<Mesh>> ivf::MeshNode::meshes() const
{
    return m_meshes;
}

void MeshNode::newMesh(int vsize, int isize, GLuint primType, GLenum usage)
{
    this->addMesh(std::make_shared<Mesh>(vsize, isize, primType, usage));
}

std::shared_ptr<Mesh> ivf::MeshNode::mesh(int idx)
{
    if ((idx >= 0) && (static_cast<size_t>(idx) < m_meshes.size()))
        return m_meshes[idx];
    else
        return nullptr;
}

std::shared_ptr<Mesh> ivf::MeshNode::lastMesh() const
{
    if (m_meshes.size() != 0)
        return m_meshes[m_meshes.size() - 1];
    else
        return nullptr;
}

std::shared_ptr<Mesh> ivf::MeshNode::currentMesh() const
{
    return lastMesh();
}

void ivf::MeshNode::clear()
{
    m_meshes.clear();
}

void ivf::MeshNode::setWireframe(bool flag)
{
    for (auto &mesh : m_meshes)
    {
        mesh->setWireframe(flag);
    }
}

void ivf::MeshNode::createFromMeshData(const MeshData &data)
{
    this->clear();

    if (data.positions.empty() || data.indices.empty())
        return;

    // Meshes can be built before any context exists (they are uploaded on first draw)
    RenderContext *context = RenderContext::current();
    this->newMesh(GLuint(data.positions.size()), GLuint(data.indices.size()), GL_TRIANGLES,
                  context != nullptr ? context->meshes()->defaultMeshUsage() : GLenum(GL_STATIC_DRAW));

    mesh()->setGenerateNormals(false);
    mesh()->begin(GL_TRIANGLES);

    for (std::size_t i = 0; i < data.positions.size(); ++i)
    {
        const glm::vec3 &p = data.positions[i];
        const glm::vec3 &n = data.normals[i];
        const glm::vec2 &t = data.texCoords[i];
        if (i < data.colors.size()) // no colours: the mesh keeps its default vertex colour
        {
            const glm::vec4 &c = data.colors[i];
            mesh()->color4f(c.r, c.g, c.b, c.a);
        }
        mesh()->normal3f(n.x, n.y, n.z);
        mesh()->tex2f(t.x, t.y);
        mesh()->vertex3f(p.x, p.y, p.z);
    }

    for (const auto &tri : data.indices)
        mesh()->index3i(tri[0], tri[1], tri[2]);

    mesh()->end();

    updateBoundingBox();
}

void MeshNode::refresh()
{
    this->doSetup();
    // Bounding box will be updated automatically in doSetup -> createFromMeshData
}

void ivf::MeshNode::updateVertices()
{
    for (auto &mesh : m_meshes)
    {
        mesh->updateVertices();
    }
    // Keep the bounds (used for culling) around the changed vertices
    updateBoundingBox();
}

void ivf::MeshNode::updateNormals()
{
    for (auto &mesh : m_meshes)
    {
        mesh->updateNormals();
    }
}

void ivf::MeshNode::updateColors()
{
    for (auto &mesh : m_meshes)
        mesh->updateColors();
}

void ivf::MeshNode::print()
{
    for (auto &mesh : m_meshes)
        mesh->print();
}

void ivf::MeshNode::setShowNormals(bool show, float length)
{
    m_showNormals = show;
    m_normalLength = length;
    if (show)
    {
        updateNormalVisualization();
    }
}

void ivf::MeshNode::updateNormalVisualization()
{
    if (!m_showNormals || m_meshes.empty())
        return;

    // Create combined normal visualization for all meshes
    int totalVertices = 0;
    for (const auto &mesh : m_meshes)
    {
        if (mesh->vertices())
        {
            totalVertices += mesh->vertices()->rows();
        }
    }

    m_normalVisMesh = std::make_shared<Mesh>(totalVertices * 2, 0, GL_LINES);
    m_normalVisMesh->begin(GL_LINES);

    for (const auto &mesh : m_meshes)
    {
        if (!mesh->vertices() || !mesh->normals())
            continue;

        for (GLuint i = 0; i < mesh->vertices()->rows(); ++i)
        {
            glm::vec3 vertex = mesh->vertices()->vertex(i);
            glm::vec3 normal = mesh->normals()->normal(i);

            m_normalVisMesh->vertex3f(vertex);
            m_normalVisMesh->color3f(1.0f, 1.0f, 0.0f); // Yellow

            m_normalVisMesh->vertex3f(vertex + normal * m_normalLength);
            m_normalVisMesh->color3f(0.0f, 1.0f, 1.0f); // Cyan
        }
    }

    m_normalVisMesh->end();
}

bool ivf::MeshNode::showNormals() const
{
    return m_showNormals;
}

void MeshNode::collect(RenderQueue &queue, const CollectState &state)
{
    if (!visible())
        return;

    DrawItem item = drawItem(state);
    if (localBoundingBox().isValid())
        item.bounds = localBoundingBox().transform(item.world);

    bool added = false;
    for (const auto &mesh : m_meshes)
    {
        if (!mesh || !mesh->enabled())
            continue;
        DrawItem meshItem = item;
        meshItem.mesh = mesh.get();
        // The mesh's material wins over the node's (most specific), so it decides the layer
        if (mesh->material() && !renderLayer())
            meshItem.layer = mesh->material()->renderLayer();
        queue.add(meshItem);
        added = true;
    }

    if (!added)
        queue.add(item); // nothing to split: one item for the node (it may draw other things)
}

void MeshNode::doDrawPass(const DrawContext &context)
{
    m_drawMesh = context.item.mesh;
    m_drawContext = &context.context;
    m_drawInstances = context.item.mesh != nullptr ? context.instances : std::span<const glm::mat4>{};
    doDraw();
    m_drawMesh = nullptr;
    m_drawContext = nullptr;
    m_drawInstances = {};
}

void ivf::MeshNode::doDraw()
{
    RenderContext &context = m_drawContext != nullptr ? *m_drawContext : *RenderContext::currentOrFallback();

    // One mesh when drawn as a renderer item, otherwise all of them
    Mesh *lastEnabled = nullptr;
    for (auto &mesh : m_meshes)
    {
        if (!mesh->enabled())
            continue;
        lastEnabled = mesh.get();
        if (m_drawMesh == nullptr || m_drawMesh == mesh.get())
        {
            if (m_drawMesh != nullptr && !m_drawInstances.empty())
                mesh->drawInstances(context, m_drawInstances);
            else
                mesh->draw(context);
        }
    }

    // Normals once per node: with the last mesh's item
    const bool drawNormals = m_drawMesh == nullptr || m_drawMesh == lastEnabled;
    if (drawNormals && m_showNormals && m_normalVisMesh)
    {
        ivf::RenderContext::currentOrFallback()->lights()->setUseLighting(false); // Disable lighting for normal visualization
        if (m_drawInstances.empty())
            m_normalVisMesh->draw(context);
        else
        {
            const glm::mat4 model = context.transforms()->modelMatrix();
            for (const glm::mat4 &world : m_drawInstances)
            {
                context.transforms()->setModelMatrix(world);
                m_normalVisMesh->draw(context);
            }
            context.transforms()->setModelMatrix(model);
        }
        ivf::RenderContext::currentOrFallback()->lights()->setUseLighting(true); // Disable lighting for normal visualization
    }
}

void MeshNode::doSetup()
{}

void ivf::MeshNode::updateBoundingBox()
{
    // Only update if auto-update is enabled
    if (!autoUpdateBoundingBox())
        return;

    BoundingBox combinedBbox;

    for (const auto &mesh : m_meshes)
    {
        if (mesh && mesh->vertices())
        {
            auto vertices = mesh->vertices();
            for (GLuint i = 0; i < vertices->rows(); ++i)
            {
                glm::vec3 vertex = vertices->vertex(i);
                combinedBbox.add(vertex);
            }
        }
    }

    // Automatically set the computed bounding box on the TransformNode
    setLocalBoundingBox(combinedBbox);

    // Debug output
    if (combinedBbox.isValid())
    {
        //    std::cout << "    Computed bbox: Min(" << combinedBbox.min().x << ", " << combinedBbox.min().y << ", " <<
        //    combinedBbox.min().z
        //              << ") Max(" << combinedBbox.max().x << ", " << combinedBbox.max().y << ", " <<
        //              combinedBbox.max().z << ")" << std::endl;
    }
    else
    {
        //    std::cout << "    Warning: Computed bbox is invalid!" << std::endl;
    }
}
