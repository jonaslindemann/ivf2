#include <ivf/fragment_shader.h>

#include <ivf/logger.h>

using namespace ivf;

#include <iostream>
#include <vector>

using namespace std;

FragmentShader::FragmentShader(const std::string &filename)
:Shader(filename)
{
}

FragmentShader::~FragmentShader()
{
    if (m_id != static_cast<GLuint>(-1))
        m_glOwner.release([id = m_id]() { glDeleteShader(id); });
}

std::shared_ptr<FragmentShader> ivf::FragmentShader::create(const std::string &filename)
{
    return std::make_shared<FragmentShader>(filename);
}

Result<void> FragmentShader::compile()
{
    // Delete existing shader if any
    
    if (m_id != static_cast<GLuint>(-1))
        m_glOwner.release([id = m_id]() { glDeleteShader(id); });
    
    // Create new shader from source
    
    m_id = glCreateShader(GL_FRAGMENT_SHADER);
    m_glOwner.capture();
    const std::string code = this->compileSource(); // GLSL ES on OpenGL ES
    const char* source = code.c_str();
    glShaderSource(m_id, 1, &source, 0);
    glCompileShader(m_id);
    
    // Check compilation status
    
    GLint result = GL_FALSE;
    int infoLogLength = 0;
    
    glGetShaderiv(m_id, GL_COMPILE_STATUS, &result);
    glGetShaderiv(m_id, GL_INFO_LOG_LENGTH, &infoLogLength);
    m_infoLog.clear();
    if (infoLogLength > 1)
    {
        std::vector<char> fragmentShaderErrorMessage(infoLogLength);
        glGetShaderInfoLog(m_id, infoLogLength, NULL, &fragmentShaderErrorMessage[0]);
        m_infoLog = &fragmentShaderErrorMessage[0];

        if (result == GL_FALSE)
            logErrorfc("FragmentShader", "Fragment shader compilation errors:");
        else
            logWarningfc("FragmentShader", "Fragment shader compilation warnings:");

        if (fragmentShaderErrorMessage[0] != '\0')
        {
            if (result == GL_FALSE)
                logErrorfc("FragmentShader", "{}", &fragmentShaderErrorMessage[0]);
            else
                logWarningfc("FragmentShader", "{}", &fragmentShaderErrorMessage[0]);
        }
    }

    if (result == GL_FALSE)
        return silentError(ErrorCode::CompileFailed,
                           "Fragment shader failed to compile" + (m_infoLog.empty() ? std::string() : ": " + m_infoLog));

    return {};
}
