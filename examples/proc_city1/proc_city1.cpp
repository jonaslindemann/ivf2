/**
 * @file proc_city1.cpp
 * @brief A city district from a shape grammar, with trees from space colonisation.
 * @ingroup proc_examples
 *
 * Demonstrates ivfproc's shape grammar (phase 5 of roadmap/ROADMAP_PROCEDURAL.md):
 *  - ShapeGrammar: one set of rules splits the district into blocks, lots and buildings
 *    (towers, offices, houses, terraced rows), their facades into floors, tiles, windows, shop fronts and
 *    doors, and puts roofs on top (flat with rooftop plant, hip, gable)
 *  - Geometry per material (walls, roofs, pavement) and modules (window, shop, door, tree spots)
 *    drawn with InstancedMeshNode: one draw call per module
 *  - Occlusion: buildings are occluders, so floors and tiles against a neighbour (terraced
 *    houses) become blind walls; offices on L-shaped and cut-corner outlines (polygons)
 *  - The same rules in JSON (assets/grammars/city.json, ShapeGrammar::loadJson()), chosen in
 *    the panel ("Rules") or with IVF2_CITY_RULES=json
 *  - Parks: ivfproc::scatter() places trees on them; trees are colonize()d, leaves baked with
 *    bakeInstances() so a whole tree is one instanced model
 *  - Walking: P (or "Walk" in the panel) puts the camera at eye height in a street; W A S D or
 *    the arrow keys walk (Shift runs), dragging looks around. Walls stop the walker and steps
 *    are climbed, both by ray casts (ivf::pick()) against the city's geometry.
 *    IVF2_CITY_WALK=1 starts walking.
 */

#include <imgui.h>
#include <ivf/environment_map.h>
#include <ivf/geometry_builders.h>
#include <ivf/gl.h>
#include <ivf/instanced_mesh_node.h>
#include <ivf/logger.h>
#include <ivf/nodes.h>
#include <ivf/pbr_material.h>
#include <ivf/skybox.h>
#include <ivfproc/ivfproc.h>
#include <ivfui/ui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <future>
#include <map>

using namespace ivf;
using namespace ivfui;
using ivfproc::ScopeAxis;
using ivfproc::Shape;
using ivfproc::SplitSize;

