#pragma once

#include <ivf/gl_owner.h>
#include <ivf/glbase.h>
#include <ivf/shader.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glad/glad.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace ivf {

/**
 * @class Program
 * @brief Manages an OpenGL shader program and its associated shaders and uniforms.
 *
 * The Program class encapsulates the creation, linking, and management of an OpenGL shader
 * program. It supports attaching multiple shaders, binding attribute locations, querying
 * uniform/attribute locations, and setting uniform values for various types. The class
 * provides a high-level interface for working with GLSL programs in modern OpenGL.
 */
class Program : public GlBase {
protected:
    std::string m_name;                             ///< Name of the program (for identification).
    std::vector<std::shared_ptr<Shader>> m_shaders; ///< Attached shaders.
    GLuint m_id;                                    ///< OpenGL program object ID.
    GlOwner m_glOwner; ///< Context of the OpenGL objects.
    bool m_enabled;                                 ///< Whether the program is currently enabled.
    std::string m_infoLog;                          ///< Linker output of the last link().

    /// Hash accepting std::string and std::string_view (lookups without building a string).
    struct NameHash {
        using is_transparent = void;
        std::size_t operator()(std::string_view name) const noexcept
        {
            return std::hash<std::string_view>{}(name);
        }
    };
    /// Uniform locations queried so far (including -1 for names the program lacks); cleared by link().
    std::unordered_map<std::string, GLint, NameHash, std::equal_to<>> m_uniformLocations;

public:
    /**
     * @brief Default constructor.
     */
    Program();

    /**
     * @brief Destructor.
     */
    virtual ~Program();

    /**
     * @brief Factory method to create a shared pointer to a Program instance.
     * @return std::shared_ptr<Program> New Program instance.
     */
    [[nodiscard]] static std::shared_ptr<Program> create();

    /**
     * @brief Attach a shader to the program.
     * @param shader Shared pointer to the shader.
     */
    void addShader(std::shared_ptr<Shader> shader);

    /**
     * @brief Remove all attached shaders from the program.
     */
    void clear();

    /**
     * @brief Get the number of attached shaders.
     * @return size_t Number of shaders.
     */
    size_t shaderCount() const;

    /**
     * @brief Link the attached shaders into a complete program.
     * @return Nothing, or LinkFailed with the linker output (also logged and kept in infoLog()).
     */
    [[nodiscard]] Result<void> link();

    /**
     * @brief Linker output (errors and warnings) of the last link(); empty if there was none.
     */
    const std::string &infoLog() const;

    /**
     * @brief Activate the program for use in OpenGL.
     */
    void use();

    /**
     * @brief Check if the program is currently enabled.
     * @return bool True if the program is enabled.
     */
    bool enabled() const;

    /**
     * @brief Set the program as enabled or disabled.
     * @param enabled True to enable, false to disable.
     */
    void setEnabled(bool enabled);

    /**
     * @brief Bind an attribute location to a named variable.
     * @param idx Attribute index.
     * @param name Attribute variable name.
     */
    void bindAttribLoc(GLuint idx, std::string_view name);

    /**
     * @brief Get the attribute location for a named variable.
     * @param name Attribute variable name.
     * @return GLint Attribute location.
     */
    GLint attribId(std::string_view name);

    /**
     * @brief Get the uniform location for a named variable.
     *
     * Locations are cached per program: the driver is asked once per name after each
     * link(), later calls are a hash lookup. Names the program does not use are cached
     * too and return -1 (setting a uniform at -1 is a no-op in OpenGL).
     *
     * @param name Uniform variable name.
     * @return GLint Uniform location, or -1 if the program has no active uniform of that name.
     */
    GLint uniformLoc(std::string_view name);

    /**
     * @brief Set a mat4 uniform by name.
     * @param name Uniform variable name.
     * @param matrix Matrix value.
     */
    void uniformMatrix4(std::string_view name, glm::mat4 matrix);

    /**
     * @brief Set a mat4 uniform by location.
     * @param id Uniform location.
     * @param matrix Matrix value.
     */
    void uniformMatrix4(GLint id, glm::mat4 matrix);

    /**
     * @brief Set a bool uniform by name.
     * @param name Uniform variable name.
     * @param flag Boolean value.
     */
    void uniformBool(std::string_view name, bool flag);

    /**
     * @brief Set a bool uniform by location.
     * @param id Uniform location.
     * @param flag Boolean value.
     */
    void uniformBool(GLint id, bool flag);

    /**
     * @brief Set an int uniform by name.
     * @param name Uniform variable name.
     * @param value Integer value.
     */
    void uniformInt(std::string_view name, int value);

