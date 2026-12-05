#include <ivfgenerator/generator_mesh.h>

#include <cstdint>

namespace ivfgenerator {

ivf::MeshData toMeshData(generator::AnyGenerator<generator::MeshVertex> vertices,
                         generator::AnyGenerator<generator::Triangle> triangles)
{
    ivf::MeshData data;
    while (!vertices.done())
    {
        const generator::MeshVertex v = vertices.generate();
        data.positions.emplace_back(v.position[0], v.position[2], v.position[1]);
        data.normals.emplace_back(v.normal[0], v.normal[2], v.normal[1]);
        data.texCoords.emplace_back(v.texCoord[0], v.texCoord[1]);
        vertices.next();
    }
    while (!triangles.done())
    {
        const generator::Triangle t = triangles.generate();
        // Swapping two axes mirrors the mesh; reversing the triangles keeps them
        // counter-clockwise around their normals.
        data.indices.emplace_back(static_cast<std::uint32_t>(t.vertices[0]), static_cast<std::uint32_t>(t.vertices[2]),
                                  static_cast<std::uint32_t>(t.vertices[1]));
        triangles.next();
    }
    return data;
}

std::shared_ptr<GeneratorMesh> GeneratorMesh::create()
{
    auto node = std::make_shared<GeneratorMesh>();
    node->setName("GeneratorMesh");
    return node;
}

void GeneratorMesh::setMeshData(const ivf::MeshData &data)
{
    createFromMeshData(data);
}

} // namespace ivfgenerator
