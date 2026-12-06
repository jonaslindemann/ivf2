#include <ivfproc/assets.h>
#include <ivfproc/mesh_ops.h>
#include <ivfproc/noise.h>
#include <ivfproc/random.h>
#include <ivfproc/sdf.h>

#include <ivf/geometry_builders.h>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace ivfproc;

ivf::MeshData ivfproc::rock(std::uint32_t seed, const RockSettings &s)
{
    Random rng(seed, 0x726f636bULL); // stream "rock"
    const Noise noise(hash32(seed));
    ivf::MeshData mesh = ivf::geometry::icoSphere(0.5, std::clamp(s.detail, 0, 5));

    // Random proportions, then noise along the normals: a lumpy stone
    const glm::vec3 stretch(rng.uniform(0.8f, 1.25f), 1.0f - s.flatness * rng.uniform(0.4f, 1.0f),
                            rng.uniform(0.8f, 1.25f));
    const FractalSettings shape{NoiseType::Simplex, 3, 1.6f, 2.1f, 0.5f};
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
    {
        const glm::vec3 p = mesh.positions[i];
        const float bump = noise.fbm(p * 2.0f + glm::vec3(static_cast<float>(seed % 97)), shape);
        mesh.positions[i] = (p + mesh.normals[i] * (bump * s.roughness * 0.5f)) * stretch;
    }

    // A flat base: what lies below a cut plane is pressed onto it; then the base sits at y = 0
    float lowest = 1e9f;
    for (const auto &p : mesh.positions)
        lowest = std::min(lowest, p.y);
    const float cut = lowest + (0.5f * stretch.y - lowest) * s.flatness * 0.5f;
    for (auto &p : mesh.positions)
        p.y = std::max(p.y, cut) - cut;

    transform(mesh, glm::mat4(glm::mat3(s.size)));
    if (s.faceted)
    {
        // Every face its own vertices: computeNormals() with a small crease angle splits them
        computeNormals(mesh, 25.0f);
    }
    else
        computeNormals(mesh);
    projectBox(mesh, 1.0f);
    return mesh;
}

ivf::MeshData ivfproc::grassTuft(std::uint32_t seed, const GrassSettings &s)
{
    Random rng(seed, 0x67726173ULL); // stream "gras"
    ivf::MeshData mesh;
    const int segments = std::max(s.segments, 1);
    for (int b = 0; b < std::max(s.blades, 1); ++b)
    {
        const glm::vec2 base = rng.inDisk() * s.spread;
        const float height = s.height * rng.uniform(0.55f, 1.0f);
        const float facing = rng.uniform(0.0f, 2.0f * std::numbers::pi_v<float>);
        // Blades lean outwards from the tuft's centre and in a random direction
        const float leanAngle = std::atan2(base.y, base.x) + rng.uniform(-0.6f, 0.6f);
        const glm::vec3 lean(std::cos(leanAngle), 0.0f, std::sin(leanAngle));
        const float bend = s.bend * rng.uniform(0.5f, 1.3f);
        const glm::vec3 side(std::cos(facing), 0.0f, std::sin(facing));
        const float shade = rng.uniform(0.85f, 1.1f);

        const auto first = static_cast<std::uint32_t>(mesh.positions.size());
        for (int k = 0; k <= segments; ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(segments);
            // A quadratic curve: straight up at the base, bending over towards the tip
            const glm::vec3 centre =
                glm::vec3(base.x, 0.0f, base.y) + glm::vec3(0.0f, height * t, 0.0f) + lean * (bend * height * t * t);
            const float halfWidth = 0.5f * s.width * (1.0f - t * 0.92f);
            const glm::vec3 tangent = glm::normalize(glm::vec3(0.0f, height, 0.0f) + lean * (2.0f * bend * height * t));
            glm::vec3 normal = glm::normalize(glm::cross(side, tangent));
            // Mostly upwards normals: blades are lit like the ground they grow from
            normal = glm::normalize(glm::mix(normal, glm::vec3(0.0f, 1.0f, 0.0f), 0.6f));
            const glm::vec4 color(glm::mix(glm::vec3(0.2f, 0.32f, 0.1f), glm::vec3(0.62f, 0.78f, 0.32f), t) * shade,
                                  1.0f);
            for (float sgn : {-1.0f, 1.0f})
            {
                mesh.positions.push_back(centre + side * (sgn * halfWidth));
                mesh.normals.push_back(normal);
                mesh.texCoords.emplace_back(0.5f + 0.5f * sgn, 1.0f - t);
                mesh.colors.push_back(color);
            }
        }
        for (int k = 0; k < segments; ++k)
        {
            const std::uint32_t a = first + static_cast<std::uint32_t>(2 * k);
            mesh.indices.emplace_back(a, a + 1, a + 3);
            mesh.indices.emplace_back(a, a + 3, a + 2);
        }
    }
    return mesh;
}

