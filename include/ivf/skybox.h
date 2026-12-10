#pragma once

/**
 * @file skybox.h
 * @brief Renders a cubemap skybox behind everything in the scene.
 *
 * @code
 * auto cm = Cubemap::create();
 * cm->loadFromDirectory("textures/skybox");
 *
 * auto sky = Skybox::create(cm);
 * scene->add(sky);  // add before other nodes — it draws first with depth-write off
 * @endcode
 *
 * Skybox::doDraw() temporarily disables depth writes and uses a cube-map
 * projection that follows the camera but ignores translation.
 */

#include <ivf/node.h>
#include <ivf/gl_owner.h>
#include <ivf/cubemap.h>

namespace ivf {

class Skybox : public Node {
public:
    explicit Skybox(CubemapPtr cubemap = nullptr);
    ~Skybox() override;

    [[nodiscard]] static std::shared_ptr<Skybox> create(CubemapPtr cubemap = nullptr);

    void setCubemap(CubemapPtr cubemap)    { m_cubemap  = cubemap; }
    void setExposure(float exposure)       { m_exposure = exposure; }
    /**
     * @brief Mip level to show (default 0, sharp). Higher levels of a cube map with mip
     *        levels, such as EnvironmentMap::cubemap(), give a blurred background.
     */
    void setLod(float lod)                 { m_lod = lod; }
    [[nodiscard]] float lod() const        { return m_lod; }
    CubemapPtr cubemap() const             { return m_cubemap; }

    void doSetup() override;
    void doDraw()  override;

private:
    CubemapPtr m_cubemap;
    float      m_exposure{1.0f};
    float      m_lod{0.0f};

    GLuint m_vao{0}, m_program{0};
    GlOwner m_glOwner; ///< Context of the OpenGL objects.
    bool   m_gpuReady{false};

    void initGPU();
    void releaseGPU();
};

using SkyboxPtr = std::shared_ptr<Skybox>;

} // namespace ivf
