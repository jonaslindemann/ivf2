// Windows that need OpenGL: failures as exceptions, hidden windows, renderToImage().
// Built with IVF2_VISUAL_TESTS and run with the visual tests (label visual).

#include "test_main.h"

#include <ivf/config.h>
#include <ivf/debug_draw.h>
#include <ivf/environment_map.h>
#include <ivf/gl.h>
#include <ivf/instanced_mesh_node.h>
#include <ivf/nodes.h>
#include <ivf/resource_watcher.h>
#include <ivf/shader_watcher.h>
#include <ivf/skybox.h>
#include <ivf/tint_effect.h>
#include <ivfui/glfw_application.h>
#include <ivfui/glfw_scene_window.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {

std::shared_ptr<ivfui::GLFWApplication> g_app;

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

IVF_TEST(prepare_allows_setup_without_a_subclass)
{
    auto window = makeWindow();
    IVF_CHECK(window->prepare());
    auto *lights = window->renderContext()->lights();
    IVF_CHECK(lights->dirLightCount() == 1);
    const auto nodes = window->scene()->count();

    // What is set up before the first frame stays, and nothing is created twice
    lights->clearLights();
    auto bloom = ivf::TintEffect::create();
    IVF_CHECK(bloom->load().has_value());
    window->setRenderToTexture(true);
    window->addEffect(bloom);
    IVF_CHECK(window->prepare());
    IVF_CHECK(window->renderToImage().has_value());
    IVF_CHECK(lights->dirLightCount() == 0);
    IVF_CHECK(window->effectCount() == 1);
    IVF_CHECK(window->scene()->count() == nodes + 1); // the sphere of onSetup()
}

IVF_TEST(gl_objects_outlive_their_window)
{
    auto window = makeWindow();
    IVF_CHECK(window->prepare());
    const unsigned char red[] = {255, 0, 0};
    auto texture = ivf::Texture::create();
    texture->setImage(1, 1, 3, red);
    auto tint = ivf::TintEffect::create();
    IVF_CHECK(tint->load().has_value());
    auto environment = ivf::EnvironmentMap::create();
    ivf::SkySettings settings;
    settings.width = 64;
    IVF_CHECK(environment->loadSky(settings).has_value());
    auto skybox = ivf::Skybox::create(environment->cubemap());
    auto instanced = ivf::InstancedMeshNode::create(ivf::Cube::create());
    instanced->addInstance(glm::mat4(1.0f));
    window->add(skybox);
    window->add(instanced);
    IVF_CHECK(window->renderToImage().has_value());

    // Another window has its own objects with the same names: they must survive
    auto other = makeWindow();
    IVF_CHECK(other->prepare());
    auto otherTexture = ivf::Texture::create();
    otherTexture->setImage(1, 1, 3, red);
    const auto name = otherTexture->id();
    texture.reset(); // freed when the first window is current again
    environment.reset();
    IVF_CHECK(glIsTexture(name) == GL_TRUE);

    // The same instances in the second window
    other->add(instanced);
    IVF_CHECK(other->renderToImage().has_value());

    window->destroy();
    window.reset();
    tint.reset();
    skybox.reset();
    instanced.reset();
    other->makeCurrent();
    IVF_CHECK(glIsTexture(name) == GL_TRUE);
    IVF_CHECK(other->renderToImage().has_value());
}

IVF_TEST(changed_lights_need_no_apply)
{
    auto window = makeWindow();
    const auto lit = window->renderToImage();
    auto *lights = window->renderContext()->lights();
    lights->clearLights();
    const auto dark = window->renderToImage();
    auto light = lights->addPointLight();
    light->setPosition(glm::vec3(0.0f, 0.0f, 5.0f));
    const auto point = window->renderToImage();
    IVF_CHECK(lit && dark && point);
    if (!lit || !dark || !point)
        return;
    const auto red = [](const ivfui::FrameImage &image) {
        return int(image.pixels[(size_t(image.height / 2) * image.width + image.width / 2) * 3]);
    };
    IVF_CHECK(red(*lit) > red(*dark) + 50);
    IVF_CHECK(red(*point) > red(*dark) + 50);
}

namespace {

// A hidden window has no mouse: this one is told where it is
class MouseWindow : public SphereWindow {
public:
    using SphereWindow::SphereWindow;
    int entered{0}, left{0};
    std::string leftName;

    void onEnterNode(ivf::Node *) override { ++entered; }
    void onLeaveNode(ivf::Node *node) override
    {
        ++left;
        leftName = node->name(); // the node must still exist
    }
    void moveTo(double x, double y) { doMousePosition(x, y); }
    void click(ivf::InputAction action) { doMouseButton(ivf::MouseButton::Left, action, ivf::Modifiers(0)); }

protected:
    bool cursorOverWindow() override { return true; }
};

} // namespace

