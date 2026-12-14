#include <ivf/shader_manager.h>
#include <ivf/environment_map.h>
#include <ivf/render_context.h>

#include <ivf/fragment_shader.h>
#include <ivf/program.h>
#include <ivf/stock_shaders.h>
#include <ivf/pbr_shaders.h>
#include <ivf/bump_shaders.h>
#include <ivf/post_shaders.h>
#include <ivf/vertex_shader.h>
#include <ivf/logger.h>
#include <ivf/resources.h>

#include <filesystem>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace ivf;
using namespace std;

namespace {

constexpr GLuint kDefaultCubemapUnit = 15;

void bindDefaultTexture2D(GLuint unit)
{
    // The fallback texture belongs to the current RenderContext (one per GL context).
    const GLuint texture = RenderContext::currentOrFallback()->fallbackTexture2D();
    GLint activeTexture = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, texture);
    glActiveTexture(activeTexture);
}

void bindDefaultCubemap(GLuint unit)
{
    // The fallback texture belongs to the current RenderContext (one per GL context).
    const GLuint texture = RenderContext::currentOrFallback()->fallbackCubemap();
    GLint activeTexture = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
    glActiveTexture(activeTexture);
}

}

ShaderManager::ShaderManager()
    : m_linkErrors(false), m_vertexCompileErrors(false), m_fragCompileErrors(false), m_currentProgram(nullptr)
{
    logDebug("ShaderManager Constructor", "ShaderManager");
}

ShaderManager::~ShaderManager()
{
    logDebug("ShaderManager Destructor", "ShaderManager");
    // Clean up any remaining programs
    m_programs.clear();
}




Result<ProgramPtr> ShaderManager::buildProgram(std::shared_ptr<VertexShader> vertexShader,
                                               std::shared_ptr<FragmentShader> fragmentShader,
                                               const std::string &name, bool makeCurrent)
{
    // The shader and program classes log the driver output themselves; here we add one line
    // that says which program failed and return the details in the Error for the caller.
    auto fail = [&](ErrorCode code, const std::string &what, const std::string &infoLog) -> Result<ProgramPtr> {
        const std::string summary = "Shader program '" + name + "': " + what;
        logError(summary, "ShaderManager");
        return silentError(code, infoLog.empty() ? summary : summary + ":\n" + infoLog);
    };

    m_vertexCompileErrors = !vertexShader->compile();
    m_fragCompileErrors = !fragmentShader->compile();
    m_linkErrors = false;

    if (m_vertexCompileErrors)
        return fail(ErrorCode::CompileFailed, "vertex shader failed to compile", vertexShader->infoLog());
    if (m_fragCompileErrors)
        return fail(ErrorCode::CompileFailed, "fragment shader failed to compile", fragmentShader->infoLog());

    auto program = std::make_shared<Program>();
    program->setName(name);
    program->addShader(vertexShader);
    program->addShader(fragmentShader);

    m_linkErrors = !program->link();
    if (m_linkErrors)
        return fail(ErrorCode::LinkFailed, "failed to link", program->infoLog());

    program->bindAttribLoc(0, "aPos");
    program->bindAttribLoc(1, "aColor");
    program->bindAttribLoc(2, "aTex");
    program->bindAttribLoc(3, "aNormal");

    m_programs[name] = program;

    if (makeCurrent)
    {
        program->use();
        m_currentProgram = program;
    }

    program->printAttribs();

    return program;
}

Result<ProgramPtr> ShaderManager::compileProgramFromFiles(const std::string &vertexFile,
                                                          const std::string &fragmentFile, const std::string &name,
                                                          bool makeCurrent)
{
    logDebug("Loading shader program '" + name + "' from " + vertexFile + " and " + fragmentFile, "ShaderManager");

    auto readShader = [&](Shader &shader, const std::string &filename) -> Result<void> {
        const std::string file = findResource(filename);
        std::error_code ec;
        if (!std::filesystem::exists(file, ec))
            return makeError(ErrorCode::FileNotFound, "Shader program '" + name + "': file '" + file + "' not found",
                             "ShaderManager");
        shader.setFilename(file);
        if (!shader.read())
            return makeError(ErrorCode::ReadFailed, "Shader program '" + name + "': could not read '" + file + "'",
                             "ShaderManager");
        return {};
    };

    auto vertexShader = std::make_shared<VertexShader>();
    if (auto ok = readShader(*vertexShader, vertexFile); !ok)
        return std::unexpected(ok.error());

    auto fragmentShader = std::make_shared<FragmentShader>();
    if (auto ok = readShader(*fragmentShader, fragmentFile); !ok)
        return std::unexpected(ok.error());

    return buildProgram(vertexShader, fragmentShader, name, makeCurrent);
}

Result<ProgramPtr> ShaderManager::compileProgramFromStrings(const std::string &vertexSource,
                                                            const std::string &fragmentSource,
                                                            const std::string &name, bool makeCurrent)
{
    logDebug("Loading shader program '" + name + "' from strings", "ShaderManager");

    auto vertexShader = std::make_shared<VertexShader>();
    vertexShader->setSource(vertexSource);

    auto fragmentShader = std::make_shared<FragmentShader>();
    fragmentShader->setSource(fragmentSource);

    return buildProgram(vertexShader, fragmentShader, name, makeCurrent);
}

