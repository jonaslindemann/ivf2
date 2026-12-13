#pragma once
// The keywords every transform node takes: Cube(position=..., material=...).

#include "bindings.h"

#include <ivf/material.h>
#include <ivf/texture.h>
#include <ivf/transform_node.h>

namespace ivfpy {

using MaterialPtr = std::shared_ptr<ivf::Material>;
using TexturePtr = std::shared_ptr<ivf::Texture>;
using OptVec3 = std::optional<glm::vec3>;
using Scale = std::variant<float, glm::vec3>; // one number for all directions

inline glm::vec3 scaleValue(const Scale &scale)
{
    return std::holds_alternative<float>(scale) ? glm::vec3(std::get<float>(scale)) : std::get<glm::vec3>(scale);
}

inline void setMaterial(ivf::Node &node, MaterialPtr material)
{
    node.setMaterial(material);
    if (material && node.texture()) // as Node::setTexture() does in the other order
        material->setUseTexture(true);
}

inline void setTexture(ivf::Node &node, TexturePtr texture)
{
    node.setTexture(texture);
    if (!texture)
    {
        node.clearTextures();
        node.setUseTexture(false);
    }
}

struct NodeArgs {
    OptVec3 position, eulerAngles;
    std::optional<Scale> scale;
    MaterialPtr material;
    TexturePtr texture;
    std::optional<std::string> name;
};

template <typename T> std::shared_ptr<T> withArgs(std::shared_ptr<T> node, const NodeArgs &args)
{
    if (args.position)
        node->setPos(*args.position);
    if (args.eulerAngles)
        node->setEulerAngles(*args.eulerAngles);
    if (args.scale)
        static_cast<ivf::TransformNode &>(*node).setScale(scaleValue(*args.scale)); // Glyphs has its own setScale()
    if (args.material)
        setMaterial(*node, args.material);
    if (args.texture)
        setTexture(*node, args.texture);
    if (args.name)
        node->setName(*args.name);
    return node;
}

// Parameters of the constructor, the same as NodeArgs, and their Python keywords
#define IVFPY_NODE_PARAMETERS                                                                                          \
    OptVec3 position, OptVec3 eulerAngles, std::optional<Scale> scale, MaterialPtr material, TexturePtr texture,       \
        std::optional<std::string> name
#define IVFPY_NODE_ARGS                                                                                                \
    NodeArgs                                                                                                           \
    {                                                                                                                  \
        position, eulerAngles, scale, material, texture, name                                                          \
    }
#define IVFPY_NODE_ARGS_LIST position, eulerAngles, scale, material, texture, name
#define IVFPY_NODE_KEYWORDS nb::kw_only(), IVFPY_NODE_NAMES
#define IVFPY_NODE_NAMES                                                                                               \
    "position"_a = nb::none(), "euler_angles"_a = nb::none(), "scale"_a = nb::none(),                                  \
        "material"_a = nb::none(), "texture"_a = nb::none(), "name"_a = nb::none()

// The constructor of a node: the arguments of make, then the keywords of every node
template <typename Cls, typename T, typename... Args, typename... Names>
void defNode(Cls &cls, std::shared_ptr<T> (*make)(Args...), const Names &...names)
{
    static_assert(sizeof...(Args) == sizeof...(Names));
    cls.def(nb::new_([make](Args... args, IVFPY_NODE_PARAMETERS) {
                return withArgs(make(std::move(args)...), IVFPY_NODE_ARGS);
            }),
            names..., IVFPY_NODE_KEYWORDS);
}

} // namespace ivfpy
