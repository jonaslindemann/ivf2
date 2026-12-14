#include <ivf/blend_shader_material.h>
#include <ivf/render_context.h>

#include <ivf/logger.h>
#include <ivf/shader_manager.h>
#include <ivf/shader_watcher.h>

#include <glad/glad.h>

using namespace ivf;

namespace {

std::shared_ptr<BlendShaderMaterial> checkedMaterial(const Result<ProgramPtr> &program, BlendMode mode)
{
    if (!program)
        return nullptr; // the reason is already logged by the ShaderManager
    return BlendShaderMaterial::create(*program, mode);
}

} // namespace

BlendShaderMaterial::BlendShaderMaterial(ProgramPtr program, BlendMode mode) : ShaderMaterial(program), m_mode(mode)
{
}

std::shared_ptr<BlendShaderMaterial> BlendShaderMaterial::create(ProgramPtr program, BlendMode mode)
{
    return std::make_shared<BlendShaderMaterial>(program, mode);
}

std::shared_ptr<BlendShaderMaterial> BlendShaderMaterial::createFromFiles(const std::string &vertPath,
                                                                          const std::string &fragPath,
                                                                          const std::string &name, BlendMode mode,
                                                                          bool watch)
{
    auto program = RenderContext::currentOrFallback()->shaders()->compileProgramFromFiles(vertPath, fragPath, name, false);
    auto material = checkedMaterial(program, mode);
    // The files were just compiled, so they exist; an error would be logged by watch()
    if (material && watch)
        static_cast<void>(RenderContext::currentOrFallback()->shaderWatcher()->watch(*program, vertPath, fragPath));
    return material;
}

std::shared_ptr<BlendShaderMaterial> BlendShaderMaterial::createFromStrings(const std::string &vertSource,
                                                                            const std::string &fragSource,
                                                                            const std::string &name, BlendMode mode)
{
    auto program = RenderContext::currentOrFallback()->shaders()->compileProgramFromStrings(vertSource, fragSource, name, false);
    return checkedMaterial(program, mode);
}

void BlendShaderMaterial::setBlendMode(BlendMode mode)
{
    m_mode = mode;
}

BlendMode BlendShaderMaterial::blendMode() const
{
    return m_mode;
}

RenderLayer BlendShaderMaterial::renderLayer() const
{
    return m_mode == BlendMode::Background ? RenderLayer::Background : RenderLayer::Transparent;
}

void BlendShaderMaterial::apply(RenderContext &context)
{
    ShaderMaterial::apply(context);

    m_blendWasEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &m_depthMaskWas);
    glGetIntegerv(GL_BLEND_SRC_RGB, &m_srcRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &m_dstRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &m_srcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &m_dstAlpha);

    if (m_mode == BlendMode::Background)
        glDisable(GL_BLEND);
    else
        glEnable(GL_BLEND);

    if (m_mode == BlendMode::Additive)
        glBlendFunc(GL_ONE, GL_ONE);
    else
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glDepthMask(GL_FALSE);
}

void BlendShaderMaterial::unapply(RenderContext &context)
{
    glDepthMask(m_depthMaskWas);
    glBlendFuncSeparate(m_srcRgb, m_dstRgb, m_srcAlpha, m_dstAlpha);
    if (m_blendWasEnabled)
        glEnable(GL_BLEND);
    else
        glDisable(GL_BLEND);

    ShaderMaterial::unapply(context);
}