Result<ProgramPtr> ivf::ShaderManager::loadBasicShader()
{
    logDebug("Loading basic shader.", "ShaderManager");
    auto result = compileProgramFromStrings(ivf::basic_vert_shader_source, ivf::basic_frag_shader_source, "basic");
    if (!result)
        return result;

    auto program = *result;
    bindDefaultTexture2D(0);
    bindDefaultTexture2D(1);
    bindDefaultTexture2D(2);
    bindDefaultTexture2D(3);
    bindDefaultTexture2D(4);
    bindDefaultCubemap(kDefaultCubemapUnit);
    program->uniformInt("texture0", 0);
    program->uniformInt("envMap", kDefaultCubemapUnit);
    return program;
}

Result<ProgramPtr> ivf::ShaderManager::loadPBRShader()
{
    logDebug("Loading PBR shader.", "ShaderManager");
    auto previousProgram = m_currentProgram;
    auto result = compileProgramFromStrings(ivf::pbr_vert_shader_source, ivf::pbr_frag_shader_source, "pbr", false);
    if (!result)
        return result;

    auto program = *result;
    bindDefaultTexture2D(0);
    bindDefaultTexture2D(1);
    bindDefaultTexture2D(2);
    bindDefaultTexture2D(3);
    bindDefaultTexture2D(4);
    bindDefaultCubemap(kDefaultCubemapUnit);
    program->use();
    program->uniformInt("albedoMap", 0);
    program->uniformInt("normalMap", 1);
    program->uniformInt("roughnessMap", 2);
    program->uniformInt("metallicMap", 3);
    program->uniformInt("aoMap", 4);
    program->uniformInt("envCubemap", kDefaultCubemapUnit);
    // Image-based lighting maps (see EnvironmentMap); distinct units so the sampler
    // types never share one
    program->uniformInt("irradianceMap", static_cast<int>(IrradianceMapUnit));
    program->uniformInt("prefilterMap", static_cast<int>(PrefilterMapUnit));
    program->uniformInt("brdfLUT", static_cast<int>(BrdfLutUnit));

    if (previousProgram)
        previousProgram->use();

    return program;
}

Result<ProgramPtr> ivf::ShaderManager::loadBumpShader()
{
    logDebug("Loading bump shader.", "ShaderManager");
    auto previousProgram = m_currentProgram;
    auto result = compileProgramFromStrings(ivf::bump_vert_shader_source, ivf::bump_frag_shader_source, "bump", false);
    if (!result)
        return result;

    auto program = *result;
    bindDefaultTexture2D(0);
    bindDefaultTexture2D(1);
    bindDefaultCubemap(kDefaultCubemapUnit);
    program->use();
    program->uniformInt("texture0", 0);
    program->uniformInt("normalMap", 1);
    program->uniformInt("envMap", kDefaultCubemapUnit);

    if (previousProgram)
        previousProgram->use();

    return program;
}

Result<ProgramPtr> ivf::ShaderManager::loadRenderToTextureShader()
{
    logDebug("Loading render to texture shader.", "ShaderManager");
    return compileProgramFromStrings(ivf::render_to_texture_vert_shader_source_330,
                                     ivf::render_to_texture_frag_shader_source_330, "render_to_texture");
}

std::shared_ptr<Program> ShaderManager::currentProgram() const
{
    return m_currentProgram;
}

bool ivf::ShaderManager::setCurrentProgram(const std::string &name)
{
    if (m_programLocked)
        return m_programs.find(name) != m_programs.end();

    auto it = m_programs.find(name);
    if (it != m_programs.end())
    {
        m_currentProgram = it->second;
        m_currentProgram->use();
        return true;
    }
    else
    {
        return false;
    }
}

bool ivf::ShaderManager::setCurrentProgram(ProgramPtr program)
{
    if (!program)
        return false;
    if (m_programLocked)
        return true;

    m_currentProgram = program;
    m_currentProgram->use();
    return true;
}

void ivf::ShaderManager::lockProgram()
{
    m_programLocked = true;
}

void ivf::ShaderManager::unlockProgram()
{
    m_programLocked = false;
}

bool ivf::ShaderManager::programLocked() const
{
    return m_programLocked;
}

ProgramPtr ivf::ShaderManager::program(const std::string &name)
{
    auto it = m_programs.find(name);
    if (it != m_programs.end())
        return it->second;
    else
        return nullptr;
}

void ShaderManager::apply()
{
    m_currentProgram->use();
}

void ivf::ShaderManager::applyProgram(const std::string &name)
{
    this->setCurrentProgram(name);
    this->apply();
}

Result<ProgramPtr> ivf::smLoadBasicShader()
{
    return RenderContext::currentOrFallback()->shaders()->loadBasicShader();
}

Result<ProgramPtr> ivf::smLoadPBRShader()
{
    return RenderContext::currentOrFallback()->shaders()->loadPBRShader();
}

Result<ProgramPtr> ivf::smLoadBumpShader()
{
    return RenderContext::currentOrFallback()->shaders()->loadBumpShader();
}

Result<ProgramPtr> ivf::smLoadRenderToTextureShader()
{
    return RenderContext::currentOrFallback()->shaders()->loadRenderToTextureShader();
}

ProgramPtr ivf::smCurrentProgram()
{
    return RenderContext::currentOrFallback()->shaders()->currentProgram();
}

bool ivf::smSetCurrentProgram(const std::string &name)
{
    return RenderContext::currentOrFallback()->shaders()->setCurrentProgram(name);
}

void ivf::smApply()
{
    return RenderContext::currentOrFallback()->shaders()->apply();
}

void ivf::smApplyProgram(const std::string &name)
{
    return RenderContext::currentOrFallback()->shaders()->applyProgram(name);
}
