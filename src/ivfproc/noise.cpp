// Noise functions written for ivf2 from the published algorithms:
//  - gradient noise: K. Perlin, "Improving Noise" (SIGGRAPH 2002), quintic fade, 12 edge gradients
//  - simplex noise: K. Perlin, "Noise hardware" (2001), in the formulation of S. Gustavson,
//    "Simplex noise demystified" (2005)
//  - cellular noise: S. Worley, "A Cellular Texture Basis Function" (SIGGRAPH 1996)
//  - analytic derivatives of gradient noise: I. Quilez, "gradient noise derivatives"
// noise_glsl.h follows this file line by line; keep them in step.

#include <ivfproc/noise.h>
#include <ivfproc/random.h>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace ivfproc;

namespace {

constexpr float Sqrt3 = 1.7320508075688772f;
constexpr float Sqrt5 = 2.2360679774997896f;

float fade(float t)
{
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

float fadeDerivative(float t)
{
    return 30.0f * t * t * (t * (t - 2.0f) + 1.0f);
}

int fastFloor(float x)
{
    const int i = static_cast<int>(x);
    return x < static_cast<float>(i) ? i - 1 : i;
}

// The 12 edge directions of a cube (Perlin's improved noise; also simplex noise's gradients)
constexpr glm::vec3 Grad3[12] = {{1, 1, 0},  {-1, 1, 0},  {1, -1, 0}, {-1, -1, 0}, {1, 0, 1},  {-1, 0, 1},
                                 {1, 0, -1}, {-1, 0, -1}, {0, 1, 1},  {0, -1, 1},  {0, 1, -1}, {0, -1, -1}};

// 3D gradient of hash h: the 12 edges, with 4 repeated to make 16 (Perlin 2002)
glm::vec3 grad3(int h)
{
    static constexpr int map16[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 0, 9, 1, 11};
    return Grad3[map16[h & 15]];
}

// 2D gradients: the 8 directions of a square's edges and diagonals, unit length
glm::vec2 grad2(int h)
{
    constexpr float d = 0.70710678f;
    static constexpr glm::vec2 g[8] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {d, d}, {-d, d}, {d, -d}, {-d, -d}};
    return g[h & 7];
}

// 4D gradients: the 32 edges of a tesseract, (0, +-1, +-1, +-1) and permutations
glm::vec4 grad4(int h)
{
    h &= 31;
    const int zero = h >> 3; // which coordinate is 0
    const float a = (h & 1) ? -1.0f : 1.0f;
    const float b = (h & 2) ? -1.0f : 1.0f;
    const float c = (h & 4) ? -1.0f : 1.0f;
    switch (zero)
    {
    case 0:
        return {0, a, b, c};
    case 1:
        return {a, 0, b, c};
    case 2:
        return {a, b, 0, c};
    default:
        return {a, b, c, 0};
    }
}

// Value of the lattice point's hash in [-1, 1]
float latticeValue(int h)
{
    return static_cast<float>(h) * (2.0f / 255.0f) - 1.0f;
}

} // namespace

const char *ivfproc::noiseTypeName(NoiseType type)
{
    switch (type)
    {
    case NoiseType::Perlin:
        return "Perlin";
    case NoiseType::Simplex:
        return "Simplex";
    case NoiseType::Value:
        return "Value";
    case NoiseType::Worley:
        return "Worley";
    }
    return "?";
}

