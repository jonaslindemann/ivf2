// Models from files: GltfModel, load_model().

#include "bindings.h"

#include <nanobind/stl/filesystem.h>
#include <nanobind/stl/vector.h>

#include <ivf/composite_node.h>
#include <ivf/config.h>
#include <ivf/gltf_model.h>
#include <ivf/mesh_node.h>
#include <ivf/model_loader.h>
#include <ivf/pbr_material.h>

using namespace ivfpy;

void bindModels(nb::module_ &m)
{
    using G = ivf::GltfModel;
    using Animation = std::variant<int, std::string>;

    nb::class_<G, ivf::CompositeNode>(m, "GltfModel",
                                      "A glTF 2.0 model (.gltf or .glb) with its materials and animations.\n\n"
                                      "Set time for each frame to play the current animation.")
        .def(nb::new_([](const std::filesystem::path &path) {
                 requireOpenGL("GltfModel");
                 return unwrap(G::load(path.string()));
             }),
             "path"_a)
        .def_prop_ro("path", [](const G &self) { return self.path(); })
        .def_prop_ro(
            "animations",
            [](const G &self) {
                std::vector<std::string> names;
                for (int i = 0; i < self.animationCount(); ++i)
                    names.push_back(self.animationName(i));
                return names;
            },
            "Names of the animations.")
        .def_prop_rw(
            "animation",
            [](const G &self) { return self.animation() < 0 ? std::nullopt : std::optional<int>(self.animation()); },
            [](G &self, const std::optional<Animation> &animation) {
                int index = -1;
                if (animation)
                {
                    const auto *name = std::get_if<std::string>(&*animation);
                    index = name ? self.findAnimation(*name) : std::get<int>(*animation);
                    if (index < 0 || index >= self.animationCount())
                        throw nb::value_error("The model has no such animation");
                }
                self.setAnimation(index);
            },
            "animation"_a.none(), "Index of the animation that plays, or None; takes its name, too.")
        .def_prop_ro(
            "duration",
            [](const G &self) { return self.animation() < 0 ? 0.0f : self.animationDuration(self.animation()); },
            "Seconds the current animation takes.")
        .def_prop_rw("time", &G::time, &G::setTime, "Seconds since the start of the animation; setting it moves the model.")
        .def_prop_rw("looping", &G::looping, &G::setLooping)
        .def("update", &G::update, "Bend skinned meshes after moving nodes of the model yourself.")
        .def(
            "find_node", [](const G &self, const std::string &name) { return self.findNode(name); }, "name"_a,
            "The node with this name in the file, or None.")
        .def_prop_ro("mesh_nodes", &G::meshNodes)
        .def_prop_ro("materials", &G::materials);

#if IVF2_HAS_ASSIMP
    m.def(
        "load_model",
        [](const std::filesystem::path &path) {
            requireOpenGL("load_model()");
            return unwrap(ivf::ModelLoader::load(path.string()));
        },
        "path"_a, "Load a model in one of the formats of Assimp (OBJ, FBX, 3DS, ...); GltfModel is better for glTF.");
#endif
}
