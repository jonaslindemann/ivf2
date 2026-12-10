#include <ivf/gl_owner.h>

#include <ivf/render_context.h>

using namespace ivf;

void GlOwner::capture()
{
    m_context = RenderContext::current();
    m_lifetime = m_context != nullptr ? m_context->lifetime() : std::weak_ptr<const void>();
}

bool GlOwner::isCurrent() const
{
    return m_context == nullptr || (!m_lifetime.expired() && m_context->isCurrent());
}

void GlOwner::release(std::function<void()> work) const
{
    if (m_context == nullptr)
    {
        work();
        return;
    }
    if (m_lifetime.expired())
        return;
    if (m_context->isCurrent())
        work();
    else
        m_context->deleteLater(std::move(work));
}
