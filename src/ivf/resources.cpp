#include <ivf/resources.h>

#include <filesystem>
#include <mutex>

namespace {

std::mutex g_mutex;
std::string g_resourcePath;

} // namespace

void ivf::setResourcePath(const std::string &path)
{
    const std::lock_guard<std::mutex> lock(g_mutex);
    g_resourcePath = path;
}

std::string ivf::resourcePath()
{
    const std::lock_guard<std::mutex> lock(g_mutex);
    return g_resourcePath;
}

std::string ivf::findResource(const std::string &filename)
{
    const std::filesystem::path file(filename);
    std::error_code ec;
    if (file.is_absolute() || std::filesystem::exists(file, ec))
        return filename;

    const std::string base = resourcePath();
    if (base.empty())
        return filename;

    const std::filesystem::path found = std::filesystem::path(base) / file;
    return std::filesystem::exists(found, ec) ? found.string() : filename;
}
