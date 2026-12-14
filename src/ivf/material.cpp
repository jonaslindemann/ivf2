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

void ivf::Material::apply(RenderContext &context)
{
    auto lights = context.lights();
    lights->setUseLighting(m_useLighting);
    lights->setUseVertexColors(m_useVertexColor);
    lights->setDiffuseColor(m_diffuseColor);
    lights->setAmbientColor(m_ambientColor);
    lights->setSpecularColor(m_specularColor);
    lights->setShininess(m_shininess);
    lights->setAlpha(m_alpha);
}
