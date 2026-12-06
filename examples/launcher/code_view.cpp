#include "code_view.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <string_view>
#include <unordered_set>

namespace fs = std::filesystem;

namespace launcher {

namespace {

bool isIdentStart(char c)
{
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

bool isIdentChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

const std::unordered_set<std::string_view> &cppKeywords()
{
    static const std::unordered_set<std::string_view> words{
        "alignas",      "alignof",      "auto",      "break",     "case",
        "catch",        "class",        "co_await",  "co_return", "co_yield",
        "concept",      "const",        "consteval", "constexpr", "constinit",
        "const_cast",   "continue",     "decltype",  "default",   "delete",
        "do",           "dynamic_cast", "else",      "enum",      "explicit",
        "export",       "extern",       "false",     "final",     "for",
        "friend",       "goto",         "if",        "inline",    "mutable",
        "namespace",    "new",          "noexcept",  "nullptr",   "operator",
        "override",     "private",      "protected", "public",    "reinterpret_cast",
        "requires",     "return",       "sizeof",    "static",    "static_assert",
        "static_cast",  "struct",       "switch",    "template",  "this",
        "thread_local", "throw",        "true",      "try",       "typedef",
        "typeid",       "typename",     "union",     "using",     "virtual",
        "volatile",     "while"};
    return words;
}

const std::unordered_set<std::string_view> &cppTypes()
{
    static const std::unordered_set<std::string_view> words{
        "bool",    "char",    "char8_t", "char16_t", "char32_t", "double",   "float",    "int",
        "long",    "short",   "signed",  "unsigned", "void",     "wchar_t",  "size_t",   "int8_t",
        "int16_t", "int32_t", "int64_t", "uint8_t",  "uint16_t", "uint32_t", "uint64_t", "std",
        "glm",     "GLuint",  "GLint",   "GLenum",   "GLfloat",  "GLsizei",  "GLboolean"};
    return words;
}

const std::unordered_set<std::string_view> &libraryNamespaces()
{
    static const std::unordered_set<std::string_view> words{"ivf",      "ivfui",   "ivfvis",      "ivfphysics",
                                                            "ivfmusic", "ivfmath", "ivfgenerator"};
    return words;
}

// Add a token, merging it with the previous one if it has the same kind.
void push(std::vector<Token> &tokens, int start, int length, TokenKind kind)
{
    if (length <= 0)
        return;
    if (!tokens.empty() && tokens.back().kind == kind && tokens.back().start + tokens.back().length == start)
    {
        tokens.back().length += length;
        return;
    }
    tokens.push_back({start, length, kind});
}

// End of a quoted string starting at quote position i (returns one past the closing quote).
std::size_t skipQuoted(const std::string &line, std::size_t i)
{
    const char quote = line[i];
    ++i;
    while (i < line.size())
    {
        if (line[i] == '\\')
            i += 2;
        else if (line[i] == quote)
            return i + 1;
        else
            ++i;
    }
    return line.size();
}

std::vector<Token> tokenizeCpp(const std::string &line, LexState &state)
{
    std::vector<Token> tokens;
    const std::size_t n = line.size();
    std::size_t i = 0;

    if (state.rawString)
    {
        const auto end = line.find(state.rawEnd);
        if (end == std::string::npos)
        {
            push(tokens, 0, static_cast<int>(n), TokenKind::String);
            return tokens;
        }
        i = end + state.rawEnd.size();
        push(tokens, 0, static_cast<int>(i), TokenKind::String);
        state.rawString = false;
    }

    // Preprocessor directive: the directive itself, then the rest as usual (#include <...> as a string).
    const auto first = line.find_first_not_of(" \t");
    bool include = false;
    if (i == 0 && !state.blockComment && first != std::string::npos && line[first] == '#')
    {
        std::size_t j = first + 1;
        while (j < n && (line[j] == ' ' || line[j] == '\t'))
            ++j;
        while (j < n && isIdentChar(line[j]))
            ++j;
        include = line.compare(first, j - first, "#include") == 0;
        push(tokens, 0, static_cast<int>(j), TokenKind::Preprocessor);
        i = j;
    }

    while (i < n)
    {
        if (state.blockComment)
        {
            const auto end = line.find("*/", i);
            const std::size_t stop = end == std::string::npos ? n : end + 2;
            push(tokens, static_cast<int>(i), static_cast<int>(stop - i), TokenKind::Comment);
            i = stop;
            if (end != std::string::npos)
                state.blockComment = false;
            continue;
        }

        const char c = line[i];
        if (c == '/' && i + 1 < n && line[i + 1] == '/')
        {
            push(tokens, static_cast<int>(i), static_cast<int>(n - i), TokenKind::Comment);
            break;
        }
        if (c == '/' && i + 1 < n && line[i + 1] == '*')
        {
            state.blockComment = true;
            push(tokens, static_cast<int>(i), 2, TokenKind::Comment);
            i += 2;
            continue;
        }
        if (include && c == '<')
        {
            const auto end = line.find('>', i);
            const std::size_t stop = end == std::string::npos ? n : end + 1;
            push(tokens, static_cast<int>(i), static_cast<int>(stop - i), TokenKind::String);
            i = stop;
            continue;
        }
        // Raw string literal R"delim( ... )delim", possibly over several lines
        if (c == 'R' && i + 1 < n && line[i + 1] == '"' &&
            (i == 0 || !isIdentChar(line[i - 1]) || line[i - 1] == 'u' || line[i - 1] == 'U' || line[i - 1] == 'L' ||
             line[i - 1] == '8'))
        {
            const auto paren = line.find('(', i + 2);
            if (paren != std::string::npos)
            {
                const std::string delim = line.substr(i + 2, paren - i - 2);
                const std::string endMark = ")" + delim + "\"";
                const auto end = line.find(endMark, paren + 1);
                if (end == std::string::npos)
                {
                    state.rawString = true;
                    state.rawEnd = endMark;
                    push(tokens, static_cast<int>(i), static_cast<int>(n - i), TokenKind::String);
                    break;
                }
                const std::size_t stop = end + endMark.size();
                push(tokens, static_cast<int>(i), static_cast<int>(stop - i), TokenKind::String);
                i = stop;
                continue;
            }
        }
        if (c == '"' || c == '\'')
        {
            const std::size_t stop = skipQuoted(line, i);
            push(tokens, static_cast<int>(i), static_cast<int>(stop - i), TokenKind::String);
            i = stop;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) ||
            (c == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(line[i + 1]))))
        {
            std::size_t j = i + 1;
            while (j < n && (isIdentChar(line[j]) || line[j] == '.' || line[j] == '\'' ||
                             ((line[j] == '+' || line[j] == '-') && (line[j - 1] == 'e' || line[j - 1] == 'E'))))
                ++j;
            push(tokens, static_cast<int>(i), static_cast<int>(j - i), TokenKind::Number);
            i = j;
            continue;
        }
        if (isIdentStart(c))
        {
            std::size_t j = i + 1;
            while (j < n && isIdentChar(line[j]))
                ++j;
            const std::string_view word(line.data() + i, j - i);

            // ivf::Name, ivfui::Name::member: the whole qualified name in the library colour
            if (libraryNamespaces().contains(word) && line.compare(j, 2, "::") == 0)
            {
                while (line.compare(j, 2, "::") == 0 && j + 2 < n && isIdentStart(line[j + 2]))
                {
                    j += 2;
                    while (j < n && isIdentChar(line[j]))
                        ++j;
                }
                push(tokens, static_cast<int>(i), static_cast<int>(j - i), TokenKind::Library);
            }
            else if (cppKeywords().contains(word))
                push(tokens, static_cast<int>(i), static_cast<int>(j - i), TokenKind::Keyword);
            else if (cppTypes().contains(word))
                push(tokens, static_cast<int>(i), static_cast<int>(j - i), TokenKind::Type);
            else
                push(tokens, static_cast<int>(i), static_cast<int>(j - i), TokenKind::Text);
            i = j;
            continue;
        }
        push(tokens, static_cast<int>(i), 1, TokenKind::Text);
        ++i;
    }
    return tokens;
}

std::vector<Token> tokenizeCMake(const std::string &line)
{
    std::vector<Token> tokens;
    const std::size_t n = line.size();
    std::size_t i = 0;
    while (i < n)
    {
        const char c = line[i];
        if (c == '#')
        {
            push(tokens, static_cast<int>(i), static_cast<int>(n - i), TokenKind::Comment);
            break;
        }
        if (c == '"')
        {
            const std::size_t stop = skipQuoted(line, i);
            push(tokens, static_cast<int>(i), static_cast<int>(stop - i), TokenKind::String);
            i = stop;
            continue;
        }
        if (c == '$' && i + 1 < n && line[i + 1] == '{')
        {
            const auto end = line.find('}', i);
            const std::size_t stop = end == std::string::npos ? n : end + 1;
            push(tokens, static_cast<int>(i), static_cast<int>(stop - i), TokenKind::Library);
            i = stop;
            continue;
        }
        if (isIdentStart(c))
        {
            std::size_t j = i + 1;
            while (j < n && isIdentChar(line[j]))
                ++j;
            std::size_t k = j;
            while (k < n && line[k] == ' ')
                ++k;
            const bool command = k < n && line[k] == '(';
            bool upper = true;
            for (std::size_t m = i; m < j; ++m)
                upper = upper && !std::islower(static_cast<unsigned char>(line[m]));
            push(tokens, static_cast<int>(i), static_cast<int>(j - i),
                 command ? TokenKind::Keyword : (upper && j - i > 1 ? TokenKind::Type : TokenKind::Text));
            i = j;
            continue;
        }
        push(tokens, static_cast<int>(i), 1, TokenKind::Text);
        ++i;
    }
    return tokens;
}

std::vector<Token> tokenizeMarkdown(const std::string &line)
{
    std::vector<Token> tokens;
    const std::size_t n = line.size();
    if (!line.empty() && line[0] == '#')
    {
        push(tokens, 0, static_cast<int>(n), TokenKind::Heading);
        return tokens;
    }
    std::size_t i = 0;
    while (i < n)
    {
        if (line[i] == '`')
        {
            const auto end = line.find('`', i + 1);
            const std::size_t stop = end == std::string::npos ? n : end + 1;
            push(tokens, static_cast<int>(i), static_cast<int>(stop - i), TokenKind::String);
            i = stop;
            continue;
        }
        push(tokens, static_cast<int>(i), 1, TokenKind::Text);
        ++i;
    }
    return tokens;
}

ImVec4 colorOf(TokenKind kind)
{
    switch (kind)
    {
    case TokenKind::Keyword:
        return {0.34f, 0.61f, 0.84f, 1.0f};
    case TokenKind::Type:
        return {0.31f, 0.79f, 0.69f, 1.0f};
    case TokenKind::String:
        return {0.81f, 0.57f, 0.47f, 1.0f};
    case TokenKind::Number:
        return {0.71f, 0.81f, 0.66f, 1.0f};
    case TokenKind::Comment:
        return {0.42f, 0.60f, 0.33f, 1.0f};
    case TokenKind::Preprocessor:
        return {0.77f, 0.53f, 0.75f, 1.0f};
    case TokenKind::Library:
        return {0.98f, 0.78f, 0.30f, 1.0f};
    case TokenKind::Heading:
        return {0.98f, 0.78f, 0.30f, 1.0f};
    case TokenKind::Text:
    default:
        return {0.86f, 0.86f, 0.86f, 1.0f};
    }
}

// Case-insensitive search.
std::size_t findNoCase(const std::string &text, const std::string &needle, std::size_t from = 0)
{
    if (needle.empty())
        return std::string::npos;
    auto it = std::search(text.begin() + static_cast<std::ptrdiff_t>(std::min(from, text.size())), text.end(),
                          needle.begin(), needle.end(), [](char a, char b) {
                              return std::tolower(static_cast<unsigned char>(a)) ==
                                     std::tolower(static_cast<unsigned char>(b));
                          });
    return it == text.end() ? std::string::npos : static_cast<std::size_t>(it - text.begin());
}

} // namespace

