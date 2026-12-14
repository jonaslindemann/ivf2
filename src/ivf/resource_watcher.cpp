#include <ivf/resource_watcher.h>

#include <ivf/gltf_model.h>
#include <ivf/logger.h>
#include <ivf/model_loader.h>
#include <ivf/render_context.h>

#include <algorithm>
#include <string>

using namespace ivf;

namespace {

bool readTimes(const std::vector<std::string> &files, std::vector<std::filesystem::file_time_type> &times)
{
    times.resize(files.size());
    for (std::size_t i = 0; i < files.size(); ++i)
    {
        std::error_code ec;
        times[i] = std::filesystem::last_write_time(files[i], ec);
        if (ec)
            return false; // missing (e.g. while an editor replaces the file): try again later
    }
    return true;
}

} // namespace

ResourceWatcher::WatchId ResourceWatcher::watch(std::vector<std::string> files, ReloadFunction reload, std::string name)
{
    Entry entry;
    entry.id = m_nextId++;
    entry.name = !name.empty() ? std::move(name) : (files.empty() ? std::string("resource") : files.front());
    entry.files = std::move(files);
    entry.reload = std::move(reload);
    readTimes(entry.files, entry.times);
    m_entries.push_back(std::move(entry));
    return m_entries.back().id;
}

ResourceWatcher::WatchId ResourceWatcher::watch(std::vector<std::string> files, std::function<bool()> reload,
                                                std::string name)
{
    return watch(
        std::move(files),
        [reload = std::move(reload)]() -> Result<void> {
            if (reload && reload())
                return {};
            return silentError(ErrorCode::Unknown, "the reload function returned false");
        },
        std::move(name));
}

ResourceWatcher::WatchId ResourceWatcher::watchTexture(TexturePtr texture, std::string path)
{
    if (path.empty() && texture)
        path = texture->filename();
    if (!texture || path.empty())
    {
        logWarning("watchTexture(): no texture or file to watch", "ResourceWatcher");
        return 0;
    }
    return watch({path}, [texture, path] { return texture->load(path); }, path);
}

ResourceWatcher::WatchId ResourceWatcher::watchModel(CompositeNodePtr node, std::string path,
                                                     std::function<void(CompositeNode &)> onReload)
{
    if (!node || path.empty())
    {
        logWarning("watchModel(): no node or file to watch", "ResourceWatcher");
        return 0;
    }
    std::weak_ptr<CompositeNode> weak = node;
    auto reload = [weak, path, onReload]() -> Result<void> {
        auto target = weak.lock();
        if (!target)
            return silentError(ErrorCode::InvalidArgument, "the node no longer exists");
        if (auto *model = dynamic_cast<GltfModel *>(target.get()))
        {
            if (auto reloaded = model->reload(path); !reloaded)
                return reloaded;
        }
        else
        {
            auto loaded = ModelLoader::load(path);
            if (!loaded)
                return std::unexpected(loaded.error());
            target->clear();
            for (auto &child : (*loaded)->nodes())
                target->add(child);
        }
        if (onReload)
            onReload(*target);
        return {};
    };
    return watch({path}, std::move(reload), path);
}

void ResourceWatcher::unwatch(WatchId id)
{
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(), [id](const Entry &e) { return e.id == id; }),
                    m_entries.end());
}

void ResourceWatcher::clear()
{
    m_entries.clear();
}

std::size_t ResourceWatcher::size() const
{
    return m_entries.size();
}

void ResourceWatcher::update(float dt, float checkInterval)
{
    if (!m_enabled)
        return;
    m_accum += dt;
    if (m_accum < checkInterval)
        return;
    m_accum = 0.0f;
    check();
}

void ResourceWatcher::check()
{
    std::vector<std::filesystem::file_time_type> current;
    // Reloads may add or remove entries: walk by id
    std::vector<WatchId> ids;
    ids.reserve(m_entries.size());
    for (const auto &e : m_entries)
        ids.push_back(e.id);

    for (WatchId id : ids)
    {
        auto it = std::find_if(m_entries.begin(), m_entries.end(), [id](const Entry &e) { return e.id == id; });
        if (it == m_entries.end())
            continue;
        if (!readTimes(it->files, current))
            continue;
        if (current == it->times)
        {
            it->hasPending = false;
            continue;
        }
        // Changed: reload once the file has stopped changing (same time at two checks)
        if (it->hasPending && current == it->pending)
        {
            it->hasPending = false;
            it->times = current; // also after a failure: the next save tries again
            static_cast<void>(runReload(*it)); // logged and passed to the callback
        }
        else
        {
            it->pending = current;
            it->hasPending = true;
        }
    }
}

Result<void> ResourceWatcher::runReload(Entry &entry)
{
    const std::string name = entry.name;
    const Result<void> result =
        entry.reload ? entry.reload() : silentError(ErrorCode::InvalidArgument, "no reload function");
    if (result)
    {
        ++m_reloadCount;
        logInfo("Reloaded " + name, "ResourceWatcher");
    }
    else
        logWarning("Reloading " + name + " failed (" + result.error().message + "); keeping the previous version",
                   "ResourceWatcher");
    if (m_onReload)
        m_onReload(name, result);
    return result;
}

Result<void> ResourceWatcher::reloadNow(WatchId id)
{
    auto it = std::find_if(m_entries.begin(), m_entries.end(), [id](const Entry &e) { return e.id == id; });
    if (it == m_entries.end())
        return makeError(ErrorCode::InvalidArgument, "reloadNow(): id " + std::to_string(id) + " is not watched",
                         "ResourceWatcher");
    readTimes(it->files, it->times);
    it->hasPending = false;
    return runReload(*it);
}

void ResourceWatcher::setEnabled(bool flag)
{
    m_enabled = flag;
}

bool ResourceWatcher::enabled() const
{
    return m_enabled;
}

int ResourceWatcher::reloadCount() const
{
    return m_reloadCount;
}

void ResourceWatcher::setOnReload(ReloadCallback callback)
{
    m_onReload = std::move(callback);
}

void ResourceWatcher::setOnReload(std::function<void(const std::string &, bool)> callback)
{
    if (!callback)
    {
        m_onReload = nullptr;
        return;
    }
    m_onReload = [callback = std::move(callback)](const std::string &name, const Result<void> &result) {
        callback(name, result.has_value());
    };
}