namespace {

// Lighter defaults in the browser (WebGL; CI renders it in software)
#if defined(__EMSCRIPTEN__)
constexpr bool Web = true;
#else
constexpr bool Web = false;
#endif

struct Settings {
    int seed{2};
    int blocks{Web ? 2 : 3}; // blocks along each side
    float parks{0.25f};  // share of blocks that are parks
    int maxFloors{14};   // of the towers
    float treeSpacing{8.0f};
    int rules{0};        // 0: the C++ rules below, 1: the same in assets/grammars/city.json
};

constexpr int TreeKinds = 3;

struct City {
    ivfproc::GrammarResult grammar;
    std::array<std::vector<ivfproc::ScatterInstance>, TreeKinds> trees;
    MeshData openings; // boxes over the doors, shop fronts and windows near the ground (walking)
    double milliseconds{0.0};
};

// A box from lo to hi with one colour, appended to mesh
void addBox(MeshData &mesh, glm::vec3 lo, glm::vec3 hi, glm::vec3 color)
{
    MeshData box = geometry::box(glm::dvec3(0.5f * (hi - lo)));
    ivfproc::transform(box, glm::translate(glm::mat4(1.0f), 0.5f * (lo + hi)));
    box.colors.assign(box.positions.size(), glm::vec4(color, 1.0f));
    ivfproc::append(mesh, box);
}

// A quad facing +Z at depth z over [x0, x1] x [y0, y1]
void addPane(MeshData &mesh, glm::vec2 lo, glm::vec2 hi, float z, glm::vec3 color)
{
    addBox(mesh, glm::vec3(lo, z - 0.005f), glm::vec3(hi, z), color);
}

// Modules: x and y in the unit square (stretched over the facade tile), z in metres (+Z out)
MeshData windowModule()
{
    MeshData m;
    const glm::vec3 frame(0.86f, 0.86f, 0.84f), glass(0.12f, 0.16f, 0.22f), sill(0.7f, 0.68f, 0.64f);
    addPane(m, {0.0f, 0.0f}, {1.0f, 1.0f}, -0.18f, glass);
    addBox(m, {0.0f, 0.0f, -0.18f}, {0.06f, 1.0f, 0.02f}, frame);
    addBox(m, {0.94f, 0.0f, -0.18f}, {1.0f, 1.0f, 0.02f}, frame);
    addBox(m, {0.06f, 0.94f, -0.18f}, {0.94f, 1.0f, 0.02f}, frame);
    addBox(m, {0.06f, 0.0f, -0.18f}, {0.94f, 0.06f, 0.02f}, frame);
    addBox(m, {0.48f, 0.06f, -0.17f}, {0.52f, 0.94f, -0.12f}, frame); // mullion
    addBox(m, {-0.06f, -0.05f, -0.05f}, {1.06f, 0.0f, 0.12f}, sill);
    return m;
}

MeshData shopModule()
{
    MeshData m;
    const glm::vec3 frame(0.18f, 0.18f, 0.2f), glass(0.2f, 0.26f, 0.3f);
    addPane(m, {0.0f, 0.0f}, {1.0f, 1.0f}, -0.12f, glass);
    addBox(m, {0.0f, 0.0f, -0.12f}, {0.03f, 1.0f, 0.03f}, frame);
    addBox(m, {0.97f, 0.0f, -0.12f}, {1.0f, 1.0f, 0.03f}, frame);
    addBox(m, {0.03f, 0.96f, -0.12f}, {0.97f, 1.0f, 0.03f}, frame);
    addBox(m, {0.03f, 0.0f, -0.12f}, {0.97f, 0.08f, 0.03f}, frame);
    return m;
}

MeshData doorModule()
{
    MeshData m;
    const glm::vec3 frame(0.86f, 0.86f, 0.84f), wood(0.32f, 0.18f, 0.09f), glass(0.15f, 0.2f, 0.26f);
    addPane(m, {0.0f, 0.0f}, {1.0f, 1.0f}, -0.2f, wood);
    addPane(m, {0.2f, 0.55f}, {0.8f, 0.9f}, -0.19f, glass);
    addBox(m, {0.0f, 0.0f, -0.2f}, {0.08f, 1.0f, 0.04f}, frame);
    addBox(m, {0.92f, 0.0f, -0.2f}, {1.0f, 1.0f, 0.04f}, frame);
    addBox(m, {0.08f, 0.95f, -0.2f}, {0.92f, 1.0f, 0.04f}, frame);
    return m;
}

ivfproc::ShapeGrammar cityRules(const Settings &settings)
{
    ivfproc::ShapeGrammar g;
    const float block = 34.0f, street = 9.0f;

    // District: a grid of cells, each a block with streets around it
    g.rule("District", [=](Shape &s) { s.repeat(ScopeAxis::X, block + street, "Column"); });
    g.rule("Column", [=](Shape &s) { s.repeat(ScopeAxis::Z, block + street, "Cell"); });
    g.rule("Cell", [=](Shape &s) { s.inset(0.5f * street, "Block"); });
    g.rule("Block", [=](Shape &s) {
        const glm::vec3 size = s.size();
        s.extrude(0.15f, "Sidewalk");
        // Street trees one metre in from the kerb
        s.part({2.0f, 0.15f, 1.0f}, {size.x - 4.0f, 0.0f, 0.0f}, "TreesX");
        s.part({2.0f, 0.15f, size.z - 1.0f}, {size.x - 4.0f, 0.0f, 0.0f}, "TreesX");
        s.part({1.0f, 0.15f, 2.0f}, {0.0f, 0.0f, size.z - 4.0f}, "TreesZ");
        s.part({size.x - 1.0f, 0.15f, 2.0f}, {0.0f, 0.0f, size.z - 4.0f}, "TreesZ");
        const bool park = s.random().chance(settings.parks);
        s.part({2.5f, park ? 0.16f : 0.15f, 2.5f}, {size.x - 5.0f, 0.0f, size.z - 5.0f}, park ? "Park" : "Lots");
    });
    g.rule("Sidewalk", [](Shape &s) { s.fill("pavement"); });
    g.rule("TreesX", [=](Shape &s) { s.repeat(ScopeAxis::X, settings.treeSpacing, "TreeTileX"); });
    g.rule("TreesZ", [=](Shape &s) { s.repeat(ScopeAxis::Z, settings.treeSpacing, "TreeTileZ"); });
    g.rule("TreeTileX", [](Shape &s) { s.part({0.5f * s.size().x, 0.0f, 0.0f}, glm::vec3(1.0f), "Tree"); });
    g.rule("TreeTileZ", [](Shape &s) { s.part({0.0f, 0.0f, 0.5f * s.size().z}, glm::vec3(1.0f), "Tree"); });
    g.rule("Tree", [](Shape &s) { s.insert("tree"); });
    g.rule("Park", [](Shape &s) {
        s.fill("grass");
        s.insert("park"); // trees scattered on it after the derivation
    });

    // Lots: two to four strips across, each split in a front and a back lot
    g.rule("Lots", [](Shape &s) {
        std::vector<ivfproc::SplitPart> strips;
        const int n = s.random().range(2, 5);
        for (int i = 0; i < n; ++i)
            strips.push_back({SplitSize::fill(s.random().uniform(0.7f, 1.3f)), "Strip"});
        s.split(ScopeAxis::X, strips);
    });
    g.rule("Strip", [](Shape &s) {
        s.split(ScopeAxis::Z, {{SplitSize::fill(s.random().uniform(0.8f, 1.2f)), "Lot"}, {SplitSize::fill(1.0f), "Lot"}});
    });
    g.rule("Lot", [=](Shape &s) {
        // Style: 0 tower, 1 office, 2 house, 3 terraced houses
        const float r = s.random().uniform();
        const int style = r < 0.2f ? 0 : (r < 0.5f ? 1 : (r < 0.72f ? 2 : 3));
        s.setAttribute("style", static_cast<float>(style));
        if (style == 3)
        {
            // A row across the whole lot: the houses touch their neighbours (and the next lot's row)
            s.part({0.0f, 0.0f, 1.5f}, {s.size().x, 0.0f, s.size().z - 3.0f}, "Row");
            return;
        }
        const int floors = style == 0 ? s.random().range(settings.maxFloors / 2, settings.maxFloors + 1)
                                      : (style == 1 ? s.random().range(3, 7) : s.random().range(1, 3));
        s.setAttribute("floors", static_cast<float>(floors));
        s.inset(style == 2 ? 1.5f : 0.8f, style == 1 ? "Office" : "Building");
    });
    g.rule("Row", [](Shape &s) { s.repeat(ScopeAxis::X, s.random().uniform(5.0f, 7.0f), "RowHouse"); });
    g.rule("RowHouse", [](Shape &s) {
        s.setAttribute("floors", static_cast<float>(s.random().range(1, 4)));
        s.derive("Building");
    });
    g.rule("Office", [](Shape &s) {
        // Offices: a rectangle, an L or a block with cut corners (polygon outlines)
        const float w = s.size().x, d = s.size().z, r = s.random().uniform();
        if (r < 0.3f && w > 8.0f && d > 8.0f)
        {
            const float cx = w * s.random().uniform(0.45f, 0.6f), cz = d * s.random().uniform(0.45f, 0.6f);
            const std::array<glm::vec2, 6> ell = {glm::vec2(0, 0), glm::vec2(w, 0), glm::vec2(w, cz),
                                                  glm::vec2(cx, cz), glm::vec2(cx, d), glm::vec2(0, d)};
            s.outline(ell, "Building");
        }
        else if (r < 0.6f)
        {
            const float c = 0.25f * std::min(w, d);
            const std::array<glm::vec2, 8> cut = {glm::vec2(c, 0),     glm::vec2(w - c, 0), glm::vec2(w, c),
                                                  glm::vec2(w, d - c), glm::vec2(w - c, d), glm::vec2(c, d),
                                                  glm::vec2(0, d - c), glm::vec2(0, c)};
            s.outline(cut, "Building");
        }
        else
            s.derive("Building");
    });
    g.rule("Building", [](Shape &s) {
        const int style = static_cast<int>(s.attribute("style"));
        const float ground = style >= 2 ? 3.0f : 4.2f;
        s.extrude(ground + 3.1f * s.attribute("floors"), "Mass");
    });
    g.rule("Mass", [](Shape &s) {
        s.occluder(); // facades hidden by it lose their windows
        s.faces({.sides = "Facade", .top = "Roof"});
    });

    // Facades: a ground floor, then floors of tiles with a window each
    g.rule("Facade", [](Shape &s) {
        s.setAttribute("face", static_cast<float>(s.index()));
        const bool house = s.attribute("style") >= 2.0f;
        s.split(ScopeAxis::Y, {{SplitSize::units(house ? 3.0f : 4.2f), house ? "Floor" : "Ground"},
                          {SplitSize::fill(), "Floors"}});
    });
    g.rule("Floors", [](Shape &s) { s.repeat(ScopeAxis::Y, 3.1f, "Floor"); });
    g.rule("Floor", [](Shape &s) {
        // Occlusion: a floor against a neighbour is a blind wall; partly hidden ones check their tiles
        const auto occlusion = s.occlusion();
        if (occlusion == ivfproc::Occlusion::Full)
        {
            s.derive("Wall");
            return;
        }
        s.setAttribute("check", occlusion == ivfproc::Occlusion::Partial ? 1.0f : 0.0f);
        s.repeat(ScopeAxis::X, s.attribute("style") == 0.0f ? 2.2f : 2.8f, "Tile");
    });
    g.rule("Tile", [](Shape &s) {
        if (s.attribute("check") != 0.0f && s.occlusion() != ivfproc::Occlusion::None)
        {
            s.derive("Wall");
            return;
        }
        const float width = s.attribute("style") == 0.0f ? 1.4f : 1.2f;
        s.split(ScopeAxis::X, {{SplitSize::fill(), "Wall"}, {SplitSize::units(width), "WindowColumn"}, {SplitSize::fill(), "Wall"}});
    });
    g.rule("WindowColumn", [](Shape &s) {
        const float height = s.attribute("style") == 0.0f ? 1.9f : 1.5f;
        s.split(ScopeAxis::Y, {{SplitSize::units(0.8f), "Wall"}, {SplitSize::units(height), "Window"}, {SplitSize::fill(), "Wall"}});
    });
    g.rule("Window", [](Shape &s) { s.insert("window"); });
    g.rule("Wall", [](Shape &s) { s.fill("wall" + std::to_string(static_cast<int>(s.attribute("style")))); });

    // Ground floors: shop fronts, a door in the middle of the front
    g.rule("Ground", [](Shape &s) { s.repeat(ScopeAxis::X, 4.0f, "Bay"); });
    g.rule("Bay", [](Shape &s) {
        const bool door = s.attribute("face") == 0.0f && s.index() == s.count() / 2;
        s.split(ScopeAxis::X, {{SplitSize::units(0.3f), "Wall"}, {SplitSize::fill(), door ? "DoorColumn" : "ShopColumn"},
                          {SplitSize::units(0.3f), "Wall"}});
    });
    g.rule("ShopColumn", [](Shape &s) { s.split(ScopeAxis::Y, {{SplitSize::units(0.4f), "Wall"}, {SplitSize::fill(), "Shop"}, {SplitSize::units(0.9f), "Wall"}}); });
    g.rule("Shop", [](Shape &s) { s.insert("shop"); });
    g.rule("DoorColumn", [](Shape &s) {
        s.split(ScopeAxis::X, {{SplitSize::fill(), "Wall"}, {SplitSize::units(1.6f), "DoorFrame"}, {SplitSize::fill(), "Wall"}});
    });
    g.rule("DoorFrame", [](Shape &s) { s.split(ScopeAxis::Y, {{SplitSize::units(2.6f), "Door"}, {SplitSize::fill(), "Wall"}}); });
    g.rule("Door", [](Shape &s) { s.insert("door"); });

    // Roofs by style
    g.rule("Roof", [](Shape &s) {
        switch (static_cast<int>(s.attribute("style")))
        {
        case 0: {
            s.roof(ivfproc::RoofType::Flat, 0.0f, 0.3f, "roofFlat");
            const glm::vec3 size = s.size();
            const float w = size.x * s.random().uniform(0.2f, 0.4f), d = size.y * s.random().uniform(0.2f, 0.4f);
            s.part({s.random().uniform(0.1f, 0.9f) * (size.x - w), s.random().uniform(0.1f, 0.9f) * (size.y - d), 0.3f},
                   {w, d, s.random().uniform(1.2f, 2.5f)}, "Plant");
            break;
        }
        case 1:
            s.roof(ivfproc::RoofType::Hip, 22.0f, 0.5f, "roofTiles");
            break;
        default:
            s.roof(ivfproc::RoofType::Gable, 38.0f, 0.45f, "roofTiles",
                   "wall" + std::to_string(static_cast<int>(s.attribute("style"))));
            break;
        }
    });
    g.rule("Plant", [](Shape &s) { s.fill("concrete"); });
    return g;
}

City buildCity(const Settings &s)
{
    const auto started = std::chrono::steady_clock::now();
    City city;
    const float side = static_cast<float>(s.blocks) * 43.0f;
    ivfproc::ShapeGrammar grammar;
    if (s.rules == 1)
    {
        // The JSON rules with the settings as constants
        auto loaded = ivfproc::ShapeGrammar::loadJson(
            "assets/grammars/city.json",
            {{"parks", s.parks}, {"maxFloors", static_cast<float>(s.maxFloors)}, {"treeSpacing", s.treeSpacing}});
        if (loaded)
            grammar = std::move(*loaded);
        else
            grammar = cityRules(s); // the error is logged
    }
    else
        grammar = cityRules(s);
    city.grammar = grammar.derive(ivfproc::Scope::footprint({-0.5f * side, 0.0f, -0.5f * side}, side, side),
                                       "District", static_cast<std::uint32_t>(s.seed));

    // Street trees, and trees scattered on the parks
    std::vector<ivfproc::ScatterInstance> trees = city.grammar.modules["tree"];
    for (auto &tree : trees) // street trees: a random turn and size
    {
        tree.rotation = glm::angleAxis(tree.random * 6.2831853f, glm::vec3(0.0f, 1.0f, 0.0f));
        tree.scale = glm::vec3(0.85f + 0.3f * tree.random);
    }
    for (const auto &park : city.grammar.modules["park"])
    {
        MeshData lawn = geometry::plane(0.5 * park.scale.x, 0.5 * park.scale.z, 1, 1);
        ivfproc::transform(lawn, park.transform() * glm::scale(glm::mat4(1.0f), 1.0f / park.scale) *
                                     glm::translate(glm::mat4(1.0f), 0.5f * glm::vec3(park.scale.x, 0.0f, park.scale.z)));
        ivfproc::ScatterRules rules;
        rules.spacing = 6.0f;
        rules.scaleRange = {0.8f, 1.3f};
        rules.seed = ivfproc::hash32(static_cast<std::uint32_t>(trees.size()) + static_cast<std::uint32_t>(s.seed));
        const auto placed = ivfproc::scatter(lawn, rules);
        trees.insert(trees.end(), placed.begin(), placed.end());
    }
    // The modules are drawn instanced (no meshes to cast rays at): boxes stand in for the ones a
    // walker could reach
    MeshData opening;
    addBox(opening, {0.0f, 0.0f, -0.2f}, {1.0f, 1.0f, 0.05f}, glm::vec3(1.0f));
    for (const char *name : {"door", "shop", "window"})
    {
        std::vector<ivfproc::ScatterInstance> low;
        for (const auto &placement : city.grammar.modules[name])
            if (placement.position.y < 4.0f)
                low.push_back(placement);
        ivfproc::append(city.openings, ivfproc::bakeInstances(opening, low));
    }
    for (const auto &tree : trees)
        city.trees[std::min(static_cast<std::size_t>(tree.random * TreeKinds), std::size_t{TreeKinds - 1})].push_back(tree);
    city.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return city;
}

} // namespace

