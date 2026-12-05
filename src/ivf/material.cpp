#include <ivf/material.h>
#include <ivf/render_context.h>

#include <ivf/light_manager.h>

using namespace ivf;

Material::Material(MaterialProps props)
    : m_useVertexColor(props.useVertexColor), m_useLighting(props.useLighting), m_useTexture(props.useTexture),
      m_diffuseColor(props.diffuseColor), m_specularColor(props.specularColor), m_ambientColor(props.ambientColor),
      m_alpha(props.alpha), m_shininess(props.shininess)
{}

std::shared_ptr<Material> ivf::Material::create(MaterialProps props)
{
    return std::make_shared<Material>(props);
}

void ivf::Material::apply()
{
    RenderContext::currentOrFallback()->lights()->setUseLighting(m_useLighting);
    RenderContext::currentOrFallback()->lights()->setUseVertexColors(m_useVertexColor);
    RenderContext::currentOrFallback()->lights()->setDiffuseColor(m_diffuseColor);
    RenderContext::currentOrFallback()->lights()->setAmbientColor(m_ambientColor);
    RenderContext::currentOrFallback()->lights()->setSpecularColor(m_specularColor);
    RenderContext::currentOrFallback()->lights()->setShininess(m_shininess);
    RenderContext::currentOrFallback()->lights()->setAlpha(m_alpha);
}
