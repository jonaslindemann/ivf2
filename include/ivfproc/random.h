#pragma once

/**
 * @file random.h
 * @brief A small seeded random number generator that gives the same numbers on every platform.
 *
 * The standard library's distributions (std::uniform_real_distribution, ...) are allowed to
 * differ between implementations, so a generator seeded the same way gives different results
 * with MSVC, libstdc++ and libc++. ivfproc's generators use Random instead, so a seed
 * describes the same result everywhere (and in the visual tests).
 */

#include <glm/glm.hpp>

#include <cstdint>

namespace ivfproc {

/**
 * @brief PCG32 random numbers (permuted congruential generator, 64-bit state).
 *
 * @code
 * ivfproc::Random rng(42);
 * float x = rng.uniform(-1.0f, 1.0f);
 * glm::vec3 dir = rng.onSphere();
 * @endcode
 */
class Random {
public:
    /** @brief A generator for @p seed; different @p stream values give independent sequences. */
    explicit Random(std::uint64_t seed = 0, std::uint64_t stream = 0);

    /** @brief 32 random bits. */
    std::uint32_t next();

    /** @brief Uniform in [0, 1). */
    float uniform();

    /** @brief Uniform in [lo, hi). */
    float uniform(float lo, float hi);

    /** @brief Uniform integer in [lo, hi) (unbiased); lo if hi <= lo. */
    int range(int lo, int hi);

    /** @brief True with probability @p p. */
    bool chance(float p);

    /** @brief Uniform point in the unit disk. */
    glm::vec2 inDisk();

    /** @brief Uniform point in the unit ball. */
    glm::vec3 inSphere();

    /** @brief Uniform unit vector. */
    glm::vec3 onSphere();

private:
    std::uint64_t m_state{0};
    std::uint64_t m_increment{1};
};

/** @brief A 32-bit integer hash (good avalanche; for seeding and lattice hashing). */
[[nodiscard]] std::uint32_t hash32(std::uint32_t x);

/** @brief Hash of several values, e.g. hashCombine(seed, i). */
[[nodiscard]] std::uint32_t hashCombine(std::uint32_t a, std::uint32_t b);

/** @brief A float in [0, 1) from 32 random bits. */
[[nodiscard]] float toUnitFloat(std::uint32_t bits);

} // namespace ivfproc
