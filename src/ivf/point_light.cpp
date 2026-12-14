#include <ivf/point_light.h>
#include <ivf/render_context.h>

// #include <ivf/light_manager.h>
#include <ivf/shader_manager.h>
#include <ivf/transform_manager.h>

#include <sstream>
#include <iostream>
#include <string>

using namespace ivf;

PointLight::PointLight() : m_constAttenuation(1.0), m_linearAttenuation(0.0), m_quadraticAttenuation(0.0)
{
    setLightArrayName("pointLights");
    setShadowSoftness(0.1f); // PCSS: radius of the light in world units
}

void ivf::PointLight::setShadowRange(float range)
{
    m_shadowRange = range > 0.0f ? range : 0.0f;
}

float ivf::PointLight::shadowRange() const
{
    return m_shadowRange;
}

std::shared_ptr<PointLight> ivf::PointLight::create()
{
    return std::make_shared<PointLight>();
}

void ivf::PointLight::setAttenuation(float cnst, float linear, float quadratic)
{
    m_constAttenuation = cnst;
    m_linearAttenuation = linear;
    m_quadraticAttenuation = quadratic;
}

float ivf::PointLight::constAttenuation() const
{
    return m_constAttenuation;
}

float ivf::PointLight::linearAttenuation() const
{
    return m_linearAttenuation;
}

float ivf::PointLight::quadraticAttenuation() const
{
    return m_quadraticAttenuation;
}

void ivf::PointLight::apply()
{
    std::string prefix;
    std::stringstream ss;

    ss << lightArrayName() << "[" << index() << "].";
    prefix = ss.str();

    RenderContext::currentOrFallback()->shaders()->currentProgram()->use();
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformVec3(prefix + "diffuseColor", diffuseColor());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformVec3(prefix + "specularColor", specularColor());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformVec3(prefix + "ambientColor", ambientColor());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformVec3(prefix + "position", position());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformBool(prefix + "enabled", enabled());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(prefix + "constant", constAttenuation());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(prefix + "linear", linearAttenuation());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(prefix + "quadratic", quadraticAttenuation());
}