SourceLanguage languageOf(const fs::path &file)
{
    const auto ext = file.extension().string();
    if (ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".cc" || ext == ".cxx")
        return SourceLanguage::Cpp;
    if (ext == ".cmake" || file.filename() == "CMakeLists.txt")
        return SourceLanguage::CMake;
    if (ext == ".md")
        return SourceLanguage::Markdown;
    return SourceLanguage::Plain;
}

std::vector<Token> tokenize(const std::string &line, SourceLanguage language, LexState &state)
{
    switch (language)
    {
    case SourceLanguage::Cpp:
        return tokenizeCpp(line, state);
    case SourceLanguage::CMake:
        return tokenizeCMake(line);
    case SourceLanguage::Markdown:
        return tokenizeMarkdown(line);
    case SourceLanguage::Plain:
    default: {
        std::vector<Token> tokens;
        push(tokens, 0, static_cast<int>(line.size()), TokenKind::Text);
        return tokens;
    }
    }
}

void CodeView::setFiles(const std::string &title, const std::vector<fs::path> &files)
{
    if (title == m_title && m_files.size() == files.size())
        return;
    m_title = title;
    m_files.clear();
    for (const auto &path : files)
        m_files.push_back({path, {}, 0, false});
    m_current = 0;
    m_selectTab = 0;
    m_headerCollapsed = true;
    m_matches.clear();
    m_matchIndex = -1;
    m_scrollToLine = -1;
}

