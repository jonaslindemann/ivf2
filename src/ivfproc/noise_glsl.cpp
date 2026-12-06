#include <ivfproc/noise_glsl.h>

#include <ivf/gl.h>
#include <ivf/shader_material.h>

using namespace ivfproc;

// Line by line the functions of noise.cpp; keep them in step.
const char *const ivfproc::noise_glsl = R"GLSL(
// ---- ivfproc noise (noise_glsl.h) ----
uniform sampler2D ivfNoisePerm;
uniform int ivfNoiseSeed; // the seed's 32 bits, read as uint(ivfNoiseSeed)

#define IVF_NOISE_PERLIN 0
#define IVF_NOISE_SIMPLEX 1
#define IVF_NOISE_VALUE 2
#define IVF_NOISE_WORLEY 3

int ivfPerm(int i)
{
    return int(texelFetch(ivfNoisePerm, ivec2(i & 255, 0), 0).r * 255.0 + 0.5);
}

float ivfFade(float t)
{
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

vec3 ivfGrad3(int h)
{
    int k = h & 15;
    if (k == 12) k = 0;
    else if (k == 13) k = 9;
    else if (k == 14) k = 1;
    else if (k == 15) k = 11;
    if (k == 0) return vec3(1.0, 1.0, 0.0);
    if (k == 1) return vec3(-1.0, 1.0, 0.0);
    if (k == 2) return vec3(1.0, -1.0, 0.0);
    if (k == 3) return vec3(-1.0, -1.0, 0.0);
    if (k == 4) return vec3(1.0, 0.0, 1.0);
    if (k == 5) return vec3(-1.0, 0.0, 1.0);
    if (k == 6) return vec3(1.0, 0.0, -1.0);
    if (k == 7) return vec3(-1.0, 0.0, -1.0);
    if (k == 8) return vec3(0.0, 1.0, 1.0);
    if (k == 9) return vec3(0.0, -1.0, 1.0);
    if (k == 10) return vec3(0.0, 1.0, -1.0);
    return vec3(0.0, -1.0, -1.0);
}

vec2 ivfGrad2(int h)
{
    const float d = 0.70710678;
    int k = h & 7;
    if (k == 0) return vec2(1.0, 0.0);
    if (k == 1) return vec2(-1.0, 0.0);
    if (k == 2) return vec2(0.0, 1.0);
    if (k == 3) return vec2(0.0, -1.0);
    if (k == 4) return vec2(d, d);
    if (k == 5) return vec2(-d, d);
    if (k == 6) return vec2(d, -d);
    return vec2(-d, -d);
}

float ivfLatticeValue(int h)
{
    return float(h) * (2.0 / 255.0) - 1.0;
}

uint ivfHash32(uint x)
{
    x ^= x >> 16u;
    x *= 0x7feb352du;
    x ^= x >> 15u;
    x *= 0x846ca68bu;
    x ^= x >> 16u;
    return x;
}

uint ivfHashCombine(uint a, uint b)
{
    return ivfHash32(a ^ (ivfHash32(b) + 0x9e3779b9u + (a << 6u) + (a >> 2u)));
}

float ivfToUnitFloat(uint bits)
{
    return float(bits >> 8u) * (1.0 / 16777216.0);
}

float ivfPerlin(vec2 p)
{
    vec2 pi = floor(p);
    vec2 f = p - pi;
    int X = int(pi.x) & 255, Y = int(pi.y) & 255;
    float u = ivfFade(f.x), v = ivfFade(f.y);
    int aa = ivfPerm(ivfPerm(X) + Y), ab = ivfPerm(ivfPerm(X) + Y + 1);
    int ba = ivfPerm(ivfPerm(X + 1) + Y), bb = ivfPerm(ivfPerm(X + 1) + Y + 1);
    float n00 = dot(ivfGrad2(aa), f);
    float n10 = dot(ivfGrad2(ba), f - vec2(1.0, 0.0));
    float n01 = dot(ivfGrad2(ab), f - vec2(0.0, 1.0));
    float n11 = dot(ivfGrad2(bb), f - vec2(1.0, 1.0));
    return mix(mix(n00, n10, u), mix(n01, n11, u), v) * 1.41421356;
}

float ivfPerlin(vec3 p)
{
    vec3 pi = floor(p);
    vec3 f = p - pi;
    int X = int(pi.x) & 255, Y = int(pi.y) & 255, Z = int(pi.z) & 255;
    int A = ivfPerm(X) + Y, AA = ivfPerm(A) + Z, AB = ivfPerm(A + 1) + Z;
    int B = ivfPerm(X + 1) + Y, BA = ivfPerm(B) + Z, BB = ivfPerm(B + 1) + Z;
    float n000 = dot(ivfGrad3(ivfPerm(AA)), f);
    float n100 = dot(ivfGrad3(ivfPerm(BA)), f - vec3(1.0, 0.0, 0.0));
    float n010 = dot(ivfGrad3(ivfPerm(AB)), f - vec3(0.0, 1.0, 0.0));
    float n110 = dot(ivfGrad3(ivfPerm(BB)), f - vec3(1.0, 1.0, 0.0));
    float n001 = dot(ivfGrad3(ivfPerm(AA + 1)), f - vec3(0.0, 0.0, 1.0));
    float n101 = dot(ivfGrad3(ivfPerm(BA + 1)), f - vec3(1.0, 0.0, 1.0));
    float n011 = dot(ivfGrad3(ivfPerm(AB + 1)), f - vec3(0.0, 1.0, 1.0));
    float n111 = dot(ivfGrad3(ivfPerm(BB + 1)), f - vec3(1.0, 1.0, 1.0));
    float u = ivfFade(f.x), v = ivfFade(f.y), w = ivfFade(f.z);
    float k0 = n000, k1 = n100 - n000, k2 = n010 - n000, k3 = n001 - n000;
    float k4 = n000 - n100 - n010 + n110, k5 = n000 - n010 - n001 + n011;
    float k6 = n000 - n100 - n001 + n101;
    float k7 = -n000 + n100 + n010 - n110 + n001 - n101 - n011 + n111;
    return k0 + k1 * u + k2 * v + k3 * w + k4 * u * v + k5 * v * w + k6 * w * u + k7 * u * v * w;
}

float ivfSimplex(vec2 p)
{
    const float F2 = 0.36602540378;  // 0.5 * (sqrt(3) - 1)
    const float G2 = 0.21132486540;  // (3 - sqrt(3)) / 6
    float s = (p.x + p.y) * F2;
    vec2 ij = floor(p + s);
    float t = (ij.x + ij.y) * G2;
    vec2 d0 = p - (ij - t);
    int i1 = d0.x > d0.y ? 1 : 0;
    int j1 = 1 - i1;
    vec2 d1 = d0 - vec2(float(i1), float(j1)) + G2;
    vec2 d2 = d0 - 1.0 + 2.0 * G2;
    int ii = int(ij.x) & 255, jj = int(ij.y) & 255;
    int h0 = ivfPerm(ii + ivfPerm(jj)) % 12;
    int h1 = ivfPerm(ii + i1 + ivfPerm(jj + j1)) % 12;
    int h2 = ivfPerm(ii + 1 + ivfPerm(jj + 1)) % 12;
    float n = 0.0;
    float t0 = 0.5 - dot(d0, d0);
    if (t0 >= 0.0) { t0 *= t0; n += t0 * t0 * dot(ivfGrad3(h0).xy, d0); }
    float t1 = 0.5 - dot(d1, d1);
    if (t1 >= 0.0) { t1 *= t1; n += t1 * t1 * dot(ivfGrad3(h1).xy, d1); }
    float t2 = 0.5 - dot(d2, d2);
    if (t2 >= 0.0) { t2 *= t2; n += t2 * t2 * dot(ivfGrad3(h2).xy, d2); }
    return 70.0 * n;
}

float ivfSimplex(vec3 p)
{
    const float F3 = 1.0 / 3.0;
    const float G3 = 1.0 / 6.0;
    float s = (p.x + p.y + p.z) * F3;
    vec3 ijk = floor(p + s);
    float t = (ijk.x + ijk.y + ijk.z) * G3;
    vec3 d0 = p - (ijk - t);
    ivec3 o1, o2;
    if (d0.x >= d0.y)
    {
        if (d0.y >= d0.z) { o1 = ivec3(1, 0, 0); o2 = ivec3(1, 1, 0); }
        else if (d0.x >= d0.z) { o1 = ivec3(1, 0, 0); o2 = ivec3(1, 0, 1); }
        else { o1 = ivec3(0, 0, 1); o2 = ivec3(1, 0, 1); }
    }
    else
    {
        if (d0.y < d0.z) { o1 = ivec3(0, 0, 1); o2 = ivec3(0, 1, 1); }
        else if (d0.x < d0.z) { o1 = ivec3(0, 1, 0); o2 = ivec3(0, 1, 1); }
        else { o1 = ivec3(0, 1, 0); o2 = ivec3(1, 1, 0); }
    }
    vec3 d1 = d0 - vec3(o1) + G3;
    vec3 d2 = d0 - vec3(o2) + 2.0 * G3;
    vec3 d3 = d0 - 1.0 + 3.0 * G3;
    int ii = int(ijk.x) & 255, jj = int(ijk.y) & 255, kk = int(ijk.z) & 255;
    int h0 = ivfPerm(ii + ivfPerm(jj + ivfPerm(kk))) % 12;
    int h1 = ivfPerm(ii + o1.x + ivfPerm(jj + o1.y + ivfPerm(kk + o1.z))) % 12;
    int h2 = ivfPerm(ii + o2.x + ivfPerm(jj + o2.y + ivfPerm(kk + o2.z))) % 12;
    int h3 = ivfPerm(ii + 1 + ivfPerm(jj + 1 + ivfPerm(kk + 1))) % 12;
    float n = 0.0;
    float t0 = 0.6 - dot(d0, d0);
    if (t0 >= 0.0) { t0 *= t0; n += t0 * t0 * dot(ivfGrad3(h0), d0); }
    float t1 = 0.6 - dot(d1, d1);
    if (t1 >= 0.0) { t1 *= t1; n += t1 * t1 * dot(ivfGrad3(h1), d1); }
    float t2 = 0.6 - dot(d2, d2);
    if (t2 >= 0.0) { t2 *= t2; n += t2 * t2 * dot(ivfGrad3(h2), d2); }
    float t3 = 0.6 - dot(d3, d3);
    if (t3 >= 0.0) { t3 *= t3; n += t3 * t3 * dot(ivfGrad3(h3), d3); }
    return 32.0 * n;
}

float ivfValue(vec2 p)
{
    vec2 pi = floor(p);
    float u = ivfFade(p.x - pi.x), v = ivfFade(p.y - pi.y);
    int X = int(pi.x) & 255, Y = int(pi.y) & 255;
    float a = ivfLatticeValue(ivfPerm(ivfPerm(X) + Y)), b = ivfLatticeValue(ivfPerm(ivfPerm(X + 1) + Y));
    float c = ivfLatticeValue(ivfPerm(ivfPerm(X) + Y + 1)), d = ivfLatticeValue(ivfPerm(ivfPerm(X + 1) + Y + 1));
    return mix(mix(a, b, u), mix(c, d, u), v);
}

float ivfValueAt(int X, int Y, int Z)
{
    return ivfLatticeValue(ivfPerm(ivfPerm(ivfPerm(X) + Y) + Z));
}

float ivfValue(vec3 p)
{
    vec3 pi = floor(p);
    float u = ivfFade(p.x - pi.x), v = ivfFade(p.y - pi.y), w = ivfFade(p.z - pi.z);
    int X = int(pi.x) & 255, Y = int(pi.y) & 255, Z = int(pi.z) & 255;
    float x00 = mix(ivfValueAt(X, Y, Z), ivfValueAt(X + 1, Y, Z), u);
    float x10 = mix(ivfValueAt(X, Y + 1, Z), ivfValueAt(X + 1, Y + 1, Z), u);
    float x01 = mix(ivfValueAt(X, Y, Z + 1), ivfValueAt(X + 1, Y, Z + 1), u);
    float x11 = mix(ivfValueAt(X, Y + 1, Z + 1), ivfValueAt(X + 1, Y + 1, Z + 1), u);
    return mix(mix(x00, x10, v), mix(x01, x11, v), w);
}

vec2 ivfWorley(vec2 p)
{
    vec2 pi = floor(p);
    float f1 = 1e30, f2 = 1e30;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
        {
            int cx = int(pi.x) + dx, cy = int(pi.y) + dy;
            uint h = ivfHashCombine(ivfHashCombine(uint(ivfNoiseSeed), uint(cx)), uint(cy));
            vec2 feature = vec2(float(cx) + ivfToUnitFloat(h), float(cy) + ivfToUnitFloat(ivfHash32(h)));
            float d = distance(p, feature);
            if (d < f1) { f2 = f1; f1 = d; }
            else if (d < f2) { f2 = d; }
        }
    return vec2(f1, f2);
}

vec2 ivfWorley(vec3 p)
{
    vec3 pi = floor(p);
    float f1 = 1e30, f2 = 1e30;
    for (int dz = -1; dz <= 1; ++dz)
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
                int cx = int(pi.x) + dx, cy = int(pi.y) + dy, cz = int(pi.z) + dz;
                uint h = ivfHashCombine(ivfHashCombine(ivfHashCombine(uint(ivfNoiseSeed), uint(cx)), uint(cy)), uint(cz));
                uint h2 = ivfHash32(h);
                vec3 feature = vec3(float(cx) + ivfToUnitFloat(h), float(cy) + ivfToUnitFloat(h2),
                                    float(cz) + ivfToUnitFloat(ivfHash32(h2)));
                float d = distance(p, feature);
                if (d < f1) { f2 = f1; f1 = d; }
                else if (d < f2) { f2 = d; }
            }
    return vec2(f1, f2);
}

