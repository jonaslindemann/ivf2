#include <ivf/shader.h>

#include <ivf/logger.h>

using namespace ivf;

#include <fstream>
#include <iostream>

using namespace std;

Shader::Shader(const std::string &filename) : m_filename(filename), m_id(static_cast<GLuint>(-1))
{
    if (filename != "")
        static_cast<void>(this->read()); // logged; compile() then fails on the empty source
}

Shader::~Shader()
{
}

std::shared_ptr<Shader> ivf::Shader::create(const std::string &filename)
{
    return std::make_shared<Shader>(filename);
}

void Shader::setFilename(std::string_view filename)
{
    m_filename = filename;
}

const std::string Shader::filename() const
{
    return m_filename;
}

void ivf::Shader::setSource(std::string_view source)
{
    m_shaderCode = source;
}

const std::string ivf::Shader::source() const
{
    return m_shaderCode;
}

Result<void> Shader::read()
{
    ifstream in(m_filename.c_str(), ios::in);

    if (in.is_open())
    {
        std::string line = "";
        m_shaderCode = "";
        while (getline(in, line))
            m_shaderCode += line + "\n";
        in.close();
        return {};
    }
    return makeError(ErrorCode::ReadFailed, "Couldn't read '" + m_filename + "'", "Shader");
}

Result<void> Shader::compile()
{
    return silentError(ErrorCode::NotSupported, "Shader::compile(): use VertexShader or FragmentShader");
}

const std::string &Shader::infoLog() const
{
    return m_infoLog;
}

std::string Shader::compileSource()
{
    return prepareShaderSource(m_shaderCode, &m_uniformDefaults);
}

const std::vector<UniformDefault> &Shader::uniformDefaults() const
{
    return m_uniformDefaults;
}

GLuint Shader::id() const
{
    return m_id;
}
