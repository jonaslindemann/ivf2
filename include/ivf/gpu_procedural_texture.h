#pragma once

/**
 * @file gpu_procedural_texture.h
 * @brief GPU-based procedural texture generation using render-to-texture.
 */

#include <ivf/texture.h>
#include <ivf/program.h>
#include <ivf/result.h>
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <memory>

namespace ivf {

/**
 * @class GpuProceduralTexture
 * @brief Base class for GPU-generated procedural textures.
 *
 * This class uses render-to-texture (RTT) to generate procedural patterns
 * using fragment shaders. The generated texture can be used like any normal
 * texture in the rendering pipeline.
 *
 * Setters only mark the texture as changed; update() (for example once per frame) renders
 * it again when something changed, and regenerate() renders it at once and reports errors.
 * Both need a current OpenGL context.
 */
class GpuProceduralTexture : public Texture {
protected:
    int m_width{512};                      ///< Texture width in pixels.
    int m_height{512};                     ///< Texture height in pixels.
    GLuint m_fbo{0};                       ///< Framebuffer object for rendering.
    GLuint m_quadVAO{0};                   ///< Vertex array object for fullscreen quad.
    GLuint m_quadVBO{0};                   ///< Vertex buffer object for quad vertices.
    GLuint m_quadEBO{0};                   ///< Element buffer object for quad indices.
    
    ProgramPtr m_generatorShader;          ///< Shader program for procedural generation.
    bool m_needsRegeneration{true};        ///< Flag indicating regeneration is needed.
    float m_time{0.0f};                    ///< Time value for animated effects.
    
    /**
     * @brief Create a fullscreen quad for rendering.
     */
    void createQuad();
    
    /**
     * @brief Cleanup OpenGL resources.
     */
    void cleanup();

public:
    /**
     * @brief Constructor.
     */
    GpuProceduralTexture();
    
    /**
     * @brief Destructor.
     */
    virtual ~GpuProceduralTexture();
    
    /**
     * @brief Set texture size.
     * @param width Texture width.
     * @param height Texture height.
     */
    void setSize(int width, int height);
    
    /**
     * @brief Get texture width.
     * @return int Texture width.
     */
    int width() const { return m_width; }
    
    /**
     * @brief Get texture height.
     * @return int Texture height.
     */
    int height() const { return m_height; }
    
    /**
     * @brief Mark texture for regeneration.
     * @param flag True to mark for regeneration.
     */
    void setNeedsRegeneration(bool flag = true);
    
    /**
     * @brief Generate the texture now by rendering with the procedural shader.
     * @return An error if there is no generator shader (InvalidArgument) or the framebuffer
     *         cannot be used (NotSupported); the texture keeps its previous contents.
     */
    [[nodiscard]] virtual Result<void> regenerate();

    /**
     * @brief Generate the texture again if a setting changed since it was last generated
     *        (or it never was). Errors are logged; use regenerate() to handle them.
     */
    void update();

    /** @brief Whether a setting changed since the texture was last generated. */
    [[nodiscard]] bool needsRegeneration() const { return m_needsRegeneration; }
    
    /**
     * @brief Set the generator shader.
     * @param shader Shader program to use for generation.
     */
    void setGeneratorShader(ProgramPtr shader);
    
    /**
     * @brief Set the time value for animated effects.
     * @param time Time value in seconds.
     */
    void setTime(float time);
    
    /**
     * @brief Get the current time value.
     * @return float Current time value.
     */
    float time() const { return m_time; }
    
protected:
    /**
     * @brief Set shader uniforms specific to the procedural type.
     * Override in derived classes to set custom uniforms.
     */
    virtual void setShaderUniforms() {}
};

/**
 * @class GpuCheckerboardTexture
 * @brief GPU-generated checkerboard pattern texture.
 */
class GpuCheckerboardTexture : public GpuProceduralTexture {
private:
    glm::vec4 m_color1{1.0f, 1.0f, 1.0f, 1.0f};  ///< First checker color.
    glm::vec4 m_color2{0.0f, 0.0f, 0.0f, 1.0f};  ///< Second checker color.
    float m_checkerSize{8.0f};                    ///< Number of checkers per axis.
    
protected:
    void setShaderUniforms() override;
    
public:
    /**
     * @brief Constructor.
     */
    GpuCheckerboardTexture();
    
    /**
     * @brief Factory method to create a shared pointer.
     * @return std::shared_ptr<GpuCheckerboardTexture> New instance.
     */
    [[nodiscard]] static std::shared_ptr<GpuCheckerboardTexture> create();
    
    /**
     * @brief Set the checker colors.
     * @param color1 First color.
     * @param color2 Second color.
     */
    void setColors(const glm::vec4 &color1, const glm::vec4 &color2);
    
    /**
     * @brief Set the checker size.
     * @param size Number of checkers per axis.
     */
    void setCheckerSize(float size);
};

/**
 * @class GpuNoiseTexture
 * @brief GPU-generated Perlin noise texture.
 */
class GpuNoiseTexture : public GpuProceduralTexture {
private:
    glm::vec4 m_colorLow{0.0f, 0.0f, 0.0f, 1.0f};   ///< Color for low noise values.
    glm::vec4 m_colorHigh{1.0f, 1.0f, 1.0f, 1.0f};  ///< Color for high noise values.
    float m_scale{4.0f};                             ///< Noise scale.
    int m_octaves{4};                                ///< Number of octaves.
    float m_persistence{0.5f};                       ///< Amplitude decay per octave.
    float m_lacunarity{2.0f};                        ///< Frequency increase per octave.
    
protected:
    void setShaderUniforms() override;
    
public:
    /**
     * @brief Constructor.
     */
    GpuNoiseTexture();
    
