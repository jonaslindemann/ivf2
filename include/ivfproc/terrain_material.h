#pragma once

/**
 * @file terrain_material.h
 * @brief A material that paints terrain by height and slope per pixel: sand, grass, rock, snow.
 *
 * The layers are chosen in the fragment shader from the world height, the slope and ivfproc
 * noise, so the detail does not depend on the mesh's resolution. Lit by the scene's directional
 * and point lights, with their shadows. Meshes from terrainMesh() with a wetness map (the flow of
 * erodeHydraulic()) darken their rivers and gullies.
 *
 * @code
 * auto material = ivfproc::TerrainMaterial::create();
 * material->setWaterLevel(0.0f);
 * material->setSnowLine(18.0f);
 * material->setUseWetness(true);
 * terrainNode->setMaterial(material);
 * @endcode
 */

#include <ivfproc/noise_glsl.h>

#include <ivf/shader_material.h>

#include <glm/glm.hpp>

#include <memory>

namespace ivfproc {

class TerrainMaterial : public ivf::ShaderMaterial {
public:
    /** @brief Use create(), which compiles (or reuses) the shader. */
    TerrainMaterial();

    /** @brief A terrain material; nullptr if the shader did not compile (logged). Needs a context. */
    [[nodiscard]] static std::shared_ptr<TerrainMaterial> create(std::uint32_t noiseSeed = 1);

    /** @brief Height of the water (sand above it up to the sand band). */
    void setWaterLevel(float height);
    /** @brief Height of the sand band above the water. */
    void setSandBand(float height);
    /** @brief Height where snow starts (on gentle slopes). */
    void setSnowLine(float height);
    /** @brief Slope (0 flat ... 1 vertical) where rock replaces grass. */
    void setRockSlope(float slope);
    /** @brief World scale of the noise that breaks up the layers' edges and tints them. */
    void setDetailScale(float scale);
    /** @brief Height jitter of the layers' edges by the noise. */
    void setDetailStrength(float height);
    /** @brief Use the vertex colour's red as wetness (darker, greener ground along water). */
    void setUseWetness(bool use);
    /** @brief How strongly wet ground (wetness above about 0.2) takes the wet colour (0..1). */
    void setWetStrength(float strength);
    /** @brief Ambient light from the sky, added to the lights' own ambient. */
    void setSkyAmbient(glm::vec3 color);

    void setSandColor(glm::vec3 color);
    void setGrassColor(glm::vec3 color);
    void setRockColor(glm::vec3 color);
    void setSnowColor(glm::vec3 color);
    void setWetColor(glm::vec3 color);

    /** @brief The vertex and fragment shaders (for checks and custom variants). */
    [[nodiscard]] static std::string vertexShaderSource();
    [[nodiscard]] static std::string fragmentShaderSource();

private:
    NoiseTexturePtr m_noise;
};

using TerrainMaterialPtr = std::shared_ptr<TerrainMaterial>;

} // namespace ivfproc
