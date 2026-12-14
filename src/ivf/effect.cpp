#include <ivf/effect.h>
#include <ivf/render_context.h>
#include <ivf/shader_manager.h>

using namespace ivf;

Effect::Effect() : GLBase(), m_time(0.0f), m_width(0), m_height(0)
{}

Effect::~Effect()
{}

std::shared_ptr<Effect> ivf::Effect::create()
{
    return std::make_shared<Effect>();
}

void ivf::Effect::setTime(float time)
{
    m_time = time;
}

void ivf::Effect::setResolution(int width, int height)
{
    m_width = width;
    m_height = height;
}

float ivf::Effect::time() const
{
    return m_time;
}

int ivf::Effect::width() const
{
    return m_width;
}

int ivf::Effect::height() const
{
    return m_height;
}

void ivf::Effect::setName(const std::string &name)
{
    m_name = name;
}

std::string ivf::Effect::name() const
{
    return m_name;
}

Result<void> ivf::Effect::load()
{
    doLoad();
    if (!m_program)
        return makeError(ErrorCode::CompileFailed,
                         "Effect '" + m_name + "': its shader program did not compile or link", "Effect");
    return {};
}

void ivf::Effect::use()
{
    if (m_program != nullptr)
    {
        if (!m_program->enabled())
            return; // Already in use

        m_program->use();
        m_program->uniformFloat("time", m_time);
        m_program->uniformInt("width", m_width);
        m_program->uniformInt("height", m_height);
        doUpdateParams();
    }
}

ProgramPtr ivf::Effect::compileProgram(const std::string &vertexSource, const std::string &fragmentSource,
                                       const std::string &name)
{
    auto program = RenderContext::currentOrFallback()->shaders()->compileProgramFromStrings(vertexSource, fragmentSource, name, false);
    return program.value_or(nullptr);
}

ProgramPtr ivf::Effect::program() const
{
    return m_program;
}

ProgramPtr ivf::Effect::prePassProgram() const
{
    return m_prePassProgram;
}
