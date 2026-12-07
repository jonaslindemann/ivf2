#pragma once

/**
 * @file ivfproc.h
 * @brief All of ivfproc: procedural generation for ivf2.
 *
 * Link `ivf2::ivfproc` (or `ivf2::proc`; CMake option `IVF2_BUILD_PROC`). Generators are
 * GL-free functions that give the same result for the same seed on every platform;
 * ProceduralNode puts their meshes in the scene, built on a worker thread.
 */

#include <ivfproc/assets.h>
#include <ivfproc/field.h>
#include <ivfproc/growth.h>
#include <ivfproc/lsystem.h>
#include <ivfproc/mesh_ops.h>
#include <ivfproc/noise.h>
#include <ivfproc/noise_glsl.h>
#include <ivfproc/plant.h>
#include <ivfproc/procedural_node.h>
#include <ivfproc/random.h>
#include <ivfproc/sampling.h>
#include <ivfproc/scatter.h>
#include <ivfproc/sdf.h>
#include <ivfproc/sdf_preview.h>
#include <ivfproc/shape_grammar.h>
#include <ivfproc/terrain.h>
#include <ivfproc/terrain_lod.h>
#include <ivfproc/terrain_material.h>
#include <ivfproc/voxels.h>
#include <ivfproc/wfc.h>
