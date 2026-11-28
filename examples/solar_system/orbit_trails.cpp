#include "orbit_trails.h"

#include <ivf/material.h>

#include <cmath>

using namespace solar_ui;

OrbitTrails::OrbitTrails() : ivf::MeshNode()
{
    auto material = ivf::Material::create();
    material->setUseLighting(false);
    material->setUseVertexColor(true);
    this->setMaterial(material);
    this->setCastShadows(false);
}

std::shared_ptr<OrbitTrails> OrbitTrails::create()
{
    return std::make_shared<OrbitTrails>();
}

void OrbitTrails::reset(const std::vector<glm::vec3> &positions, const std::vector<glm::vec4> &colors, int length)
{
    m_length = length;
    m_count = positions.size();
    m_head = 0;
    this->clear();

    if (m_length < 2 || m_count == 0)
    {
        m_history.clear();
        return;
    }

    // Every trail starts collapsed at its planet
    m_history.assign(m_count * static_cast<size_t>(m_length), glm::vec3(0.0f));
    for (size_t p = 0; p < m_count; ++p)
        for (int k = 0; k < m_length; ++k)
            m_history[p * static_cast<size_t>(m_length) + static_cast<size_t>(k)] = positions[p];

    // Two vertices per segment; the colour depends only on the age, so it is set once
    const int segments = m_length - 1;
    this->newMesh(static_cast<int>(m_count) * segments * 2, 0, GL_LINES, GL_DYNAMIC_DRAW);
    auto mesh = this->mesh();
    mesh->begin(GL_LINES);
    for (size_t p = 0; p < m_count; ++p)
    {
        const glm::vec4 c = p < colors.size() ? colors[p] : glm::vec4(1.0f);
        for (int k = 0; k < segments; ++k)
            for (int end = 0; end < 2; ++end)
            {
                const float age = static_cast<float>(k + end) / static_cast<float>(segments);
                const float fade = std::pow(1.0f - age, 1.5f);
                mesh->color4f(c.r * fade, c.g * fade, c.b * fade, 1.0f);
                mesh->normal3f(0.0f, 1.0f, 0.0f);
                mesh->vertex3f(positions[p]);
            }
    }
    mesh->end();
    this->updateVertices();
}

void OrbitTrails::record(const std::vector<glm::vec3> &positions)
{
    if (m_history.empty() || positions.size() != m_count)
        return;

    m_head = (m_head + 1) % m_length;
    const size_t len = static_cast<size_t>(m_length);
    for (size_t p = 0; p < m_count; ++p)
        m_history[p * len + static_cast<size_t>(m_head)] = positions[p];

    // Segment k runs from the position of age k to that of age k + 1 (age 0: newest)
    auto vertices = this->mesh()->vertices();
    GLuint idx = 0;
    for (size_t p = 0; p < m_count; ++p)
    {
        const glm::vec3 *trail = &m_history[p * len];
        for (int k = 0; k < m_length - 1; ++k)
        {
            const glm::vec3 &a = trail[(m_head - k + m_length) % m_length];
            const glm::vec3 &b = trail[(m_head - k - 1 + m_length) % m_length];
            vertices->setVertex(idx++, a.x, a.y, a.z);
            vertices->setVertex(idx++, b.x, b.y, b.z);
        }
    }
    this->updateVertices();
}

int OrbitTrails::length() const
{
    return m_length;
}
