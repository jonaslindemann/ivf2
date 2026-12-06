#pragma once

/**
 * @file corridor_builder.h
 * @brief Builds the museum from the catalog: a lobby, a spine corridor and one wing per hall.
 *
 * Nothing is placed by hand: the layout follows from the number of halls and exhibits. The
 * builder returns the scene and a FloorPlan with the walls and the exhibits' positions, which
 * navigation and the minimap use (they never query the scene graph for layout).
 */

#include "catalog.h"

#include <ivf/composite_node.h>
#include <ivf/environment_map.h>
#include <ivf/material.h>
#include <ivf/mesh_node.h>
#include <ivf/pbr_material.h>
#include <ivf/texture.h>
#include <ivf/transform_node.h>

#include <glm/glm.hpp>

#include <map>
#include <memory>
#include <vector>

namespace launcher {

/** @brief Axis-aligned rectangle in the floor plane (x, z). */
struct Rect {
    glm::vec2 min{0.0f};
    glm::vec2 max{0.0f};

    [[nodiscard]] bool contains(glm::vec2 p) const
    {
        return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y;
    }
    [[nodiscard]] glm::vec2 center() const
    {
        return (min + max) * 0.5f;
    }
};

/** @brief Where an exhibit hangs and where to stand to look at it. */
struct ExhibitSpot {
    int exhibit{-1};                       ///< Index in Catalog::exhibits.
    glm::vec3 canvasCenter{0.0f};          ///< Centre of the picture.
    glm::vec3 normal{0.0f};                ///< Direction the picture faces.
    glm::vec3 standPoint{0.0f};            ///< Eye position in front of it.
    float yaw{0.0f};                       ///< View direction from the stand point (radians, 0 = -Z).
    float width{0.0f};                     ///< Picture width.
    bool lobby{false};                     ///< The large copy in the lobby.
    std::shared_ptr<ivf::MeshNode> canvas; ///< The picture (picked by the mouse).
    ivf::PBRMaterialPtr frameMaterial;     ///< Frame material (gold when current, glows on hover).
    glm::vec3 lightPosition{0.0f};         ///< Where a spot light for the picture hangs.
    glm::vec3 lightTarget{0.0f};           ///< Where it points.
    ivf::MaterialPtr canvasMaterial;       ///< Picture material (dimmed by the search).
};

/** @brief A hall's wing. */
struct HallSpot {
    int hall{-1};
    glm::vec3 entrance{0.0f}; ///< Eye position on the spine in front of the wing.
    float yaw{0.0f};          ///< Looking into the wing.
    glm::vec3 color{1.0f};    ///< Hall colour.
    Rect area;                ///< Floor of the wing.
    int side{0};              ///< -1 left (-x), +1 right (+x).
};

/** @brief The layout of the museum, used for walking, travelling and the minimap. */
struct FloorPlan {
    std::vector<Rect> walls;        ///< Wall footprints (collision).
    std::vector<Rect> floors;       ///< Walkable areas (minimap).
    std::vector<ExhibitSpot> spots; ///< One per exhibit, plus the lobby copy.
    std::vector<HallSpot> halls;    ///< One per hall, in catalog order.
    glm::vec3 start{0.0f};          ///< Start position.
    float startYaw{0.0f};           ///< Start view direction.
    Rect bounds;                    ///< Everything.

    /** @brief The spot of exhibit @p exhibit in its hall (not the lobby copy), or nullptr. */
    [[nodiscard]] const ExhibitSpot *spotOf(int exhibit) const;
};

/** @brief Eye height when walking. */
inline constexpr float EyeHeight = 1.7f;

/** @brief Walnut colour of a frame. */
inline constexpr glm::vec3 FrameColor{0.10f, 0.065f, 0.04f};

/** @brief Direction towards the sun (the sky's and the sun light's). */
[[nodiscard]] glm::vec3 sunDirection();

/** @brief View direction for a yaw (radians, 0 = -Z, positive turns towards +X) and pitch. */
[[nodiscard]] glm::vec3 viewDirection(float yaw, float pitch = 0.0f);

/** @brief Yaw of a direction (inverse of viewDirection()). */
[[nodiscard]] float yawOf(glm::vec3 direction);

/** @brief Colour of hall @p index. */
[[nodiscard]] glm::vec3 hallColor(int index);

/**
 * @brief Builds the scene and floor plan from a catalog.
 *
 * Needs a current OpenGL context (it loads the thumbnails).
 */
class CorridorBuilder {
public:
    explicit CorridorBuilder(const Catalog &catalog);

    /** @brief Build everything; the scene is added to @p root. */
    FloorPlan build(ivf::CompositeNodePtr root);

    /** @brief Thumbnail texture of an exhibit (shared by the canvas and the plaque), or nullptr. */
    [[nodiscard]] ivf::TexturePtr thumbnail(int exhibit) const;

    /** @brief Replace an exhibit's thumbnail (after generating one). */
    void reloadThumbnail(int exhibit, FloorPlan &plan);

private:
    ivf::TexturePtr loadThumbnail(const std::filesystem::path &file, bool grey);
    ivf::PBRMaterialPtr pbr(glm::vec3 albedo, float roughness, float metallic = 0.0f);
    void addWall(ivf::CompositeNodePtr root, FloorPlan &plan, glm::vec2 a, glm::vec2 b, float height);
    void addLabel(ivf::CompositeNodePtr root, const std::string &text, glm::vec3 pos, glm::vec3 normal, float size,
                  glm::vec3 color);
    ExhibitSpot addExhibit(ivf::CompositeNodePtr root, int exhibit, glm::vec3 wallPoint, glm::vec3 normal, float width,
                           bool lobby, glm::vec3 hallColor);

    const Catalog &m_catalog;
    std::map<int, ivf::TexturePtr> m_thumbnails;
    ivf::MaterialPtr m_wallMaterial;
    ivf::EnvironmentMapPtr m_environment;
};

} // namespace launcher
