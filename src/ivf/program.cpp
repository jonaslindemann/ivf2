#include <ivf/program.h>
#include <ivf/gl_debug.h>
#include <ivf/render_context.h>
#include <ivf/uniform_blocks.h>

using namespace ivf;

#include <iostream>
#include <algorithm> // std::max

#include <ivf/utils.h>
#include <ivf/logger.h>

using namespace std;

Program::Program() : m_name("generic"), m_id(static_cast<GLuint>(-1)), m_enabled(true)
{}

Program::~Program()
{
    if (m_id != static_cast<GLuint>(-1))
        m_glOwner.release([id = m_id]() { glDeleteProgram(id); });
}

std::shared_ptr<Program> ivf::Program::create()
{
    return std::make_shared<Program>();
}

void Program::addShader(std::shared_ptr<Shader> shader)
{
    m_shaders.push_back(shader);
}

void Program::clear()
{
    m_shaders.clear();
}

size_t Program::shaderCount() const
{
    return m_shaders.size();
}

Result<void> Program::link()
{
    if (m_id != static_cast<GLuint>(-1))
        m_glOwner.release([id = m_id]() { glDeleteProgram(id); });

    // Link the program
    logDebugfc("Program", "Linking program: {}", m_name);
    m_id = glCreateProgram();
    m_glOwner.capture();

    for (int i = 0; i < (int)m_shaders.size(); i++)
        glAttachShader(m_id, m_shaders[i]->id());

    glLinkProgram(m_id);
    m_uniformLocations.clear(); // a new program object: locations may differ
    glLabel(GL_PROGRAM, m_id, m_name);

    GLint result = GL_FALSE;
    int infoLogLength = 0;

    // Check the program
    glGetProgramiv(m_id, GL_LINK_STATUS, &result);
    glGetProgramiv(m_id, GL_INFO_LOG_LENGTH, &infoLogLength);
    m_infoLog.clear();
    if (infoLogLength > 1)
    {
        std::vector<char> programErrorMessage(std::max(infoLogLength, int(1)));
        glGetProgramInfoLog(m_id, infoLogLength, NULL, &programErrorMessage[0]);
        m_infoLog = &programErrorMessage[0];

        if (result == GL_FALSE)
            logErrorfc("Program", "Program link error in {}: {}", m_name, std::string(&programErrorMessage[0]));
        else if (programErrorMessage[0] != '\0')
            logWarningfc("Program", "Program link warning in {}: {}", m_name, std::string(&programErrorMessage[0]));
    }

    // Connect the shared uniform blocks the program declares to their binding points
    // (GLSL 3.30 has no layout(binding = n)).
    if (result == GL_TRUE)
    {
        const GLuint cameraBlock = glGetUniformBlockIndex(m_id, CameraBlockName);
        if (cameraBlock != GL_INVALID_INDEX)
            glUniformBlockBinding(m_id, cameraBlock, CameraBlockBinding);
        const GLuint lightsBlock = glGetUniformBlockIndex(m_id, LightsBlockName);
        if (lightsBlock != GL_INVALID_INDEX)
            glUniformBlockBinding(m_id, lightsBlock, LightsBlockBinding);

        // Shadow map samplers (ivf/shadow_shaders.h) always use the same texture units
        const GLint shadowMaps = glGetUniformLocation(m_id, "shadowMaps[0]");
        if (shadowMaps != -1)
        {
            GLint previous = 0;
            glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
            GLint units[MaxShadowMaps];
            for (int i = 0; i < MaxShadowMaps; ++i)
                units[i] = static_cast<GLint>(ShadowMapUnit) + i;
            glUseProgram(m_id);
            glUniform1iv(shadowMaps, MaxShadowMaps, units);
            glUseProgram(static_cast<GLuint>(previous));
        }

        // Uniform initialisers the GLSL ES translation removed (none on desktop GL)
        for (const auto &shader : m_shaders)
            applyUniformDefaults(m_id, shader->uniformDefaults());
    }

    if (result != GL_TRUE)
        return silentError(ErrorCode::LinkFailed, "Program '" + m_name + "' failed to link" +
                                                      (m_infoLog.empty() ? std::string() : ": " + m_infoLog));
    return {};
}

const std::string &Program::infoLog() const
{
    return m_infoLog;
}

void Program::use()
{
    if (m_id == static_cast<GLuint>(-1))
    {
        logError("Program not linked yet, cannot use it.", "Program");
        return;
    }

    if (m_enabled)
    {
        glUseProgram(m_id);
        if (auto *context = RenderContext::current())
            context->countProgramUse(m_id);
        this->doParams();
    }
}

bool ivf::Program::enabled() const
{
    return m_enabled;
}

void ivf::Program::setEnabled(bool enabled)
{
    m_enabled = enabled;
}

void ivf::Program::bindAttribLoc(GLuint idx, std::string_view name)
{
    GL_ERR(glBindAttribLocation(m_id, idx, std::string(name).c_str()));
}

GLint Program::attribId(std::string_view name)
{
    GL_ERR(GLint id = glGetAttribLocation(m_id, std::string(name).c_str()));
    return id;
}

GLint Program::uniformLoc(std::string_view name)
{
    if (auto it = m_uniformLocations.find(name); it != m_uniformLocations.end())
        return it->second;

    // std::string: glGetUniformLocation needs a null-terminated name, a string_view may not be.
    std::string key(name);
    GL_ERR(GLint id = glGetUniformLocation(m_id, key.c_str()));
    if (auto *context = RenderContext::current())
        context->countUniformLookup();
    m_uniformLocations.emplace(std::move(key), id);
    return id;
}

