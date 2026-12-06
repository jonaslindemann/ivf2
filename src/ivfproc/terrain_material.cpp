#include <ivfproc/terrain_material.h>

#include <ivf/render_context.h>
#include <ivf/shader_manager.h>
#include <ivf/shadow_shaders.h>
#include <ivf/uniform_blocks.h>

using namespace ivfproc;

namespace {

constexpr const char *ProgramName = "ivfproc_terrain";

const char *TerrainVertex = R"(#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec4 aColor;
layout (location = 3) in vec3 aNormal;
uniform mat4 model;
)" IVF_CAMERA_BLOCK_GLSL R"(
out vec3 fragPos;
out vec3 fragNormal;
out float wetness;
void main()
{
    vec4 world = model * vec4(aPos, 1.0);
    fragPos = world.xyz;
    fragNormal = mat3(transpose(inverse(model))) * aNormal;
    wetness = aColor.r;
    gl_Position = viewProjection * world;
}
)";

const char *TerrainFragmentHead = R"(#version 330 core
in vec3 fragPos;
in vec3 fragNormal;
in float wetness;
out vec4 fragColor;
)" IVF_CAMERA_BLOCK_GLSL IVF_LIGHTS_BLOCK_GLSL R"(
uniform vec3 sandColor;
uniform vec3 grassColor;
uniform vec3 rockColor;
uniform vec3 snowColor;
uniform vec3 wetColor;
uniform vec3 skyAmbient;
uniform float waterLevel;
uniform float sandBand;
uniform float snowLine;
uniform float rockSlope;
uniform float detailScale;
uniform float detailStrength;
uniform float wetStrength;
uniform bool useWetness;
)";

const char *TerrainFragmentMain = R"(
void main()
{
    vec3 n = normalize(fragNormal);
    float slope = 1.0 - n.y;

    // Noise breaks up the layers' edges and varies their colour
    float detail = ivfFbm(fragPos * detailScale, IVF_NOISE_SIMPLEX, 3, 1.0, 2.0, 0.5);
    float patches = ivfFbm(fragPos * detailScale * 0.12, IVF_NOISE_SIMPLEX, 2, 1.0, 2.0, 0.5);
    float h = fragPos.y + detail * detailStrength;

    vec3 albedo = sandColor * (0.92 + 0.12 * detail);
    float grass = smoothstep(waterLevel + sandBand, waterLevel + sandBand + 0.6 * detailStrength + 0.2, h);
    albedo = mix(albedo, grassColor * (0.8 + 0.25 * patches + 0.1 * detail), grass);
    float rock = smoothstep(rockSlope - 0.05, rockSlope + 0.05, slope + 0.06 * detail);
    albedo = mix(albedo, rockColor * (0.85 + 0.25 * detail), rock);
    float snow = smoothstep(snowLine - 0.5, snowLine + 0.5, h) * (1.0 - smoothstep(0.3, 0.55, slope + 0.1 * detail));
    albedo = mix(albedo, snowColor, snow);
    if (useWetness)
        albedo = mix(albedo, wetColor, smoothstep(0.2, 0.75, wetness) * wetStrength * (1.0 - snow) * (1.0 - rock * 0.5));
    // Under water: darker and greener
    float under = smoothstep(waterLevel, waterLevel - 1.0, fragPos.y);
    albedo = mix(albedo, albedo * vec3(0.45, 0.55, 0.5), under);

    vec3 color = albedo * skyAmbient * (0.6 + 0.4 * n.y);
    for (int i = 0; i < dirLightCount; i++)
    {
        if (!dirLights[i].enabled)
            continue;
        vec3 l = normalize(-dirLights[i].direction);
        float diffuse = max(dot(n, l), 0.0);
        float shadow = ivfShadowFactor(dirLights[i].shadowIndex, fragPos, n, l);
        color += dirLights[i].ambientColor * albedo +
                 (1.0 - shadow * dirLights[i].shadowStrength) * dirLights[i].diffuseColor * diffuse * albedo;
    }
    for (int i = 0; i < pointLightCount; i++)
    {
        if (!pointLights[i].enabled)
            continue;
        vec3 toLight = pointLights[i].position - fragPos;
        float distance = length(toLight);
        vec3 l = toLight / max(distance, 1e-4);
        float attenuation = 1.0 / (pointLights[i].constant + pointLights[i].linear * distance +
                                   pointLights[i].quadratic * distance * distance);
        float shadow = ivfShadowFactor(pointLights[i].shadowIndex, fragPos, n, l);
        color += attenuation * (pointLights[i].ambientColor * albedo +
                                (1.0 - shadow * pointLights[i].shadowStrength) * pointLights[i].diffuseColor *
                                    max(dot(n, l), 0.0) * albedo);
    }
    fragColor = vec4(color, 1.0);
}
)";

} // namespace

