#include <ivfproc/mesh_ops.h>
#include <ivfproc/sdf_preview.h>

#include <ivf/geometry_builders.h>
#include <ivf/gl.h>
#include <ivf/uniform_blocks.h>

#include <atomic>
#include <glm/gtc/matrix_transform.hpp>

using namespace ivfproc;

namespace {

const char *PreviewVertex = R"(#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 model;
)" IVF_CAMERA_BLOCK_GLSL R"(
out vec3 objectPos;
flat out vec3 rayOrigin;
void main()
{
    objectPos = aPos;
    rayOrigin = (inverse(model) * vec4(viewPos, 1.0)).xyz;
    gl_Position = viewProjection * model * vec4(aPos, 1.0);
}
)";

const char *PreviewFragmentHead = R"(#version 330 core
in vec3 objectPos;
flat in vec3 rayOrigin;
out vec4 fragColor;
uniform mat4 model;
)" IVF_CAMERA_BLOCK_GLSL R"(
uniform vec3 boundsMin;
uniform vec3 boundsMax;
uniform vec3 surfaceColor;
uniform vec3 lightDir;
uniform int maxSteps;
uniform float stepScale;
)";

const char *PreviewFragmentMain = R"(
vec3 sdfNormal(vec3 p, float h)
{
    // Tetrahedron of four samples
    vec2 k = vec2(1.0, -1.0);
    return normalize(k.xyy * ivfSdf(p + k.xyy * h) + k.yyx * ivfSdf(p + k.yyx * h) +
                     k.yxy * ivfSdf(p + k.yxy * h) + k.xxx * ivfSdf(p + k.xxx * h));
}

void main()
{
    vec3 ro = rayOrigin;
    vec3 rd = normalize(objectPos - ro);

    // The ray's part inside the bounds
    vec3 inv = 1.0 / rd;
    vec3 t0 = (boundsMin - ro) * inv, t1 = (boundsMax - ro) * inv;
    vec3 tmin = min(t0, t1), tmax = max(t0, t1);
    float tNear = max(max(tmin.x, tmin.y), max(tmin.z, 0.0));
    float tFar = min(min(tmax.x, tmax.y), tmax.z);
    if (tNear > tFar)
        discard;

    float t = tNear;
    float size = length(boundsMax - boundsMin);
    float eps = 1e-4 * size;
    bool hit = false;
    for (int i = 0; i < 512; ++i)
    {
        if (i >= maxSteps)
            break;
        float d = ivfSdf(ro + rd * t);
        if (d < eps * max(1.0, t))
        {
            hit = true;
            break;
        }
        t += d * stepScale;
        if (t > tFar)
            break;
    }
    if (!hit)
        discard;

    vec3 p = ro + rd * t;
    vec3 n = sdfNormal(p, 5e-4 * size);
    vec3 l = normalize(lightDir);
    vec3 v = -rd;
    float key = max(dot(n, l), 0.0);
    float fill = max(dot(n, normalize(vec3(-l.x, 0.3, -l.z))), 0.0) * 0.25;
    float rim = pow(1.0 - max(dot(n, v), 0.0), 3.0) * 0.15;
    float spec = pow(max(dot(n, normalize(l + v)), 0.0), 48.0) * 0.35;
    vec3 color = surfaceColor * (0.18 + 0.8 * key + fill) + vec3(spec + rim);
    fragColor = vec4(color, 1.0);

    vec4 clip = viewProjection * model * vec4(p, 1.0);
    gl_FragDepth = clamp(clip.z / clip.w * 0.5 + 0.5, 0.0, 1.0);
}
)";

std::string uniqueProgramName()
{
    static std::atomic<int> counter{0};
    return "ivfproc_sdf_preview_" + std::to_string(counter++);
}

} // namespace

SdfPreview::SdfPreview() : m_programName(uniqueProgramName())
{
    setCastShadows(false); // the box is not the shape
}

std::shared_ptr<SdfPreview> SdfPreview::create()
{
    return std::make_shared<SdfPreview>();
}

ivf::Result<void> SdfPreview::setSdf(const Sdf &sdf)
{
    if (!sdf.valid())
        return ivf::makeError(ivf::ErrorCode::InvalidArgument, "SdfPreview: empty shape", "ivfproc");
    if (sdf.unbounded())
        return ivf::makeError(ivf::ErrorCode::InvalidArgument,
                              "SdfPreview: the shape repeats infinitely (intersect it with a box)", "ivfproc");

    auto material =
        ivf::ShaderMaterial::createFromStrings(vertexShaderSource(), fragmentShaderSource(sdf), m_programName);
    if (!material)
        return ivf::makeError(ivf::ErrorCode::CompileFailed, "SdfPreview: the shape's shader did not compile",
                              "ivfproc");
    m_material = material;
    m_sdf = sdf;

    if (sdf.usesNoise())
    {
        const Noise noise(sdf.noiseSeed());
        if (!m_noise)
            m_noise = NoiseTexture::create(noise);
        else
            m_noise->setNoise(noise);
        m_noise->apply(*m_material);
    }

    // The bounding box (slightly larger) as the geometry the fragments come from
    Bounds b = sdf.bounds();
    const glm::vec3 pad = 0.02f * glm::max(b.size(), glm::vec3(1e-3f));
    b.min -= pad;
    b.max += pad;
    ivf::MeshData box = ivf::geometry::box(glm::dvec3(0.5 * glm::dvec3(b.size())), glm::ivec3(1));
    transform(box, glm::translate(glm::mat4(1.0f), b.center()));
    createFromMeshData(box);
    setMaterial(m_material);
    m_material->setUniform("boundsMin", b.min);
    m_material->setUniform("boundsMax", b.max);
    updateUniforms();
    return {};
}

std::string SdfPreview::vertexShaderSource()
{
    return PreviewVertex;
}

std::string SdfPreview::fragmentShaderSource(const Sdf &sdf)
{
    std::string fragment = PreviewFragmentHead;
    if (sdf.usesNoise())
        fragment += noise_glsl;
    fragment += sdf.glsl("ivfSdf");
    fragment += PreviewFragmentMain;
    return fragment;
}

void SdfPreview::setColor(glm::vec3 color)
{
    m_color = color;
    updateUniforms();
}

void SdfPreview::setMaxSteps(int steps)
{
    m_maxSteps = std::clamp(steps, 8, 512);
    updateUniforms();
}

void SdfPreview::setStepScale(float scale)
{
    m_stepScale = std::clamp(scale, 0.05f, 1.0f);
    updateUniforms();
}

void SdfPreview::setLightDirection(glm::vec3 direction)
{
    m_light = direction;
    updateUniforms();
}

void SdfPreview::updateUniforms()
{
    if (!m_material)
        return;
    m_material->setUniform("surfaceColor", m_color);
    m_material->setUniform("lightDir", m_light);
    m_material->setUniform("maxSteps", m_maxSteps);
    m_material->setUniform("stepScale", m_stepScale);
}

void SdfPreview::doPreDraw()
{
    // The back faces of the box: the preview works with the camera inside it, too
    GLboolean cull = GL_FALSE;
    glGetBooleanv(GL_CULL_FACE, &cull);
    GLint mode = GL_BACK;
    glGetIntegerv(GL_CULL_FACE_MODE, &mode);
    m_cullWas = cull ? 1 : 0;
    m_cullModeWas = mode;
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    MeshNode::doPreDraw();
}

void SdfPreview::doPostDraw()
{
    MeshNode::doPostDraw();
    glCullFace(static_cast<GLenum>(m_cullModeWas));
    if (!m_cullWas)
        glDisable(GL_CULL_FACE);
}
