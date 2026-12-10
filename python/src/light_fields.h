#pragma once
// Properties of the lights, which are keywords of SceneWindow.add_..._light(), too.

#include "bindings.h"

#include <ivf/dir_light.h>
#include <ivf/light.h>
#include <ivf/point_light.h>
#include <ivf/spot_light.h>

namespace ivfpy {

// For the keywords C is the light itself, so that one list holds these and its own fields
template <typename C> auto lightFields()
{
    return std::make_tuple(IVFPY_FIELD(C, "position", position, setPosition),
                           IVFPY_FIELD(C, "diffuse_color", diffuseColor, setDiffuseColor),
                           IVFPY_FIELD(C, "specular_color", specularColor, setSpecularColor),
                           IVFPY_FIELD(C, "ambient_color", ambientColor, setAmbientColor),
                           IVFPY_FIELD(C, "enabled", enabled, setEnabled),
                           IVFPY_FIELD(C, "cast_shadows", castsShadows, setCastShadows),
                           field<C, int>(
                               "shadow_map_size", [](C &self) { return static_cast<int>(self.shadowMapWidth()); },
                               [](C &self, const int &size) {
                                   if (size < 1)
                                       throw nb::value_error("shadow_map_size must be positive");
                                   self.setShadowMapSize(static_cast<size_t>(size), static_cast<size_t>(size));
                               },
                               "Width and height of the shadow map in pixels."),
                           IVFPY_FIELD_ENUM(C, ivf::ShadowFilter, "shadow_filter", shadowFilter, setShadowFilter),
                           IVFPY_FIELD(C, "shadow_softness", shadowSoftness, setShadowSoftness),
                           IVFPY_FIELD(C, "shadow_bias", shadowBias, setShadowBias),
                           IVFPY_FIELD(C, "shadow_normal_bias", shadowNormalBias, setShadowNormalBias),
                           IVFPY_FIELD(C, "shadow_strength", shadowStrength, setShadowStrength));
}

inline auto directionalLightFields()
{
    using C = ivf::DirectionalLight;
    return std::make_tuple(IVFPY_FIELD(C, "direction", direction, setDirection),
                           IVFPY_FIELD(C, "shadow_cascades", shadowCascades, setShadowCascades),
                           IVFPY_FIELD(C, "shadow_distance", shadowDistance, setShadowDistance));
}

template <typename C> auto attenuationField()
{
    return field<C, glm::vec3>(
        "attenuation",
        [](C &self) {
            return glm::vec3(self.constAttenuation(), self.linearAttenutation(), self.quadraticAttenuation());
        },
        [](C &self, const glm::vec3 &a) { self.setAttenuation(a.x, a.y, a.z); },
        "(a, b, c): at the distance d the light is divided by a + b d + c d^2.");
}

inline auto pointLightFields()
{
    using C = ivf::PointLight;
    return std::make_tuple(attenuationField<C>(), IVFPY_FIELD(C, "shadow_range", shadowRange, setShadowRange));
}

inline auto spotLightFields()
{
    using C = ivf::SpotLight;
    return std::make_tuple(
        IVFPY_FIELD(C, "direction", direction, setDirection), attenuationField<C>(),
        field<C, float>(
            "inner_cutoff", [](C &self) { return self.innerCutoff(); },
            [](C &self, const float &degrees) { self.setCutoff(degrees, self.outerCutoff()); },
            "Full brightness within this angle in degrees."),
        field<C, float>(
            "outer_cutoff", [](C &self) { return self.outerCutoff(); },
            [](C &self, const float &degrees) { self.setCutoff(self.innerCutoff(), degrees); },
            "No light beyond this angle in degrees."),
        IVFPY_FIELD(C, "shadow_range", shadowRange, setShadowRange));
}

} // namespace ivfpy