class CityWindow : public GLFWSceneWindow {
private:
    Settings m_settings;
    EnvironmentMapPtr m_environment;
    std::map<std::string, MeshNodePtr> m_geometry;
    std::map<std::string, InstancedMeshNodePtr> m_modules;
    std::array<InstancedMeshNodePtr, TreeKinds> m_wood, m_foliage;
    std::map<std::string, PBRMaterialPtr> m_materials;
    PBRMaterialPtr m_default;
    std::future<City> m_building;
    bool m_pending{false};
    bool m_unattended{false};
    std::size_t m_shapes{0}, m_instances{0}, m_triangles{0}, m_treeTriangles{0};
    double m_milliseconds{0.0};

    // Walking: the city's geometry as a queue for ray casts, the walker's feet and view
    static constexpr float EyeHeight = 1.7f;
    static constexpr float BodyRadius = 0.4f;
    static constexpr float StepHeight = 0.5f;
    RenderQueue m_colliders;
    MeshNodePtr m_openings; // not in the scene: only for ray casts
    bool m_walking{false};
    glm::vec3 m_feet{0.0f};
    float m_yaw{0.0f}, m_pitch{0.0f};
    bool m_looking{false};
    double m_lastX{0.0}, m_lastY{0.0};
    glm::vec3 m_flyPosition{0.0f}, m_flyTarget{0.0f};
    double m_flyNear{1.0};

public:
    CityWindow(int w, int h, const std::string &title) : GLFWSceneWindow(w, h, title)
    {}

