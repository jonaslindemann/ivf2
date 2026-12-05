#pragma once

#include <ivf/mesh_data.h>
#include <ivf/mesh_node.h>

#include <generator/AnyGenerator.hpp>
#include <generator/MeshVertex.hpp>
#include <generator/Triangle.hpp>

#include <memory>

/**
 * @file generator_mesh.h
 * @brief Use meshes of the bundled generator library as ivf2 scene nodes.
 *
 * ivfgenerator is optional (CMake option IVF2_WITH_GENERATOR, target ivf2::ivfgenerator). It
 * links the generator library by Markus Ilmola (https://github.com/jonaslindemann/generator, a
 * fork of https://github.com/ilmola/generator), which is not part of ivf2 and is licensed under
 * the LGPL-2.1-or-later: see THIRD_PARTY_NOTICES.md for what that means for programs you
 * distribute. ivf2's own
 * primitives do not need it (they use ivf/geometry_builders.h).
 */
namespace ivfgenerator {

/**
 * @brief Converts generator mesh output to MeshData in ivf2's axes.
 *
 * generator uses Z as the up axis, ivf2 uses Y: positions and normals have Y and Z swapped, and
 * the triangles are reversed so they stay counter-clockwise around their normals.
 */
[[nodiscard]] ivf::MeshData toMeshData(generator::AnyGenerator<generator::MeshVertex> vertices,
                                       generator::AnyGenerator<generator::Triangle> triangles);

/**
 * @brief Converts any generator mesh (SphereMesh, TorusKnotMesh, a composed mesh, ...).
 */
template <typename Mesh> [[nodiscard]] ivf::MeshData toMeshData(const Mesh &mesh)
{
    return toMeshData(generator::AnyGenerator<generator::MeshVertex>(mesh.vertices()),
                      generator::AnyGenerator<generator::Triangle>(mesh.triangles()));
}

/**
 * @class GeneratorMesh
 * @brief Scene node showing a mesh of the generator library.
 *
 * @code
 * #include <generator/generator.hpp>
 * #include <ivfgenerator/generator_mesh.h>
 *
 * auto knot = ivfgenerator::GeneratorMesh::create(generator::TorusKnotMesh(2, 3, 16, 256));
 * knot->setMaterial(material);
 * scene->add(knot);
 * @endcode
 *
 * The mesh is converted once (see toMeshData()); call setMesh() to replace it.
 */
class GeneratorMesh : public ivf::MeshNode {
public:
    GeneratorMesh() = default;

    /// Creates an empty node; give it a mesh with setMesh().
    [[nodiscard]] static std::shared_ptr<GeneratorMesh> create();

    /// Creates a node showing a generator mesh.
    template <typename Mesh> [[nodiscard]] static std::shared_ptr<GeneratorMesh> create(const Mesh &mesh)
    {
        auto node = create();
        node->setMesh(mesh);
        return node;
    }

    /// Replaces the node's geometry with a generator mesh.
    template <typename Mesh> void setMesh(const Mesh &mesh)
    {
        setMeshData(toMeshData(mesh));
    }

    /// Replaces the node's geometry with converted mesh data.
    void setMeshData(const ivf::MeshData &data);
};

using GeneratorMeshPtr = std::shared_ptr<GeneratorMesh>;

} // namespace ivfgenerator
