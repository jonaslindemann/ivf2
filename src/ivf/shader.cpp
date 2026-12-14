#include <ivf/shader.h>

#include <ivf/logger.h>

using namespace ivf;

#include <fstream>
#include <iostream>

using namespace std;

Shader::Shader(const std::string &filename) : m_filename(filename), m_id(static_cast<GLuint>(-1))
{
    if (filename != "")
        this->read();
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

bool Shader::read()
{
    ifstream in(m_filename.c_str(), ios::in);

    if (in.is_open())
    {
        std::string line = "";
        m_shaderCode = "";
        while (getline(in, line))
            m_shaderCode += line + "\n";
        in.close();
        return true;
    }
    else
    {
        logErrorfc("Shader", "Couldn't read {}", m_filename.c_str());
        return false;
    }
}

bool Shader::compile()
{
    return false;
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