float ivfNoise(int type, vec3 p)
{
    if (type == IVF_NOISE_PERLIN) return ivfPerlin(p);
    if (type == IVF_NOISE_SIMPLEX) return ivfSimplex(p);
    if (type == IVF_NOISE_VALUE) return ivfValue(p);
    return min(ivfWorley(p).x, 1.0) * 2.0 - 1.0;
}

vec3 ivfOctaveOffset(int octave)
{
    uint h = ivfHashCombine(uint(ivfNoiseSeed), uint(octave) + 1u);
    uint h2 = ivfHash32(h);
    uint h3 = ivfHash32(h2);
    return (vec3(ivfToUnitFloat(h), ivfToUnitFloat(h2), ivfToUnitFloat(h3)) - 0.5) * 256.0;
}

// shape: 0 = n (fbm), 1 = ridged, 2 = billow, 3 = turbulence
float ivfFractal(vec3 p, int type, int octaves, float frequency, float lacunarity, float gain, int shape)
{
    float sum = 0.0, amplitude = 1.0, norm = 0.0, f = frequency;
    for (int o = 0; o < 16; ++o)
    {
        if (o >= max(octaves, 1))
            break;
        float n = ivfNoise(type, p * f + ivfOctaveOffset(o));
        if (shape == 1) { float r = 1.0 - abs(n); n = r * r; }
        else if (shape == 2) n = 2.0 * abs(n) - 1.0;
        else if (shape == 3) n = abs(n);
        sum += amplitude * n;
        norm += amplitude;
        amplitude *= gain;
        f *= lacunarity;
    }
    return norm > 0.0 ? sum / norm : 0.0;
}

