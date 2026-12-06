// The example launcher's GL-free parts (examples/launcher/): catalog, source tokenizer and
// child processes. The child process is CMake itself (IVF2_TEST_CMAKE), which every build has.

#include "test_main.h"

#include "catalog.h"
#include "code_view.h"
#include "process_runner.h"

#include <ivf/logger.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;
using namespace launcher;

namespace {

fs::path tempDir(const std::string &name)
{
    const fs::path dir = fs::temp_directory_path() / ("ivf2_test_launcher_" + name);
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void writeFile(const fs::path &path, const std::string &text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

// Run a child to completion (at most 30 s).
int runToEnd(ProcessRunner &runner)
{
    for (int i = 0; i < 3000 && runner.poll() == ProcessRunner::State::Running; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return runner.state() == ProcessRunner::State::Exited ? runner.exitCode() : -999;
}

std::string tokenText(const std::string &line, const Token &t)
{
    return line.substr(static_cast<std::size_t>(t.start), static_cast<std::size_t>(t.length));
}

bool hasToken(const std::string &line, const std::vector<Token> &tokens, const std::string &text, TokenKind kind)
{
    for (const auto &t : tokens)
        if (t.kind == kind && tokenText(line, t) == text)
            return true;
    return false;
}

void setEnv(const char *name, const char *value)
{
#if defined(_WIN32)
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

} // namespace

IVF_TEST(brief_of_a_source_file)
{
    const fs::path dir = tempDir("brief");
    writeFile(dir / "a.cpp", "/**\n * @file a.cpp\n * @brief Shows a thing\n *        over two lines.\n * @ingroup x\n */\n"
                             "int main() {}\n");
    IVF_CHECK(readBrief(dir / "a.cpp") == "Shows a thing over two lines.");
    writeFile(dir / "b.cpp", "#include <x>\n/** @brief Too late */\n");
    IVF_CHECK(readBrief(dir / "b.cpp").empty());
    IVF_CHECK(readBrief(dir / "missing.cpp").empty());
    fs::remove_all(dir);
}

IVF_TEST(tokens_cover_the_line)
{
    LexState state;
    const std::string line = "auto x = ivf::Sphere::create(1.0f); // a \"comment\"";
    const auto tokens = tokenize(line, SourceLanguage::Cpp, state);
    int covered = 0;
    for (const auto &t : tokens)
    {
        IVF_CHECK(t.start == covered);
        covered += t.length;
    }
    IVF_CHECK(covered == static_cast<int>(line.size()));
    IVF_CHECK(hasToken(line, tokens, "auto", TokenKind::Keyword));
    IVF_CHECK(hasToken(line, tokens, "ivf::Sphere::create", TokenKind::Library));
    IVF_CHECK(hasToken(line, tokens, "1.0f", TokenKind::Number));
    IVF_CHECK(hasToken(line, tokens, "// a \"comment\"", TokenKind::Comment));
}

IVF_TEST(tokens_across_lines)
{
    LexState state;
    const std::string include = "#include <ivf/gl.h>";
    auto tokens = tokenize(include, SourceLanguage::Cpp, state);
    IVF_CHECK(hasToken(include, tokens, "#include", TokenKind::Preprocessor));
    IVF_CHECK(hasToken(include, tokens, "<ivf/gl.h>", TokenKind::String));

    // Block comment over two lines
    const std::string open = "int a; /* start";
    tokens = tokenize(open, SourceLanguage::Cpp, state);
    IVF_CHECK(state.blockComment);
    const std::string close = "end */ int b;";
    tokens = tokenize(close, SourceLanguage::Cpp, state);
    IVF_CHECK(!state.blockComment);
    IVF_CHECK(hasToken(close, tokens, "end */", TokenKind::Comment));
    IVF_CHECK(hasToken(close, tokens, "int", TokenKind::Type));

    // Raw string (a shader) over three lines
    const std::string first = "const char *src = R\"(#version 330";
    tokens = tokenize(first, SourceLanguage::Cpp, state);
    IVF_CHECK(state.rawString);
    const std::string middle = "void main() { /* not a comment */ }";
    tokens = tokenize(middle, SourceLanguage::Cpp, state);
    IVF_CHECK(tokens.size() == 1 && tokens[0].kind == TokenKind::String);
    IVF_CHECK(!state.blockComment);
    const std::string last = ")\"; int c;";
    tokens = tokenize(last, SourceLanguage::Cpp, state);
    IVF_CHECK(!state.rawString);
    IVF_CHECK(hasToken(last, tokens, ")\"", TokenKind::String));

    LexState cmake;
    const std::string cmakeLine = "add_ivf2_example(${name} SOURCES a.cpp) # comment";
    tokens = tokenize(cmakeLine, SourceLanguage::CMake, cmake);
    IVF_CHECK(hasToken(cmakeLine, tokens, "add_ivf2_example", TokenKind::Keyword));
    IVF_CHECK(hasToken(cmakeLine, tokens, "${name}", TokenKind::Library));
    IVF_CHECK(hasToken(cmakeLine, tokens, "# comment", TokenKind::Comment));
}

IVF_TEST(catalog_from_json)
{
    const fs::path dir = tempDir("catalog");
    writeFile(dir / "launcher" / "src" / "one" / "one.cpp", "/** @brief The first. */\n");
    writeFile(dir / "one.exe", "");
    writeFile(dir / "launcher" / "catalog.json", R"({
  "version": 1,
  "halls": ["A", "B"],
  "exhibits": [
    {"name": "one", "hall": "A", "shows": "First", "guide": "", "guideTitle": "",
     "exe": "one.exe", "sources": ["src/one/one.cpp"], "thumb": "thumbs/none.png",
     "available": true, "requires": ""},
    {"name": "two", "hall": "B", "shows": "Second", "guide": "https://x/", "guideTitle": "X",
     "exe": "", "sources": [], "thumb": "", "available": false, "requires": "IVF2_BUILD_X=ON"},
    {"name": "three", "hall": "B", "shows": "", "guide": "", "guideTitle": "",
     "exe": "missing.exe", "sources": [], "thumb": "", "available": true, "requires": ""}
  ]
})");
    auto catalog = loadCatalog(dir);
    IVF_CHECK(catalog.has_value());
    if (!catalog)
        return;
    IVF_CHECK(catalog->halls.size() == 2);
    IVF_CHECK(catalog->exhibits.size() == 3);
    IVF_CHECK(catalog->find("two") == 1);
    IVF_CHECK(catalog->exhibitsInHall(1) == std::vector<int>({1, 2}));
    const Exhibit &one = catalog->exhibits[0];
    IVF_CHECK(one.available && one.exe == dir / "one.exe");
    IVF_CHECK(one.brief == "The first.");
    IVF_CHECK(one.thumb.empty()); // listed but missing
    IVF_CHECK(!catalog->exhibits[1].available && catalog->exhibits[1].needs == "IVF2_BUILD_X=ON");
    IVF_CHECK(!catalog->exhibits[2].available); // its executable is missing

    IVF_CHECK(!loadCatalog(dir / "nowhere").has_value());
    fs::remove_all(dir);
}

IVF_TEST(child_process_exit_codes_and_environment)
{
    const fs::path cmake = IVF2_TEST_CMAKE;
    const fs::path dir = tempDir("process");

    ProcessRunner runner;
    IVF_CHECK(runner.state() == ProcessRunner::State::Idle);
    auto started = runner.start(cmake, dir, {}, {"-E", "true"});
    IVF_CHECK(started.has_value());
    IVF_CHECK(runToEnd(runner) == 0);

    started = runner.start(cmake, dir, {}, {"-E", "false"});
    IVF_CHECK(started.has_value());
    IVF_CHECK(runToEnd(runner) != 0);

    // Variables are added, an empty value removes one, the working directory is used
    setEnv("IVF2_TEST_LAUNCHER_REMOVED", "1");
    writeFile(dir / "check.cmake", "if(NOT \"$ENV{IVF2_TEST_LAUNCHER_ADDED}\" STREQUAL \"hello world\")\n"
                                   "  message(FATAL_ERROR \"added variable missing\")\n"
                                   "endif()\n"
                                   "if(DEFINED ENV{IVF2_TEST_LAUNCHER_REMOVED})\n"
                                   "  message(FATAL_ERROR \"removed variable still set\")\n"
                                   "endif()\n"
                                   "file(WRITE marker.txt ok)\n");
    started = runner.start(cmake, dir,
                           {{"IVF2_TEST_LAUNCHER_ADDED", "hello world"}, {"IVF2_TEST_LAUNCHER_REMOVED", ""}},
                           {"-P", (dir / "check.cmake").string()});
    IVF_CHECK(started.has_value());
    IVF_CHECK(runToEnd(runner) == 0);
    IVF_CHECK(fs::exists(dir / "marker.txt"));
    // The launcher's own environment is unchanged
    const char *removed = std::getenv("IVF2_TEST_LAUNCHER_REMOVED");
    IVF_CHECK(removed != nullptr && std::string(removed) == "1");

    // A missing program
    started = runner.start(dir / "no_such_program", dir, {}, {});
    if (started)
        IVF_CHECK(runToEnd(runner) != 0); // POSIX: the fork succeeds, the exec fails
    fs::remove_all(dir);
}

IVF_TEST(child_process_kill)
{
    const fs::path cmake = IVF2_TEST_CMAKE;
    const fs::path dir = tempDir("kill");
    ProcessRunner runner;
    auto started = runner.start(cmake, dir, {}, {"-E", "sleep", "30"});
    IVF_CHECK(started.has_value());
    IVF_CHECK(runner.poll() == ProcessRunner::State::Running);
    IVF_CHECK(!runner.start(cmake, dir, {}, {"-E", "true"}).has_value()); // one at a time
    runner.kill();
    IVF_CHECK(runner.state() == ProcessRunner::State::Exited);
    IVF_CHECK(runner.killed());
    fs::remove_all(dir);
}

int main()
{
    ivf::Logger::instance()->setConsoleOutput(false);
    return ivftest::runAll();
}