int CodeView::lineCount()
{
    if (m_files.empty())
        return 0;
    load(m_files.front());
    return static_cast<int>(m_files.front().lines.size());
}

void CodeView::load(File &file)
{
    if (file.loaded)
        return;
    file.loaded = true;
    std::ifstream in(file.path);
    if (!in)
    {
        file.lines.push_back({"(could not read " + file.path.string() + ")", {}});
        return;
    }
    const auto language = languageOf(file.path);
    LexState state;
    std::string text;
    while (std::getline(in, text))
    {
        if (!text.empty() && text.back() == '\r')
            text.pop_back();
        // Tabs as four spaces, so columns line up in the monospace font
        std::string expanded;
        for (char c : text)
            if (c == '\t')
                expanded.append(4 - expanded.size() % 4, ' ');
            else
                expanded.push_back(c);
        Line line{expanded, {}};
        line.tokens = tokenize(line.text, language, state);
        file.lines.push_back(std::move(line));
    }

    // The leading /** ... */ block (file header) is collapsed by default
    file.headerLines = 0;
    if (language == SourceLanguage::Cpp && !file.lines.empty() && file.lines[0].text.rfind("/**", 0) == 0)
    {
        for (std::size_t i = 0; i < file.lines.size(); ++i)
            if (file.lines[i].text.find("*/") != std::string::npos)
            {
                file.headerLines = static_cast<int>(i) + 1;
                break;
            }
    }
}

