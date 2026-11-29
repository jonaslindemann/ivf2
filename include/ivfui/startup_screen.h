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
 * @brief Loading screen with the latest log messages, and the error screen when setup fails.
 *
 * GLFWWindow shows it while doSetup() runs (see GLFWWindow::setStartupScreen()); a log sink
 * passes it the messages. While loading it shows a spinner, a title and the last three
 * messages, the newest brightest; when setup fails, the recent messages with the error in
 * red and a Quit button. Warnings are amber, errors red.
 *
 * The class only collects lines and draws with ImGui (on the background draw list, so it
 * needs an ImGui frame); the window clears, starts the frame and swaps.
 */
class StartupScreen {
public:
    enum class Level { Info, Warning, Error };

    struct Line {
        Level level;
        std::string text;
    };

private:
    mutable std::mutex m_mutex;
    std::deque<Line> m_lines;
    bool m_failed{false};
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

    /** @brief Text in the bottom-right corner, such as the library and OpenGL versions. */
    void setFooter(const std::string &footer);

    /**
     * @brief Draw the screen into the current ImGui frame.
     * @param time Seconds, for the spinner.
     * @param mono Font for the log lines (nullptr: the current font).
     * @return True when the user asked to quit (error screen: Quit button or Esc).
     */
    bool draw(double time, ImFont *mono);

    /** @brief The background colour (the window clears to it before drawing). */
    [[nodiscard]] static ImVec4 backgroundColor();
};

using StartupScreenPtr = std::unique_ptr<StartupScreen>;

} // namespace ivfui
