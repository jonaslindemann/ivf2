/**
 * @file proc_noise1.cpp
 * @brief Seeded noise from ivfproc: a displaced sphere, a terrain and the same noise on the GPU.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc (phase 1 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - ivfproc::Noise: Perlin, simplex, value and Worley noise with fBm, ridged, billow and
 *    turbulence sums and domain warping, all deterministic for a seed
 *  - ivfproc::ProceduralNode: geometry generated on a worker thread whenever a slider moves
 *  - ivfproc::displace() and vertex colours on an icosphere and on a height-mapped grid
 *  - noise_glsl: the same noise in a fragment shader; the two squares at the back show it
 *    computed on the CPU (a texture) and on the GPU, and should look the same
 */

#include <imgui.h>
#include <ivf/config.h>
#include <ivf/geometry_builders.h>
#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivf/shader_material.h>
#include <ivf/uniform_blocks.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <vector>

using namespace ivf;
using namespace ivfui;

namespace {

// Settings of the noise, copied into each generation job
struct NoiseSettings {
    int type{static_cast<int>(ivfproc::NoiseType::Simplex)};
    int shape{0}; // 0 fBm, 1 ridged, 2 billow, 3 turbulence
    int octaves{5};
    float frequency{1.2f};
    float lacunarity{2.0f};
    float gain{0.5f};
    float warp{0.0f};
    float amplitude{0.3f};
    int seed{2026};
    int detail{5}; // sphere subdivisions; the terrain has 32 * detail cells per side

    [[nodiscard]] ivfproc::FractalSettings fractal() const
    {
        return {static_cast<ivfproc::NoiseType>(type), octaves, frequency, lacunarity, gain};
    }

    // The noise at p, in about [-1, 1] (ridged and turbulence moved from [0, 1])
    [[nodiscard]] float at(const ivfproc::Noise &noise, glm::vec3 p) const
    {
        const auto f = fractal();
        if (warp > 0.0f)
            p = noise.warp(p, warp, f);
        switch (shape)
        {
        case 1:
            return noise.ridged(p, f) * 2.0f - 1.0f;
        case 2:
            return noise.billow(p, f);
        case 3:
            return noise.turbulence(p, f) * 2.0f - 1.0f;
        default:
            return noise.fbm(p, f);
        }
    }
};

const char *ShapeNames[] = {"fBm", "Ridged", "Billow", "Turbulence"};

// Colour ramp for heights in [-1, 1]: deep water, sand, grass, rock, snow
glm::vec4 heightColor(float h)
{
    struct Stop {
        float at;
        glm::vec3 color;
    };
    static const Stop stops[] = {{-1.0f, {0.05f, 0.12f, 0.35f}}, {-0.15f, {0.15f, 0.35f, 0.6f}},
                                 {-0.05f, {0.8f, 0.72f, 0.5f}},  {0.1f, {0.25f, 0.55f, 0.2f}},
                                 {0.45f, {0.42f, 0.36f, 0.3f}},  {0.7f, {0.95f, 0.95f, 0.97f}}};
    if (h <= stops[0].at)
        return glm::vec4(stops[0].color, 1.0f);
    for (std::size_t i = 1; i < std::size(stops); ++i)
        if (h <= stops[i].at)
        {
            const float t = (h - stops[i - 1].at) / (stops[i].at - stops[i - 1].at);
            return glm::vec4(glm::mix(stops[i - 1].color, stops[i].color, t), 1.0f);
        }
    return glm::vec4(stops[std::size(stops) - 1].color, 1.0f);
}

// A square in the XY plane facing +Z; texture v = 0 at the top
std::shared_ptr<MeshNode> makeSquare(float size)
{
    MeshData data;
    const float h = size * 0.5f;
    data.positions = {{-h, h, 0.0f}, {h, h, 0.0f}, {h, -h, 0.0f}, {-h, -h, 0.0f}};
    data.normals.assign(4, {0.0f, 0.0f, 1.0f});
    data.texCoords = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    data.indices = {{3, 2, 1}, {3, 1, 0}};
    auto node = MeshNode::create();
    node->createFromMeshData(data);
    return node;
}

// The squares sample the noise over this extent of the (x, z) plane
constexpr float PatchExtent = 4.0f;
constexpr int PatchPixels = 192;

const char *GpuVertexShader = R"(#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 2) in vec2 aTex;
uniform mat4 model;
)" IVF_CAMERA_BLOCK_GLSL R"(
out vec2 texCoord;
void main()
{
    texCoord = aTex;
    gl_Position = projection * view * model * vec4(aPos, 1.0);
}
)";

