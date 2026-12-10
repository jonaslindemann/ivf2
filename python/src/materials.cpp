// Textures, environment maps and materials.

#include "bindings.h"

#include <nanobind/stl/filesystem.h>

#include <ivf/cubemap.h>
#include <ivf/environment_map.h>
#include <ivf/glow_material.h>
#include <ivf/gradient_sky_material.h>
#include <ivf/material.h>
#include <ivf/pbr_material.h>
#include <ivf/shader_material.h>
#include <ivf/texture.h>

using namespace ivfpy;

namespace {

enum class Wrap : GLint { Repeat = GL_REPEAT, Clamp = GL_CLAMP_TO_EDGE, Mirror = GL_MIRRORED_REPEAT };
enum class Filter : int { Linear, Nearest };

// uint8 array (height, width), (height, width, 3) or (height, width, 4), top row first
void setPixels(ivf::Texture &texture, const ArrayLike &pixels)
{
    nb::object array = nb::module_::import_("numpy").attr("ascontiguousarray")(pixels);
    nb::ndarray<nb::numpy, const unsigned char, nb::c_contig, nb::device::cpu> image;
    if (!nb::try_cast(array, image, false))
        throw nb::type_error("The pixels must be an array of uint8 (0 to 255)");
    const size_t channels = image.ndim() == 3 ? image.shape(2) : 1;
    if ((image.ndim() != 2 && image.ndim() != 3) || (channels != 1 && channels != 3 && channels != 4) ||
        image.size() == 0)
        throw nb::value_error("The pixels must have the shape (height, width), (height, width, 3) or "
                              "(height, width, 4)");
    texture.setImage(static_cast<int>(image.shape(1)), static_cast<int>(image.shape(0)), static_cast<int>(channels),
                     image.data());
}

using WrapArg = std::optional<EnumArg<Wrap>>;
using FilterArg = std::optional<EnumArg<Filter>>;

std::shared_ptr<ivf::Texture> withSampling(std::shared_ptr<ivf::Texture> texture, const WrapArg &wrap,
                                           const FilterArg &filter)
{
    if (wrap)
    {
        const auto mode = static_cast<GLint>(enumValue<Wrap>(*wrap));
        texture->setWrapS(mode);
        texture->setWrapT(mode);
    }
    if (filter && enumValue<Filter>(*filter) == Filter::Nearest)
    {
        texture->setMinFilter(GL_NEAREST);
        texture->setMagFilter(GL_NEAREST);
    }
    return texture;
}

using UniformArg = std::variant<bool, std::int64_t, double, glm::vec2, glm::vec3, glm::vec4, glm::mat3, glm::mat4>;

void setUniform(ivf::ShaderMaterial &material, const std::string &name, const UniformArg &value)
{
    std::visit(
        [&](const auto &v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, std::int64_t>)
                material.setUniform(name, static_cast<int>(v));
            else if constexpr (std::is_same_v<T, double>)
                material.setUniform(name, static_cast<float>(v));
            else
                material.setUniform(name, v);
        },
        value);
}

std::shared_ptr<ivf::ShaderMaterial> checkedShader(std::shared_ptr<ivf::ShaderMaterial> material,
                                                   const std::string &name)
{
    if (!material || !material->program())
        throw IvfError(ivf::Error{ivf::ErrorCode::CompileFailed,
                                  "The shader '" + name + "' did not compile; the log has the compiler's messages"});
    return material;
}