TerrainMaterial::TerrainMaterial() = default;

std::string TerrainMaterial::vertexShaderSource()
{
    return TerrainVertex;
}

std::string TerrainMaterial::fragmentShaderSource()
{
    return std::string(TerrainFragmentHead) + ivf::shadow_glsl + noise_glsl + TerrainFragmentMain;
}

std::shared_ptr<TerrainMaterial> TerrainMaterial::create(std::uint32_t noiseSeed)
{
    auto shaders = ivf::RenderContext::currentOrFallback()->shaders();
    auto program = shaders->program(ProgramName);
    if (!program)
    {
        auto result =
            shaders->compileProgramFromStrings(vertexShaderSource(), fragmentShaderSource(), ProgramName, false);
        if (!result)
            return nullptr; // logged
        program = *result;
    }
    auto material = std::make_shared<TerrainMaterial>();
    material->setProgram(program);
    material->m_noise = NoiseTexture::create(Noise(noiseSeed));
    material->m_noise->apply(*material);

    // Defaults for a terrain about 0 to 30 units high
    material->setSandColor({0.76f, 0.69f, 0.52f});
    material->setGrassColor({0.27f, 0.42f, 0.17f});
    material->setRockColor({0.45f, 0.41f, 0.37f});
    material->setSnowColor({0.93f, 0.94f, 0.97f});
    material->setWetColor({0.16f, 0.24f, 0.13f});
    material->setSkyAmbient({0.36f, 0.4f, 0.46f});
    material->setWaterLevel(0.0f);
    material->setSandBand(0.8f);
    material->setSnowLine(22.0f);
    material->setRockSlope(0.25f);
    material->setDetailScale(0.35f);
    material->setDetailStrength(1.0f);
    material->setUseWetness(false);
    material->setWetStrength(0.8f);
    return material;
}

void TerrainMaterial::setWaterLevel(float height)
{
    setUniform("waterLevel", height);
}

void TerrainMaterial::setSandBand(float height)
{
    setUniform("sandBand", height);
}

void TerrainMaterial::setSnowLine(float height)
{
    setUniform("snowLine", height);
}

void TerrainMaterial::setRockSlope(float slope)
{
    setUniform("rockSlope", slope);
}

void TerrainMaterial::setDetailScale(float scale)
{
    setUniform("detailScale", scale);
}

void TerrainMaterial::setDetailStrength(float height)
{
    setUniform("detailStrength", height);
}

void TerrainMaterial::setUseWetness(bool use)
{
    setUniform("useWetness", use);
}

void TerrainMaterial::setWetStrength(float strength)
{
    setUniform("wetStrength", strength);
}

void TerrainMaterial::setSkyAmbient(glm::vec3 color)
{
    setUniform("skyAmbient", color);
}

void TerrainMaterial::setSandColor(glm::vec3 color)
{
    setUniform("sandColor", color);
}

void TerrainMaterial::setGrassColor(glm::vec3 color)
{
    setUniform("grassColor", color);
}

void TerrainMaterial::setRockColor(glm::vec3 color)
{
    setUniform("rockColor", color);
}

void TerrainMaterial::setSnowColor(glm::vec3 color)
{
    setUniform("snowColor", color);
}

void TerrainMaterial::setWetColor(glm::vec3 color)
{
    setUniform("wetColor", color);
}