    /**
     * @brief Set an int uniform by location.
     * @param id Uniform location.
     * @param value Integer value.
     */
    void uniformInt(GLint id, int value);

    /**
     * @brief Set a uint uniform by name.
     * @param name Uniform variable name.
     * @param value Unsigned integer value.
     */
    void uniformUint(std::string_view name, int value);

    /**
     * @brief Set a uint uniform by location.
     * @param id Uniform location.
     * @param value Unsigned integer value.
     */
    void uniformUint(GLint id, int value);
    [[deprecated("Use uniformUint()")]] void uniformUInt(std::string_view name, int value) { uniformUint(name, value); }
    [[deprecated("Use uniformUint()")]] void uniformUInt(GLint id, int value) { uniformUint(id, value); }

    /**
     * @brief Set a float uniform by name.
     * @param name Uniform variable name.
     * @param value Float value.
     */
    void uniformFloat(std::string_view name, float value);

    /**
     * @brief Set a float uniform by location.
     * @param id Uniform location.
     * @param value Float value.
     */
    void uniformFloat(GLint id, float value);

    /**
     * @brief Set a vec4 uniform by name.
     * @param name Uniform variable name.
     * @param v0 First component.
     * @param v1 Second component.
     * @param v2 Third component.
     * @param v3 Fourth component.
     */
    void uniformVec4f(std::string_view name, float v0, float v1, float v2, float v3);

    /**
     * @brief Set a vec4 uniform by location.
     * @param id Uniform location.
     * @param v0 First component.
     * @param v1 Second component.
     * @param v2 Third component.
     * @param v3 Fourth component.
     */
    void uniformVec4f(GLint id, float v0, float v1, float v2, float v3);

    /**
     * @brief Set a vec3 uniform by name.
     * @param name Uniform variable name.
     * @param v0 First component.
     * @param v1 Second component.
     * @param v2 Third component.
     */
    void uniformVec3f(std::string_view name, float v0, float v1, float v2);

    /**
     * @brief Set a vec3 uniform by location.
     * @param id Uniform location.
     * @param v0 First component.
     * @param v1 Second component.
     * @param v2 Third component.
     */
    void uniformVec3f(GLint id, float v0, float v1, float v2);

    /**
     * @brief Set a vec3 uniform by name using a glm::vec3.
     * @param name Uniform variable name.
     * @param v Vector value.
     */
    void uniformVec3(std::string_view name, const glm::vec3 v);

    /**
     * @brief Set a vec3 uniform by location using a glm::vec3.
     * @param id Uniform location.
     * @param v Vector value.
     */
    void uniformVec3(GLint id, const glm::vec3 v);

    /**
     * @brief Set a vec4 uniform by name using a glm::vec4.
     * @param name Uniform variable name.
     * @param v Vector value.
     */
    void uniformVec4(std::string_view name, const glm::vec4 v);

    /**
     * @brief Set a vec4 uniform by location using a glm::vec4.
     * @param id Uniform location.
     * @param v Vector value.
     */
    void uniformVec4(GLint id, const glm::vec4 v);

    /**
     * @brief Set a mat4 uniform by name using a glm::mat4.
     * @param name Uniform variable name.
     * @param matrix Matrix value.
     */
    void uniformMat4(std::string_view name, const glm::mat4 matrix);

    /**
     * @brief Set a mat4 uniform by location using a glm::mat4.
     * @param id Uniform location.
     * @param matrix Matrix value.
     */
    void uniformMat4(GLint id, const glm::mat4 matrix);

    /**
     * @brief Set an int array uniform by name.
     * @param name Uniform variable name.
     * @param count Number of elements.
     * @param values Pointer to the int array.
     */
    void uniformIntArray(std::string_view name, int count, const int *values);

    /**
     * @brief Set a mat4 array uniform by name (all elements in one call).
     * @param name Uniform variable name (without index).
     * @param count Number of matrices.
     * @param matrices Pointer to the array of glm::mat4.
     */
    void uniformMatrix4Array(std::string_view name, int count, const glm::mat4 *matrices);

    /**
     * @brief Print all active attribute locations and names.
     */
    void printAttribs();

    /**
     * @brief Get the OpenGL program object ID.
     * @return GLuint Program ID.
     */
    GLuint id() const;

    /**
     * @brief Get the name of the program.
     * @return std::string Program name.
     */
    std::string name() const;

    /**
     * @brief Set the name of the program.
     * @param name Program name.
     */
    void setName(std::string_view name);

protected:
    /**
     * @brief Hook for derived classes to set custom parameters after linking.
     */
    virtual void doParams();
};

/**
 * @typedef ProgramPtr
 * @brief Shared pointer type for Program.
 */
using ProgramPtr = std::shared_ptr<Program>;

}; // namespace ivf
