#include <ivfui/scene_window_extension.h>

#include <utility>
#include <vector>

namespace ivfui {

namespace {

struct Entry {
    int id;
    SceneWindowExtensionFactory factory;
};

// Function-local, so factories can be registered from static initialisers of any file.
std::vector<Entry> &entries()
{
    static std::vector<Entry> list;
    return list;
}

} // namespace

int SceneWindowExtensions::add(SceneWindowExtensionFactory factory)
{
    static int nextId = 0;
    const int id = ++nextId;
    entries().push_back(Entry{id, std::move(factory)});
    return id;
}

void SceneWindowExtensions::remove(int id)
{
    auto &list = entries();
    for (auto it = list.begin(); it != list.end(); ++it)
        if (it->id == id)
        {
            list.erase(it);
            return;
        }
}

std::vector<SceneWindowExtensionPtr> SceneWindowExtensions::create(GLFWSceneWindow &window)
{
    std::vector<SceneWindowExtensionPtr> result;
    for (const Entry &entry : entries())
        if (entry.factory)
            if (auto extension = entry.factory(window))
                result.push_back(std::move(extension));
    return result;
}

} // namespace ivfui