Noise::Noise(std::uint32_t seed) : m_seed(seed)
{
    // Fisher-Yates shuffle of 0..255 with the seeded generator, then repeated
    std::array<std::uint8_t, 256> p{};
    for (int i = 0; i < 256; ++i)
        p[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(i);
    Random rng(seed, 0x6e6f697365ULL); // stream "noise"
    for (int i = 255; i > 0; --i)
        std::swap(p[static_cast<std::size_t>(i)], p[static_cast<std::size_t>(rng.range(0, i + 1))]);
    for (std::size_t i = 0; i < 512; ++i)
        m_perm[i] = p[i & 255];
}

// ---------------------------------------------------------------------------------------------
// Gradient noise

float Noise::perlin(glm::vec2 p) const
{
    const int xi = fastFloor(p.x), yi = fastFloor(p.y);
    const float x = p.x - static_cast<float>(xi), y = p.y - static_cast<float>(yi);
    const int X = xi & 255, Y = yi & 255;
    const float u = fade(x), v = fade(y);
    const int aa = perm(perm(X) + Y), ab = perm(perm(X) + Y + 1);
    const int ba = perm(perm(X + 1) + Y), bb = perm(perm(X + 1) + Y + 1);
    const float n00 = glm::dot(grad2(aa), glm::vec2(x, y));
    const float n10 = glm::dot(grad2(ba), glm::vec2(x - 1.0f, y));
    const float n01 = glm::dot(grad2(ab), glm::vec2(x, y - 1.0f));
    const float n11 = glm::dot(grad2(bb), glm::vec2(x - 1.0f, y - 1.0f));
    const float n = glm::mix(glm::mix(n00, n10, u), glm::mix(n01, n11, u), v);
    return n * 1.41421356f; // to about [-1, 1]
}

float Noise::perlin(glm::vec3 p) const
{
    glm::vec3 gradient;
    return perlin(p, gradient);
}

float Noise::perlin(glm::vec3 p, glm::vec3 &gradient) const
{
    const int xi = fastFloor(p.x), yi = fastFloor(p.y), zi = fastFloor(p.z);
    const glm::vec3 f = p - glm::vec3(static_cast<float>(xi), static_cast<float>(yi), static_cast<float>(zi));
    const int X = xi & 255, Y = yi & 255, Z = zi & 255;

    const int A = perm(X) + Y, AA = perm(A) + Z, AB = perm(A + 1) + Z;
    const int B = perm(X + 1) + Y, BA = perm(B) + Z, BB = perm(B + 1) + Z;

    const glm::vec3 g000 = grad3(perm(AA)), g100 = grad3(perm(BA));
    const glm::vec3 g010 = grad3(perm(AB)), g110 = grad3(perm(BB));
    const glm::vec3 g001 = grad3(perm(AA + 1)), g101 = grad3(perm(BA + 1));
    const glm::vec3 g011 = grad3(perm(AB + 1)), g111 = grad3(perm(BB + 1));

    const float n000 = glm::dot(g000, f);
    const float n100 = glm::dot(g100, f - glm::vec3(1, 0, 0));
    const float n010 = glm::dot(g010, f - glm::vec3(0, 1, 0));
    const float n110 = glm::dot(g110, f - glm::vec3(1, 1, 0));
    const float n001 = glm::dot(g001, f - glm::vec3(0, 0, 1));
    const float n101 = glm::dot(g101, f - glm::vec3(1, 0, 1));
    const float n011 = glm::dot(g011, f - glm::vec3(0, 1, 1));
    const float n111 = glm::dot(g111, f - glm::vec3(1, 1, 1));

    const float u = fade(f.x), v = fade(f.y), w = fade(f.z);
    const glm::vec3 du(fadeDerivative(f.x), fadeDerivative(f.y), fadeDerivative(f.z));

    // Trilinear interpolation written as a polynomial in u, v, w
    const float k0 = n000, k1 = n100 - n000, k2 = n010 - n000, k3 = n001 - n000;
    const float k4 = n000 - n100 - n010 + n110, k5 = n000 - n010 - n001 + n011;
    const float k6 = n000 - n100 - n001 + n101;
    const float k7 = -n000 + n100 + n010 - n110 + n001 - n101 - n011 + n111;

    const glm::vec3 c1 = g100 - g000, c2 = g010 - g000, c3 = g001 - g000;
    const glm::vec3 c4 = g000 - g100 - g010 + g110, c5 = g000 - g010 - g001 + g011;
    const glm::vec3 c6 = g000 - g100 - g001 + g101;
    const glm::vec3 c7 = -g000 + g100 + g010 - g110 + g001 - g101 - g011 + g111;

    gradient = g000 + u * c1 + v * c2 + w * c3 + u * v * c4 + v * w * c5 + w * u * c6 + u * v * w * c7 +
               du * glm::vec3(k1 + k4 * v + k6 * w + k7 * v * w, k2 + k5 * w + k4 * u + k7 * w * u,
                              k3 + k6 * u + k5 * v + k7 * u * v);
    return k0 + k1 * u + k2 * v + k3 * w + k4 * u * v + k5 * v * w + k6 * w * u + k7 * u * v * w;
}

float Noise::perlin(glm::vec4 p) const
{
    const int xi = fastFloor(p.x), yi = fastFloor(p.y), zi = fastFloor(p.z), wi = fastFloor(p.w);
    const glm::vec4 f =
        p - glm::vec4(static_cast<float>(xi), static_cast<float>(yi), static_cast<float>(zi), static_cast<float>(wi));
    const int X = xi & 255, Y = yi & 255, Z = zi & 255, W = wi & 255;
    const glm::vec4 t(fade(f.x), fade(f.y), fade(f.z), fade(f.w));

    // Quadrilinear interpolation of the 16 corners
    float corner[16];
    for (int c = 0; c < 16; ++c)
    {
        const int dx = c & 1, dy = (c >> 1) & 1, dz = (c >> 2) & 1, dw = (c >> 3) & 1;
        const int h = perm(perm(perm(perm(X + dx) + Y + dy) + Z + dz) + W + dw);
        corner[c] = glm::dot(grad4(h), f - glm::vec4(static_cast<float>(dx), static_cast<float>(dy),
                                                     static_cast<float>(dz), static_cast<float>(dw)));
    }
    float lerpW[8];
    for (int c = 0; c < 8; ++c)
        lerpW[c] = glm::mix(corner[c], corner[c + 8], t.w);
    float lerpZ[4];
    for (int c = 0; c < 4; ++c)
        lerpZ[c] = glm::mix(lerpW[c], lerpW[c + 4], t.z);
    const float y0 = glm::mix(lerpZ[0], lerpZ[2], t.y), y1 = glm::mix(lerpZ[1], lerpZ[3], t.y);
    return glm::mix(y0, y1, t.x) * 0.85f; // to about [-1, 1]
}

// ---------------------------------------------------------------------------------------------
// Simplex noise

float Noise::simplex(glm::vec2 p) const
{
    const float F2 = 0.5f * (Sqrt3 - 1.0f), G2 = (3.0f - Sqrt3) / 6.0f;
    const float s = (p.x + p.y) * F2;
    const int i = fastFloor(p.x + s), j = fastFloor(p.y + s);
    const float t = static_cast<float>(i + j) * G2;
    const glm::vec2 d0(p.x - (static_cast<float>(i) - t), p.y - (static_cast<float>(j) - t));
    const int i1 = d0.x > d0.y ? 1 : 0, j1 = 1 - i1;
    const glm::vec2 d1 = d0 - glm::vec2(static_cast<float>(i1), static_cast<float>(j1)) + G2;
    const glm::vec2 d2 = d0 - 1.0f + 2.0f * G2;
    const int ii = i & 255, jj = j & 255;
    const int h0 = perm(ii + perm(jj)) % 12, h1 = perm(ii + i1 + perm(jj + j1)) % 12;
    const int h2 = perm(ii + 1 + perm(jj + 1)) % 12;

    auto contribution = [](int h, glm::vec2 d) {
        float t0 = 0.5f - glm::dot(d, d);
        if (t0 < 0.0f)
            return 0.0f;
        t0 *= t0;
        return t0 * t0 * glm::dot(glm::vec2(Grad3[h]), d);
    };
    return 70.0f * (contribution(h0, d0) + contribution(h1, d1) + contribution(h2, d2));
}

float Noise::simplex(glm::vec3 p) const
{
    constexpr float F3 = 1.0f / 3.0f, G3 = 1.0f / 6.0f;
    const float s = (p.x + p.y + p.z) * F3;
    const int i = fastFloor(p.x + s), j = fastFloor(p.y + s), k = fastFloor(p.z + s);
    const float t = static_cast<float>(i + j + k) * G3;
    const glm::vec3 d0 = p - (glm::vec3(static_cast<float>(i), static_cast<float>(j), static_cast<float>(k)) - t);

    // Which of the six simplices of the cube
    glm::ivec3 o1, o2;
    if (d0.x >= d0.y)
    {
        if (d0.y >= d0.z)
            o1 = {1, 0, 0}, o2 = {1, 1, 0};
        else if (d0.x >= d0.z)
            o1 = {1, 0, 0}, o2 = {1, 0, 1};
        else
            o1 = {0, 0, 1}, o2 = {1, 0, 1};
    }
    else
    {
        if (d0.y < d0.z)
            o1 = {0, 0, 1}, o2 = {0, 1, 1};
        else if (d0.x < d0.z)
            o1 = {0, 1, 0}, o2 = {0, 1, 1};
        else
            o1 = {0, 1, 0}, o2 = {1, 1, 0};
    }
    const glm::vec3 d1 = d0 - glm::vec3(o1) + G3;
    const glm::vec3 d2 = d0 - glm::vec3(o2) + 2.0f * G3;
    const glm::vec3 d3 = d0 - 1.0f + 3.0f * G3;
    const int ii = i & 255, jj = j & 255, kk = k & 255;
    const int h0 = perm(ii + perm(jj + perm(kk))) % 12;
    const int h1 = perm(ii + o1.x + perm(jj + o1.y + perm(kk + o1.z))) % 12;
    const int h2 = perm(ii + o2.x + perm(jj + o2.y + perm(kk + o2.z))) % 12;
    const int h3 = perm(ii + 1 + perm(jj + 1 + perm(kk + 1))) % 12;

    auto contribution = [](int h, const glm::vec3 &d) {
        float t0 = 0.6f - glm::dot(d, d);
        if (t0 < 0.0f)
            return 0.0f;
        t0 *= t0;
        return t0 * t0 * glm::dot(Grad3[h], d);
    };
    return 32.0f * (contribution(h0, d0) + contribution(h1, d1) + contribution(h2, d2) + contribution(h3, d3));
}

float Noise::simplex(glm::vec4 p) const
{
    const float F4 = (Sqrt5 - 1.0f) / 4.0f, G4 = (5.0f - Sqrt5) / 20.0f;
    const float s = (p.x + p.y + p.z + p.w) * F4;
    const int i = fastFloor(p.x + s), j = fastFloor(p.y + s), k = fastFloor(p.z + s), l = fastFloor(p.w + s);
    const float t = static_cast<float>(i + j + k + l) * G4;
    const glm::vec4 d0 =
        p - (glm::vec4(static_cast<float>(i), static_cast<float>(j), static_cast<float>(k), static_cast<float>(l)) - t);

    // Rank the coordinates to find the simplex (the order in which the corners are visited)
    int rank[4] = {0, 0, 0, 0};
    for (int a = 0; a < 4; ++a)
        for (int b = a + 1; b < 4; ++b)
            ++rank[d0[a] > d0[b] ? a : b];
    glm::ivec4 o[3];
    for (int step = 0; step < 3; ++step)
        for (int a = 0; a < 4; ++a)
            o[step][a] = rank[a] >= 3 - step ? 1 : 0;

    const glm::vec4 d1 = d0 - glm::vec4(o[0]) + G4;
    const glm::vec4 d2 = d0 - glm::vec4(o[1]) + 2.0f * G4;
    const glm::vec4 d3 = d0 - glm::vec4(o[2]) + 3.0f * G4;
    const glm::vec4 d4 = d0 - 1.0f + 4.0f * G4;
    const int ii = i & 255, jj = j & 255, kk = k & 255, ll = l & 255;
    auto hashAt = [&](glm::ivec4 c) { return perm(ii + c.x + perm(jj + c.y + perm(kk + c.z + perm(ll + c.w)))); };

    auto contribution = [](int h, const glm::vec4 &d) {
        float t0 = 0.6f - glm::dot(d, d);
        if (t0 < 0.0f)
            return 0.0f;
        t0 *= t0;
        return t0 * t0 * glm::dot(grad4(h), d);
    };
    return 27.0f *
           (contribution(hashAt({0, 0, 0, 0}), d0) + contribution(hashAt(o[0]), d1) + contribution(hashAt(o[1]), d2) +
            contribution(hashAt(o[2]), d3) + contribution(hashAt({1, 1, 1, 1}), d4));
}

// ---------------------------------------------------------------------------------------------
// Value noise

float Noise::value(glm::vec2 p) const
{
    const int xi = fastFloor(p.x), yi = fastFloor(p.y);
    const float u = fade(p.x - static_cast<float>(xi)), v = fade(p.y - static_cast<float>(yi));
    const int X = xi & 255, Y = yi & 255;
    const float a = latticeValue(perm(perm(X) + Y)), b = latticeValue(perm(perm(X + 1) + Y));
    const float c = latticeValue(perm(perm(X) + Y + 1)), d = latticeValue(perm(perm(X + 1) + Y + 1));
    return glm::mix(glm::mix(a, b, u), glm::mix(c, d, u), v);
}

float Noise::value(glm::vec3 p) const
{
    const int xi = fastFloor(p.x), yi = fastFloor(p.y), zi = fastFloor(p.z);
    const float u = fade(p.x - static_cast<float>(xi)), v = fade(p.y - static_cast<float>(yi));
    const float w = fade(p.z - static_cast<float>(zi));
    const int X = xi & 255, Y = yi & 255, Z = zi & 255;
    auto at = [&](int dx, int dy, int dz) { return latticeValue(perm(perm(perm(X + dx) + Y + dy) + Z + dz)); };
    const float x00 = glm::mix(at(0, 0, 0), at(1, 0, 0), u), x10 = glm::mix(at(0, 1, 0), at(1, 1, 0), u);
    const float x01 = glm::mix(at(0, 0, 1), at(1, 0, 1), u), x11 = glm::mix(at(0, 1, 1), at(1, 1, 1), u);
    return glm::mix(glm::mix(x00, x10, v), glm::mix(x01, x11, v), w);
}

// ---------------------------------------------------------------------------------------------
// Cellular noise: one feature point per cell, at a hashed position inside it

WorleyResult Noise::worley(glm::vec2 p) const
{
    const int xi = fastFloor(p.x), yi = fastFloor(p.y);
    WorleyResult r{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), 0};
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
        {
            const int cx = xi + dx, cy = yi + dy;
            const std::uint32_t h =
                hashCombine(hashCombine(m_seed, static_cast<std::uint32_t>(cx)), static_cast<std::uint32_t>(cy));
            const glm::vec2 feature(static_cast<float>(cx) + toUnitFloat(h),
                                    static_cast<float>(cy) + toUnitFloat(hash32(h)));
            const float d = glm::distance(p, feature);
            if (d < r.f1)
            {
                r.f2 = r.f1;
                r.f1 = d;
                r.cell = h;
            }
            else if (d < r.f2)
                r.f2 = d;
        }
    return r;
}