void Program::uniformMatrix4(std::string_view name, glm::mat4 matrix)
{
    GL_ERR(glUniformMatrix4fv(uniformLoc(name), 1, GL_FALSE, glm::value_ptr(matrix)));
}

void ivf::Program::uniformMatrix4(GLint id, glm::mat4 matrix)
{
    GL_ERR(glUniformMatrix4fv(id, 1, GL_FALSE, glm::value_ptr(matrix)));
}

void Program::uniformBool(std::string_view name, bool flag)
{
    GL_ERR(glUniform1i(uniformLoc(name), flag));
}

void ivf::Program::uniformBool(GLint id, bool flag)
{
    GL_ERR(glUniform1i(id, flag));
}

void Program::uniformInt(std::string_view name, int value)
{
    GL_ERR(glUniform1i(uniformLoc(name), value));
}

void ivf::Program::uniformInt(GLint id, int value)
{
    GL_ERR(glUniform1i(id, value));
}

void ivf::Program::uniformUint(std::string_view name, int value)
{
    GL_ERR(glUniform1ui(uniformLoc(name), value));
}

void ivf::Program::uniformUint(GLint id, int value)
{
    GL_ERR(glUniform1ui(id, value));
}

void ivf::Program::uniformFloat(std::string_view name, float value)
{
    GL_ERR(glUniform1f(uniformLoc(name), value));
}

void ivf::Program::uniformFloat(GLint id, float value)
{
    GL_ERR(glUniform1f(id, value));
}

void ivf::Program::uniformVec4f(std::string_view name, float v0, float v1, float v2, float v3)
{
    GL_ERR(glUniform4f(uniformLoc(name), v0, v1, v2, v3));
}

void ivf::Program::uniformVec4f(GLint id, float v0, float v1, float v2, float v3)
{
    GL_ERR(glUniform4f(id, v0, v1, v2, v3));
}

void ivf::Program::uniformVec3f(std::string_view name, float v0, float v1, float v2)
{
    GL_ERR(glUniform3f(uniformLoc(name), v0, v1, v2));
}

void ivf::Program::uniformVec3f(GLint id, float v0, float v1, float v2)
{
    GL_ERR(glUniform3f(id, v0, v1, v2));
}

void ivf::Program::uniformVec3(std::string_view name, const glm::vec3 v)
{
    GL_ERR(glUniform3f(uniformLoc(name), v.x, v.y, v.z));
}

void ivf::Program::uniformVec3(GLint id, const glm::vec3 v)
{
    GL_ERR(glUniform3f(id, v.x, v.y, v.z));
}

void ivf::Program::uniformVec4(std::string_view name, const glm::vec4 v)
{
    GL_ERR(glUniform4f(uniformLoc(name), v.x, v.y, v.z, v.w));
}

void ivf::Program::uniformVec4(GLint id, const glm::vec4 v)
{
    GL_ERR(glUniform4f(id, v.x, v.y, v.z, v.w));
}

void ivf::Program::uniformMat4(std::string_view name, const glm::mat4 matrix)
{
    GL_ERR(glUniformMatrix4fv(uniformLoc(name), 1, GL_FALSE, glm::value_ptr(matrix)));
}

void ivf::Program::uniformMat4(GLint id, const glm::mat4 matrix)
{
    GL_ERR(glUniformMatrix4fv(id, 1, GL_FALSE, glm::value_ptr(matrix)));
}

void ivf::Program::uniformIntArray(std::string_view name, int count, const int *values)
{
    GLint location = uniformLoc(name);
    if (location != -1)
    {
        glUniform1iv(location, count, values);
    }
}

void ivf::Program::uniformMatrix4Array(std::string_view name, int count, const glm::mat4 *matrices)
{
    // Elements of a uniform array of a basic type have consecutive locations; one call sets them all.
    GLint location = uniformLoc(std::string(name) + "[0]");
    if (location != -1)
        glUniformMatrix4fv(location, count, GL_FALSE, glm::value_ptr(matrices[0]));
}

void ivf::Program::printAttribs()
{
    int nrAttributes;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &nrAttributes);

    logDebugfc("Program", "Maximum nr of vertex attributes supported: {}", nrAttributes);

    GLint maxLength, nAttribs;
    glGetProgramiv(m_id, GL_ACTIVE_ATTRIBUTES, &nAttribs);
    glGetProgramiv(m_id, GL_ACTIVE_ATTRIBUTE_MAX_LENGTH, &maxLength);

    GLchar *name = (GLchar *)malloc(maxLength);

    GLint written, size, location;
    GLenum type;

    logDebug("Index | Name", "Program");
    logDebug("------------------------------------------------", "Program");
    for (int i = 0; i < nAttribs; i++)
    {
        glGetActiveAttrib(m_id, i, maxLength, &written, &size, &type, name);
        location = glGetAttribLocation(m_id, name);

        logDebugfc("Program", " {}    | {}", location, name);
    }

    free(name);
}

GLuint Program::id() const
{
    return m_id;
}

std::string ivf::Program::name() const
{
    return m_name;
}

void ivf::Program::setName(std::string_view name)
{
    m_name = name;
    // m_id is a GLuint holding -1 until link() creates the program; link() applies the label.
    if (m_id != static_cast<GLuint>(-1) && m_id != 0)
        glLabel(GL_PROGRAM, m_id, m_name);
}

void ivf::Program::doParams()
{}
