#include <ivfproc/random.h>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace ivfproc;

Random::Random(std::uint64_t seed, std::uint64_t stream)
{
    // PCG32 initialisation (O'Neill, "PCG: A Family of Simple Fast Space-Efficient
    // Statistically Good Algorithms for Random Number Generation")
    m_state = 0;
    m_increment = (stream << 1u) | 1u;
    next();
    m_state += seed;
    next();
}

std::uint32_t Random::next()
{
    const std::uint64_t old = m_state;
    m_state = old * 6364136223846793005ULL + m_increment;
    const auto xorshifted = static_cast<std::uint32_t>(((old >> 18u) ^ old) >> 27u);
    const auto rot = static_cast<std::uint32_t>(old >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((32u - rot) & 31u));
}

float Random::uniform()
{
    return toUnitFloat(next());
}

float Random::uniform(float lo, float hi)
{
    return lo + (hi - lo) * uniform();
}

int Random::range(int lo, int hi)
{
    if (hi <= lo)
        return lo;
    const auto span = static_cast<std::uint32_t>(static_cast<std::int64_t>(hi) - lo);
    // Rejection of the biased top part of the 32-bit range
    const std::uint32_t limit = static_cast<std::uint32_t>(0x100000000ULL - (0x100000000ULL % span));
    std::uint32_t x = next();
    while (limit != 0 && x >= limit)
        x = next();
    return lo + static_cast<int>(x % span);
}

bool Random::chance(float p)
{
    return uniform() < p;
}

glm::vec2 Random::inDisk()
{
    const float r = std::sqrt(uniform());
    const float a = 2.0f * std::numbers::pi_v<float> * uniform();
    return {r * std::cos(a), r * std::sin(a)};
}

glm::vec3 Random::inSphere()
{
    const float r = std::cbrt(uniform());
    return onSphere() * r;
}

glm::vec3 Random::onSphere()
{
    const float z = uniform(-1.0f, 1.0f);
    const float a = 2.0f * std::numbers::pi_v<float> * uniform();
    const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
    return {r * std::cos(a), r * std::sin(a), z};
}

std::uint32_t ivfproc::hash32(std::uint32_t x)
{
    // "lowbias32" (Chris Wellons, hash-prospector)
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

std::uint32_t ivfproc::hashCombine(std::uint32_t a, std::uint32_t b)
{
    return hash32(a ^ (hash32(b) + 0x9e3779b9U + (a << 6) + (a >> 2)));
}

float ivfproc::toUnitFloat(std::uint32_t bits)
{
    return static_cast<float>(bits >> 8) * (1.0f / 16777216.0f); // 24 bits: exact in a float
}
