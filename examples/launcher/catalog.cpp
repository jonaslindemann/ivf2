#include "catalog.h"

#include <ivf/logger.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <fstream>
#include <string_view>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <climits>
#else
#include <unistd.h>
#include <climits>
#endif

namespace fs = std::filesystem;

namespace launcher {

std::vector<int> Catalog::exhibitsInHall(int hall) const
{
    std::vector<int> result;
    for (int i = 0; i < static_cast<int>(exhibits.size()); ++i)
        if (exhibits[i].hallIndex == hall)
            result.push_back(i);
    return result;
}

int Catalog::find(const std::string &name) const
{
    for (int i = 0; i < static_cast<int>(exhibits.size()); ++i)
        if (exhibits[i].name == name)
            return i;
    return -1;
}

ivf::Result<Catalog> loadCatalog(const fs::path &root)
{
    const fs::path file = root / "launcher" / "catalog.json";
    std::ifstream in(file);
    if (!in)
        return ivf::makeError(ivf::ErrorCode::FileNotFound,
                              "Could not open '" + file.string() + "' (built with the launcher target)", "Launcher");

    nlohmann::json doc;
    try
    {
        in >> doc;
    } catch (const nlohmann::json::exception &e)
    {
        return ivf::makeError(ivf::ErrorCode::InvalidData, "Could not parse '" + file.string() + "': " + e.what(),
                              "Launcher");
    }

    Catalog catalog;
    catalog.root = root;
    const fs::path dataDir = root / "launcher";
    try
    {
        for (const auto &hall : doc.at("halls"))
            catalog.halls.push_back(hall.get<std::string>());

        for (const auto &item : doc.at("exhibits"))
        {
            Exhibit ex;
            ex.name = item.at("name").get<std::string>();
            ex.hall = item.at("hall").get<std::string>();
            ex.shows = item.value("shows", "");
            ex.guide = item.value("guide", "");
            ex.guideTitle = item.value("guideTitle", "");
            ex.available = item.value("available", false);
            ex.needs = item.value("requires", "");

            const std::string exe = item.value("exe", "");
            if (!exe.empty())
                ex.exe = root / exe;
            const std::string thumb = item.value("thumb", "");
            if (!thumb.empty() && fs::exists(dataDir / thumb))
                ex.thumb = dataDir / thumb;
            for (const auto &src : item.value("sources", nlohmann::json::array()))
                ex.sources.push_back(dataDir / src.get<std::string>());

            // An executable that is listed but missing (a failed or partial build) is not runnable.
            if (ex.available && !fs::exists(ex.exe))
            {
                ex.available = false;
                ex.needs = "the executable " + ex.exe.filename().string() + " is missing - build the examples";
            }

            ex.hallIndex = 0;
            for (int h = 0; h < static_cast<int>(catalog.halls.size()); ++h)
                if (catalog.halls[h] == ex.hall)
                    ex.hallIndex = h;

            if (!ex.sources.empty())
                ex.brief = readBrief(ex.sources.front());

            catalog.exhibits.push_back(std::move(ex));
        }
    } catch (const nlohmann::json::exception &e)
    {
        return ivf::makeError(ivf::ErrorCode::InvalidData, "Unexpected content in '" + file.string() + "': " + e.what(),
                              "Launcher");
    }

    if (catalog.exhibits.empty())
        return ivf::makeError(ivf::ErrorCode::InvalidData, "No examples in '" + file.string() + "'", "Launcher");

    return catalog;
}

std::string readBrief(const fs::path &source)
{
    std::ifstream in(source);
    std::string line;
    std::string brief;
    bool inComment = false;
    bool inBrief = false;
    int lines = 0;
    while (std::getline(in, line) && lines++ < 40)
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!inComment)
        {
            if (line.find("/**") == std::string::npos)
            {
                if (line.find_first_not_of(" \t") == std::string::npos)
                    continue;
                break; // code before any doc comment
            }
            inComment = true;
        }
        const bool end = line.find("*/") != std::string::npos;

        // Strip the comment decoration: "/**", " * ", "*/"
        std::string text = line;
        for (std::string_view token : {std::string_view("/**"), std::string_view("*/")})
            if (auto pos = text.find(token); pos != std::string::npos)
                text.erase(pos, token.size());
        auto first = text.find_first_not_of(" \t");
        if (first != std::string::npos && text[first] == '*')
            text.erase(0, first + 1);
        first = text.find_first_not_of(" \t");
        text = first == std::string::npos ? std::string{} : text.substr(first);

        if (auto pos = text.find("@brief"); pos != std::string::npos)
        {
            inBrief = true;
            brief = text.substr(pos + 6);
        }
        else if (inBrief)
        {
            if (text.empty() || text[0] == '@')
                inBrief = false;
            else
                brief += " " + text;
        }
        if (end)
            break;
    }
    const auto first = brief.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    const auto last = brief.find_last_not_of(" \t");
    return brief.substr(first, last - first + 1);
}

fs::path executableDir()
{
#if defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (n == 0)
            return fs::current_path();
        if (n < buffer.size())
        {
            buffer.resize(n);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    return fs::path(buffer).parent_path();
#elif defined(__APPLE__)
    char path[PATH_MAX];
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0)
        return fs::current_path();
    std::error_code ec;
    auto canonical = fs::canonical(path, ec);
    return (ec ? fs::path(path) : canonical).parent_path();
#else
    std::error_code ec;
    auto exe = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::current_path() : exe.parent_path();
#endif
}

} // namespace launcher
