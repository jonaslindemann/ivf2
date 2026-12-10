// Scene graph: nodes, primitives, materials.

#include "bindings.h"

#include <nanobind/stl/optional.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>

#include <ivf/nodes.h>
#include <ivf/material.h>

#include <optional>

using namespace nb::literals;

namespace {

// Keywords every transform node takes in its constructor
struct NodeArgs {
    std::optional<glm::vec3> position;
    std::shared_ptr<ivf::Material> material;
};

template <typename T> std::shared_ptr<T> withArgs(std::shared_ptr<T> node, const NodeArgs &args)
{
    if (args.position)
        node->setPos(*args.position);
    if (args.material)
        node->setMaterial(args.material);
    return node;
}

} // namespace

void bindCore(nb::module_ &m)
{
    nb::class_<ivf::Material>(m, "Material")
        .def(nb::new_([](std::optional<glm::vec4> diffuse) {
                 auto material = ivf::Material::create();
                 if (diffuse)
                     material->setDiffuseColor(*diffuse);
                 return material;
             }),
             nb::kw_only(), "diffuse"_a = nb::none())
        .def(nb::new_([](glm::vec3 diffuse) {
                 auto material = ivf::Material::create();
                 material->setDiffuseColor(glm::vec4(diffuse, 1.0f));
                 return material;
             }),
             nb::kw_only(), "diffuse"_a)
        .def_prop_rw(
            "diffuse_color", [](const ivf::Material &self) { return self.diffuseColor(); },
            [](ivf::Material &self, glm::vec4 color) { self.setDiffuseColor(color); });

    nb::class_<ivf::Node>(m, "Node")
        .def_prop_rw(
            "name", [](const ivf::Node &self) { return std::string(self.name()); },
            [](ivf::Node &self, const std::string &name) { self.setName(name); })
        .def_prop_rw(
            "visible", [](const ivf::Node &self) { return self.visible(); },
            [](ivf::Node &self, bool visible) { self.setVisible(visible); })
        .def_prop_rw(
            "material", [](ivf::Node &self) { return self.material(); },
            [](ivf::Node &self, std::shared_ptr<ivf::Material> material) { self.setMaterial(material); },
            nb::arg("material").none());

    nb::class_<ivf::TransformNode, ivf::Node>(m, "TransformNode")
        .def_prop_rw(
            "position", [](const ivf::TransformNode &self) { return self.pos(); },
            [](ivf::TransformNode &self, glm::vec3 position) { self.setPos(position); })
        .def_prop_rw(
            "euler_angles", [](const ivf::TransformNode &self) { return self.eulerAngles(); },
            [](ivf::TransformNode &self, glm::vec3 angles) { self.setEulerAngles(angles); });

    nb::class_<ivf::CompositeNode, ivf::TransformNode>(m, "CompositeNode")
        .def(nb::new_([]() { return ivf::CompositeNode::create(); }))
        .def("add", [](ivf::CompositeNode &self, std::shared_ptr<ivf::Node> node) { self.add(node); }, "node"_a)
        .def("remove", [](ivf::CompositeNode &self, std::shared_ptr<ivf::Node> node) { self.remove(node); }, "node"_a)
        .def("clear", &ivf::CompositeNode::clear)
        .def("__len__", [](ivf::CompositeNode &self) { return self.count(); })
        .def("__getitem__", [](ivf::CompositeNode &self, nb::ssize_t index) {
            const auto count = static_cast<nb::ssize_t>(self.count());
            if (index < 0)
                index += count;
            if (index < 0 || index >= count)
                throw nb::index_error();
            return self.at(static_cast<int>(index));
        });

    nb::class_<ivf::MeshNode, ivf::TransformNode>(m, "MeshNode");

    nb::class_<ivf::Cube, ivf::MeshNode>(m, "Cube").def(
        nb::new_([](std::optional<glm::vec3> position, std::shared_ptr<ivf::Material> material) {
            return withArgs(ivf::Cube::create(), {position, material});
        }),
        nb::kw_only(), "position"_a = nb::none(), "material"_a = nb::none());

    nb::class_<ivf::Sphere, ivf::MeshNode>(m, "Sphere")
        .def(nb::new_([](double radius, std::optional<glm::vec3> position, std::shared_ptr<ivf::Material> material) {
                 return withArgs(ivf::Sphere::create(radius), {position, material});
             }),
             "radius"_a = 1.0, nb::kw_only(), "position"_a = nb::none(), "material"_a = nb::none());

    nb::class_<ivf::TextNode, ivf::TransformNode>(m, "TextNode")
        .def(nb::new_([](const std::string &text, std::optional<glm::vec3> position) {
                 auto node = ivf::TextNode::create();
                 node->setText(text);
                 return withArgs(node, {position, nullptr});
             }),
             "text"_a, nb::kw_only(), "position"_a = nb::none());
}