WorleyResult Noise::worley(glm::vec3 p) const
{
    const int xi = fastFloor(p.x), yi = fastFloor(p.y), zi = fastFloor(p.z);
    WorleyResult r{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), 0};
    for (int dz = -1; dz <= 1; ++dz)
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
                const int cx = xi + dx, cy = yi + dy, cz = zi + dz;
                const std::uint32_t h = hashCombine(
                    hashCombine(hashCombine(m_seed, static_cast<std::uint32_t>(cx)), static_cast<std::uint32_t>(cy)),
                    static_cast<std::uint32_t>(cz));
                const std::uint32_t h2 = hash32(h);
                const glm::vec3 feature(static_cast<float>(cx) + toUnitFloat(h),
                                        static_cast<float>(cy) + toUnitFloat(h2),
                                        static_cast<float>(cz) + toUnitFloat(hash32(h2)));
                const float d = glm::distance(p, feature);
                if (d < r.f1)
                {
                    r.f2 = r.f1;
                    r.f1 = d;
                    r.cell = h;
                }
                else if (d < r.f2)
                    r.f2 = d;
            }
    return r;
}

// ---------------------------------------------------------------------------------------------
// Dispatch and fractal sums

float Noise::sample(NoiseType type, glm::vec3 p) const
{
    switch (type)
    {
    case NoiseType::Perlin:
        return perlin(p);
    case NoiseType::Simplex:
        return simplex(p);
    case NoiseType::Value:
        return value(p);
    case NoiseType::Worley:
        return std::min(worley(p).f1, 1.0f) * 2.0f - 1.0f;
    }
    return 0.0f;
}

