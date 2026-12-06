#pragma once

/**
 * @file noise.h
 * @brief Seeded gradient, simplex, value and cellular noise with fractal sums and domain warping.
 *
 * All functions are deterministic for a seed and need no OpenGL. noise_glsl.h has the same
 * functions in GLSL, giving the same values on the GPU (bind the permutation table with
 * NoiseTexture).
 *
 * @code
 * ivfproc::Noise noise(1234);
 * float h = noise.fbm(glm::vec3(x, 0.0f, z), {.octaves = 6, .frequency = 0.05f});
 * @endcode
 */

#include <glm/glm.hpp>

#include <array>
#include <cstdint>

namespace ivfproc {

/** @brief The basic noise functions. */
enum class NoiseType {
    Perlin,  ///< Gradient noise on a cubic lattice (Perlin's improved noise), about [-1, 1].
    Simplex, ///< Gradient noise on a simplex lattice: fewer directional artefacts, about [-1, 1].
    Value,   ///< Interpolated random values on a lattice: blockier, [-1, 1].
    Worley,  ///< Cellular noise: distance to the nearest feature point (F1), mapped to [-1, 1].
};

/** @brief Readable name of a noise type. */
[[nodiscard]] const char *noiseTypeName(NoiseType type);

/** @brief Number of NoiseType values. */
inline constexpr int NoiseTypeCount = 4;

/** @brief Parameters of the fractal sums (fbm(), ridged(), billow(), turbulence()). */
struct FractalSettings {
    NoiseType type{NoiseType::Simplex}; ///< Noise of each octave.
    int octaves{4};                     ///< Number of octaves (layers).
    float frequency{1.0f};              ///< Frequency of the first octave.
    float lacunarity{2.0f};             ///< Frequency factor from one octave to the next.
    float gain{0.5f};                   ///< Amplitude factor from one octave to the next.
};

/** @brief Result of cellular noise. */
struct WorleyResult {
    float f1{0.0f};        ///< Distance to the nearest feature point.
    float f2{0.0f};        ///< Distance to the second nearest.
    std::uint32_t cell{0}; ///< Hash of the nearest point's cell (a random id per cell).
};

/**
 * @brief Noise functions for one seed.
 *
 * Cheap to copy (a 512-byte table). Thread safe: all functions are const.
 */
class Noise {
public:
    /** @brief Noise for @p seed (the permutation table is shuffled with it). */
    explicit Noise(std::uint32_t seed = 0);

    [[nodiscard]] std::uint32_t seed() const
    {
        return m_seed;
    }

    // Gradient noise (Perlin)
    [[nodiscard]] float perlin(glm::vec2 p) const;
    [[nodiscard]] float perlin(glm::vec3 p) const;
    [[nodiscard]] float perlin(glm::vec4 p) const;

    /** @brief 3D gradient noise and its analytic gradient (for normals, erosion, curl). */
    [[nodiscard]] float perlin(glm::vec3 p, glm::vec3 &gradient) const;

    // Simplex noise
    [[nodiscard]] float simplex(glm::vec2 p) const;
    [[nodiscard]] float simplex(glm::vec3 p) const;
    [[nodiscard]] float simplex(glm::vec4 p) const;

    // Value noise
    [[nodiscard]] float value(glm::vec2 p) const;
    [[nodiscard]] float value(glm::vec3 p) const;

    // Cellular noise (one feature point per unit cell)
    [[nodiscard]] WorleyResult worley(glm::vec2 p) const;
    [[nodiscard]] WorleyResult worley(glm::vec3 p) const;

    /** @brief Noise of the given type at @p p, about [-1, 1]. */
    [[nodiscard]] float sample(NoiseType type, glm::vec3 p) const;
    [[nodiscard]] float sample(NoiseType type, glm::vec2 p) const;

    /** @brief Fractal Brownian motion: octaves of noise summed, normalised to about [-1, 1]. */
    [[nodiscard]] float fbm(glm::vec3 p, const FractalSettings &settings = {}) const;
    [[nodiscard]] float fbm(glm::vec2 p, const FractalSettings &settings = {}) const;

    /** @brief Ridged multifractal: sharp crests (mountain ridges), in [0, 1]. */
    [[nodiscard]] float ridged(glm::vec3 p, const FractalSettings &settings = {}) const;
    [[nodiscard]] float ridged(glm::vec2 p, const FractalSettings &settings = {}) const;

    /** @brief Billowy noise: octaves of |noise| (rounded hills, clouds), in [-1, 1]. */
    [[nodiscard]] float billow(glm::vec3 p, const FractalSettings &settings = {}) const;

    /** @brief Turbulence: octaves of |noise|, in [0, 1]. */
    [[nodiscard]] float turbulence(glm::vec3 p, const FractalSettings &settings = {}) const;

    /**
     * @brief Domain warping: @p p moved by a vector of fbm noise times @p amount. Sample any
     * noise at the result for swirling, marbled patterns.
     */
    [[nodiscard]] glm::vec3 warp(glm::vec3 p, float amount, const FractalSettings &settings = {}) const;
    [[nodiscard]] glm::vec2 warp(glm::vec2 p, float amount, const FractalSettings &settings = {}) const;

    /** @brief Offset added to octave @p octave (decorrelates the octaves; the same in GLSL). */
    [[nodiscard]] glm::vec3 octaveOffset(int octave) const;

    /** @brief The permutation table (256 entries, repeated once), as NoiseTexture uploads it. */
    [[nodiscard]] const std::array<std::uint8_t, 512> &permutation() const
    {
        return m_perm;
    }

private:
    [[nodiscard]] int perm(int i) const
    {
        return m_perm[static_cast<std::size_t>(i & 511)];
    }

    std::uint32_t m_seed{0};
    std::array<std::uint8_t, 512> m_perm{};
};

} // namespace ivfproc