void CodeView::findMatches()
{
    m_matches.clear();
    m_matchIndex = -1;
    if (m_files.empty() || m_find[0] == '\0')
        return;
    File &file = m_files[m_current];
    load(file);
    const std::string needle(m_find);
    for (int i = 0; i < static_cast<int>(file.lines.size()); ++i)
        if (findNoCase(file.lines[i].text, needle) != std::string::npos)
            m_matches.push_back(i);
    if (!m_matches.empty())
    {
        m_matchIndex = 0;
        m_scrollToLine = m_matches[0];
    }
}

void CodeView::drawToolbar(File &file)
{
    if (m_focusFind)
    {
        ImGui::SetKeyboardFocusHere();
        m_focusFind = false;
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::InputTextWithHint("##find", "Find (Ctrl+F)", m_find, sizeof(m_find)))
        findMatches();
    const bool enter =
        ImGui::IsItemDeactivatedAfterEdit() || (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Enter));
    ImGui::SameLine();
    const bool hasMatches = !m_matches.empty();
    ImGui::BeginDisabled(!hasMatches);
    if (ImGui::ArrowButton("##prev", ImGuiDir_Up) && hasMatches)
    {
        m_matchIndex = (m_matchIndex + static_cast<int>(m_matches.size()) - 1) % static_cast<int>(m_matches.size());
        m_scrollToLine = m_matches[m_matchIndex];
    }
    ImGui::SameLine();
    if ((ImGui::ArrowButton("##next", ImGuiDir_Down) || enter) && hasMatches)
    {
        m_matchIndex = (m_matchIndex + 1) % static_cast<int>(m_matches.size());
        m_scrollToLine = m_matches[m_matchIndex];
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (m_find[0] != '\0')
        ImGui::TextDisabled("%d/%d", hasMatches ? m_matchIndex + 1 : 0, static_cast<int>(m_matches.size()));
    else
        ImGui::TextDisabled("   ");
    ImGui::SameLine();
    if (ImGui::Button("Copy file"))
    {
        std::string all;
        for (const auto &line : file.lines)
            all += line.text + "\n";
        ImGui::SetClipboardText(all.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("-"))
        m_zoom = std::max(0.6f, m_zoom - 0.1f);
    ImGui::SameLine();
    if (ImGui::Button("+"))
        m_zoom = std::min(2.0f, m_zoom + 0.1f);
}

void CodeView::drawLines(File &file, ImFont *mono)
{
    // Rows shown: the collapsed header as one row (-1), then the lines
    std::vector<int> rows;
    rows.reserve(file.lines.size() + 1);
    int startLine = 0;
    if (file.headerLines > 0 && m_headerCollapsed)
    {
        rows.push_back(-1);
        startLine = file.headerLines;
        // A match inside the header opens it
        if (m_scrollToLine >= 0 && m_scrollToLine < file.headerLines)
        {
            m_headerCollapsed = false;
            startLine = 0;
            rows.clear();
        }
    }
    for (int i = startLine; i < static_cast<int>(file.lines.size()); ++i)
        rows.push_back(i);

    ImGui::BeginChild("##lines", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    const float baseSize = ImGui::GetStyle().FontSizeBase * 0.8f * m_zoom;
    if (mono)
        ImGui::PushFont(mono, baseSize);
    else
        ImGui::PushFont(nullptr, baseSize);

    const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
    const int digits = static_cast<int>(std::to_string(file.lines.size()).size());
    const float gutter = ImGui::CalcTextSize("0").x * static_cast<float>(digits + 1);

    if (m_scrollToLine >= 0)
    {
        const auto it = std::find(rows.begin(), rows.end(), m_scrollToLine);
        if (it != rows.end())
        {
            const float y = static_cast<float>(it - rows.begin()) * lineHeight;
            ImGui::SetScrollY(std::max(0.0f, y - ImGui::GetWindowHeight() * 0.35f));
        }
        m_scrollToLine = -1;
    }

    const std::string needle(m_find);
    const int current =
        (m_matchIndex >= 0 && m_matchIndex < static_cast<int>(m_matches.size())) ? m_matches[m_matchIndex] : -1;
    ImDrawList *draw = ImGui::GetWindowDrawList();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows.size()), lineHeight);
    while (clipper.Step())
    {
        for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r)
        {
            const int index = rows[r];
            if (index < 0)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, colorOf(TokenKind::Comment));
                std::string label =
                    "  /** file header (" + std::to_string(file.headerLines) + " lines) - click to show */";
                if (ImGui::Selectable(label.c_str(), false))
                    m_headerCollapsed = false;
                ImGui::PopStyleColor();
                continue;
            }

            const Line &line = file.lines[index];
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const float textX = pos.x + gutter;

            // Find highlights
            if (!needle.empty())
            {
                std::size_t at = findNoCase(line.text, needle);
                while (at != std::string::npos)
                {
                    const float x0 = textX + ImGui::CalcTextSize(line.text.c_str(), line.text.c_str() + at).x;
                    const float x1 =
                        x0 + ImGui::CalcTextSize(line.text.c_str() + at, line.text.c_str() + at + needle.size()).x;
                    draw->AddRectFilled({x0, pos.y}, {x1, pos.y + ImGui::GetTextLineHeight()},
                                        index == current ? IM_COL32(230, 160, 40, 160) : IM_COL32(200, 200, 80, 70));
                    at = findNoCase(line.text, needle, at + needle.size());
                }
            }

            ImGui::TextDisabled("%*d", digits, index + 1);
            ImGui::SameLine(gutter, 0.0f);
            if (line.text.empty())
            {
                ImGui::NewLine();
                continue;
            }
            bool firstToken = true;
            for (const Token &token : line.tokens)
            {
                if (!firstToken)
                    ImGui::SameLine(0.0f, 0.0f);
                firstToken = false;
                ImGui::PushStyleColor(ImGuiCol_Text, colorOf(token.kind));
                ImGui::TextUnformatted(line.text.c_str() + token.start, line.text.c_str() + token.start + token.length);
                ImGui::PopStyleColor();
            }

            // Click on the last header line to fold the header again
            if (file.headerLines > 0 && index == file.headerLines - 1 && !m_headerCollapsed)
            {
                ImGui::SameLine();
                if (ImGui::SmallButton("fold"))
                    m_headerCollapsed = true;
            }
        }
    }
    clipper.End();

    ImGui::PopFont();
    ImGui::EndChild();
}

