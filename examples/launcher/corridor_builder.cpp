#include "corridor_builder.h"

#include <ivf/box.h>
#include <ivf/config.h>
#include <ivf/cylinder.h>
#include <ivf/environment_map.h>
#include <ivf/image_io.h>
#include <ivf/logger.h>
#include <ivf/mesh_data.h>
#include <ivf/plane.h>
#include <ivf/program.h>
#include <ivf/render_context.h>
#include <ivf/render_layer.h>
#include <ivf/shader_manager.h>
#include <ivf/skybox.h>
#include <ivf/texture_manager.h>
#include <ivf/text_node.h>
#include <ivf/version.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

namespace launcher {

namespace {

// Layout (metres)
constexpr float WallHeight = 4.2f;
constexpr float WallThickness = 0.2f;
constexpr float SpineHalfWidth = 2.5f;
constexpr float WingWidth = 7.0f;    // along the spine
constexpr float WingStep = 4.5f;     // spine distance between consecutive wings (alternating sides)
constexpr float ExhibitPitch = 3.0f; // distance between pictures along a wall
constexpr float WingEntry = 3.0f;    // free space between the spine and the first pictures
constexpr float LobbyHalfWidth = 9.0f;
constexpr float LobbyDepth = 14.0f;
constexpr float CanvasWidth = 2.2f;
constexpr float CanvasHeightRatio = 9.0f / 16.0f;
constexpr float CanvasY = 1.95f;     // height of a picture's centre
constexpr float ViewDistance = 2.7f; // stand point in front of a picture
constexpr int ThumbWidth = 320;      // canvases use reduced thumbnails

glm::quat facing(glm::vec3 normal)
{
    // Rotate +Z (the front of canvases and text) to normal, about Y
    return glm::angleAxis(std::atan2(normal.x, normal.z), glm::vec3(0.0f, 1.0f, 0.0f));
}

// A picture. The stock shader's useTexture switch and texture blend mode are global state
// (TextNode turns texturing off after each label), so the canvas sets them around its own draw.
class CanvasNode : public ivf::MeshNode {
protected:
    void doPreDraw() override
    {
        MeshNode::doPreDraw();
        const auto material = this->material();
        const bool textured = material && material->useTexture() && texture();
        auto program = ivf::RenderContext::currentOrFallback()->shaders()->currentProgram();
        program->uniformBool("useTexture", textured);
        program->uniformInt("blendMode", static_cast<int>(ivf::TextureBlendMode::Normal)); // the picture as it is
        program->uniformFloat("blendFactor", 1.0f);
    }
    void doPostDraw() override
    {
        ivf::RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformBool("useTexture", false);
        MeshNode::doPostDraw();
    }
};

// A quad in the XY plane facing +Z, texture upright.
std::shared_ptr<ivf::MeshNode> makeQuad(float width, float height)
{
    ivf::MeshData data;
    const float w = width * 0.5f;
    const float h = height * 0.5f;
    data.positions = {{-w, h, 0.0f}, {w, h, 0.0f}, {w, -h, 0.0f}, {-w, -h, 0.0f}};
    data.normals.assign(4, {0.0f, 0.0f, 1.0f});
    data.texCoords = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    data.indices = {{3, 2, 1}, {3, 1, 0}};
    auto node = std::make_shared<CanvasNode>();
    node->createFromMeshData(data);
    return node;
}

ivf::MaterialPtr makeMaterial(glm::vec3 color, bool lit = true, float shininess = 16.0f)
{
    auto material = ivf::Material::create();
    material->setDiffuseColor({color, 1.0f});
    material->setAmbientColor({color * 0.35f, 1.0f});
    material->setSpecularColor({0.15f, 0.15f, 0.15f, 1.0f});
    material->setShininess(shininess);
    material->setUseLighting(lit);
    return material;
}

std::shared_ptr<ivf::Box> makeBox(glm::vec3 center, glm::vec3 size, ivf::MaterialPtr material)
{
    auto box = ivf::Box::create(size * 0.5f, {1, 1, 1}); // Box takes half extents
    box->setPos(center);
    box->setMaterial(std::move(material));
    return box;
}

} // namespace

const ExhibitSpot *FloorPlan::spotOf(int exhibit) const
{
    for (const auto &spot : spots)
        if (spot.exhibit == exhibit && !spot.lobby)
            return &spot;
    return nullptr;
}

glm::vec3 viewDirection(float yaw, float pitch)
{
    return {std::cos(pitch) * std::sin(yaw), std::sin(pitch), -std::cos(pitch) * std::cos(yaw)};
}

float yawOf(glm::vec3 direction)
{
    return std::atan2(direction.x, -direction.z);
}

glm::vec3 hallColor(int index)
{
    static const glm::vec3 colors[] = {{0.90f, 0.62f, 0.25f}, {0.35f, 0.62f, 0.86f}, {0.55f, 0.78f, 0.36f},
                                       {0.84f, 0.38f, 0.42f}, {0.62f, 0.48f, 0.84f}, {0.30f, 0.75f, 0.72f},
                                       {0.92f, 0.80f, 0.32f}, {0.86f, 0.50f, 0.74f}, {0.55f, 0.62f, 0.70f},
                                       {0.70f, 0.55f, 0.40f}};
    constexpr int count = static_cast<int>(std::size(colors));
    return colors[((index % count) + count) % count];
}

CorridorBuilder::CorridorBuilder(const Catalog &catalog) : m_catalog(catalog)
{}

glm::vec3 sunDirection()
{
    return glm::normalize(glm::vec3(0.45f, 0.8f, 0.35f));
}

ivf::PBRMaterialPtr CorridorBuilder::pbr(glm::vec3 albedo, float roughness, float metallic)
{
    auto material = ivf::PBRMaterial::create();
    material->setAlbedo(glm::vec4(albedo, 1.0f));
    material->setRoughness(roughness);
    material->setMetallic(metallic);
    if (m_environment)
    {
        material->setEnvironment(m_environment);  // ambient light and reflections from the sky
        material->setEnvironmentIntensity(0.55f); // leaves room for the sun's shadows
    }
    return material;
}

ivf::TexturePtr CorridorBuilder::loadThumbnail(const std::filesystem::path &file, bool grey)
{
    int width = 0, height = 0, channels = 0;
    unsigned char *pixels = ivf::loadImage(file.string().c_str(), &width, &height, &channels, 3);
    if (!pixels)
    {
        ivf::logWarning("Could not read thumbnail " + file.string(), "Launcher");
        return nullptr;
    }

    // Box filter down to ThumbWidth wide: 70 full-size pictures would take ~250 MB of textures
    const int step = std::max(1, width / ThumbWidth);
    const int w = width / step;
    const int h = height / step;
    std::vector<unsigned char> small(static_cast<std::size_t>(w) * h * 3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            int sum[3] = {0, 0, 0};
            for (int dy = 0; dy < step; ++dy)
                for (int dx = 0; dx < step; ++dx)
                {
                    const unsigned char *p =
                        pixels + (static_cast<std::size_t>(y * step + dy) * width + (x * step + dx)) * 3;
                    sum[0] += p[0];
                    sum[1] += p[1];
                    sum[2] += p[2];
                }
            unsigned char *q = small.data() + (static_cast<std::size_t>(y) * w + x) * 3;
            const int n = step * step;
            if (grey)
            {
                const int l = (sum[0] * 3 + sum[1] * 6 + sum[2]) / (10 * n);
                q[0] = q[1] = q[2] = static_cast<unsigned char>(l / 2 + 30);
            }
            else
                for (int c = 0; c < 3; ++c)
                    q[c] = static_cast<unsigned char>(sum[c] / n);
        }
    ivf::freeImage(pixels);

    auto texture = ivf::Texture::create();
    texture->setImage(w, h, 3, small.data(), file.filename().string());
    return texture;
}

ivf::TexturePtr CorridorBuilder::thumbnail(int exhibit) const
{
    auto it = m_thumbnails.find(exhibit);
    return it == m_thumbnails.end() ? nullptr : it->second;
}

void CorridorBuilder::reloadThumbnail(int exhibit, FloorPlan &plan)
{
    const Exhibit &ex = m_catalog.exhibits[exhibit];
    if (ex.thumb.empty())
        return;
    auto texture = loadThumbnail(ex.thumb, !ex.available);
    if (!texture)
        return;
    m_thumbnails[exhibit] = texture;
    for (auto &spot : plan.spots)
        if (spot.exhibit == exhibit && spot.canvas)
        {
            spot.canvas->setTexture(texture);
            spot.canvasMaterial->setUseTexture(true);
            spot.canvasMaterial->setDiffuseColor({0.08f, 0.08f, 0.09f, 1.0f});
        }
}

void CorridorBuilder::addWall(ivf::CompositeNodePtr root, FloorPlan &plan, glm::vec2 a, glm::vec2 b, float height)
{
    // a, b: ends of the wall's centre line (axis-aligned)
    const glm::vec2 lo = glm::min(a, b) - glm::vec2(WallThickness * 0.5f);
    const glm::vec2 hi = glm::max(a, b) + glm::vec2(WallThickness * 0.5f);
    if (hi.x - lo.x <= WallThickness * 1.01f && hi.y - lo.y <= WallThickness * 1.01f)
        return; // zero length
    const glm::vec2 size = hi - lo;
    const glm::vec2 c = (lo + hi) * 0.5f;
    root->add(makeBox({c.x, height * 0.5f, c.y}, {size.x, height, size.y}, m_wallMaterial));
    plan.walls.push_back({lo, hi});
}

void CorridorBuilder::addLabel(ivf::CompositeNodePtr root, const std::string &text, glm::vec3 pos, glm::vec3 normal,
                               float size, glm::vec3 color)
{
#if IVF2_HAS_FREETYPE
    auto label = ivf::TextNode::create();
    label->setText(text);
    label->setSize(size);
    // Glyphs rasterised near the size they are seen at: large glyphs alias when minified
    label->setResolution(size >= 0.4f ? 128 : (size >= 0.2f ? 96 : 64));
    label->setAlignX(ivf::TextAlignX::CENTER);
    label->setAlignY(ivf::TextAlignY::MIDDLE);
    label->setColor(color);
    label->setPos(pos + normal * 0.02f);
    label->setRotation(facing(normal));
    // Drawn after the opaque geometry: the clear parts of the glyph quads must not hide the
    // plaque behind them (opaque items are drawn front to back)
    label->setRenderLayer(ivf::RenderLayer::Transparent);
    label->setCastShadows(false);
    root->add(label);
#else
    // Without FreeType the window shows labels with ImGui instead
    static_cast<void>(root);
    static_cast<void>(text);
    static_cast<void>(pos);
    static_cast<void>(normal);
    static_cast<void>(size);
    static_cast<void>(color);
#endif
}

ExhibitSpot CorridorBuilder::addExhibit(ivf::CompositeNodePtr root, int exhibit, glm::vec3 wallPoint, glm::vec3 normal,
                                        float width, bool lobby, glm::vec3 color)
{
    const Exhibit &ex = m_catalog.exhibits[exhibit];
    const float height = width * CanvasHeightRatio;
    const glm::quat rotation = facing(normal);
    const glm::vec3 center = wallPoint + normal * (WallThickness * 0.5f + 0.06f);

    ExhibitSpot spot;
    spot.exhibit = exhibit;
    spot.canvasCenter = center;
    spot.normal = normal;
    spot.width = width;
    spot.lobby = lobby;
    spot.standPoint = glm::vec3(center.x, EyeHeight, center.z) + normal * (ViewDistance * width / CanvasWidth);
    spot.yaw = yawOf(-normal);
    // A gallery spot light high in front of the picture, aimed at it
    spot.lightPosition = glm::vec3(center.x, WallHeight - 0.3f, center.z) + normal * (1.6f * width / CanvasWidth);
    spot.lightTarget = center - glm::vec3(0.0f, 0.15f * width / CanvasWidth, 0.0f);

    // Frame: a thin box behind the picture
    const float border = 0.09f * width / CanvasWidth;
    spot.frameMaterial = pbr(FrameColor, 0.45f);
    auto frame = makeBox(center - normal * 0.03f, {width + 2 * border, height + 2 * border, 0.06f}, spot.frameMaterial);
    frame->setRotation(rotation);
    frame->setPos(center - normal * 0.03f);
    root->add(frame);

    // Picture: the stock shader shows a texture unshaded (blend mode Normal), so pictures read
    // the same under any light
    auto texture = thumbnail(exhibit);
    if (!texture && !ex.thumb.empty())
    {
        texture = loadThumbnail(ex.thumb, !ex.available);
        if (texture)
            m_thumbnails[exhibit] = texture;
    }
    spot.canvasMaterial = makeMaterial({0.08f, 0.08f, 0.09f});
    spot.canvas = makeQuad(width, height);
    spot.canvas->setName("canvas:" + ex.name);
    spot.canvas->setPos(center + normal * 0.005f);
    spot.canvas->setRotation(rotation);
    spot.canvas->setCastShadows(false); // lies on the frame
    if (texture)
    {
        spot.canvasMaterial->setUseTexture(true);
        spot.canvas->setTexture(texture);
    }
    else
    {
        // No thumbnail: a plain canvas with the name on it
        spot.canvasMaterial->setDiffuseColor({0.22f, 0.24f, 0.28f, 1.0f});
        addLabel(root, ex.name, center + normal * 0.01f, normal, 0.22f * width / CanvasWidth, {0.85f, 0.85f, 0.85f});
    }
    spot.canvas->setMaterial(spot.canvasMaterial);
    root->add(spot.canvas);

    // Name plaque below the picture
    const glm::vec3 plaqueCenter = center - glm::vec3(0.0f, height * 0.5f + border + 0.28f, 0.0f);
    auto plaque = makeBox(plaqueCenter, {std::min(width, 1.5f), 0.32f, 0.04f}, pbr(color * 0.45f, 0.55f));
    plaque->setRotation(rotation);
    plaque->setPos(plaqueCenter);
    root->add(plaque);
    addLabel(root, ex.name, plaqueCenter + normal * 0.03f, normal, 0.16f, {0.95f, 0.95f, 0.92f});

    // Not built in this configuration: a rope in front of it
    if (!ex.available && !lobby)
    {
        const glm::vec3 side = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), normal);
        const glm::vec3 base = glm::vec3(center.x, 0.0f, center.z) + normal * 0.9f;
        auto brass = pbr({1.0f, 0.78f, 0.45f}, 0.3f, 1.0f);
        for (float s : {-1.0f, 1.0f})
        {
            auto post = ivf::Cylinder::create(0.04, 0.95, 12, 1);
            post->setPos(base + side * (s * width * 0.5f) + glm::vec3(0.0f, 0.475f, 0.0f));
            post->setMaterial(brass);
            root->add(post);
        }
        auto rope =
            makeBox(base + glm::vec3(0.0f, 0.85f, 0.0f), {width, 0.035f, 0.035f}, pbr({0.55f, 0.05f, 0.07f}, 0.9f));
        rope->setRotation(rotation);
        rope->setPos(base + glm::vec3(0.0f, 0.85f, 0.0f));
        root->add(rope);
    }
    return spot;
}

