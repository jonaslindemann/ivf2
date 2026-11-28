#pragma once

#include <memory>
#include <vector>

#include <ivf/mesh_node.h>

#include <glm/glm.hpp>

namespace solar_ui {

/**
 * Orbit trails of all planets in one line mesh (one draw call).
 *
 * Each planet keeps the last `length` positions in a ring buffer; record() adds the current
 * positions once per frame. A trail is drawn as segments from the newest to the oldest
 * position, fading from the planet's colour to black, so only the vertex positions change
 * from frame to frame.
 */
class OrbitTrails : public ivf::MeshNode {
private:
    int m_length{0};
    size_t m_count{0};
    int m_head{0};
    std::vector<glm::vec3> m_history; // m_count * m_length positions

public:
    OrbitTrails();

    static std::shared_ptr<OrbitTrails> create();

    /** Start trails of @p length positions for planets at @p positions with @p colors. */
    void reset(const std::vector<glm::vec3> &positions, const std::vector<glm::vec4> &colors, int length);

    /** Add the current positions (one per planet, in the order given to reset()). */
    void record(const std::vector<glm::vec3> &positions);

    [[nodiscard]] int length() const;
};

using OrbitTrailsPtr = std::shared_ptr<OrbitTrails>;

} // namespace solar_ui
