#pragma once

/**
 * @file startup_screen.h
 * @brief The screen a window shows while its setup runs: a spinner and the latest log messages.
 */

#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <imgui.h>

namespace ivfui {

/**
 * @brief Loading screen with the latest log messages, and the screens after setup.
 *
 * GLFWWindow shows it while doSetup() runs (see GLFWWindow::setStartupScreen()); a log sink
 * passes it the messages. It has three states:
 * - Loading: a spinner, "Loading scene" and the last three messages, the newest brightest.
 * - Ready (GLFWWindow::setStartupDelay()): "Scene loaded", the messages that fit, a bar
 *   counting down the delay; a click or key press continues at once.
 * - Failed: "Could not load the scene", the messages that fit and a Quit button (or Esc).
 *
 * Warnings are amber, errors red. The class only collects lines and draws with ImGui (on the
 * background draw list, so it needs an ImGui frame); the window clears, starts the frame and
 * swaps.
 */
class StartupScreen {
public:
    enum class Level { Info, Warning, Error };

    /** @brief What the user asked for in draw(). */
    enum class Action { None, Continue, Quit };

    struct Line {
        Level level;
        std::string text;
    };

private:
    mutable std::mutex m_mutex;
    std::deque<Line> m_lines;
    bool m_failed{false};
    bool m_ready{false};
    double m_readyStart{0.0};
    double m_readyDuration{0.0};
    std::string m_footer;

public:
    StartupScreen() = default;

    [[nodiscard]] static std::unique_ptr<StartupScreen> create();

    /** @brief Add a message (thread safe). Messages with several lines add one line each. */
    void add(Level level, const std::string &message);

    /** @brief The collected lines, oldest first (at most the last 200). */
    [[nodiscard]] std::vector<Line> lines() const;

    /**
     * @brief Switch to the error screen.
     * @param errorCode The setup's return value, named in an added line if nothing logged an error.
     */
    void setFailed(int errorCode);

    /** @brief True after setFailed(). */
    [[nodiscard]] bool failed() const;

    /**
     * @brief Switch to the ready screen, shown for a while after a successful setup.
     * @param now Current time in seconds (the clock passed to draw()).
     * @param duration How long it is shown, for the countdown bar.
     */
    void setReady(double now, double duration);

    /** @brief True after setReady(). */
    [[nodiscard]] bool ready() const;

    /** @brief True when the ready screen's time is up. */
    [[nodiscard]] bool readyElapsed(double now) const;

    /** @brief Text in the bottom-right corner, such as the library and OpenGL versions. */
    void setFooter(const std::string &footer);

    /**
     * @brief Draw the screen into the current ImGui frame.
     * @param time Seconds, for the spinner and the countdown (same clock as setReady()).
     * @param mono Font for the log lines (nullptr: the current font).
     * @return Quit (error screen: Quit button or Esc), Continue (ready screen: click or key)
     *         or None.
     */
    Action draw(double time, ImFont *mono);

    /** @brief The background colour (the window clears to it before drawing). */
    [[nodiscard]] static ImVec4 backgroundColor();
};

using StartupScreenPtr = std::unique_ptr<StartupScreen>;

} // namespace ivfui
