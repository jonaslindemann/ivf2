#include <ivfproc/mesh_ops.h>
#include <ivfproc/procedural_node.h>

#include <ivf/logger.h>

#include <cstdlib>
#include <exception>

using namespace ivfproc;

namespace {

// Unattended runs (visual tests, screenshots) build synchronously
bool unattended()
{
    for (const char *name : {"IVF2_EXIT_AFTER_FRAMES", "IVF2_SCREENSHOT"})
        if (const char *value = std::getenv(name); value != nullptr && value[0] != '\0')
            return true;
    return false;
}

bool threadsAvailable()
{
#if defined(__EMSCRIPTEN__)
    return false;
#else
    return true;
#endif
}

} // namespace

ProceduralNode::ProceduralNode() : m_async(threadsAvailable() && !unattended())
{}

ProceduralNode::~ProceduralNode()
{
    // A running job only touches its own data: wait for it so the thread does not outlive us
    if (m_running.valid())
        m_running.wait();
}

std::shared_ptr<ProceduralNode> ProceduralNode::create()
{
    return std::make_shared<ProceduralNode>();
}

ProceduralNode::Job ProceduralNode::job() const
{
    return {};
}

void ProceduralNode::regenerate()
{
    if (auto j = job())
        generate(std::move(j));
}

void ProceduralNode::setAsync(bool async)
{
    m_async = async && threadsAvailable();
}

bool ProceduralNode::async() const
{
    return m_async;
}

bool ProceduralNode::building() const
{
    return m_running.valid() || static_cast<bool>(m_pending);
}

ProceduralNode::Result ProceduralNode::run(const Job &job)
{
    Result result;
    const auto start = std::chrono::steady_clock::now();
    try
    {
        result.mesh = job();
        ensureAttributes(result.mesh);
        result.ok = true;
    } catch (const std::exception &e)
    {
        ivf::logError(std::string("Generation failed: ") + e.what(), "ProceduralNode");
    }
    result.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return result;
}

void ProceduralNode::generate(Job job)
{
    if (!job)
        return;
    if (!m_async)
    {
        apply(run(job));
        return;
    }
    if (m_running.valid())
        m_pending = std::move(job); // the newest wins; started when the running one is done
    else
        start(std::move(job));
}

void ProceduralNode::start(Job job)
{
    m_running = std::async(std::launch::async, [job = std::move(job)] { return run(job); });
}

void ProceduralNode::apply(Result result)
{
    if (!result.ok)
        return;
    m_stats.milliseconds = result.milliseconds;
    m_stats.vertices = result.mesh.positions.size();
    m_stats.triangles = result.mesh.indices.size();
    ++m_stats.builds;
    createFromMeshData(result.mesh);
}

void ProceduralNode::poll(bool wait)
{
    while (m_running.valid())
    {
        if (!wait && m_running.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        apply(m_running.get());
        if (m_pending)
        {
            Job next = std::move(m_pending);
            m_pending = {};
            start(std::move(next));
        }
    }
}

void ProceduralNode::finish()
{
    poll(true);
}

void ProceduralNode::collect(ivf::RenderQueue &queue, const ivf::CollectState &state)
{
    // A finished job's mesh goes in before the draw items are made
    poll(false);
    MeshNode::collect(queue, state);
}

void ProceduralNode::onPropertyChanged(const std::string &propertyName)
{
    MeshNode::onPropertyChanged(propertyName);
    regenerate();
}
