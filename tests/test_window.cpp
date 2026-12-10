// Windows that need OpenGL: failures as exceptions, hidden windows, renderToImage().
// Built with IVF2_VISUAL_TESTS and run with the visual tests (label visual).

#include "test_main.h"

#include <ivf/config.h>
#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivfui/glfw_application.h>
#include <ivfui/glfw_scene_window.h>

#include <stdexcept>

namespace {

// A red sphere (unlit colours would do, but this is what applications draw)
class SphereWindow : public ivfui::GLFWSceneWindow {
public:
    using ivfui::GLFWSceneWindow::GLFWSceneWindow;

    int setupResult{0};
    int updates{0};
    bool nested{false};
    bool nestedFailed{false};
    bool throwInUpdate{false};

    int onSetup() override
    {
        if (setupResult != 0)
            return setupResult;
        auto material = ivf::Material::create();
        material->setDiffuseColor(glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
        auto sphere = ivf::Sphere::create(1.0);
        sphere->setMaterial(material);
        this->add(sphere);
        return 0;
    }

    void onUpdate() override
    {
        ++updates;
        if (nested)
            nestedFailed = !this->renderToImage();
        if (throwInUpdate)
            throw std::logic_error("from onUpdate");
    }
};

std::shared_ptr<SphereWindow> makeWindow(int width = 160, int height = 120)
{
    return std::make_shared<SphereWindow>(width, height, "test_window");
}

} // namespace

IVF_TEST(failed_window_throws_and_others_keep_working)
{
    auto window = makeWindow();
    bool thrown = false;
    try
    {
        makeWindow(0, 0); // GLFW refuses empty windows
    }
    catch (const std::runtime_error &e)
    {
        thrown = std::string(e.what()).find("test_window") != std::string::npos;
    }
    IVF_CHECK(thrown);
    IVF_CHECK(window->renderToImage().has_value()); // GLFW was not terminated
}

IVF_TEST(hidden_window_renders_an_image)
{
    auto window = makeWindow();
    IVF_CHECK(window->isHidden());

    const auto image = window->renderToImage();
    IVF_CHECK(image.has_value());
    if (!image)
        return;
    IVF_CHECK(image->width >= 160 && image->height >= 120); // more pixels on high-DPI displays
    IVF_CHECK(image->pixels.size() == size_t(image->width) * image->height * 3);
    IVF_CHECK(window->updates == 1);

    // Red in the middle, the background in the corner
    const auto pixel = [&](int x, int y) { return &image->pixels[(size_t(y) * image->width + x) * 3]; };
    const auto *middle = pixel(image->width / 2, image->height / 2);
    const auto *corner = pixel(2, image->height - 3);
    IVF_CHECK(middle[0] > middle[1] + 50 && middle[0] > middle[2] + 50);
    IVF_CHECK(corner[0] < 100);

    IVF_CHECK(window->renderToImage(true).has_value()); // with the interface
    IVF_CHECK(window->updates == 2);
}

IVF_TEST(image_has_the_top_row_first)
{
    auto window = makeWindow();
    auto first = window->renderToImage();
    auto marker = ivf::Sphere::create(0.6);
    marker->setPos(glm::vec3(0.0f, 2.0f, 0.0f));
    window->add(marker);
    auto second = window->renderToImage();
    IVF_CHECK(first.has_value() && second.has_value());
    if (!first || !second)
        return;

    // The sphere above the first one changes the upper half of the image only
    size_t upper = 0, lower = 0;
    const size_t half = first->pixels.size() / 2;
    for (size_t i = 0; i < first->pixels.size(); ++i)
        if (first->pixels[i] != second->pixels[i])
            ++(i < half ? upper : lower);
    IVF_CHECK(upper > 0);
    IVF_CHECK(upper > 10 * lower);
}

IVF_TEST(text_created_before_the_first_frame)
{
    auto empty = makeWindow()->renderToImage();

    auto window = makeWindow(); // no shaders and no font yet
    auto text = ivf::TextNode::create();
    text->setText("ivf2");
    text->setPos(glm::vec3(0.0f, 1.5f, 0.0f));
    window->add(text);
    auto image = window->renderToImage();
    IVF_CHECK(empty.has_value() && image.has_value());
#if IVF2_HAS_FREETYPE
    IVF_CHECK(empty && image && empty->pixels != image->pixels);
    IVF_CHECK(text->textWidth() > 0.0f);
#endif
}

IVF_TEST(failures_of_render_to_image)
{
    auto failing = makeWindow();
    failing->setupResult = -1;
    IVF_CHECK(!failing->renderToImage().has_value());

    // Not from inside a frame
    auto nested = makeWindow();
    nested->nested = true;
    IVF_CHECK(nested->renderToImage().has_value());
    IVF_CHECK(nested->nestedFailed);

    // An exception of the application passes through, and the window can draw again
    auto throwing = makeWindow();
    throwing->throwInUpdate = true;
    bool thrown = false;
    try
    {
        static_cast<void>(throwing->renderToImage());
    }
    catch (const std::logic_error &)
    {
        thrown = true;
    }
    IVF_CHECK(thrown);
    throwing->throwInUpdate = false;
    IVF_CHECK(throwing->renderToImage().has_value());

    auto destroyed = makeWindow();
    destroyed->destroy();
    IVF_CHECK(!destroyed->renderToImage().has_value());
}

int main()
{
    auto app = ivfui::GLFWApplication::create();
    ivfui::GLFWWindow::setCreateHidden(true);
    return ivftest::runAll();
}
