#include <ivf/texture_manager.h>
#include <ivf/render_context.h>

#include <ivf/shader_manager.h>


using namespace ivf;

// The manager lives in the current RenderContext (see ivf/render_context.h).
TextureManager::TextureManager()
    : m_textureBlendMode(TextureBlendMode::Normal), m_textureBlendModeId(-1), m_blendFactor(1.0), m_blendFactorId(-1),
      m_useTexture(true), m_useTextureId(-1), m_globalMultitexturingEnabled(true)
{
    m_textureBlendModeId = RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformLoc("blendMode");
    m_blendFactorId = RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformLoc("blendFactor");
    m_useTextureId = RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformLoc("useTexture");
}

void ivf::TextureManager::setTextureBlendMode(TextureBlendMode blendMode)
{
    m_textureBlendMode = blendMode;
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformInt(m_textureBlendModeId, (GLint)m_textureBlendMode);
}

void ivf::TextureManager::setBlendFactor(float blendFactor)
{
    m_blendFactor = blendFactor;
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(m_blendFactorId, m_blendFactor);
}

void TextureManager::setUseTexture(bool flag)
{
    m_useTexture = flag;
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformBool(m_useTextureId, m_useTexture);
}

TextureBlendMode ivf::TextureManager::textureBlendMode() const
{
    return m_textureBlendMode;
}

GLfloat ivf::TextureManager::blendFactor() const
{
    return m_blendFactor;
}

GLboolean ivf::TextureManager::useTexture() const
{
    return m_useTexture;
}

void ivf::TextureManager::setGlobalMultitexturingEnabled(bool flag)
{
    m_globalMultitexturingEnabled = flag;
}

bool ivf::TextureManager::globalMultitexturingEnabled() const
{
    return m_globalMultitexturingEnabled;
}

void ivf::TextureManager::apply()
{
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformInt(m_textureBlendModeId, (GLint)m_textureBlendMode);
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(m_blendFactorId, m_blendFactor);
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformBool(m_useTextureId, m_useTexture);
}

void TextureManager::saveState()
{
    m_savedTextureBlendMode = m_textureBlendMode;
    m_savedBlendFactor = m_blendFactor;
    m_savedUseTexture = m_useTexture;
}

void TextureManager::restoreState()
{
    m_textureBlendMode = m_savedTextureBlendMode;
    m_blendFactor = m_savedBlendFactor;
    m_useTexture = m_savedUseTexture;
}
