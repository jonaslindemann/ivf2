#pragma once

#include <algorithm>
#include <functional>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

namespace ivf {

/**
 * @brief Singleton for scheduling one-shot and repeating callbacks by elapsed time or frame count.
 *
 * GLFWSceneWindow calls update() automatically each frame.
 *
 * Usage:
 * @code
 * // Fire once after 2 seconds
 * TimerManager::instance()->after(2.0f, []{ spawnEnemy(); });
 *
 * // Fire every 0.5 seconds
 * int id = TimerManager::instance()->every(0.5f, []{ pulse(); });
 *
 * // Cancel a repeating timer
 * TimerManager::instance()->cancel(id);
 * @endcode
 */
class TimerManager {
private:
    struct Entry {
        int   id{0};
        float interval{0.0f};
        float remaining{0.0f};
        int   framesRemaining{-1};  // -1 = time-based
        bool  repeat{false};
        bool  cancelled{false};
        std::function<void()> callback;
    };

    std::vector<Entry> m_entries;
    std::vector<Entry> m_pending; ///< Timers added by a callback during update().
    bool m_updating{false};
    int m_nextId{1};

    int add(Entry entry)
    {
        // Adding to m_entries while update() goes through them would invalidate the callback's entry
        entry.id = m_nextId++;
        (m_updating ? m_pending : m_entries).push_back(std::move(entry));
        return m_nextId - 1;
    }

    static TimerManager* m_instance;
    TimerManager() = default;

public:
    static TimerManager* instance()
    {
        if (!m_instance)
            m_instance = new TimerManager();
        return m_instance;
    }

    /**
     * Schedule a one-shot callback after `seconds` elapsed game time.
     * Returns a cancellable ID.
     */
    int after(float seconds, std::function<void()> callback)
    {
        return add({0, seconds, seconds, -1, false, false, std::move(callback)});
    }

    /**
     * Schedule a repeating callback every `seconds` game time.
     * Returns a cancellable ID.
     */
    int every(float seconds, std::function<void()> callback)
    {
        return add({0, seconds, seconds, -1, true, false, std::move(callback)});
    }

    /**
     * Schedule a one-shot callback after `frames` frames.
     * Returns a cancellable ID.
     */
    int afterFrames(int frames, std::function<void()> callback)
    {
        return add({0, 0.0f, 0.0f, frames, false, false, std::move(callback)});
    }

    /** Cancel a timer by ID. Safe to call from inside a callback. */
    void cancel(int id)
    {
        for (auto* entries : {&m_entries, &m_pending})
            for (auto& e : *entries)
                if (e.id == id) { e.cancelled = true; return; }
    }

    /** Cancel all pending timers. Safe to call from inside a callback. */
    void clear()
    {
        m_pending.clear();
        if (!m_updating)
            m_entries.clear();
        for (auto& e : m_entries)
            e.cancelled = true;
    }

    /** Update all timers. Called automatically by GLFWSceneWindow. */
    void update(float dt)
    {
        m_updating = true;
        for (auto& e : m_entries) {
            if (e.cancelled) continue;
            if (e.framesRemaining >= 0) {
                if (--e.framesRemaining <= 0) {
                    e.callback();
                    e.cancelled = true;
                }
            } else {
                e.remaining -= dt;
                if (e.remaining <= 0.0f) {
                    e.callback();
                    if (e.repeat)
                        e.remaining = e.interval;
                    else
                        e.cancelled = true;
                }
            }
        }
        m_updating = false;
        std::erase_if(m_entries, [](const Entry& e) { return e.cancelled; });
        std::move(m_pending.begin(), m_pending.end(), std::back_inserter(m_entries));
        m_pending.clear();
    }
};

} // namespace ivf