const char *GpuFragmentHead = R"(#version 330 core
in vec2 texCoord;
out vec4 fragColor;
uniform int noiseType;
uniform int shape;
uniform int octaves;
uniform float frequency;
uniform float lacunarity;
uniform float gain;
uniform float warp;
uniform float extent;
)";

const char *GpuFragmentMain = R"(
float noiseAt(vec3 p)
{
    if (warp > 0.0)
        p = ivfWarp(p, warp, noiseType, octaves, frequency, lacunarity, gain);
    if (shape == 1)
        return ivfRidged(p, noiseType, octaves, frequency, lacunarity, gain) * 2.0 - 1.0;
    if (shape == 2)
        return ivfBillow(p, noiseType, octaves, frequency, lacunarity, gain);
    if (shape == 3)
        return ivfTurbulence(p, noiseType, octaves, frequency, lacunarity, gain) * 2.0 - 1.0;
    return ivfFbm(p, noiseType, octaves, frequency, lacunarity, gain);
}

void main()
{
    vec3 p = vec3(texCoord.x * extent, 0.0, texCoord.y * extent);
    float v = clamp(0.5 + 0.5 * noiseAt(p), 0.0, 1.0);
    fragColor = vec4(v, v, v, 1.0);
}
)";

} // namespace

class NoiseWindow : public GLFWSceneWindow {
private:
    NoiseSettings m_settings;
    ivfproc::ProceduralNodePtr m_sphere;
    ivfproc::ProceduralNodePtr m_terrain;
    std::shared_ptr<MeshNode> m_cpuSquare;
    std::shared_ptr<MeshNode> m_gpuSquare;
    TexturePtr m_cpuTexture;
    ShaderMaterialPtr m_gpuMaterial;
    ivfproc::NoiseTexturePtr m_noiseTable;
    std::future<std::vector<unsigned char>> m_pixels;
    bool m_unattended{false};

public:
    NoiseWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<NoiseWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<NoiseWindow>(w, h, title);
    }

    int onSetup() override
    {
        const char *exitAfter = std::getenv("IVF2_EXIT_AFTER_FRAMES");
        m_unattended = exitAfter != nullptr && exitAfter[0] != '\0';

        // IVF2_NOISE_SETTINGS=type,sum,warp (screenshots and tests): e.g. 3,1,0.5
        if (const char *preset = std::getenv("IVF2_NOISE_SETTINGS"); preset != nullptr && preset[0] != '\0')
        {
            int type = m_settings.type, shape = m_settings.shape;
            float warp = m_settings.warp;
            if (std::sscanf(preset, "%d,%d,%f", &type, &shape, &warp) >= 1)
            {
                m_settings.type = std::clamp(type, 0, ivfproc::NoiseTypeCount - 1);
                m_settings.shape = std::clamp(shape, 0, 3);
                m_settings.warp = std::clamp(warp, 0.0f, 2.0f);
            }
        }

        auto lights = renderContext()->lights();
        lights->clearLights();
        auto sun = lights->addDirectionalLight();
        sun->setDirection({-0.5f, -1.0f, -0.6f});
        sun->setDiffuseColor(glm::vec3(0.9f, 0.88f, 0.82f));
        sun->setAmbientColor(glm::vec3(0.35f));
        sun->setSpecularColor(glm::vec3(0.2f));
        sun->setEnabled(true);
        lights->apply();

        // Vertex colours show the noise value
        auto colored = Material::create();
        colored->setUseVertexColor(true);
        colored->setShininess(24.0f);
        colored->setSpecularColor({0.15f, 0.15f, 0.15f, 1.0f});

        m_sphere = ivfproc::ProceduralNode::create();
        m_sphere->setPos({-1.0f, 1.4f, 0.0f});
        m_sphere->setMaterial(colored);
        add(m_sphere);

        m_terrain = ivfproc::ProceduralNode::create();
        m_terrain->setPos({3.8f, 0.2f, 0.4f});
        m_terrain->setMaterial(colored);
        add(m_terrain);

        // The same noise twice: computed on the CPU (a texture) and in a fragment shader
        m_cpuTexture = Texture::create();
        m_cpuTexture->setMinFilter(GL_LINEAR);
        m_cpuSquare = makeSquare(2.6f);
        m_cpuSquare->setPos({0.05f, 3.9f, -2.5f});
        m_cpuSquare->setTexture(m_cpuTexture);
        m_cpuSquare->setMaterial(Material::create());
        add(m_cpuSquare);

        m_gpuMaterial = ShaderMaterial::createFromStrings(
            GpuVertexShader, std::string(GpuFragmentHead) + ivfproc::noise_glsl + GpuFragmentMain, "proc_noise1");
        if (!m_gpuMaterial)
            return -1; // the compile error is logged
        m_noiseTable = ivfproc::NoiseTexture::create(ivfproc::Noise(static_cast<std::uint32_t>(m_settings.seed)));
        m_noiseTable->apply(*m_gpuMaterial);
        m_gpuSquare = makeSquare(2.6f);
        m_gpuSquare->setPos({2.95f, 3.9f, -2.5f});
        m_gpuSquare->setMaterial(m_gpuMaterial);
        add(m_gpuSquare);

#if IVF2_HAS_FREETYPE
        for (auto [label, x] : {std::pair{"CPU", 0.05f}, std::pair{"GPU", 2.95f}})
        {
            auto text = TextNode::create();
            text->setText(label);
            text->setSize(0.3f);
            text->setAlignX(TextAlignX::Center);
            text->setColor({0.9f, 0.9f, 0.9f});
            text->setPos({x, 5.4f, -2.5f});
            add(text);
        }
#endif

        rebuild();

        setClearColor({0.07f, 0.08f, 0.1f, 1.0f});
        cameraManipulator()->setCameraPosition({0.9f, 4.0f, 11.0f});
        cameraManipulator()->setCameraTarget({0.9f, 2.0f, 0.0f});
        return 0;
    }

    // New geometry and a new CPU texture from the current settings
    void rebuild()
    {
        const NoiseSettings s = m_settings; // copied into the jobs: they run on other threads

        m_sphere->generate([s] {
            const ivfproc::Noise noise(static_cast<std::uint32_t>(s.seed));
            MeshData mesh = geometry::icoSphere(1.2, s.detail);
            mesh.colors.resize(mesh.positions.size());
            for (std::size_t i = 0; i < mesh.positions.size(); ++i)
            {
                const glm::vec3 p = mesh.positions[i];
                const float h = s.at(noise, p);
                mesh.positions[i] += mesh.normals[i] * (h * s.amplitude);
                mesh.colors[i] = heightColor(h);
            }
            ivfproc::computeNormals(mesh);
            return mesh;
        });

        m_terrain->generate([s] {
            const ivfproc::Noise noise(static_cast<std::uint32_t>(s.seed));
            const int cells = 32 * s.detail;
            MeshData mesh = geometry::plane(2.2, 2.2, cells, cells);
            mesh.colors.resize(mesh.positions.size());
            for (std::size_t i = 0; i < mesh.positions.size(); ++i)
            {
                glm::vec3 &p = mesh.positions[i];
                // Broader features than on the sphere: half the frequency
                const float h = s.at(noise, glm::vec3(p.x, 0.0f, p.z) * 0.5f);
                p.y = std::max(h, -0.15f) * s.amplitude * 1.6f; // water stays flat
                mesh.colors[i] = heightColor(h);
            }
            ivfproc::computeNormals(mesh);
            return mesh;
        });

        // The CPU square: the noise over the same extent the shader samples
        auto job = [s] {
            const ivfproc::Noise noise(static_cast<std::uint32_t>(s.seed));
            std::vector<unsigned char> pixels(PatchPixels * PatchPixels);
            for (int j = 0; j < PatchPixels; ++j)
                for (int i = 0; i < PatchPixels; ++i)
                {
                    const float u = (static_cast<float>(i) + 0.5f) / PatchPixels;
                    const float v = (static_cast<float>(j) + 0.5f) / PatchPixels;
                    const float n = s.at(noise, glm::vec3(u * PatchExtent, 0.0f, v * PatchExtent));
                    pixels[static_cast<std::size_t>(j * PatchPixels + i)] =
                        static_cast<unsigned char>(std::clamp(0.5f + 0.5f * n, 0.0f, 1.0f) * 255.0f + 0.5f);
                }
            return pixels;
        };
#if defined(__EMSCRIPTEN__)
        const auto policy = std::launch::deferred; // no threads in the browser
#else
        const auto policy = m_unattended ? std::launch::deferred : std::launch::async;
#endif
        m_pixels = std::async(policy, job);
        if (policy == std::launch::deferred)
            uploadPixels();

        m_noiseTable->setNoise(ivfproc::Noise(static_cast<std::uint32_t>(s.seed)));
        m_noiseTable->apply(*m_gpuMaterial);
    }

    void uploadPixels()
    {
        // Grey as RGB, so the texture shows as grey in the stock shader
        const auto grey = m_pixels.get();
        std::vector<unsigned char> rgb(grey.size() * 3);
        for (std::size_t i = 0; i < grey.size(); ++i)
            rgb[i * 3] = rgb[i * 3 + 1] = rgb[i * 3 + 2] = grey[i];
        m_cpuTexture->setImage(PatchPixels, PatchPixels, 3, rgb.data(), "proc_noise1 CPU noise");
    }

    void onUpdate() override
    {
        if (m_pixels.valid() && m_pixels.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            uploadPixels();

        m_gpuMaterial->setUniform("noiseType", m_settings.type);
        m_gpuMaterial->setUniform("shape", m_settings.shape);
        m_gpuMaterial->setUniform("octaves", m_settings.octaves);
        m_gpuMaterial->setUniform("frequency", m_settings.frequency);
        m_gpuMaterial->setUniform("lacunarity", m_settings.lacunarity);
        m_gpuMaterial->setUniform("gain", m_settings.gain);
        m_gpuMaterial->setUniform("warp", m_settings.warp);
        m_gpuMaterial->setUniform("extent", PatchExtent);
    }

    void onDrawUi() override
    {
        placeNextWindow(PanelPlacement::TopLeft);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 17.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Noise");
        bool changed = false;
        const char *types[ivfproc::NoiseTypeCount];
        for (int i = 0; i < ivfproc::NoiseTypeCount; ++i)
            types[i] = ivfproc::noiseTypeName(static_cast<ivfproc::NoiseType>(i));
        changed |= ImGui::Combo("Noise", &m_settings.type, types, ivfproc::NoiseTypeCount);
        changed |= ImGui::Combo("Sum", &m_settings.shape, ShapeNames, 4);
        changed |= ImGui::SliderInt("Octaves", &m_settings.octaves, 1, 8);
        changed |= ImGui::SliderFloat("Frequency", &m_settings.frequency, 0.2f, 4.0f);
        changed |= ImGui::SliderFloat("Lacunarity", &m_settings.lacunarity, 1.5f, 3.0f);
        changed |= ImGui::SliderFloat("Gain", &m_settings.gain, 0.2f, 0.8f);
        changed |= ImGui::SliderFloat("Warp", &m_settings.warp, 0.0f, 2.0f);
        changed |= ImGui::SliderFloat("Amplitude", &m_settings.amplitude, 0.0f, 0.8f);
        changed |= ImGui::InputInt("Seed", &m_settings.seed);
        ImGui::SameLine();
        if (ImGui::Button("New"))
        {
            m_settings.seed = static_cast<int>(ivfproc::hash32(static_cast<std::uint32_t>(m_settings.seed)) & 0xffff);
            changed = true;
        }
        changed |= ImGui::SliderInt("Detail", &m_settings.detail, 2, 6);
        if (changed)
            rebuild();

        ImGui::Separator();
        const auto &sphere = m_sphere->stats();
        const auto &terrain = m_terrain->stats();
        ImGui::Text("Sphere: %zu triangles, %.0f ms", sphere.triangles, sphere.milliseconds);
        ImGui::Text("Terrain: %zu triangles, %.0f ms", terrain.triangles, terrain.milliseconds);
        if (m_sphere->building() || m_terrain->building())
            ImGui::TextDisabled("Building...");
        ImGui::TextWrapped("The squares at the back: the same noise computed on the CPU (left) and "
                           "in a shader (right).");
        ImGui::End();
    }
};

int main()
{
    auto app = GLFWApplication::create();
    app->hint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    app->hint(GLFW_CONTEXT_VERSION_MINOR, 3);
    app->hint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    app->hint(GLFW_SAMPLES, 4);

    auto win = NoiseWindow::create(1280, 720, "Procedural noise");
    app->addWindow(win);
    return app->loop();
}