float ivfFbm(vec3 p, int type, int octaves, float frequency, float lacunarity, float gain)
{
    return ivfFractal(p, type, octaves, frequency, lacunarity, gain, 0);
}

float ivfRidged(vec3 p, int type, int octaves, float frequency, float lacunarity, float gain)
{
    return ivfFractal(p, type, octaves, frequency, lacunarity, gain, 1);
}

float ivfBillow(vec3 p, int type, int octaves, float frequency, float lacunarity, float gain)
{
    return ivfFractal(p, type, octaves, frequency, lacunarity, gain, 2);
}

float ivfTurbulence(vec3 p, int type, int octaves, float frequency, float lacunarity, float gain)
{
    return ivfFractal(p, type, octaves, frequency, lacunarity, gain, 3);
}

vec3 ivfWarp(vec3 p, float amount, int type, int octaves, float frequency, float lacunarity, float gain)
{
    vec3 q = vec3(ivfFbm(p, type, octaves, frequency, lacunarity, gain),
                  ivfFbm(p + vec3(5.2, 1.3, 7.7), type, octaves, frequency, lacunarity, gain),
                  ivfFbm(p + vec3(9.1, 4.6, 2.8), type, octaves, frequency, lacunarity, gain));
    return p + amount * q;
}
// ---- end ivfproc noise ----
)GLSL";