FloorPlan CorridorBuilder::build(ivf::CompositeNodePtr root)
{
    FloorPlan plan;
    // The sky: background, ambient light and reflections of the PBR materials
    m_environment = ivf::EnvironmentMap::create();
    ivf::SkySettings sky;
    sky.sunDirection = sunDirection();
    sky.zenithColor = {0.20f, 0.36f, 0.75f};
    sky.horizonColor = {0.80f, 0.84f, 0.92f};
    sky.groundColor = {0.30f, 0.26f, 0.22f};
    if (auto loaded = m_environment->loadSky(sky); !loaded)
        m_environment.reset(); // logged; the materials do without
    else
        root->add(ivf::Skybox::create(m_environment->cubemap()));

    m_wallMaterial = pbr({0.80f, 0.78f, 0.74f}, 0.9f);
    const int hallCount = static_cast<int>(m_catalog.halls.size());

    // Wings along the spine, alternating left (-x) and right (+x)
    std::vector<float> wingCenter(hallCount);
    std::vector<float> wingLength(hallCount);
    for (int h = 0; h < hallCount; ++h)
    {
        const int n = static_cast<int>(m_catalog.exhibitsInHall(h).size());
        wingCenter[h] = -(WingWidth * 0.5f + 1.5f) - static_cast<float>(h) * WingStep;
        wingLength[h] = WingEntry + static_cast<float>((n + 1) / 2) * ExhibitPitch + 1.5f;
    }
    const float spineEnd = (hallCount > 0 ? wingCenter.back() : -6.0f) - WingWidth * 0.5f - 3.0f;

    // Floors
    plan.floors.push_back({{-LobbyHalfWidth, 0.0f}, {LobbyHalfWidth, LobbyDepth}});
    plan.floors.push_back({{-SpineHalfWidth, spineEnd}, {SpineHalfWidth, 0.0f}});
    float maxReach = LobbyHalfWidth;
    for (int h = 0; h < hallCount; ++h)
    {
        const float side = (h % 2 == 0) ? -1.0f : 1.0f;
        const float x0 = side * SpineHalfWidth;
        const float x1 = side * (SpineHalfWidth + wingLength[h]);
        plan.floors.push_back({{std::min(x0, x1), wingCenter[h] - WingWidth * 0.5f},
                               {std::max(x0, x1), wingCenter[h] + WingWidth * 0.5f}});
        maxReach = std::max(maxReach, SpineHalfWidth + wingLength[h]);
    }
    plan.bounds = {{-maxReach - 1.0f, spineEnd - 1.0f}, {maxReach + 1.0f, LobbyDepth + 1.0f}};

    const glm::vec2 boundsSize = plan.bounds.max - plan.bounds.min;
    const glm::vec2 boundsCenter = plan.bounds.center();
    auto floor = ivf::Plane::create(boundsSize.x * 0.5, boundsSize.y * 0.5, 1, 1);
    floor->setPos({boundsCenter.x, 0.0f, boundsCenter.y});
    floor->setMaterial(pbr({0.22f, 0.14f, 0.08f}, 0.42f)); // polished wood; open to the sky above
    root->add(floor);

    // Lobby: back wall, side walls, front wall with the opening to the spine
    addWall(root, plan, {-LobbyHalfWidth, LobbyDepth}, {LobbyHalfWidth, LobbyDepth}, WallHeight);
    addWall(root, plan, {-LobbyHalfWidth, 0.0f}, {-LobbyHalfWidth, LobbyDepth}, WallHeight);
    addWall(root, plan, {LobbyHalfWidth, 0.0f}, {LobbyHalfWidth, LobbyDepth}, WallHeight);
    addWall(root, plan, {-LobbyHalfWidth, 0.0f}, {-SpineHalfWidth, 0.0f}, WallHeight);
    addWall(root, plan, {SpineHalfWidth, 0.0f}, {LobbyHalfWidth, 0.0f}, WallHeight);

    plan.start = {0.0f, EyeHeight, LobbyDepth - 3.0f};
    plan.startYaw = 0.0f;

    // The lobby's large exhibit (hello_ivf, else the first) and the welcome sign
    const float lobbyPanelX = (LobbyHalfWidth + SpineHalfWidth) * 0.5f;
    int lobbyExhibit = m_catalog.find("hello_ivf");
    if (lobbyExhibit < 0)
        lobbyExhibit = 0;
    plan.spots.push_back(addExhibit(root, lobbyExhibit, {-lobbyPanelX, CanvasY + 0.35f, 0.0f}, {0.0f, 0.0f, 1.0f}, 4.4f,
                                    true, hallColor(m_catalog.exhibits[lobbyExhibit].hallIndex)));
    const glm::vec3 signNormal{0.0f, 0.0f, 1.0f};
    const glm::vec3 signCenter{lobbyPanelX, 2.4f, 0.0f};
    auto sign = makeBox(signCenter + signNormal * 0.13f, {5.0f, 2.6f, 0.05f}, pbr({0.04f, 0.045f, 0.06f}, 0.35f));
    root->add(sign);
    const glm::vec3 signFront = signCenter + signNormal * 0.17f;
    addLabel(root, ivf::version_name, signFront + glm::vec3(0.0f, 0.85f, 0.0f), signNormal, 0.55f,
             {0.98f, 0.78f, 0.30f});
    addLabel(root, std::string(ivf::version_string), signFront + glm::vec3(0.0f, 0.35f, 0.0f), signNormal, 0.28f,
             {0.9f, 0.9f, 0.9f});
    addLabel(root, std::to_string(m_catalog.exhibits.size()) + " examples in " + std::to_string(hallCount) + " halls",
             signFront + glm::vec3(0.0f, -0.1f, 0.0f), signNormal, 0.22f, {0.78f, 0.78f, 0.8f});
    addLabel(root, "Walk: WASD, look: drag the mouse", signFront + glm::vec3(0.0f, -0.55f, 0.0f), signNormal, 0.17f,
             {0.62f, 0.62f, 0.66f});
    addLabel(root, "Halls: 1-9, next: arrows, run: Enter", signFront + glm::vec3(0.0f, -0.85f, 0.0f), signNormal, 0.17f,
             {0.62f, 0.62f, 0.66f});

    // Spine walls: left and right, with openings for the wings on that side
    for (float side : {-1.0f, 1.0f})
    {
        std::vector<std::pair<float, float>> openings; // z ranges, descending
        for (int h = 0; h < hallCount; ++h)
            if ((h % 2 == 0 ? -1.0f : 1.0f) == side)
                openings.emplace_back(wingCenter[h] + WingWidth * 0.5f, wingCenter[h] - WingWidth * 0.5f);
        float z = 0.0f;
        const float x = side * SpineHalfWidth;
        for (const auto &[top, bottom] : openings)
        {
            addWall(root, plan, {x, z}, {x, top}, WallHeight);
            z = bottom;
        }
        addWall(root, plan, {x, z}, {x, spineEnd}, WallHeight);
    }
    addWall(root, plan, {-SpineHalfWidth, spineEnd}, {SpineHalfWidth, spineEnd}, WallHeight);

    // Wings
    for (int h = 0; h < hallCount; ++h)
    {
        const float side = (h % 2 == 0) ? -1.0f : 1.0f;
        const float c = wingCenter[h];
        const float x0 = side * SpineHalfWidth;
        const float x1 = side * (SpineHalfWidth + wingLength[h]);
        const float zTop = c + WingWidth * 0.5f;
        const float zBottom = c - WingWidth * 0.5f;
        const glm::vec3 color = hallColor(h);

        addWall(root, plan, {x0, zTop}, {x1, zTop}, WallHeight);
        addWall(root, plan, {x0, zBottom}, {x1, zBottom}, WallHeight);
        addWall(root, plan, {x1, zBottom}, {x1, zTop}, WallHeight);

        HallSpot hall;
        hall.hall = h;
        hall.side = static_cast<int>(side);
        hall.color = color;
        hall.entrance = {0.0f, EyeHeight, c};
        hall.yaw = yawOf({side, 0.0f, 0.0f});
        hall.area = plan.floors[2 + h];
        plan.halls.push_back(hall);

        // Coloured floor strip at the entrance and down the middle of the wing
        const float stripLength = wingLength[h] - 0.5f;
        root->add(
            makeBox({x0 + side * stripLength * 0.5f, 0.006f, c}, {stripLength, 0.012f, 1.2f}, pbr(color * 0.7f, 0.6f)));
        root->add(makeBox({x0 + side * 0.6f, 0.008f, c}, {1.2f, 0.016f, WingWidth - 0.6f}, pbr(color, 0.6f)));

        // Banner over the entrance, turned towards the lobby so it reads from the spine
        const glm::vec3 bannerNormal = glm::normalize(glm::vec3(-side, 0.0f, 0.9f));
        const glm::vec3 bannerPos{x0 - side * 0.3f, 3.45f, zTop - 0.9f};
        auto banner = makeBox(bannerPos - bannerNormal * 0.04f, {3.6f, 0.62f, 0.05f}, pbr(color * 0.5f, 0.5f));
        banner->setRotation(facing(bannerNormal));
        banner->setPos(bannerPos - bannerNormal * 0.04f);
        root->add(banner);
        addLabel(root, m_catalog.halls[h], bannerPos, bannerNormal, 0.3f, {1.0f, 1.0f, 1.0f});
        // Also on the end wall, facing back down the wing
        addLabel(root, m_catalog.halls[h], {x1 - side * (WallThickness * 0.5f + 0.02f), 3.3f, c}, {-side, 0.0f, 0.0f},
                 0.45f, color);

        // Pictures, alternating between the two long walls
        const auto exhibits = m_catalog.exhibitsInHall(h);
        for (int k = 0; k < static_cast<int>(exhibits.size()); ++k)
        {
            const float d = WingEntry + static_cast<float>(k / 2) * ExhibitPitch + ExhibitPitch * 0.5f;
            const float x = side * (SpineHalfWidth + d);
            const bool top = (k % 2 == 0);
            const glm::vec3 wallPoint{x, CanvasY, top ? zTop : zBottom};
            const glm::vec3 normal{0.0f, 0.0f, top ? -1.0f : 1.0f};
            plan.spots.push_back(addExhibit(root, exhibits[k], wallPoint, normal, CanvasWidth, false, color));
        }
    }

    ivf::logInfo("Museum: " + std::to_string(plan.spots.size()) + " pictures, " + std::to_string(plan.walls.size()) +
                     " walls",
                 "Launcher");
    return plan;
}

} // namespace launcher
