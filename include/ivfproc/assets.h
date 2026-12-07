#pragma once

/**
 * @file assets.h
 * @brief Small procedural models to scatter: rocks, grass tufts, bushes.
 *
 * Each is generated from a seed (different seeds give different shapes) as ivf::MeshData,
 * centred on the origin with its base at y = 0, to use as the source of an
 * ivf::InstancedMeshNode.
 *
 * @code
 * auto rock = ivf::MeshNode::create();
 * rock->createFromMeshData(ivfproc::rock(3));
 * auto rocks = ivf::InstancedMeshNode::create(rock);
 * @endcode
 */

#include <ivf/mesh_data.h>

#include <cstdint>

namespace ivfproc {

/** @brief Parameters of rock(). */
struct RockSettings {
    float size{1.0f};      ///< About the rock's diameter.
    int detail{3};         ///< Subdivisions of the icosphere it starts from.
    float roughness{0.3f}; ///< Strength of the noise that shapes it.
    float flatness{0.35f}; ///< How much it is squashed and its base flattened (0..1).
    bool faceted{true};    ///< Sharp edges between faces (a broken stone) or smooth (a pebble).
};

/** @brief A rock: a noise-displaced, squashed icosphere with a flat base. */
[[nodiscard]] ivf::MeshData rock(std::uint32_t seed, const RockSettings &settings = {});

/** @brief Parameters of grassTuft(). */
struct GrassSettings {
    int blades{9};       ///< Blades per tuft.
    float height{0.5f};  ///< Height of the tallest blades.
    float width{0.035f}; ///< Width of a blade at its base.
    float spread{0.15f}; ///< Radius over which the blades grow.
    float bend{0.35f};   ///< How far the blades curve over (0 straight).
    int segments{4};     ///< Segments along each blade.
};

/**
 * @brief A tuft of grass: tapered, curved blades with vertex colours from a dark base to a light
 * tip (use a material with vertex colours; draw both sides: blades are single sheets).
 */
[[nodiscard]] ivf::MeshData grassTuft(std::uint32_t seed, const GrassSettings &settings = {});

/** @brief Parameters of bush(). */
struct BushSettings {
    float radius{0.6f};     ///< About the bush's radius.
    int lobes{6};           ///< Blobs it is made of.
    float roughness{0.12f}; ///< Leafy noise on the surface.
    int resolution{28};     ///< Mesh resolution (cells across).
};

/** @brief A bush: blobs blended into one rounded, leafy-noisy shape (a distance field, meshed). */
[[nodiscard]] ivf::MeshData bush(std::uint32_t seed, const BushSettings &settings = {});

/** @brief Parameters of leaf(). */
struct LeafSettings {
    float length{1.0f};  ///< Along +Y; the stalk end is at the origin.
    float width{0.45f};  ///< Widest point, as a fraction of the length.
    float fold{0.15f};   ///< V-fold along the midrib (0 flat).
    float curl{0.2f};    ///< How far the tip curls back (towards -Z).
    int segments{6};     ///< Segments along the leaf.
};

/**
 * @brief A leaf: a pointed blade along +Y with its face towards +Z, folded at the midrib, with
 * vertex colours from a darker base to a lighter tip (a single sheet: leave culling off). Its
 * size is 1 (length); ivfproc::PlantSkeleton::leaves scale it.
 */
[[nodiscard]] ivf::MeshData leaf(std::uint32_t seed, const LeafSettings &settings = {});

} // namespace ivfproc
