#pragma once

#include <ivf/gl.h>
#include <ivf/property_inspectable.h>
#include <ivf/result.h>

namespace ivf {

/**
 * @class Effect
 * @brief Base class for post-processing and rendering effects.
 *
 * The Effect class provides a common interface for implementing post-processing effects
 * or custom rendering passes. It manages effect timing, resolution, and shader program usage.
 * Derived classes should override doLoad() and doUpdateParams() to implement effect-specific
 * resource loading and parameter updates.
 */
class Effect : public GlBase, public PropertyInspectable {
private:
    float m_time{0.0};  ///< Current effect time (for time-based effects).
    int m_width{0};     ///< Width of the effect's render target.
    int m_height{0};    ///< Height of the effect's render target.
    std::string m_name; ///< Name of the effect (optional).

public:
    /**
     * @brief Default constructor.
     */
    Effect();

    /**
     * @brief Virtual destructor.
     */
    virtual ~Effect();

    /**
     * @brief Factory method to create a shared pointer to an Effect instance.
     * @return std::shared_ptr<Effect> New Effect instance.
     */
    [[nodiscard]] static std::shared_ptr<Effect> create();

    /**
     * @brief Set the current time for the effect (useful for animated effects).
     * @param time Time value.
     */
    void setTime(float time);

    /**
     * @brief Set the resolution for the effect's render target.
     * @param width Width in pixels.
     * @param height Height in pixels.
     */
    void setResolution(int width, int height);

    /**
     * @brief Set the name of the effect (for identification).
     * @param name Name of the effect.
     */
    void setName(const std::string &name);

    /**
     * @brief Get the name of the effect.
     * @return std::string Name of the effect.
     */
    std::string name() const;

    /**
     * @brief Get the current effect time.
     * @return float Current time value.
     */
    float time() const;

    /**
     * @brief Get the current render target width.
     * @return int Width in pixels.
     */
    int width() const;

    /**
     * @brief Get the current render target height.
     * @return int Height in pixels.
     */
    int height() const;

    /**
     * @brief Load and initialize the effect's resources (compiles its shaders with doLoad()).
     *
     * GLFWSceneWindow::addEffect() loads effects that are not loaded yet; call load() first
     * to react to a failure. Loading again compiles the shaders again (in the current context).
     * @return An error (CompileFailed) if the effect has no shader program afterwards; the
     *         compiler's messages are logged.
     */
    [[nodiscard]] Result<void> load();

    /**
     * @brief Activate the effect for rendering (binds the shader program, etc.).
     */
    void use();

    /**
     * @brief Get the shader program associated with this effect.
     * @return ProgramPtr Shared pointer to the shader program.
     */
    ProgramPtr program() const;

    /**
     * @brief Get the optional program run just before program() in the effect chain.
     *
     * Lets an effect prepare per-pixel data once (e.g. distances from the depth
     * buffer) that its main pass then samples many times. The pre-pass receives
     * the same standard uniforms as any effect (screenTexture, depthTexture,
     * invProjection, ...) but not the effect's own parameters.
     * @return ProgramPtr Pre-pass program, or nullptr if the effect has none.
     */
    ProgramPtr prePassProgram() const;

protected:
    ProgramPtr m_program;        ///< Shader program used by the effect.
    ProgramPtr m_prePassProgram; ///< Optional pre-pass program, see prePassProgram().

    /**
     * @brief Compile a program for this effect, for use in doLoad().
     *
     * Registered with the ShaderManager under @p name; does not change the current program.
     * @return The program, or nullptr if it failed to compile or link. The reason is logged,
     *         and GLFWSceneWindow::addEffect() skips an effect without a program.
     */
    ProgramPtr compileProgram(const std::string &vertexSource, const std::string &fragmentSource,
                              const std::string &name);

    /**
     * @brief Load effect-specific resources (to be overridden by derived classes).
     */
    virtual void doLoad(){};

    /**
     * @brief Update effect-specific parameters (to be overridden by derived classes).
     */
    virtual void doUpdateParams(){};
};

/**
 * @typedef EffectPtr
 * @brief Shared pointer type for Effect.
 */
using EffectPtr = std::shared_ptr<Effect>;

} // namespace ivf