float Noise::sample(NoiseType type, glm::vec2 p) const
{
    switch (type)
    {
    case NoiseType::Perlin:
        return perlin(p);
    case NoiseType::Simplex:
        return simplex(p);
    case NoiseType::Value:
        return value(p);
    case NoiseType::Worley:
        return std::min(worley(p).f1, 1.0f) * 2.0f - 1.0f;
    }
    return 0.0f;
}

glm::vec3 Noise::octaveOffset(int octave) const
{
    // Large, seed-dependent offsets per octave: the octaves do not line up at the origin
    const std::uint32_t h = hashCombine(m_seed, static_cast<std::uint32_t>(octave) + 1u);
    const std::uint32_t h2 = hash32(h), h3 = hash32(h2);
    return (glm::vec3(toUnitFloat(h), toUnitFloat(h2), toUnitFloat(h3)) - 0.5f) * 256.0f;
}

namespace {

// Sum of octaves of shape(noise); normalised by the sum of the amplitudes
template <typename Vec, typename Shape> float fractal(const Noise &noise, Vec p, const FractalSettings &s, Shape shape)
{
    float sum = 0.0f, amplitude = 1.0f, norm = 0.0f, frequency = s.frequency;
    const int octaves = std::max(1, s.octaves);
    for (int o = 0; o < octaves; ++o)
    {
        const Vec q = p * frequency + Vec(noise.octaveOffset(o));
        sum += amplitude * shape(noise.sample(s.type, q));
        norm += amplitude;
        amplitude *= s.gain;
        frequency *= s.lacunarity;
    }
    return norm > 0.0f ? sum / norm : 0.0f;
}

} // namespace

