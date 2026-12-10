// ivf::setResourcePath()/findResource(): runtime files outside the working directory.

#include "test_main.h"

#include <ivf/resources.h>

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace {

// A directory with fonts/a.ttf, removed at the end
struct TemporaryResources {
    fs::path dir = fs::temp_directory_path() / "ivf2_test_resources";
    TemporaryResources()
    {
        fs::remove_all(dir);
        fs::create_directories(dir / "fonts");
        std::ofstream(dir / "fonts" / "a.ttf") << "a";
    }
    ~TemporaryResources()
    {
        ivf::setResourcePath("");
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

} // namespace

IVF_TEST(no_resource_path_leaves_names_alone)
{
    IVF_CHECK(ivf::resourcePath().empty());
    IVF_CHECK(ivf::findResource("fonts/does_not_exist.ttf") == "fonts/does_not_exist.ttf");
}

IVF_TEST(files_are_found_below_the_resource_path)
{
    TemporaryResources resources;
    ivf::setResourcePath(resources.dir.string());
    IVF_CHECK(ivf::resourcePath() == resources.dir.string());

    const fs::path found(ivf::findResource("fonts/a.ttf"));
    IVF_CHECK(found.is_absolute());
    IVF_CHECK(fs::exists(found));

    // Missing files keep their name, for the error message
    IVF_CHECK(ivf::findResource("fonts/b.ttf") == "fonts/b.ttf");
}

IVF_TEST(existing_and_absolute_files_win)
{
    TemporaryResources resources;
    ivf::setResourcePath((resources.dir / "elsewhere").string());
    const std::string absolute = (resources.dir / "fonts" / "a.ttf").string();
    IVF_CHECK(ivf::findResource(absolute) == absolute);

    const fs::path before = fs::current_path();
    fs::current_path(resources.dir);
    IVF_CHECK(ivf::findResource("fonts/a.ttf") == "fonts/a.ttf");
    fs::current_path(before);
}

int main()
{
    return ivftest::runAll();
}
