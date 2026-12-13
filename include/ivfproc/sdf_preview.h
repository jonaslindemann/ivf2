#pragma once

/**
 * @file sdf_preview.h
 * @brief A node that ray marches an Sdf on the GPU: instant feedback while a mesh is built.
 *
 * @code
 * auto preview = ivfproc::SdfPreview::create();
 * if (!preview->setSdf(shape))   // compiles the shape's GLSL
 *     return -1;                 // (the compile error is logged)
 * add(preview);
 * @endcode
 *
 * The node draws the shape's bounding box with a fragment shader that marches each pixel's ray
 * through Sdf::glsl(), shades the hit with a simple two-light model and writes its depth, so the
 * preview intersects correctly with other geometry. Changing the shape recompiles the program
 * (a few milliseconds; much faster than meshing a fine grid). Uniform scaling of the node is
 * fine; non-uniform scaling distorts the distances.
 */

#include <ivfproc/noise_glsl.h>
#include <ivfproc/sdf.h>

#include <ivf/mesh_node.h>
#include <ivf/result.h>
#include <ivf/shader_material.h>

#include <glm/glm.hpp>

#include <memory>
#include <string>

namespace ivfproc {

class SdfPreview : public ivf::MeshNode {
public:
    SdfPreview();

    [[nodiscard]] static std::shared_ptr<SdfPreview> create();

    /** @brief Show @p sdf (compiles its shader; needs a current OpenGL context). */
    [[nodiscard]] ivf::Result<void> setSdf(const Sdf &sdf);

    /** @brief The shape shown. */
    [[nodiscard]] const Sdf &sdf() const
    {
        return m_sdf;
    }

    /** @brief Surface colour. */
    void setColor(glm::vec3 color);
    [[nodiscard]] glm::vec3 color() const
    {
        return m_color;
    }

    /** @brief Most marching steps per pixel (default 160); more for thin or distorted shapes. */
    void setMaxSteps(int steps);
    [[nodiscard]] int maxSteps() const
    {
        return m_maxSteps;
    }

    /** @brief Fraction of the distance stepped (default 0.9; lower for twisted or displaced shapes). */
    void setStepScale(float scale);
    [[nodiscard]] float stepScale() const
    {
        return m_stepScale;
    }

    /** @brief Light direction (towards the light, in the node's space). */
    void setLightDirection(glm::vec3 direction);
    [[nodiscard]] glm::vec3 lightDirection() const
    {
        return m_light;
    }

    /** @brief The vertex shader of the preview. */
    [[nodiscard]] static std::string vertexShaderSource();

    /** @brief The fragment shader of the preview for @p sdf (with noise_glsl if it needs it). */
    [[nodiscard]] static std::string fragmentShaderSource(const Sdf &sdf);

protected:
    void doPreDraw() override;
    void doPostDraw() override;

private:
    void updateUniforms();

    Sdf m_sdf;
    ivf::ShaderMaterialPtr m_material;
    NoiseTexturePtr m_noise;
    std::string m_programName;
    glm::vec3 m_color{0.8f, 0.6f, 0.45f};
    glm::vec3 m_light{0.5f, 0.8f, 0.4f};
    int m_maxSteps{160};
    float m_stepScale{0.9f};
    int m_cullWas{0};
    int m_cullModeWas{0};
};

using SdfPreviewPtr = std::shared_ptr<SdfPreview>;

} // namespace ivfproc