IVF_TEST(picking_follows_the_scene)
{
    auto window = makeWindow();
    IVF_CHECK(window->prepare());
    const auto middle = [&] { return window->pick(80, 60); };
    IVF_CHECK(!middle());

    // Before the first frame
    auto cube = ivf::Cube::create();
    window->add(cube);
    auto hit = middle();
    IVF_CHECK(hit.node == cube.get());
    const float distance = glm::length(window->cameraManipulator()->cameraPosition()) - hit.distance;
    IVF_CHECK(distance > 0.4f && distance < 1.8f);

    // Removed, freed and moved nodes since the last frame
    IVF_CHECK(window->renderToImage().has_value());
    window->scene()->clear(); // the sphere of onSetup(), too
    cube.reset();
    IVF_CHECK(!middle());
    auto sphere = ivf::Sphere::create(0.5);
    window->add(sphere);
    IVF_CHECK(middle().node == sphere.get());
    sphere->setPos(glm::vec3(50.0f, 0.0f, 0.0f));
    IVF_CHECK(!middle());

    // The window's own helpers are no part of the scene
    window->clear();
    window->enableAxis();
    window->enableGrid();
    window->enableCursor();
    IVF_CHECK(!middle());
}

IVF_TEST(hovered_node_can_be_removed)
{
    for (const auto method : {ivfui::SelectionMethod::Ray, ivfui::SelectionMethod::Buffer})
    {
        auto window = std::make_shared<MouseWindow>(160, 120, "test_window");
        window->setSelectionMethod(method);
        window->setSelectionEnabled(true);
        IVF_CHECK(window->renderToImage().has_value());
        window->scene()->clear();
        auto cube = ivf::Cube::create();
        cube->setName("cube");
        window->add(cube);
        window->moveTo(80, 60);
        window->entered = window->left = 0;
        IVF_CHECK(window->renderToImage().has_value());
        IVF_CHECK(window->entered == 1);

        window->remove(cube);
        cube.reset();
        window->moveTo(81, 60);
        IVF_CHECK(window->renderToImage().has_value());
        IVF_CHECK(window->left >= 1 && window->leftName == "cube");
        window->click(ivf::InputAction::Press);
        window->click(ivf::InputAction::Release);

        // Turning selection off ends the hover state
        cube = ivf::Cube::create();
        cube->setName("second");
        window->add(cube);
        window->moveTo(80, 60);
        IVF_CHECK(window->renderToImage().has_value());
        IVF_CHECK(window->entered == 2);
        window->setSelectionEnabled(false);
        IVF_CHECK(window->renderToImage().has_value());
        IVF_CHECK(window->leftName == "second");
    }
}

namespace {

struct CountingBehavior : ivf::Behavior {
    int entered{0}, left{0}, clicked{0};
    bool removeOnClick{false};
    void onUpdate(ivf::Node *, float) override {}
    void onMouseEnter(ivf::Node *) override { ++entered; }
    void onMouseLeave(ivf::Node *) override { ++left; }
    void onClick(ivf::Node *owner, ivf::MouseButton) override
    {
        ++clicked;
        if (removeOnClick)
            owner->clearBehaviors();
    }
};

} // namespace

IVF_TEST(groups_get_the_events_of_their_nodes)
{
    auto window = std::make_shared<MouseWindow>(160, 120, "test_window");
    window->setSelectionMethod(ivfui::SelectionMethod::Ray);
    window->setSelectionEnabled(true);
    IVF_CHECK(window->renderToImage().has_value());
    window->scene()->clear();

    // Two cubes side by side in one group
    auto group = ivf::CompositeNode::create();
    auto onGroup = std::make_shared<CountingBehavior>();
    auto onCube = std::make_shared<CountingBehavior>();
    group->addBehavior(onGroup);
    for (const float x : {-0.5f, 0.5f})
    {
        auto cube = ivf::Cube::create();
        cube->setPos(glm::vec3(x, 0.0f, 0.0f));
        if (x < 0.0f)
            cube->addBehavior(onCube);
        group->add(cube);
    }
    window->add(group);

    const auto moveTo = [&window](double x) {
        window->moveTo(x, 60);
        IVF_CHECK(window->renderToImage().has_value());
    };
    moveTo(76);
    IVF_CHECK(onCube->entered + onGroup->entered == 2);
    moveTo(84);
    IVF_CHECK(onCube->left == 1);
    IVF_CHECK(onGroup->entered == 1 && onGroup->left == 0);
    onGroup->removeOnClick = true;
    window->click(ivf::InputAction::Press);
    window->click(ivf::InputAction::Release);
    IVF_CHECK(onCube->clicked == 0 && onGroup->clicked == 1);
    IVF_CHECK(!group->hasBehaviors());
    group->addBehavior(onGroup);
    moveTo(1);
    IVF_CHECK(onGroup->left == 1);
}

IVF_TEST(removed_windows_are_freed)
{
    auto &app = g_app;
    auto window = makeWindow();
    const std::weak_ptr<SphereWindow> weak = window;
    app->addWindow(window);
    IVF_CHECK(app->frame());
    window->close();
    IVF_CHECK(!app->frame());
    window->destroy();
    app->removeWindow(window);
    window.reset();
    IVF_CHECK(weak.expired());
}

