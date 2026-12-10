#pragma once
/**
 * @file gl_owner.h
 * @brief Declares ivf::GlOwner, which frees OpenGL objects in the context they belong to.
 */

#include <functional>
#include <memory>

namespace ivf {

class RenderContext;

/**
 * @class GlOwner
 * @brief The render context an object's OpenGL names belong to.
 *
 * Nodes, textures and programs can outlive the window they were drawn in, or be released
 * while another window's context is current, where the same names mean other objects. A class
 * holding OpenGL names keeps a GlOwner, calls capture() when it creates them and frees them
 * through release().
 */
class GlOwner {
public:
    /** @brief Remember the current RenderContext as the owner. Call it when creating GL objects. */
    void capture();

    /**
     * @brief Delete GL objects: now if the owner is current, the next time it is made current
     * otherwise, and not at all if it was destroyed (the objects went with it).
     * @param work Deletes the objects; copies their names, since it may run later.
     *
     * Runs right away if no RenderContext was current in capture() (a host without one).
     */
    void release(std::function<void()> work) const;

    /**
     * @brief True if the objects can be used in the current context. Objects drawn in several
     * windows, one after the other, create their GL objects anew when this is false.
     */
    [[nodiscard]] bool isCurrent() const;

private:
    RenderContext *m_context{nullptr};
    std::weak_ptr<const void> m_lifetime;
};

} // namespace ivf