void bindTextures(nb::module_ &m)
{
    nb::enum_<Wrap>(m, "TextureWrap", "What a texture shows outside 0 to 1.")
        .value("REPEAT", Wrap::Repeat)
        .value("CLAMP", Wrap::Clamp)
        .value("MIRROR", Wrap::Mirror);
    nb::enum_<Filter>(m, "TextureFilter", "How a texture is enlarged and reduced.")
        .value("LINEAR", Filter::Linear)
        .value("NEAREST", Filter::Nearest);

    nb::class_<ivf::Texture>(m, "Texture",
                             "An image for nodes and materials, from a file or an array of uint8.\n\n"
                             "A texture belongs to the window that was created or drawn last when it was made, and "
                             "cannot be used in another one.")
        .def(nb::new_([](const std::filesystem::path &path, const WrapArg &wrap, const FilterArg &filter) {
                 requireOpenGL("Texture");
                 return withSampling(unwrap(ivf::Texture::fromFile(path.string())), wrap, filter);
             }),
             "path"_a, nb::kw_only(), "wrap"_a = nb::none(), "filter"_a = nb::none())
        .def_static(
            "from_array",
            [](const ArrayLike &pixels, const WrapArg &wrap, const FilterArg &filter) {
                requireOpenGL("Texture");
                auto texture = ivf::Texture::create();
                setPixels(*texture, pixels);
                return withSampling(texture, wrap, filter);
            },
            "pixels"_a, nb::kw_only(), "wrap"_a = nb::none(), "filter"_a = nb::none(),
            "From an array of uint8: (height, width), (height, width, 3) or (height, width, 4), top row first.")
        .def_prop_ro("filename", [](const ivf::Texture &self) { return self.filename(); })
        .def(
            "update",
            [](ivf::Texture &self, const ArrayLike &pixels) {
                requireOpenGL("Texture.update()");
                setPixels(self, pixels);
            },
            "pixels"_a, "Replace the image by an array of uint8, as in from_array().");

    nb::class_<ivf::Cubemap>(m, "Cubemap", "Six images around a point, such as the sky of a Skybox.")
        .def(nb::new_([](const std::filesystem::path &directory) {
                 requireOpenGL("Cubemap");
                 auto cubemap = ivf::Cubemap::create();
                 unwrap(cubemap->loadFromDirectory(directory.string()));
                 return cubemap;
             }),
             "directory"_a, "Load the six faces from a directory.")
        .def_prop_ro("size", &ivf::Cubemap::size);

    nb::class_<ivf::EnvironmentMap>(m, "EnvironmentMap",
                                    "Light from all directions for PBRMaterial.environment, from an .hdr image.")
        .def(nb::new_([](const std::filesystem::path &path) {
                 requireOpenGL("EnvironmentMap");
                 auto environment = ivf::EnvironmentMap::create();
                 unwrap(environment->load(path.string()));
                 return environment;
             }),
             "path"_a)
        .def_static(
            "sky",
            [](std::optional<glm::vec3> zenith, std::optional<glm::vec3> horizon, std::optional<glm::vec3> ground,
               std::optional<glm::vec3> sunDirection, std::optional<glm::vec3> sunColor,
               std::optional<float> sunIntensity, std::optional<float> sunRadius, std::optional<float> sunGlow) {
                requireOpenGL("EnvironmentMap");
                ivf::SkySettings sky;
                sky.zenithColor = zenith.value_or(sky.zenithColor);
                sky.horizonColor = horizon.value_or(sky.horizonColor);
                sky.groundColor = ground.value_or(sky.groundColor);
                sky.sunDirection = sunDirection.value_or(sky.sunDirection);
                sky.sunColor = sunColor.value_or(sky.sunColor);
                sky.sunIntensity = sunIntensity.value_or(sky.sunIntensity);
                sky.sunRadiusDeg = sunRadius.value_or(sky.sunRadiusDeg);
                sky.sunGlow = sunGlow.value_or(sky.sunGlow);
                auto environment = ivf::EnvironmentMap::create();
                unwrap(environment->loadSky(sky));
                return environment;
            },
            nb::kw_only(), "zenith_color"_a = nb::none(), "horizon_color"_a = nb::none(),
            "ground_color"_a = nb::none(), "sun_direction"_a = nb::none(), "sun_color"_a = nb::none(),
            "sun_intensity"_a = nb::none(), "sun_radius"_a = nb::none(), "sun_glow"_a = nb::none(),
            "A sky with a sun; sun_radius is in degrees.")
        .def_static(
            "from_array",
            [](const ArrayLike &pixels) {
                requireOpenGL("EnvironmentMap");
                auto image = nb::cast<nb::ndarray<nb::numpy, const float, nb::c_contig, nb::device::cpu>>(
                    nb::module_::import_("numpy").attr("asarray")(pixels, "dtype"_a = "float32", "order"_a = "C"));
                if (image.ndim() != 3 || image.shape(2) != 3 || image.size() == 0)
                    throw nb::value_error("pixels must have the shape (height, width, 3)");
                auto environment = ivf::EnvironmentMap::create();
                unwrap(environment->loadEquirectangular(image.data(), static_cast<int>(image.shape(1)),
                                                        static_cast<int>(image.shape(0))));
                return environment;
            },
            "pixels"_a, "From a panorama (equirectangular) as an array (height, width, 3) of linear colours.")
        .def_prop_ro("cubemap", &ivf::EnvironmentMap::cubemap, "The environment itself, for a Skybox.");
}

} // namespace

