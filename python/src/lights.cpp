// Lights, made by SceneWindow.add_..._light() (window.cpp).

#include "light_fields.h"

using namespace ivfpy;

void bindLights(nb::module_ &m)
{
    using F = ivf::ShadowFilter;
    nb::enum_<F>(m, "ShadowFilter", "How the edges of shadows look.")
        .value("HARD", F::Hard)
        .value("PCF", F::Pcf)
        .value("PCSS", F::Pcss);

    nb::class_<ivf::Light> light(m, "Light", "Common to all lights; see SceneWindow.add_directional_light().");
    defProperties(light, lightFields<ivf::Light>());

    nb::class_<ivf::DirectionalLight, ivf::Light> directional(m, "DirectionalLight",
                                                              "Parallel light from far away, such as the sun.");
    defProperties(directional, directionalLightFields());

    nb::class_<ivf::PointLight, ivf::Light> point(m, "PointLight", "Light in all directions from a position.");
    defProperties(point, pointLightFields());

    nb::class_<ivf::SpotLight, ivf::Light> spot(m, "SpotLight", "A cone of light.");
    defProperties(spot, spotLightFields());
}
