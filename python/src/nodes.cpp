// Scene graph: the node classes, meshes from arrays, instances, text. Primitives: primitives.cpp.

#include "behaviors.h"
#include "node_args.h"

#include <ivf/billboard.h>
#include <ivf/composite_node.h>
#include <ivf/cubemap.h>
#include <ivf/environment_map.h>
#include <ivf/instance_node.h>
#include <ivf/instanced_mesh_node.h>
#include <ivf/mesh_data.h>
#include <ivf/mesh_node.h>
#include <ivf/overlay_node.h>
#include <ivf/skybox.h>
#include <ivf/text_node.h>

#include <nanobind/stl/pair.h>
#include <nanobind/stl/vector.h>

#include <algorithm>

using namespace ivfpy;

namespace {

// Smooth normals: the mean of the triangles around a vertex, larger ones counting more
std::vector<glm::vec3> smoothNormals(const std::vector<glm::vec3> &positions, const std::vector<glm::uvec3> &triangles)
{
    std::vector<glm::vec3> normals(positions.size(), glm::vec3(0.0f));
    for (const auto &t : triangles)
    {
        const glm::vec3 n = glm::cross(positions[t[1]] - positions[t[0]], positions[t[2]] - positions[t[0]]);
        for (glm::length_t k = 0; k < 3; ++k)
            normals[t[k]] += n;
    }
    for (auto &n : normals)
    {
        const float length = glm::length(n);
        n = length > 0.0f ? n / length : glm::vec3(0.0f, 1.0f, 0.0f);
    }
    return normals;
}

void checkCount(size_t count, size_t expected, const char *name)
{
    if (count != expected)
        throw nb::value_error(
            (std::string(name) + " has " + std::to_string(count) + " rows, not " + std::to_string(expected)).c_str());
}

ivf::MeshData meshData(const ArrayLike &positions, const ArrayLike &indices, const ArrayLike &normals,
                       const ArrayLike &colors, const ArrayLike &uvs)
{
    ivf::MeshData data;
    data.positions = toVectors<glm::vec3>(positions, "positions");
    data.indices = toTriangles(indices, data.positions.size());
    data.normals =
        normals.is_none() ? smoothNormals(data.positions, data.indices) : toVectors<glm::vec3>(normals, "normals");
    if (uvs.is_none())
        data.texCoords.resize(data.positions.size());
    else
        data.texCoords = toVectors<glm::vec2>(uvs, "uvs");
    checkCount(data.normals.size(), data.positions.size(), "normals");
    checkCount(data.texCoords.size(), data.positions.size(), "uvs");
    if (!colors.is_none())
    {
        data.colors = toColors(colors, "colors");
        checkCount(data.colors.size(), data.positions.size(), "colors");
    }
    return data;
}

// A node needs a normal and a texture coordinate per vertex, and colours for all or none
const ivf::MeshData &drawable(const ivf::MeshData &data, ivf::MeshData &completed)
{
    const size_t n = data.positions.size();
    if (n == 0 || data.indices.empty())
        throw nb::value_error("A mesh needs at least one triangle");
    if (data.normals.size() == n && data.texCoords.size() == n && (data.colors.empty() || data.colors.size() == n))
        return data;
    completed = data;
    if (completed.normals.size() != n)
        completed.normals = smoothNormals(completed.positions, completed.indices);
    completed.texCoords.resize(n);
    if (!completed.colors.empty())
        completed.colors.resize(n, glm::vec4(1.0f));
    return completed;
}

std::shared_ptr<ivf::MeshNode> nodeFromMesh(const ivf::MeshData &data, IVFPY_NODE_PARAMETERS)
{
    ivf::MeshData completed;
    const auto &mesh = drawable(data, completed);
    if (!mesh.colors.empty() && !material)
    {
        material = ivf::Material::create();
        material->setUseVertexColor(true);
    }
    auto node = ivf::MeshNode::create();
    node->createFromMeshData(mesh);
    return withArgs(node, IVFPY_NODE_ARGS);
}

std::shared_ptr<ivf::MeshNode> meshFromArrays(const ArrayLike &positions, const ArrayLike &indices, const ArrayLike &normals,
                                              const ArrayLike &colors, const ArrayLike &uvs, IVFPY_NODE_PARAMETERS)
{
    return nodeFromMesh(meshData(positions, indices, normals, colors, uvs), IVFPY_NODE_ARGS_LIST);
}

nb::object vectorsToNumpy(const float *values, size_t rows, size_t columns)
{
    return nb::steal(numbersToNumpy(values, nullptr, rows, columns));
}

template <typename Vec> void setVectors(std::vector<Vec> &target, size_t count, const ArrayLike &values, const char *name)
{
    auto rows = toVectors<Vec>(values, name);
    checkCount(rows.size(), count, name);
    target = std::move(rows);
}

void bindMeshData(nb::module_ &m)
{
    using D = ivf::MeshData;
    nb::class_<D>(m, "MeshData",
                  "Triangles on the CPU, without OpenGL: positions, normals, texture coordinates (uvs) and\n"
                  "colours per vertex, and three vertex indices per triangle. ivf2.proc makes and changes\n"
                  "them; MeshNode.from_mesh() draws one. The arrays are copies; assign them to change the mesh.")
        .def(nb::new_([](const ArrayLike &positions, const ArrayLike &triangles, const ArrayLike &normals,
                         const ArrayLike &colors, const ArrayLike &uvs) {
                 if (positions.is_none() && triangles.is_none())
                     return D();
                 if (positions.is_none() || triangles.is_none())
                     throw nb::value_error("A mesh needs positions and triangles, or neither (an empty mesh)");
                 return meshData(positions, triangles, normals, colors, uvs);
             }),
             "positions"_a = nb::none(), "triangles"_a = nb::none(), "normals"_a = nb::none(),
             "colors"_a = nb::none(), "uvs"_a = nb::none(),
             "Positions (n, 3) and triangles (m, 3); smooth normals are computed if there are none.\n"
             "Without arguments an empty mesh.")
        .def("copy", [](const D &self) { return D(self); })
        .def("__copy__", [](const D &self) { return D(self); })
        .def("__deepcopy__", [](const D &self, nb::handle) { return D(self); }, "memo"_a)
        .def_prop_rw(
            "positions",
            [](const D &self) { return vectorsToNumpy(reinterpret_cast<const float *>(self.positions.data()), self.positions.size(), 3); },
            [](D &self, const ArrayLike &values) {
                setVectors(self.positions, self.positions.size(), values, "positions");
            },
            nb::for_getter(nb::sig("def positions(self) -> numpy.typing.NDArray")),
            "(n, 3); the number of vertices stays.")
        .def_prop_rw(
            "normals", [](const D &self) { return vectorsToNumpy(reinterpret_cast<const float *>(self.normals.data()), self.normals.size(), 3); },
            [](D &self, const ArrayLike &values) { setVectors(self.normals, self.positions.size(), values, "normals"); },
            nb::for_getter(nb::sig("def normals(self) -> numpy.typing.NDArray")), "(n, 3).")
        .def_prop_rw(
            "uvs", [](const D &self) { return vectorsToNumpy(reinterpret_cast<const float *>(self.texCoords.data()), self.texCoords.size(), 2); },
            [](D &self, const ArrayLike &values) {
                setVectors(self.texCoords, self.positions.size(), values, "uvs");
            },
            nb::for_getter(nb::sig("def uvs(self) -> numpy.typing.NDArray")), "Texture coordinates (n, 2).")
        .def_prop_rw(
            "colors",
            [](const D &self) -> nb::object {
                if (self.colors.empty())
                    return nb::none();
                return vectorsToNumpy(reinterpret_cast<const float *>(self.colors.data()), self.colors.size(), 4);
            },
            [](D &self, const ArrayLike &values) {
                if (values.is_none())
                {
                    self.colors.clear();
                    return;
                }
                auto colors = toColors(values, "colors");
                checkCount(colors.size(), self.positions.size(), "colors");
                self.colors = std::move(colors);
            },
            nb::for_getter(nb::sig("def colors(self) -> numpy.typing.NDArray | None")),
            nb::for_setter(nb::sig("def colors(self, value: numpy.typing.ArrayLike | None, /) -> None")),
            "(n, 4), or None; assign (n, 3) or (n, 4) colours, or None.")
        .def_prop_rw(
            "triangles",
            [](const D &self) {
                return nb::steal(numbersToNumpy(reinterpret_cast<const glm::uint *>(self.indices.data()), nullptr, self.indices.size(), size_t{3}));
            },
            [](D &self, const ArrayLike &values) { self.indices = toTriangles(values, self.positions.size()); },
            nb::for_getter(nb::sig("def triangles(self) -> numpy.typing.NDArray")),
            "Vertex indices (m, 3), counter-clockwise seen from outside.")
        .def_prop_ro("vertex_count", [](const D &self) { return self.positions.size(); })
        .def_prop_ro("triangle_count", [](const D &self) { return self.indices.size(); })
        .def_prop_ro(
            "bounds",
            [](const D &self) -> std::optional<std::pair<glm::vec3, glm::vec3>> {
                if (self.positions.empty())
                    return std::nullopt;
                glm::vec3 low(self.positions.front()), high(low);
                for (const auto &p : self.positions)
                {
                    low = glm::min(low, p);
                    high = glm::max(high, p);
                }
                return std::pair(low, high);
            },
            "(minimum, maximum) of the positions, or None.")
        .def(
            "__add__",
            [](const D &self, const D &other) {
                D result(self);
                const auto offset = static_cast<glm::uint>(self.positions.size());
                const auto append = [](auto &to, const auto &from) { to.insert(to.end(), from.begin(), from.end()); };
                if (!self.colors.empty() || !other.colors.empty())
                {
                    result.colors.resize(self.positions.size(), glm::vec4(1.0f));
                    auto colors = other.colors;
                    colors.resize(other.positions.size(), glm::vec4(1.0f));
                    append(result.colors, colors);
                }
                append(result.positions, other.positions);
                append(result.normals, other.normals);
                append(result.texCoords, other.texCoords);
                for (const auto &t : other.indices)
                    result.indices.push_back(t + offset);
                return result;
            },
            "other"_a, "Both meshes in one.")
        .def("__len__", [](const D &self) { return self.indices.size(); }, "The number of triangles.")
        .def("__repr__", [](const D &self) {
            return "MeshData(" + std::to_string(self.positions.size()) + " vertices, " +
                   std::to_string(self.indices.size()) + " triangles)";
        });
}

ivf::Mesh &firstMesh(ivf::MeshNode &node)
{
    if (node.meshes().empty())
        throw std::runtime_error("The node has no mesh yet");
    return *node.meshes().front();
}

void updateVertices(ivf::MeshNode &self, const ArrayLike &positions, const ArrayLike &normals, const ArrayLike &colors)
{
    auto &mesh = firstMesh(self);
    const size_t count = mesh.vertices()->rows();

    // Check everything before changing anything
    std::vector<glm::vec3> newPositions, newNormals;
    std::vector<glm::vec4> newColors;
    if (!positions.is_none())
    {
        newPositions = toVectors<glm::vec3>(positions, "positions");
        checkCount(newPositions.size(), count, "positions");
    }
    if (!normals.is_none())
    {
        newNormals = toVectors<glm::vec3>(normals, "normals");
        checkCount(newNormals.size(), count, "normals");
    }
    else if (!newPositions.empty() && mesh.indices() && mesh.primType() == GL_TRIANGLES)
    {
        std::vector<glm::uvec3> triangles(mesh.indices()->rows());
        const auto *index = static_cast<const GLuint *>(mesh.indices()->data());
        for (auto &t : triangles)
            for (glm::length_t k = 0; k < 3; ++k)
                t[k] = *index++;
        newNormals = smoothNormals(newPositions, triangles);
    }
    if (!colors.is_none())
    {
        newColors = toColors(colors, "colors");
        checkCount(newColors.size(), count, "colors");
    }

    if (!newPositions.empty())
    {
        std::copy_n(&newPositions[0].x, count * 3, static_cast<float *>(mesh.vertices()->data()));
        self.updateVertices();
    }
    if (!newNormals.empty() && mesh.normals())
    {
        std::copy_n(&newNormals[0].x, count * 3, static_cast<float *>(mesh.normals()->data()));
        self.updateNormals();
    }
    if (!newColors.empty() && mesh.colors())
    {
        std::copy_n(&newColors[0].x, count * 4, static_cast<float *>(mesh.colors()->data()));
        self.updateColors();
    }
}

// Scales of n copies: None, one number, (n,) or (n, 3)
std::vector<glm::vec3> toScales(const ArrayLike &scales, size_t count)
{
    std::vector<glm::vec3> result(count, glm::vec3(1.0f));
    if (scales.is_none())
        return result;
    nb::object rows = nb::module_::import_("numpy").attr("asarray")(scales);
    const int dimensions = nb::cast<int>(rows.attr("ndim"));
    if (dimensions == 0)
    {
        std::fill(result.begin(), result.end(), glm::vec3(nb::cast<float>(rows.attr("item")())));
        return result;
    }
    if (dimensions == 1)
        rows = rows.attr("reshape")(-1, 1);
    const Rows values = toRows(rows, "scales", dimensions == 1 ? 1 : 3, dimensions == 1 ? 1 : 3);
    checkCount(values.count, count, "scales");
    for (size_t i = 0; i < count; ++i)
        for (glm::length_t k = 0; k < 3; ++k)
            result[i][k] = values.row(i)[values.columns == 3 ? static_cast<size_t>(k) : 0];
    return result;
}

void setInstances(ivf::InstancedMeshNode &self, const ArrayLike &positions, const ArrayLike &scales, const ArrayLike &colors)
{
    const auto where = toVectors<glm::vec3>(positions, "positions");
    const auto sizes = toScales(scales, where.size());
    const auto tints =
        colors.is_none() ? std::vector<glm::vec4>(where.size(), glm::vec4(1.0f)) : toColors(colors, "colors");
    checkCount(tints.size(), where.size(), "colors");
    self.clearInstances();
    for (size_t i = 0; i < where.size(); ++i)
        self.addInstance(ivf::InstancedMeshNode::makeTransform(where[i], glm::vec3(0.0f), sizes[i]), tints[i]);
}

void setTransforms(ivf::InstancedMeshNode &self, const ArrayLike &transforms)
{
    nb::object array =
        nb::module_::import_("numpy").attr("asarray")(transforms, "dtype"_a = "float32", "order"_a = "C");
    nb::ndarray<nb::numpy, const float, nb::shape<-1, 4, 4>, nb::c_contig, nb::device::cpu> matrices;
    if (!nb::try_cast(array, matrices))
        throw nb::value_error("transforms must have the shape (n, 4, 4)");
    const size_t before = self.instanceCount();
    self.setInstanceCount(matrices.shape(0));
    for (size_t i = 0; i < matrices.shape(0); ++i)
    {
        glm::mat4 rows;
        std::copy_n(matrices.data() + 16 * i, 16, &rows[0][0]);
        self.setInstanceTransform(i, glm::transpose(rows));
        if (i >= before)
            self.setInstanceColor(i, glm::vec4(1.0f));
    }
}

nb::object boundingBox(const ivf::BoundingBox &box)
{
    if (!box.isValid())
        return nb::none();
    return nb::make_tuple(box.min(), box.max());
}

void bindBaseNodes(nb::module_ &m)
{
    nb::class_<ivf::Node> node(m, "Node", nb::is_weak_referenceable(), "Everything in a scene.");
    node.def_prop_rw(
            "name", [](const ivf::Node &self) { return self.name(); },
            [](ivf::Node &self, const std::string &name) { self.setName(name); })
        .def_prop_rw(
            "visible", [](const ivf::Node &self) { return self.visible(); },
            [](ivf::Node &self, bool visible) { self.setVisible(visible); })
        .def_prop_rw(
            "cast_shadows", [](const ivf::Node &self) { return self.castsShadows(); },
            [](ivf::Node &self, bool cast) { self.setCastShadows(cast); })
        .def_prop_rw(
            "material", [](ivf::Node &self) { return self.material(); }, &setMaterial, "material"_a.none(),
            "The surface; None inherits the material of the group.")
        .def_prop_rw(
            "texture", [](ivf::Node &self) { return self.texture(); }, &setTexture, "texture"_a.none())
        .def_prop_ro("parent", [](const ivf::Node &self) { return self.parent(); });
    defInspectable(node);
    bindNodeBehaviors(node);

    using T = ivf::TransformNode;
    nb::class_<T, ivf::Node>(m, "TransformNode", "A node with a position, rotation and scale.")
        .def_prop_rw(
            "position", [](const T &self) { return self.pos(); }, [](T &self, glm::vec3 p) { self.setPos(p); })
        .def_prop_rw(
            "euler_angles", [](const T &self) { return self.eulerAngles(); },
            [](T &self, glm::vec3 angles) { self.setEulerAngles(angles); }, "Rotation around x, y and z in degrees.")
        .def_prop_rw(
            "quaternion", [](const T &self) { return self.rotation(); },
            [](T &self, const glm::quat &rotation) { self.setRotation(rotation); },
            "Rotation as (x, y, z, w), the order SciPy uses.")
        .def_prop_rw(
            "rotation_axis", [](const T &self) { return self.rotAxis(); },
            [](T &self, glm::vec3 axis) { self.setRotAxis(axis); })
        .def_prop_rw(
            "rotation_angle", [](const T &self) { return self.rotAngle(); },
            [](T &self, float degrees) { self.setRotAngle(degrees); }, "Angle around rotation_axis in degrees.")
        .def_prop_rw(
            "scale", [](const T &self) { return self.scale(); },
            [](T &self, const Scale &scale) { self.setScale(scaleValue(scale)); },
            "Scale along x, y and z; takes one number for all three.")
        .def("rotate_towards", &T::rotateTowards, "target"_a, "Point the node at a position.")
        .def_prop_ro("world_position", &T::worldPos)
        .def_prop_ro("local_transform", &T::localTransform, "4x4 matrix relative to the parent.")
        .def_prop_ro("global_transform", &T::globalTransform, "4x4 matrix to world coordinates.")
        .def_prop_ro(
            "bounding_box", [](const T &self) { return boundingBox(self.worldBoundingBox()); },
            nb::sig("def bounding_box(self) -> tuple[numpy.typing.NDArray, numpy.typing.NDArray] | None"),
            "Smallest and largest corner in world coordinates, or None.");

    nb::class_<ivf::CompositeNode, T> composite(m, "CompositeNode", "A group: its children move with it.");
    defNode(composite, &ivf::CompositeNode::create);
    composite
        .def(
            "add",
            [](ivf::CompositeNode &self, std::shared_ptr<ivf::Node> node) {
                for (auto parent = self.shared_from_this(); parent; parent = parent->parent())
                    if (parent == node)
                        throw nb::value_error("A group cannot be inside itself");
                self.add(node);
            },
            "node"_a)
        .def("remove", &ivf::CompositeNode::remove, "node"_a)
        .def("clear", &ivf::CompositeNode::clear)
        .def("__len__", [](const ivf::CompositeNode &self) { return self.count(); })
        .def(
            "__getitem__",
            [](ivf::CompositeNode &self, nb::ssize_t index) {
                const auto count = static_cast<nb::ssize_t>(self.count());
                if (index < 0)
                    index += count;
                if (index < 0 || index >= count)
                    throw nb::index_error();
                return self.at(static_cast<size_t>(index));
            },
            "index"_a);
}

void bindMeshes(nb::module_ &m)
{
    bindMeshData(m);
    nb::class_<ivf::MeshNode, ivf::TransformNode> meshNode(
        m, "MeshNode", "A node drawing triangles. Without arguments it is empty until set_mesh().");
    defNode(meshNode, &ivf::MeshNode::create);
    meshNode
        .def_static("from_mesh", &nodeFromMesh, "mesh"_a, IVFPY_NODE_KEYWORDS,
                    "A node drawing a MeshData. Colours need a material with use_vertex_color; without a material "
                    "the node gets one if the mesh has colours.")
        .def(
            "set_mesh",
            [](ivf::MeshNode &self, const ivf::MeshData &data) {
                ivf::MeshData completed;
                self.createFromMeshData(drawable(data, completed));
            },
            "mesh"_a, "Replace the node's geometry by a MeshData (any number of vertices).")
        .def_static("from_arrays", &meshFromArrays, "positions"_a, "indices"_a, "normals"_a = nb::none(),
                    "colors"_a = nb::none(), "uvs"_a = nb::none(), IVFPY_NODE_KEYWORDS,
                    "A mesh from arrays: positions (n, 3), triangles (m, 3), and for each vertex normals (n, 3), "
                    "colors (n, 3 or 4) and texture coordinates (n, 2).\n\n"
                    "Smooth normals are computed if there are none. Colors need a material with use_vertex_color; "
                    "without a material the mesh gets one.")
        .def("update_vertices", &updateVertices, "positions"_a = nb::none(), "normals"_a = nb::none(),
             "colors"_a = nb::none(),
             "Change the vertices, keeping their number. New positions get new smooth normals unless given.")
        .def_prop_ro(
            "positions",
            [](ivf::MeshNode &self) {
                auto vertices = firstMesh(self).vertices();
                return nb::steal(
                    numbersToNumpy(static_cast<float *>(vertices->data()), nullptr, vertices->rows(), 3));
            },
            nb::sig("def positions(self) -> numpy.typing.NDArray"), "Vertices of the (first) mesh, as a copy.")
        .def_prop_ro(
            "normals",
            [](ivf::MeshNode &self) {
                auto normals = firstMesh(self).normals();
                return nb::steal(numbersToNumpy(static_cast<float *>(normals->data()), nullptr, normals->rows(), 3));
            },
            nb::sig("def normals(self) -> numpy.typing.NDArray"), "Normals of the (first) mesh, as a copy.")
        .def_prop_rw(
            "wireframe",
            [](const ivf::MeshNode &self) { return !self.meshes().empty() && self.meshes().front()->wireframe(); },
            &ivf::MeshNode::setWireframe);

    nb::class_<ivf::InstanceNode, ivf::TransformNode> instance(m, "InstanceNode",
                                                               "Another node once more, at another place.");
    defNode(
        instance,
        +[](std::shared_ptr<ivf::TransformNode> node) {
            auto copy = ivf::InstanceNode::create();
            copy->setNode(node);
            return copy;
        },
        "node"_a);
    instance.def_prop_ro("node", &ivf::InstanceNode::node);

    using I = ivf::InstancedMeshNode;
    nb::class_<I, ivf::TransformNode> instanced(
        m, "InstancedMeshNode", "Many copies of a mesh drawn at once: thousands of objects at little cost.");
    defNode(instanced, &I::create, "source"_a);
    instanced
        .def(
            "add_instance",
            [](I &self, glm::vec3 position, OptVec3 eulerAngles, const Scale &scale, std::optional<Color> color) {
                return self.addInstance(I::makeTransform(position, eulerAngles.value_or(glm::vec3(0.0f)),
                                                         scaleValue(scale)),
                                        color.value_or(Color()));
            },
            "position"_a, "euler_angles"_a = nb::none(), "scale"_a = 1.0f, "color"_a = nb::none(),
            "Add a copy and return its index.")
        .def("set_instances", &setInstances, "positions"_a, "scales"_a = nb::none(), "colors"_a = nb::none(),
             "Replace all copies: positions (n, 3), scales (one number, (n,) or (n, 3)), colors (n, 3 or 4).")
        .def("set_transforms", &setTransforms, "transforms"_a,
             "Place the copies with matrices (n, 4, 4); their colors are kept.")
        .def("clear_instances", &I::clearInstances)
        .def("__len__", &I::instanceCount);
}

void bindOtherNodes(nb::module_ &m)
{
    using X = ivf::TextAlignX;
    using Y = ivf::TextAlignY;
    nb::enum_<X>(m, "TextAlignX").value("LEFT", X::LEFT).value("CENTER", X::CENTER).value("RIGHT", X::RIGHT);
    nb::enum_<Y>(m, "TextAlignY").value("BOTTOM", Y::BOTTOM).value("MIDDLE", Y::MIDDLE).value("TOP", Y::TOP);

    using T = ivf::TextNode;
    nb::class_<T, ivf::TransformNode> text(m, "TextNode", "Text in the scene.");
    defNode(
        text,
        +[](const std::string &content, std::optional<float> size, OptVec3 color, std::optional<int> resolution,
            std::optional<EnumArg<X>> alignX, std::optional<EnumArg<Y>> alignY) {
            auto node = T::create();
            if (size)
                node->setSize(*size);
            if (color)
                node->setColor(*color);
            if (resolution)
                node->setResolution(*resolution);
            if (alignX)
                node->setAlignX(enumValue<X>(*alignX));
            if (alignY)
                node->setAlignY(enumValue<Y>(*alignY));
            node->setText(content);
            return node;
        },
        "text"_a, "size"_a = nb::none(), "color"_a = nb::none(), "resolution"_a = nb::none(),
        "align_x"_a = nb::none(), "align_y"_a = nb::none());
    defProperties(text, std::make_tuple(IVFPY_FIELD(T, "text", text, setText), IVFPY_FIELD(T, "size", size, setSize),
                                        IVFPY_FIELD(T, "color", color, setColor),
                                        IVFPY_FIELD(T, "resolution", resolution, setResolution),
                                        IVFPY_FIELD_ENUM(T, X, "align_x", alignX, setAlignX),
                                        IVFPY_FIELD_ENUM(T, Y, "align_y", alignY, setAlignY)));

    nb::class_<ivf::OverlayNode, ivf::CompositeNode> overlay(
        m, "OverlayNode", "A group in window pixels, with the origin at the bottom left.");
    defNode(overlay, &ivf::OverlayNode::create);

    using CubemapPtr = std::shared_ptr<ivf::Cubemap>;
    using EnvironmentPtr = std::shared_ptr<ivf::EnvironmentMap>;
    nb::class_<ivf::Skybox, ivf::Node>(m, "Skybox", "An environment or a cube map behind the scene.")
        .def(nb::new_([](const std::variant<EnvironmentPtr, CubemapPtr> &source, float exposure, float blur) {
                 const auto *cubemap = std::get_if<CubemapPtr>(&source);
                 auto sky = ivf::Skybox::create(cubemap ? *cubemap : std::get<EnvironmentPtr>(source)->cubemap());
                 sky->setExposure(exposure);
                 sky->setLod(blur);
                 return sky;
             }),
             "source"_a, nb::kw_only(), "exposure"_a = 1.0f, "blur"_a = 0.0f)
        .def_prop_rw(
            "blur", [](const ivf::Skybox &self) { return self.lod(); },
            [](ivf::Skybox &self, float blur) { self.setLod(blur); }, "Mip level shown; 0 is sharp.");

    nb::class_<ivf::Billboard, ivf::Node>(m, "Billboard", "A picture that always faces the camera.")
        .def(nb::new_([](TexturePtr texture, float width, float height, OptVec3 position, std::optional<Color> color) {
                 auto node = ivf::Billboard::create(width, height);
                 node->setTexture(texture);
                 if (position)
                     node->setPosition(*position);
                 if (color)
                     node->setColor(*color);
                 return node;
             }),
             "texture"_a, "width"_a = 1.0f, "height"_a = 1.0f, nb::kw_only(), "position"_a = nb::none(),
             "color"_a = nb::none())
        .def_prop_rw(
            "position", [](const ivf::Billboard &self) { return self.position(); },
            [](ivf::Billboard &self, glm::vec3 position) { self.setPosition(position); });
}

} // namespace

void bindNodes(nb::module_ &m)
{
    bindBaseNodes(m);
    bindMeshes(m);
    bindOtherNodes(m);
}
