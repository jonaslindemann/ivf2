#pragma once
// Behaviors of nodes (behaviors.cpp), and what windows need to know about them.

#include "scene_window.h"

#include <ivf/composite_node.h>
#include <ivf/node.h>

namespace ivfpy {

void bindBehaviors(nb::module_ &m);
void bindNodeBehaviors(nb::class_<ivf::Node> &node);

// Take behaviors made in Python from the nodes of a scene, or from all nodes
void dropPythonBehaviors(ivf::CompositeNode &group);
void dropAllPythonBehaviors();

} // namespace ivfpy
