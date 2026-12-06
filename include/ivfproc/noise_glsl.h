#pragma once

/**
 * @file noise_glsl.h
 * @brief The noise of noise.h in GLSL, with the same values for the same seed.
 *
 * Append ivfproc::noise_glsl to a shader (after its #version line and declarations) and bind
 * the seed's permutation table with a NoiseTexture:
 *
 * @code
 * // C++
 * auto noise = ivfproc::Noise(7);
 * auto table = ivfproc::NoiseTexture::create(noise);
 * auto material = ivf::ShaderMaterial::createFromStrings(vertexSource,
 *                                                      fragmentHead + ivfproc::noise_glsl + fragmentMain, "noisy");
 * table->apply(*material); // or table->bind(program) where you draw yourself
 *
 * // GLSL
 * float h = ivfFbm(position, IVF_NOISE_SIMPLEX, 5, 1.0, 2.0, 0.5);
 * @endcode
 *
 * Functions: ivfPerlin(vec2/vec3), ivfSimplex(vec2/vec3), ivfValue(vec2/vec3),
 * ivfWorley(vec2/vec3) (returns vec2(F1, F2)), ivfNoise(type, vec3), ivfFbm, ivfRidged,
 * ivfBillow, ivfTurbulence (type, octaves, frequency, lacunarity, gain) and ivfWarp. Types:
 * IVF_NOISE_PERLIN, IVF_NOISE_SIMPLEX, IVF_NOISE_VALUE, IVF_NOISE_WORLEY (the order of
 * ivfproc::NoiseType). The 4D functions and the analytic gradient are CPU only.
 *
 * Valid GLSL 3.30 and GLSL ES 3.00 (texelFetch, no loops over textures with derivatives).
 */

#include <ivfproc/noise.h>

#include <ivf/program.h>
#include <ivf/shader_material.h>
#include <ivf/texture.h>

#include <memory>

namespace ivfproc {

/** @brief GLSL source of the noise functions (uniforms ivfNoisePerm and ivfNoiseSeed). */
extern const char *const noise_glsl;

/**
 * @brief The permutation table of a Noise as a 256 x 1 texture, for noise_glsl.
 */
class NoiseTexture {
public:
    explicit NoiseTexture(const Noise &noise);

    [[nodiscard]] static std::shared_ptr<NoiseTexture> create(const Noise &noise);

    /** @brief Replace the table (another seed). */
    void setNoise(const Noise &noise);

    /**
     * @brief Bind the table to texture unit @p unit and set the uniforms ivfNoisePerm and
     * ivfNoiseSeed of @p program (which must be in use).
     */
    void bind(ivf::Program &program, int unit = 7);

    /**
     * @brief Give @p material the table (sampler ivfNoisePerm on texture unit @p unit) and the
     * seed (ivfNoiseSeed): the material binds them whenever it is applied.
     */
    void apply(ivf::ShaderMaterial &material, int unit = 7);

    /** @brief Unbind the table from its unit (WebGL: textures must not stay bound needlessly). */
    void unbind();

    [[nodiscard]] std::uint32_t seed() const
    {
        return m_seed;
    }

    [[nodiscard]] ivf::TexturePtr texture() const
    {
        return m_texture;
    }

private:
    ivf::TexturePtr m_texture;
    std::uint32_t m_seed{0};
};

using NoiseTexturePtr = std::shared_ptr<NoiseTexture>;

} // namespace ivfproc