float Noise::fbm(glm::vec3 p, const FractalSettings &settings) const
{
    return fractal(*this, p, settings, [](float n) { return n; });
}

float Noise::fbm(glm::vec2 p, const FractalSettings &settings) const
{
    return fractal(*this, p, settings, [](float n) { return n; });
}

float Noise::ridged(glm::vec3 p, const FractalSettings &settings) const
{
    return fractal(*this, p, settings, [](float n) {
        const float r = 1.0f - std::abs(n);
        return r * r;
    });
}

float Noise::ridged(glm::vec2 p, const FractalSettings &settings) const
{
    return fractal(*this, p, settings, [](float n) {
        const float r = 1.0f - std::abs(n);
        return r * r;
    });
}

float Noise::billow(glm::vec3 p, const FractalSettings &settings) const
{
    return fractal(*this, p, settings, [](float n) { return 2.0f * std::abs(n) - 1.0f; });
}

float Noise::turbulence(glm::vec3 p, const FractalSettings &settings) const
{
    return fractal(*this, p, settings, [](float n) { return std::abs(n); });
}

glm::vec3 Noise::warp(glm::vec3 p, float amount, const FractalSettings &settings) const
{
    // Three decorrelated fbm samples (offsets far apart) as a displacement vector
    const glm::vec3 q(fbm(p, settings), fbm(p + glm::vec3(5.2f, 1.3f, 7.7f), settings),
                      fbm(p + glm::vec3(9.1f, 4.6f, 2.8f), settings));
    return p + amount * q;
}

glm::vec2 Noise::warp(glm::vec2 p, float amount, const FractalSettings &settings) const
{
    const glm::vec2 q(fbm(p, settings), fbm(p + glm::vec2(5.2f, 1.3f), settings));
    return p + amount * q;
}
