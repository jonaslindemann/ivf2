#pragma once

/**
 * @file process_runner.h
 * @brief Starts one example as a child process and watches it.
 */

#include <ivf/result.h>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace launcher {

/**
 * @brief One child process at a time: start, poll, kill.
 *
 * The child gets the launcher's environment plus the given variables. It is killed when the
 * runner is destroyed (on Windows also if the launcher crashes: the child is in a job object
 * that closes with the launcher).
 */
class ProcessRunner {
public:
    enum class State {
        Idle,    ///< Nothing started yet.
        Running, ///< The child is running.
        Exited,  ///< The child has exited; see exitCode().
    };

    using Environment = std::vector<std::pair<std::string, std::string>>;

    ProcessRunner();
    ~ProcessRunner();
    ProcessRunner(const ProcessRunner &) = delete;
    ProcessRunner &operator=(const ProcessRunner &) = delete;

    /**
     * @brief Start @p exe in @p workDir with @p env added to the environment.
     *
     * A variable with an empty value is removed from the child's environment.
     */
    [[nodiscard]] ivf::Result<void> start(const std::filesystem::path &exe, const std::filesystem::path &workDir,
                                          const Environment &env, const std::vector<std::string> &args = {});

    /** @brief Check on the child; call once per frame. */
    State poll();

    /** @brief Terminate the child if it is running. */
    void kill();

    [[nodiscard]] State state() const
    {
        return m_state;
    }
    [[nodiscard]] bool running() const
    {
        return m_state == State::Running;
    }

    /** @brief Exit code of the last child (valid in State::Exited). */
    [[nodiscard]] int exitCode() const
    {
        return m_exitCode;
    }

    /** @brief True if the last child was stopped with kill(). */
    [[nodiscard]] bool killed() const
    {
        return m_killed;
    }

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    State m_state{State::Idle};
    int m_exitCode{0};
    bool m_killed{false};
};

/** @brief Open a URL, file or folder with the desktop's default application. */
void openWithSystem(const std::string &target);

} // namespace launcher
