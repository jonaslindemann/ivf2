#include <ivf/spot_light.h>
#include <ivf/render_context.h>

// #include <ivf/light_manager.h>
#include <ivf/shader_manager.h>

#include <sstream>
#include <iostream>
#include <string>

using namespace ivf;

SpotLight::SpotLight()
    : m_direction(glm::vec3(0.0, 0.0, 1.0)), m_cutoff(25.5f), m_outerCutoff(30.0f), m_constAttenuation(1.0),
      m_linearAttenuation(0.0), m_quadraticAttenuation(0.0)
{
    setLightArrayName("spotLights");
    setShadowSoftness(0.1f); // PCSS: radius of the light in world units
}

void ivf::SpotLight::setShadowRange(float range)
{
    m_shadowRange = range > 0.0f ? range : 0.0f;
}

float ivf::SpotLight::shadowRange() const
{
    return m_shadowRange;
}

std::shared_ptr<SpotLight> ivf::SpotLight::create()
{
    return std::make_shared<SpotLight>();
}

void ivf::SpotLight::setDirection(glm::vec3 direction)
{
    m_direction = direction;
}

void ivf::SpotLight::setAttenuation(float cnst, float linear, float quadratic)
{
    m_constAttenuation = cnst;
    m_linearAttenuation = linear;
    m_quadraticAttenuation = quadratic;
}

void ivf::SpotLight::setCutoff(float inner, float outer)
{
    m_cutoff = inner;
    m_outerCutoff = outer;
}

glm::vec3 ivf::SpotLight::direction() const
{
    return m_direction;
}

float ivf::SpotLight::constAttenuation() const
{
    return m_constAttenuation;
}

float ivf::SpotLight::linearAttenuation() const
{
    return m_linearAttenuation;
}

float ivf::SpotLight::quadraticAttenuation() const
{
    return m_quadraticAttenuation;
}

float ivf::SpotLight::innerCutoff() const
{
    return m_cutoff;
}

float ivf::SpotLight::outerCutoff() const
{
    return m_outerCutoff;
}

void ivf::SpotLight::apply()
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
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformVec3(prefix + "direction", direction());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformBool(prefix + "enabled", enabled());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(prefix + "constant", constAttenuation());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(prefix + "linear", linearAttenuation());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(prefix + "quadratic", quadraticAttenuation());
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(prefix + "cutOff", glm::cos(glm::radians(innerCutoff())));
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformFloat(prefix + "outerCutOff",
                                                              glm::cos(glm::radians(outerCutoff())));
}