NoiseTexture::NoiseTexture(const Noise &noise)
{
    setNoise(noise);
}

std::shared_ptr<NoiseTexture> NoiseTexture::create(const Noise &noise)
{
    return std::make_shared<NoiseTexture>(noise);
}

void NoiseTexture::setNoise(const Noise &noise)
{
    m_seed = noise.seed();
    if (!m_texture)
        m_texture = ivf::Texture::create();
    m_texture->setMinFilter(GL_NEAREST);
    m_texture->setMagFilter(GL_NEAREST);
    m_texture->setImage(256, 1, 1, noise.permutation().data(), "ivfNoisePerm");
}

void NoiseTexture::bind(ivf::Program &program, int unit)
{
    m_texture->setTexUnit(unit);
    m_texture->bind();
    program.uniformInt("ivfNoisePerm", unit);
    program.uniformInt("ivfNoiseSeed", static_cast<int>(m_seed)); // the bits; the shader reads uint()
}

void NoiseTexture::apply(ivf::ShaderMaterial &material, int unit)
{
    material.setTexture("ivfNoisePerm", m_texture, unit);
    material.setUniform("ivfNoiseSeed", static_cast<int>(m_seed));
}

void NoiseTexture::unbind()
{
    m_texture->unbind();
    glActiveTexture(GL_TEXTURE0);
}