    [[nodiscard]] static std::shared_ptr<CityWindow> create(int w, int h, const std::string &title)
    {
        return std::make_shared<CityWindow>(w, h, title);
    }

    PBRMaterialPtr pbr(glm::vec3 albedo, float roughness, bool vertexColors = false)
    {
        auto material = PBRMaterial::create();
        material->setAlbedo(glm::vec4(albedo, 1.0f));
        material->setRoughness(roughness);
        material->setUseVertexColors(vertexColors);
        material->setEnvironment(m_environment);
        return material;
    }

    InstancedMeshNodePtr instanced(const MeshData &model, MaterialPtr material)
    {
        auto source = MeshNode::create();
        source->createFromMeshData(model);
        auto node = InstancedMeshNode::create(source);
        node->setMaterial(material);
        add(node);
        return node;
    }

    int onSetup() override
    {
        const char *exitAfter = std::getenv("IVF2_EXIT_AFTER_FRAMES");
        m_unattended = exitAfter != nullptr && exitAfter[0] != '\0';
        if (const char *rules = std::getenv("IVF2_CITY_RULES"); rules != nullptr && std::string_view(rules) == "json")
            m_settings.rules = 1;

        const glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.55f, 0.65f, 0.35f));
        m_environment = EnvironmentMap::create();
        SkySettings sky;
        sky.sunDirection = sunDirection;
        if (!m_environment->loadSky(sky))
            return -1; // logged
        add(Skybox::create(m_environment->cubemap()));

        auto lights = renderContext()->lights();
        lights->clearLights();
        lights->setUseShadows(true);
        auto sun = lights->addDirectionalLight();
        sun->setDirection(-sunDirection);
        sun->setDiffuseColor(glm::vec3(1.6f, 1.5f, 1.35f));
        sun->setSpecularColor(glm::vec3(1.6f, 1.5f, 1.35f));
        sun->setAmbientColor(glm::vec3(0.0f));
        sun->setCastShadows(true);
        sun->setShadowCascades(Web ? 2 : 3);
        sun->setShadowDistance(220.0f);
        sun->setShadowMapSize(Web ? 1024 : 2048, Web ? 1024 : 2048);
        sun->setShadowNormalBias(1.5f);
        sun->setEnabled(true);
        lights->apply();

        auto asphalt = MeshNode::create();
        asphalt->createFromMeshData(geometry::disk(600.0, 0.0, 96, 8));
        asphalt->setMaterial(pbr({0.16f, 0.16f, 0.17f}, 0.9f));
        add(asphalt);

        m_materials = {{"wall0", pbr({0.72f, 0.71f, 0.68f}, 0.8f)},     {"wall1", pbr({0.55f, 0.29f, 0.2f}, 0.85f)},
                       {"wall2", pbr({0.86f, 0.8f, 0.64f}, 0.85f)},     {"wall3", pbr({0.9f, 0.89f, 0.85f}, 0.85f)},     {"roofTiles", pbr({0.38f, 0.17f, 0.12f}, 0.7f)},
                       {"roofFlat", pbr({0.42f, 0.42f, 0.42f}, 0.9f)},  {"concrete", pbr({0.62f, 0.62f, 0.6f}, 0.9f)},
                       {"pavement", pbr({0.58f, 0.57f, 0.55f}, 0.85f)}, {"grass", pbr({0.28f, 0.42f, 0.16f}, 0.95f)}};
        m_default = pbr({0.6f, 0.6f, 0.6f}, 0.8f);

        auto modules = pbr({1.0f, 1.0f, 1.0f}, 0.3f, true);
        m_modules["window"] = instanced(windowModule(), modules);
        m_modules["shop"] = instanced(shopModule(), modules);
        m_modules["door"] = instanced(doorModule(), modules);

        // Trees: grown once; the leaves baked into one foliage mesh per kind
        auto bark = pbr({0.3f, 0.22f, 0.15f}, 0.9f);
        auto foliage = pbr({1.0f, 1.0f, 1.0f}, 0.85f, true);
        const MeshData leafModel = ivfproc::leaf(4, {.segments = 3}); // small on screen: few triangles
        for (int k = 0; k < TreeKinds; ++k)
        {
            const auto seed = static_cast<std::uint32_t>(11 + k);
            const auto crown = ivfproc::ellipsoidPoints({0.0f, 4.6f, 0.0f}, {2.2f, 1.9f, 2.2f}, 320, seed);
            ivfproc::ColonizationSettings growth;
            growth.influenceRadius = 2.0f;
            growth.killRadius = 0.5f;
            growth.segmentLength = 0.25f;
            growth.tropism = {0.0f, 0.2f, 0.0f};
            growth.tipRadius = 0.015f;
            auto tree = ivfproc::colonize(crown, growth);
            ivfproc::addLeaves(tree, {.maxRadius = 0.04f, .spacing = 0.3f, .sizeRange = {0.45f, 0.62f}, .spread = 60.0f,
                                      .droop = 0.3f, .seed = seed});
            const MeshData wood = ivfproc::branchMesh(tree, {.sides = 6, .minSides = 3, .minRadius = 0.025f});
            const MeshData leaves = ivfproc::bakeInstances(leafModel, tree.leaves, 0.15f);
            m_treeTriangles += (wood.indices.size() + leaves.indices.size()) / TreeKinds;
            m_wood[static_cast<std::size_t>(k)] = instanced(wood, bark);
            m_foliage[static_cast<std::size_t>(k)] = instanced(leaves, foliage);
        }

        rebuild();
        ivf::logInfo(std::format("{} shapes, {} instances; trees of {} triangles", m_shapes, m_instances, m_treeTriangles), "City");

        cameraManipulator()->setCameraPosition({95.0f, 70.0f, 105.0f});
        cameraManipulator()->setCameraTarget({0.0f, 0.0f, 0.0f});
        cameraManipulator()->setFarZ(2000.0);

        addShortcutHelp("P", "Walk in the streets / fly again", "City");
        addShortcutHelp("W A S D, arrows", "Walk (Shift: run)", "City");
        addShortcutHelp("Left drag", "Look around while walking", "City");
        if (const char *walk = std::getenv("IVF2_CITY_WALK"); walk != nullptr && std::string_view(walk) == "1")
            setWalking(true);
        return 0;
    }

    // Ray casts against the triangles only, up to @p maxDistance
    static PickOptions pickOptions(float maxDistance)
    {
        PickOptions options;
        options.boundsFallback = false;
        options.maxDistance = maxDistance;
        return options;
    }

    // Where the walker stands: the highest surface at most a step above the feet
    float groundAt(glm::vec2 p, float feet) const
    {
        const Ray down{{p.x, feet + StepHeight, p.y}, {0.0f, -1.0f, 0.0f}};
        const RayHit hit = ivf::pick(m_colliders, down, pickOptions(StepHeight + 2.0f));
        return hit ? hit.position.y : 0.0f;
    }

    // A wall, shop front or door within the body's radius in direction @p dir (a unit vector), at
    // two heights: above the kerbs and at the shop windows
    bool blocked(glm::vec2 from, glm::vec2 dir, float distance) const
    {
        for (const float height : {0.3f, 1.2f})
        {
            const Ray ray{{from.x, m_feet.y + height, from.y}, {dir.x, 0.0f, dir.y}};
            if (ivf::pick(m_colliders, ray, pickOptions(distance + BodyRadius)))
                return true;
        }
        return false;
    }

    glm::vec3 viewDirection() const
    {
        return {std::cos(m_pitch) * std::sin(m_yaw), std::sin(m_pitch), -std::cos(m_pitch) * std::cos(m_yaw)};
    }

    void applyWalkCamera()
    {
        const glm::vec3 eye = m_feet + glm::vec3(0.0f, EyeHeight, 0.0f);
        cameraManipulator()->setCameraPosition(eye);
        cameraManipulator()->setCameraTarget(eye + viewDirection());
    }

    void setWalking(bool walking)
    {
        if (walking == m_walking)
            return;
        m_walking = walking;
        m_looking = false;
        auto camera = cameraManipulator();
        camera->setManipulationBlocked(walking);
        if (walking)
        {
            m_flyPosition = camera->cameraPosition();
            m_flyTarget = camera->cameraTarget();
            m_flyNear = camera->nearZ();
            // Start in a street between the blocks (district edge if there is only one block),
            // looking along it
            const float side = static_cast<float>(m_settings.blocks) * 43.0f;
            const float x = -0.5f * side + 43.0f * static_cast<float>(m_settings.blocks / 2);
            m_feet = {x, 0.0f, -0.5f * side + 6.0f};
            m_feet.y = groundAt({m_feet.x, m_feet.z}, 0.0f);
            m_yaw = 3.14159265f; // towards +z
            m_pitch = 0.05f;
            camera->setNearZ(0.1);
            applyWalkCamera();
        }
        else
        {
            camera->setNearZ(m_flyNear);
            camera->setCameraPosition(m_flyPosition);
            camera->setCameraTarget(m_flyTarget);
        }
    }

    void updateWalking(float dt)
    {
        if (ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput)
            return;
        GLFWwindow *window = ref();
        auto down = [window](int key) { return glfwGetKey(window, key) == GLFW_PRESS; };
        glm::vec2 move{0.0f};
        if (down(GLFW_KEY_W) || down(GLFW_KEY_UP))
            move.y += 1.0f;
        if (down(GLFW_KEY_S) || down(GLFW_KEY_DOWN))
            move.y -= 1.0f;
        if (down(GLFW_KEY_D) || down(GLFW_KEY_RIGHT))
            move.x += 1.0f;
        if (down(GLFW_KEY_A) || down(GLFW_KEY_LEFT))
            move.x -= 1.0f;
        if (move != glm::vec2(0.0f))
        {
            const float speed = (down(GLFW_KEY_LEFT_SHIFT) || down(GLFW_KEY_RIGHT_SHIFT)) ? 12.0f : 4.0f;
            const glm::vec2 forward{std::sin(m_yaw), -std::cos(m_yaw)};
            const glm::vec2 right{std::cos(m_yaw), std::sin(m_yaw)};
            const glm::vec2 delta = glm::normalize(forward * move.y + right * move.x) * speed * std::min(dt, 0.1f);
            // Slide along walls: each axis on its own
            glm::vec2 p{m_feet.x, m_feet.z};
            if (delta.x != 0.0f && !blocked(p, {delta.x > 0.0f ? 1.0f : -1.0f, 0.0f}, std::abs(delta.x)))
                p.x += delta.x;
            if (delta.y != 0.0f && !blocked(p, {0.0f, delta.y > 0.0f ? 1.0f : -1.0f}, std::abs(delta.y)))
                p.y += delta.y;
            m_feet = {p.x, groundAt(p, m_feet.y), p.y};
        }
        applyWalkCamera();
    }

    void doKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods) override
    {
        // While walking, W A S D move the walker instead of the scene window's shortcuts
        const bool typing = ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput;
        const bool plain = !(mods.control() || mods.alt() || mods.super());
        const bool walkKey =
            key == ivf::Key::W || key == ivf::Key::A || key == ivf::Key::S || key == ivf::Key::D;
        if (m_walking && !typing && plain && walkKey)
        {
            GLFWWindow::doKey(key, scancode, action, mods);
            return;
        }
        GLFWSceneWindow::doKey(key, scancode, action, mods);
    }

    void onKey(ivf::Key key, int /*scancode*/, ivf::InputAction action, ivf::Modifiers mods) override
    {
        if (action != ivf::InputAction::Press || mods.control() || mods.alt() || mods.super())
            return;
        if (ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput)
            return;
        if (key == ivf::Key::P)
            setWalking(!m_walking);
    }

    void onMouseButton(ivf::MouseButton button, ivf::InputAction action, ivf::Modifiers /*mods*/) override
    {
        const bool overUi = ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureMouse;
        if (button == ivf::MouseButton::Left)
            m_looking = m_walking && action == ivf::InputAction::Press && !overUi;
        m_lastX = mouseX();
        m_lastY = mouseY();
    }

    void onMousePosition(double x, double y) override
    {
        if (m_looking)
        {
            constexpr float sensitivity = 0.0035f;
            m_yaw += static_cast<float>(x - m_lastX) * sensitivity;
            m_pitch = std::clamp(m_pitch - static_cast<float>(y - m_lastY) * sensitivity, -1.3f, 1.3f);
        }
        m_lastX = x;
        m_lastY = y;
    }

    void rebuild()
    {
        if (m_building.valid())
        {
            m_pending = true; // the newest settings are built when the running build is done
            return;
        }
#if defined(__EMSCRIPTEN__)
        const auto policy = std::launch::deferred; // no threads in the browser
#else
        const auto policy = m_unattended ? std::launch::deferred : std::launch::async;
#endif
        m_building = std::async(policy, buildCity, m_settings);
        if (policy == std::launch::deferred)
            apply(m_building.get());
    }

    void apply(const City &city)
    {
        m_shapes = city.grammar.shapes;
        m_milliseconds = city.milliseconds;
        m_triangles = 0;
        m_instances = 0;
        for (auto &[name, node] : m_geometry)
            node->createFromMeshData(MeshData{});
        for (const auto &[name, mesh] : city.grammar.meshes)
        {
            auto &node = m_geometry[name];
            if (!node)
            {
                node = MeshNode::create();
                const auto material = m_materials.find(name);
                node->setMaterial(material != m_materials.end() ? material->second : m_default);
                add(node);
            }
            node->createFromMeshData(mesh);
            m_triangles += mesh.indices.size();
        }
        for (auto &[name, node] : m_modules)
        {
            node->clearInstances();
            if (const auto it = city.grammar.modules.find(name); it != city.grammar.modules.end())
            {
                ivfproc::addInstances(*node, it->second);
                m_instances += it->second.size();
            }
        }
        for (std::size_t k = 0; k < TreeKinds; ++k)
        {
            m_wood[k]->clearInstances();
            m_foliage[k]->clearInstances();
            ivfproc::addInstances(*m_wood[k], city.trees[k]);
            ivfproc::addInstances(*m_foliage[k], city.trees[k], 0.1f);
            m_instances += city.trees[k].size();
        }

        // The walker collides with the grammar's geometry (walls, roofs, pavement) and modules
        m_colliders.clear();
        for (const auto &[name, node] : m_geometry)
            node->collect(m_colliders, CollectState{});
        if (!m_openings)
            m_openings = MeshNode::create();
        m_openings->createFromMeshData(city.openings);
        m_openings->collect(m_colliders, CollectState{});
        if (m_walking)
            m_feet.y = groundAt({m_feet.x, m_feet.z}, m_feet.y);
    }

    void onUpdate() override
    {
        if (m_building.valid() && m_building.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            apply(m_building.get());
            if (m_pending)
            {
                m_pending = false;
                rebuild();
            }
        }
        if (m_walking)
            updateWalking(static_cast<float>(frameTime()));
    }

    void onDrawUi() override
    {
        placeNextWindow(PanelPlacement::TopLeft);
        ImGui::SetNextWindowSize({ImGui::GetFontSize() * 16.0f, 0.0f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("City");
        bool changed = false;
        changed |= ImGui::Combo("Rules", &m_settings.rules, "C++\0JSON\0");
        changed |= ImGui::InputInt("Seed", &m_settings.seed);
        changed |= ImGui::SliderInt("Blocks", &m_settings.blocks, 1, 20);
        changed |= ImGui::SliderFloat("Parks", &m_settings.parks, 0.0f, 1.0f);
        changed |= ImGui::SliderInt("Tower floors", &m_settings.maxFloors, 4, 30);
        changed |= ImGui::SliderFloat("Tree spacing", &m_settings.treeSpacing, 4.0f, 20.0f);
        if (changed)
            rebuild();
        bool walking = m_walking;
        if (ImGui::Checkbox("Walk (P)", &walking))
            setWalking(walking);
        if (m_walking)
            ImGui::TextDisabled("W A S D: walk, Shift: run, drag: look");
        ImGui::Separator();
        ImGui::Text("%zu shapes in %.0f ms", m_shapes, m_milliseconds);
        ImGui::Text("%zu triangles, %zu instances", m_triangles, m_instances);
        ImGui::Text("Trees: %zu triangles each", m_treeTriangles);
        if (m_building.valid())
            ImGui::TextDisabled("Building...");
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

    auto win = CityWindow::create(1280, 720, "Procedural city");
    app->addWindow(win);
    return app->loop();
}
