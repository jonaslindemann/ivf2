#pragma once

/**
 * @file procedural_node.h
 * @brief A mesh node whose geometry comes from a generator, rebuilt in the background.
 *
 * @code
 * auto node = ivfproc::ProceduralNode::create();
 * add(node);
 * ...
 * // Whenever a parameter changes (a slider):
 * node->generate([radius = m_radius, seed = m_seed] {
 *     auto mesh = ivf::MeshData(ivf::geometry::icoSphere(radius, 4));
 *     ivfproc::displace(mesh, [noise = ivfproc::Noise(seed)](glm::vec3 p) { return noise.fbm(p); }, 0.2f);
 *     return mesh;
 * });
 * @endcode
 */

#include <ivf/mesh_data.h>
#include <ivf/mesh_node.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>

namespace ivfproc {

/**
 * @brief A MeshNode built by generation jobs.
 *
 * generate() takes a job: a function returning MeshData that captures everything it needs by
 * value (it runs on a worker thread, so it must not touch the scene or OpenGL). One job runs at
 * a time; while it runs, only the newest further job is kept. The finished mesh replaces the
 * node's geometry when the scene is next collected for drawing (on the render thread).
 *
 * Generation runs synchronously, inside generate(), when asynchronous generation is off
 * (setAsync(false)), in web builds (no threads) and in unattended runs (IVF2_EXIT_AFTER_FRAMES
 * or IVF2_SCREENSHOT: screenshots never show a half-built scene).
 *
 * Subclasses with parameters override job() and call regenerate() when they change (also
 * done for properties edited in the scene inspector, through onPropertyChanged()).
 */
class ProceduralNode : public ivf::MeshNode {
public:
    /** @brief A generation job: returns the new geometry; runs on a worker thread. */
    using Job = std::function<ivf::MeshData()>;

    /** @brief Timings and sizes of the last build. */
    struct Stats {
        double milliseconds{0.0}; ///< Time the last job took.
        std::size_t vertices{0};  ///< Vertices of the current geometry.
        std::size_t triangles{0}; ///< Triangles of the current geometry.
        std::uint64_t builds{0};  ///< Jobs completed.
    };

    ProceduralNode();
    ~ProceduralNode() override;

    [[nodiscard]] static std::shared_ptr<ProceduralNode> create();

    /** @brief Build new geometry with @p job (see the class description). */
    void generate(Job job);

    /** @brief generate(job()): rebuild from the node's own parameters (subclasses). */
    void regenerate();

    /** @brief The subclass's job for its current parameters; empty by default. */
    [[nodiscard]] virtual Job job() const;

    /** @brief Run jobs on a worker thread (default) or inside generate(). */
    void setAsync(bool async);

    /** @brief Whether jobs run on a worker thread (false where threads are not used). */
    [[nodiscard]] bool async() const;

    /** @brief A job is running or waiting. */
    [[nodiscard]] bool building() const;

    /** @brief Wait for the running and pending jobs and apply their result (tests, export). */
    void finish();

    [[nodiscard]] const Stats &stats() const
    {
        return m_stats;
    }

    void collect(ivf::RenderQueue &queue, const ivf::CollectState &state) override;

protected:
    void onPropertyChanged(const std::string &propertyName) override;

private:
    struct Result {
        ivf::MeshData mesh;
        double milliseconds{0.0};
        bool ok{false};
    };

    static Result run(const Job &job);
    void start(Job job);
    void apply(Result result);
    void poll(bool wait);

    std::future<Result> m_running;
    Job m_pending;
    bool m_async{true};
    Stats m_stats;
};

using ProceduralNodePtr = std::shared_ptr<ProceduralNode>;

} // namespace ivfproc
