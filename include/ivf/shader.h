#pragma once

#include <ivf/gl_owner.h>
#include <ivf/glbase.h>
#include <ivf/glsl_es.h>
#include <ivf/result.h>

#include <string>
#include <string_view>
#include <vector>

namespace ivf {

/**
 * @class Shader
 * @brief Encapsulates an OpenGL shader object, including source code and compilation.
 *
 * The Shader class manages the loading, source code, and compilation of an OpenGL shader.
 * It supports reading shader code from a file, setting source code directly, and compiling
 * the shader for use in a shader program. The class provides access to the shader's OpenGL ID
 * and filename for resource management and debugging.
 */
class Shader : public GlBase {
protected:
    std::string m_filename;   ///< Filename of the shader source (if loaded from file).
    std::string m_shaderCode; ///< Shader source code.
    GLuint m_id;              ///< OpenGL shader object ID.
    GlOwner m_glOwner; ///< Context of the OpenGL objects.
    std::string m_infoLog;    ///< Compiler output of the last compile().
    std::vector<UniformDefault> m_uniformDefaults; ///< Uniform initialisers removed for GLSL ES.

    /**
     * @brief The source to pass to glShaderSource(): translated to GLSL ES on OpenGL ES
     *        (see ivf/glsl_es.h), which also records uniformDefaults().
     */
    std::string compileSource();

public:
    /**
     * @brief Constructor.
     * @param filename Optional filename to load shader source from.
     */
    Shader(const std::string &filename = "");

    /**
     * @brief Destructor.
     */
    virtual ~Shader();

    /**
     * @brief Factory method to create a shared pointer to a Shader instance.
     * @param filename Optional filename to load shader source from.
     * @return std::shared_ptr<Shader> New Shader instance.
     */
    [[nodiscard]] static std::shared_ptr<Shader> create(const std::string &filename = "");

    /**
     * @brief Set the filename for the shader source.
     * @param filename Shader source filename.
     */
    void setFilename(std::string_view filename);

    /**
     * @brief Get the filename of the shader source.
     * @return const std::string Shader source filename.
     */
    const std::string filename() const;

    /**
     * @brief Set the shader source code directly.
     * @param source Shader source code.
     */
    void setSource(std::string_view source);

    /**
     * @brief Get the shader source code.
     * @return const std::string Shader source code.
     */
    const std::string source() const;

    /**
     * @brief Read the shader source code from the file.
     * @return Nothing, or ReadFailed (logged) if the file cannot be read.
     */
    [[nodiscard]] Result<void> read();

    /**
     * @brief Compile the shader from its source code.
     * @return Nothing, or CompileFailed with the compiler output (also logged and kept in infoLog()).
     */
    [[nodiscard]] virtual Result<void> compile();

    /**
     * @brief Compiler output (errors and warnings) of the last compile(); empty if there was none.
     */
    const std::string &infoLog() const;

    /**
     * @brief Uniform initialisers removed by the GLSL ES translation of the last compile()
     *        (empty on desktop OpenGL). Program::link() sets them after linking.
     */
    const std::vector<UniformDefault> &uniformDefaults() const;

    /**
     * @brief Get the OpenGL shader object ID.
     * @return GLuint Shader object ID.
     */
    GLuint id() const;
};

/**
 * @typedef ShaderPtr
 * @brief Shared pointer type for Shader.
 */
using ShaderPtr = std::shared_ptr<Shader>;

}; // namespace ivf