    /**
     * @brief Factory method to create a shared pointer.
     * @return std::shared_ptr<GpuNoiseTexture> New instance.
     */
    [[nodiscard]] static std::shared_ptr<GpuNoiseTexture> create();
    
    /**
     * @brief Set noise scale.
     * @param scale Noise scale (higher = more zoomed out).
     */
    void setScale(float scale);
    
    /**
     * @brief Set number of octaves.
     * @param octaves Number of octaves.
     */
    void setOctaves(int octaves);
    
    /**
     * @brief Set persistence.
     * @param persistence Amplitude decay (typically 0.5).
     */
    void setPersistence(float persistence);
    
    /**
     * @brief Set lacunarity.
     * @param lacunarity Frequency increase (typically 2.0).
     */
    void setLacunarity(float lacunarity);
    
    /**
     * @brief Set color range.
     * @param colorLow Color for low values.
     * @param colorHigh Color for high values.
     */
    void setColorRange(const glm::vec4 &colorLow, const glm::vec4 &colorHigh);
};

/**
 * @class GpuGradientTexture
 * @brief GPU-generated gradient texture.
 */
class GpuGradientTexture : public GpuProceduralTexture {
public:
    enum class Type { Linear, Radial };
    
private:
    Type m_type{Type::Linear};                      ///< Gradient type.
    glm::vec4 m_colorStart{0.0f, 0.0f, 0.0f, 1.0f}; ///< Start color.
    glm::vec4 m_colorEnd{1.0f, 1.0f, 1.0f, 1.0f};   ///< End color.
    float m_angle{0.0f};                             ///< Angle in radians (linear).
    glm::vec2 m_center{0.5f, 0.5f};                  ///< Center point (radial).
    
protected:
    void setShaderUniforms() override;
    
public:
    /**
     * @brief Constructor.
     */
    GpuGradientTexture();
    
    /**
     * @brief Factory method to create a shared pointer.
     * @return std::shared_ptr<GpuGradientTexture> New instance.
     */
    [[nodiscard]] static std::shared_ptr<GpuGradientTexture> create();
    
    /**
     * @brief Set gradient type.
     * @param type Gradient type (Linear or Radial).
     */
    void setType(Type type);
    
    /**
     * @brief Set gradient colors.
     * @param colorStart Start color.
     * @param colorEnd End color.
     */
    void setColors(const glm::vec4 &colorStart, const glm::vec4 &colorEnd);
    
    /**
     * @brief Set gradient angle (for linear gradients).
     * @param angle Angle in radians.
     */
    void setAngle(float angle);
    
    /**
     * @brief Set center point (for radial gradients).
     * @param center Center point in normalized coordinates [0, 1].
     */
    void setCenter(const glm::vec2 &center);
};

/**
 * @typedef GpuProceduralTexturePtr
 * @brief Shared pointer type for GpuProceduralTexture.
 */
using GpuProceduralTexturePtr = std::shared_ptr<GpuProceduralTexture>;

/**
 * @typedef GpuCheckerboardTexturePtr
 * @brief Shared pointer type for GpuCheckerboardTexture.
 */
using GpuCheckerboardTexturePtr = std::shared_ptr<GpuCheckerboardTexture>;

/**
 * @typedef GpuNoiseTexturePtr
 * @brief Shared pointer type for GpuNoiseTexture.
 */
using GpuNoiseTexturePtr = std::shared_ptr<GpuNoiseTexture>;

/**
 * @typedef GpuGradientTexturePtr
 * @brief Shared pointer type for GpuGradientTexture.
 */
using GpuGradientTexturePtr = std::shared_ptr<GpuGradientTexture>;

/// @name Names before 2.0 (deprecated)
///@{
using GPUProceduralTexture [[deprecated("Use ivf::GpuProceduralTexture")]] = GpuProceduralTexture;
using GPUCheckerboardTexture [[deprecated("Use ivf::GpuCheckerboardTexture")]] = GpuCheckerboardTexture;
using GPUNoiseTexture [[deprecated("Use ivf::GpuNoiseTexture")]] = GpuNoiseTexture;
using GPUGradientTexture [[deprecated("Use ivf::GpuGradientTexture")]] = GpuGradientTexture;
using GPUProceduralTexturePtr [[deprecated("Use ivf::GpuProceduralTexturePtr")]] = GpuProceduralTexturePtr;
using GPUCheckerboardTexturePtr [[deprecated("Use ivf::GpuCheckerboardTexturePtr")]] = GpuCheckerboardTexturePtr;
using GPUNoiseTexturePtr [[deprecated("Use ivf::GpuNoiseTexturePtr")]] = GpuNoiseTexturePtr;
using GPUGradientTexturePtr [[deprecated("Use ivf::GpuGradientTexturePtr")]] = GpuGradientTexturePtr;
///@}

} // namespace ivf