ivf::MeshData ivfproc::bush(std::uint32_t seed, const BushSettings &s)
{
    Random rng(seed, 0x62757368ULL); // stream "bush"
    // Blobs on a dome, blended smoothly, with leafy noise
    Sdf shape = Sdf::sphere(s.radius * 0.6f).translated({0.0f, s.radius * 0.55f, 0.0f});
    for (int i = 0; i < std::max(s.lobes, 1); ++i)
    {
        glm::vec3 d = rng.onSphere();
        d.y = std::abs(d.y) * 0.8f + 0.2f;
        const float r = s.radius * rng.uniform(0.35f, 0.55f);
        shape = smoothUnion(shape,
                            Sdf::sphere(r).translated(glm::vec3(0.0f, s.radius * 0.5f, 0.0f) + d * (s.radius * 0.55f)),
                            s.radius * 0.3f);
    }
    // Flat underside at y = 0
    shape = shape & Sdf::plane({0.0f, -1.0f, 0.0f}, 0.0f);
    if (s.roughness > 0.0f)
        shape = shape.displaced(Noise(hash32(seed)), s.radius * s.roughness,
                                {NoiseType::Simplex, 3, 3.0f / s.radius, 2.0f, 0.5f});
    ivf::MeshData mesh = meshSdf(shape, {.resolution = std::clamp(s.resolution, 8, 96)});
    projectSpherical(mesh);
    return mesh;
}

ivf::MeshData ivfproc::leaf(std::uint32_t seed, const LeafSettings &s)
{
    Random rng(seed, 0x6c656166ULL); // stream "leaf"
    ivf::MeshData mesh;
    const int segments = std::max(s.segments, 2);
    const float width = s.width * rng.uniform(0.85f, 1.15f);
    const float curl = s.curl * rng.uniform(0.6f, 1.4f);
    const float skew = rng.uniform(-0.08f, 0.08f); // a slightly asymmetric blade
    const float shade = rng.uniform(0.9f, 1.1f);
    for (int k = 0; k <= segments; ++k)
    {
        const float t = static_cast<float>(k) / static_cast<float>(segments);
        // Pointed blade, widest a little below the middle, a narrow stalk at the base
        const float profile = std::pow(std::sin(std::numbers::pi_v<float> * std::pow(t, 0.8f)), 0.75f);
        const float halfWidth = std::max(0.5f * width * s.length * profile, 0.01f * s.length);
        const float y = t * s.length;
        const float back = -curl * s.length * t * t; // the tip curls back
        const glm::vec3 mid(skew * halfWidth, y, back);
        const glm::vec3 base = glm::mix(glm::vec3(0.16f, 0.3f, 0.07f), glm::vec3(0.4f, 0.58f, 0.17f), t) * shade;
        const float rise = s.fold * halfWidth; // V-fold: the edges stand up towards the face
        mesh.positions.push_back(mid + glm::vec3(-halfWidth, 0.0f, rise));
        mesh.positions.push_back(mid);
        mesh.positions.push_back(mid + glm::vec3(halfWidth, 0.0f, rise));
        mesh.texCoords.emplace_back(0.0f, 1.0f - t);
        mesh.texCoords.emplace_back(0.5f, 1.0f - t);
        mesh.texCoords.emplace_back(1.0f, 1.0f - t);
        mesh.colors.emplace_back(base * 0.9f, 1.0f);
        mesh.colors.emplace_back(glm::min(base * 1.25f, glm::vec3(1.0f)), 1.0f); // lighter midrib
        mesh.colors.emplace_back(base * 0.9f, 1.0f);
    }
    for (int k = 0; k < segments; ++k)
    {
        const auto r = static_cast<std::uint32_t>(3 * k);
        const std::uint32_t l0 = r, m0 = r + 1, r0 = r + 2, l1 = r + 3, m1 = r + 4, r1 = r + 5;
        mesh.indices.emplace_back(l0, m0, m1);
        mesh.indices.emplace_back(l0, m1, l1);
        mesh.indices.emplace_back(m0, r0, r1);
        mesh.indices.emplace_back(m0, r1, m1);
    }
    computeNormals(mesh);
    return mesh;
}