IVF_TEST(shader_reload_keeps_the_program_when_a_save_is_broken)
{
    namespace fs = std::filesystem;
    auto window = makeWindow();
    IVF_CHECK(window->prepare());
    window->makeCurrent();
    auto ctx = window->renderContext();

    const auto vert = (fs::temp_directory_path() / "ivf2_test_reload.vert").string();
    const auto frag = (fs::temp_directory_path() / "ivf2_test_reload.frag").string();
    int saves = 0;
    auto save = [&](const std::string &path, const char *source) {
        std::ofstream(path) << source;
        // A later modification time than any before (quick writes can get the same one)
        fs::last_write_time(path, fs::file_time_type::clock::now() + std::chrono::seconds(10 + 2 * ++saves));
    };
    save(vert, "#version 330 core\nlayout(location = 0) in vec3 aPos;\n"
               "void main() { gl_Position = vec4(aPos, 1.0); }\n");
    const char *good = "#version 330 core\nout vec4 fragColor;\nvoid main() { fragColor = vec4(1.0); }\n";
    save(frag, good);

    auto program = ctx->shaders()->compileProgramFromFiles(vert, frag, "reload_test", false);
    IVF_CHECK(program.has_value());
    if (!program)
        return;
    auto *shaders = ctx->shaderWatcher();
    IVF_CHECK(!shaders->watch(*program, vert, "ivf2_no_such_file.frag").has_value());
    IVF_CHECK(!shaders->watch(nullptr, vert, frag).has_value());
    IVF_CHECK(shaders->watch(*program, vert, frag).has_value());

    auto *watcher = ctx->resourceWatcher();
    ivf::Result<void> last;
    int attempts = 0;
    watcher->setOnReload([&](const std::string &, const ivf::Result<void> &result) {
        last = result;
        ++attempts;
    });
    auto linked = [&] {
        GLint status = GL_FALSE;
        if (glIsProgram((*program)->id()))
            glGetProgramiv((*program)->id(), GL_LINK_STATUS, &status);
        return status == GL_TRUE;
    };
    auto reload = [&](const char *source) {
        save(frag, source);
        watcher->check(); // changed
        watcher->check(); // settled: reloaded
    };

    // A compile error: the error has the compiler's message, the program is unchanged
    const GLuint before = (*program)->id();
    reload("#version 330 core\nout vec4 fragColor;\nvoid main() { fragColor = vec4(1.0) }\n");
    IVF_CHECK(attempts == 1 && !last && last.error().code == ivf::ErrorCode::CompileFailed);
    IVF_CHECK(!last && !last.error().message.empty());
    IVF_CHECK((*program)->id() == before && linked());

    // A link error (a shader without main() compiles but does not link): the program still works
    reload("#version 330 core\nout vec4 fragColor;\nvoid shade() { fragColor = vec4(1.0); }\n");
    IVF_CHECK(attempts == 2 && !last && last.error().code == ivf::ErrorCode::LinkFailed);
    IVF_CHECK((*program)->id() == before && linked());

    // A good save is reloaded into the same Program object
    reload(good);
    IVF_CHECK(attempts == 3 && last.has_value());
    IVF_CHECK(linked());

    watcher->setOnReload(ivf::ResourceWatcher::ReloadCallback{});
    shaders->clear();
    fs::remove(vert);
    fs::remove(frag);
}

IVF_TEST(debug_labels_are_projected_and_aged)
{
    auto window = makeWindow(160, 120);
    IVF_CHECK(window->prepare());
    auto *debug = window->renderContext()->debugDraw();
    const ivf::Ray centre = window->cameraRay(80.0, 60.0);

    debug->text(centre.at(5.0f), "centre");                // one frame
    debug->text(centre.at(5.0f), "kept", {1, 0, 0, 1}, 1000.0f); // timed
    debug->text(centre.at(-5.0f), "behind");               // behind the camera: left out
    IVF_CHECK(window->renderToImage().has_value());

    const auto &labels = debug->labels();
    IVF_CHECK(labels.size() == 2);
    if (labels.size() == 2)
    {
        IVF_CHECK(labels[0].text == "centre" && labels[1].text == "kept");
        // Window coordinates, origin top left: the centre of the 160 x 120 window
        IVF_CHECK(std::abs(labels[0].position.x - 80.0f) < 1.0f && std::abs(labels[0].position.y - 60.0f) < 1.0f);
        IVF_CHECK(labels[1].color == glm::vec4(1, 0, 0, 1));
    }

    // The next frame: the one-frame label is gone, the timed one stays
    IVF_CHECK(window->renderToImage().has_value());
    IVF_CHECK(debug->labels().size() == 1 && debug->labels()[0].text == "kept");
    debug->clear();
    IVF_CHECK(debug->labels().empty());
}

int main()
{
    g_app = ivfui::GLFWApplication::create();
    ivfui::GLFWWindow::setCreateHidden(true);
    const int result = ivftest::runAll();
    g_app.reset(); // before the statics it uses are gone
    return result;
}