void CodeView::draw(bool *open, ImFont *mono)
{
    const std::string title = "Source - " + (m_title.empty() ? std::string("(no example)") : m_title) + "###Source";
    if (!ImGui::Begin(title.c_str(), open))
    {
        ImGui::End();
        return;
    }

    if (m_files.empty())
    {
        ImGui::TextDisabled("No source files for this example.");
        ImGui::End();
        return;
    }

    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl &&
        ImGui::IsKeyPressed(ImGuiKey_F))
        m_focusFind = true;

    if (ImGui::BeginTabBar("##files", ImGuiTabBarFlags_FittingPolicyScroll))
    {
        for (int i = 0; i < static_cast<int>(m_files.size()); ++i)
        {
            const ImGuiTabItemFlags flags = (m_selectTab == i) ? ImGuiTabItemFlags_SetSelected : 0;
            const std::string label = m_files[i].path.filename().string() + "###tab" + std::to_string(i);
            if (ImGui::BeginTabItem(label.c_str(), nullptr, flags))
            {
                if (m_current != i)
                {
                    m_current = i;
                    findMatches();
                }
                ImGui::EndTabItem();
            }
        }
        m_selectTab = -1;
        ImGui::EndTabBar();
    }

    File &file = m_files[m_current];
    load(file);
    drawToolbar(file);
    drawLines(file, mono);
    ImGui::End();
}

} // namespace launcher