void bindMaterials(nb::module_ &m)
{
    bindTextures(m);

    using M = ivf::Material;
    const auto fields = std::make_tuple(
        IVFPY_FIELD_AS(M, Color, "diffuse_color", diffuseColor, setDiffuseColor),
        IVFPY_FIELD_AS(M, Color, "specular_color", specularColor, setSpecularColor),
        IVFPY_FIELD_AS(M, Color, "ambient_color", ambientColor, setAmbientColor),
        IVFPY_FIELD(M, "shininess", shininess, setShininess), IVFPY_FIELD(M, "alpha", alpha, setAlpha),
        IVFPY_FIELD(M, "use_texture", useTexture, setUseTexture),
        IVFPY_FIELD(M, "use_vertex_color", useVertexColor, setUseVertexColor),
        IVFPY_FIELD(M, "use_lighting", useLighting, setUseLighting));
    nb::class_<M> material(m, "Material", "Colours and shininess of a surface (Blinn-Phong).");
    defConstructor(material, [] { return M::create(); }, fields);
    defProperties(material, fields);

    using P = ivf::PBRMaterial;
    nb::enum_<P::AlphaMode>(m, "AlphaMode")
        .value("OPAQUE", P::AlphaMode::Opaque)
        .value("MASK", P::AlphaMode::Mask)
        .value("BLEND", P::AlphaMode::Blend);
    const auto pbrFields = std::make_tuple(
        IVFPY_FIELD_AS(P, Color, "albedo", albedo, setAlbedo), IVFPY_FIELD(P, "roughness", roughness, setRoughness),
        IVFPY_FIELD(P, "metallic", metallic, setMetallic), IVFPY_FIELD(P, "emissive", emissive, setEmissive),
        IVFPY_FIELD(P, "ao", ao, setAO), IVFPY_FIELD(P, "albedo_map", albedoMap, setAlbedoMap),
        IVFPY_FIELD(P, "normal_map", normalMap, setNormalMap),
        IVFPY_FIELD(P, "metallic_roughness_map", metallicRoughnessMap, setMetallicRoughnessMap),
        IVFPY_FIELD(P, "emissive_map", emissiveMap, setEmissiveMap), IVFPY_FIELD(P, "ao_map", aoMap, setAOMap),
        IVFPY_FIELD_ENUM(P, P::AlphaMode, "alpha_mode", alphaMode, setAlphaMode),
        IVFPY_FIELD(P, "alpha_cutoff", alphaCutoff, setAlphaCutoff),
        IVFPY_FIELD(P, "use_vertex_colors", useVertexColors, setUseVertexColors),
        IVFPY_FIELD(P, "environment", environment, setEnvironment),
        IVFPY_FIELD(P, "environment_intensity", environmentIntensity, setEnvironmentIntensity),
        IVFPY_FIELD(P, "tone_mapping", toneMapping, setToneMapping));
    nb::class_<P, M> pbr(m, "PBRMaterial", "Physically based material: albedo, roughness, metallic and maps.");
    defConstructor(pbr, [] { return P::create(); }, pbrFields);
    defProperties(pbr, pbrFields);

    using S = ivf::ShaderMaterial;
    nb::class_<S, M>(m, "ShaderMaterial", "A material with its own GLSL vertex and fragment shader.")
        .def(nb::new_([](const std::string &vertex, const std::string &fragment, const std::string &name) {
                 requireOpenGL("ShaderMaterial");
                 return checkedShader(S::createFromStrings(vertex, fragment, name), name);
             }),
             "vertex"_a, "fragment"_a, "name"_a = "shader")
        .def_static(
            "from_files",
            [](const std::filesystem::path &vertex, const std::filesystem::path &fragment, const std::string &name,
               bool watch) {
                requireOpenGL("ShaderMaterial");
                return checkedShader(S::createFromFiles(vertex.string(), fragment.string(), name, watch), name);
            },
            "vertex"_a, "fragment"_a, "name"_a = "shader", nb::kw_only(), "watch"_a = false,
            "Load the shaders from files; watch=True compiles them again when they change.")
        .def("set_uniform", &setUniform, "name"_a, "value"_a)
        .def(
            "set_texture",
            [](S &self, const std::string &name, std::shared_ptr<ivf::Texture> texture, int unit) {
                self.setTexture(name, texture, unit);
            },
            "name"_a, "texture"_a, "unit"_a = 0);

    using G = ivf::GlowMaterial;
    const auto glowFields = std::make_tuple(IVFPY_FIELD(G, "color", color, setColor),
                                            IVFPY_FIELD(G, "brightness", brightness, setBrightness),
                                            IVFPY_FIELD(G, "falloff", falloff, setFalloff));
    nb::class_<G, S> glow(m, "GlowMaterial", "Light added to what is behind: halos, beams, sparks.");
    defConstructor(
        glow,
        [] {
            requireOpenGL("GlowMaterial");
            return G::create();
        },
        glowFields);
    defProperties(glow, glowFields);

    using K = ivf::GradientSkyMaterial;
    const auto skyFields = std::make_tuple(
        IVFPY_FIELD(K, "zenith_color", zenithColor, setZenithColor),
        IVFPY_FIELD(K, "horizon_color", horizonColor, setHorizonColor),
        IVFPY_FIELD(K, "ground_color", groundColor, setGroundColor),
        IVFPY_FIELD(K, "gradient_exponent", gradientExponent, setGradientExponent),
        IVFPY_FIELD(K, "glow_color", glowColor, setGlowColor),
        IVFPY_FIELD(K, "glow_sharpness", glowSharpness, setGlowSharpness),
        IVFPY_FIELD(K, "star_intensity", starIntensity, setStarIntensity));
    nb::class_<K, S> sky(m, "GradientSkyMaterial", "A gradient sky for a large sphere around the scene.");
    defConstructor(
        sky,
        [] {
            requireOpenGL("GradientSkyMaterial");
            return K::create();
        },
        skyFields);
    defProperties(sky, skyFields);
}
