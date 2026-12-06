#pragma once

/**
 * @file code_view.h
 * @brief ImGui viewer for an example's source files with C++ syntax colouring.
 */

#include <imgui.h>

#include <filesystem>
#include <string>
#include <vector>

namespace launcher {

/** @brief Kinds of tokens the viewer colours. */
enum class TokenKind {
    Text,
    Keyword,
    Type,
    String,
    Number,
    Comment,
    Preprocessor,
    Library, ///< Names qualified with an ivf2 namespace (ivf::, ivfui::, ...).
    Heading, ///< Markdown headings.
};

/** @brief A token: a range of a line and its kind. */
struct Token {
    int start{0};
    int length{0};
    TokenKind kind{TokenKind::Text};
};

/** @brief File types the tokenizer knows. */
enum class SourceLanguage {
    Cpp,
    CMake,
    Markdown,
    Plain
};

/** @brief The language of @p file from its name. */
[[nodiscard]] SourceLanguage languageOf(const std::filesystem::path &file);

/** @brief What a line starts inside of (carried from one line to the next). */
struct LexState {
    bool blockComment{false}; ///< Inside /* ... */.
    bool rawString{false};    ///< Inside R"delim( ... )delim".
    std::string rawEnd;       ///< ")delim\"" that ends the raw string.
};

/**
 * @brief Split @p line into tokens that cover it from start to end.
 * @param state In: what the line starts inside of. Out: what the next line starts inside of.
 */
[[nodiscard]] std::vector<Token> tokenize(const std::string &line, SourceLanguage language, LexState &state);

/**
 * @brief Source viewer: one tab per file, line numbers, colouring, find, copy.
 */
class CodeView {
public:
    /** @brief Show these files (read when first shown). */
    void setFiles(const std::string &title, const std::vector<std::filesystem::path> &files);

    /** @brief Draw the viewer as an ImGui window. @p mono is the monospace font (or nullptr). */
    void draw(bool *open, ImFont *mono);

    /** @brief Number of lines of the first file (0 if none or unread). */
    [[nodiscard]] int lineCount();

private:
    struct Line {
        std::string text;
        std::vector<Token> tokens;
    };
    struct File {
        std::filesystem::path path;
        std::vector<Line> lines;
        int headerLines{0}; ///< Lines of the leading Doxygen comment (0 if none).
        bool loaded{false};
    };

    void load(File &file);
    void findMatches();
    void drawToolbar(File &file);
    void drawLines(File &file, ImFont *mono);

    std::string m_title;
    std::vector<File> m_files;
    int m_current{0};
    int m_selectTab{-1};
    bool m_headerCollapsed{true};
    char m_find[128]{};
    std::vector<int> m_matches; ///< Lines of the current file that contain the search text.
    int m_matchIndex{-1};
    int m_scrollToLine{-1};
    bool m_focusFind{false};
    float m_zoom{1.0f};
};

} // namespace launcher
