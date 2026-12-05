/**
 * @file textures1.cpp
 * @brief Texture example
 * @author Jonas Lindemann
 * @example textures1.cpp
 * @ingroup general_examples
 *
 * This example demonstrates the use of textures in a 3D scene using the IVF library.
 * It includes a scene with a sphere and a box, each with different textures applied.
 * It also allows switching between different texture blend modes and toggling texture usage.
 * It is a GLFWSceneWindow (camera control, menu, ? for the shortcuts) and a simple UI for interaction.
 * The scene includes a point light to illuminate the objects.
 */

#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

#include <ivf/gl.h>
#include <ivf/nodes.h>
#include <ivfui/ui.h>

using namespace ivf;
using namespace ivfui;
using namespace std;

class ExampleWindow : public GLFWSceneWindow {
private:
    TextureManagerPtr m_texMgr;
    LightManagerPtr m_lightMgr;

    bool m_showDemoWindow{false};
    float m_blendFactor{1.0};

public:
    ExampleWindow(int width, int height, std::string title)
        : GLFWSceneWindow(width, height, title), m_texMgr(nullptr),
          m_lightMgr(nullptr), m_showDemoWindow(false)
    {}

    static std::shared_ptr<ExampleWindow> create(int width, int height, std::string title)
    {
        return std::make_shared<ExampleWindow>(width, height, title);
    }

    int onSetup() override
    {
        // Create the LightManager and add a point light to the scene.

        m_lightMgr = renderContext()->lights();

        // Configure the point light's properties.

        m_lightMgr->clearLights(); // instead of the scene window's default light
        auto pointLight1 = m_lightMgr->addPointLight();
        pointLight1->setEnabled(true);
        pointLight1->setDiffuseColor(glm::vec3(1.0, 1.0, 1.0));
        pointLight1->setSpecularColor(glm::vec3(1.0, 1.0, 1.0));
        pointLight1->setAttenuation(1.0, 0.0, 0.0);
        pointLight1->setPosition(glm::vec3(5.0, 5.0, 5.0));
        m_lightMgr->apply();

        // Create the TextureManager and enable texture usage.

        m_texMgr = renderContext()->textures();
        m_texMgr->setUseTexture(true);
        m_texMgr->apply();

        // Add axis and grid helpers to the scene.

        auto axis = Axis::create();
        auto grid = Grid::create();
        grid->setType(GridType::LinesAndMarkers);

        // Create a material for the sphere and enable texture usage.

        auto sphereMaterial = Material::create();
        sphereMaterial->setDiffuseColor(glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
        sphereMaterial->setUseTexture(true);
        sphereMaterial->setShininess(100.0);

        // Load textures for the sphere and box.

        auto textureCat = Texture::create();
        if (!textureCat->load("assets/pop_cat.png"))
            return -1; // the reason is already logged

        auto textureBrick = Texture::create();
        if (!textureBrick->load("assets/brick.png"))
            return -1; // the reason is already logged

        // Create a textured sphere and set its position.

        auto sphere = Sphere::create();
        sphere->setTexture(textureCat);
        sphere->setMaterial(sphereMaterial);
        sphere->setPos(glm::vec3(-3.0, 0.0, 0.0));

        // Create a textured box and set its position.

        auto box = Box::create();
        box->setTexture(textureBrick);
        box->setMaterial(sphereMaterial);
        box->setPos(glm::vec3(3.0, 0.0, 0.0));

        // Add objects and helpers to the scene.

        this->add(box);
        this->add(sphere);

        // Camera start (also what Ctrl+R returns to).

        cameraManipulator()->setCameraPosition(glm::vec3(0.0, 0.0, 10.0));

        cameraManipulator()->saveState();

        // Listed under ? (keyboard shortcuts)
        addShortcutHelp("1-6", "Blend mode: normal, multiply, add, screen, overlay, decal");
        addShortcutHelp("T", "Textures on or off");
        addShortcutHelp("Up, Down", "Blend factor");
        addShortcutHelp("F1", "ImGui demo window");
        return 0;
    }

    void onKey(ivf::Key key, int /*scancode*/, ivf::InputAction action, ivf::Modifiers /*mods*/) override
    {
        // Handle key events for closing the window, toggling the demo window, and changing texture blend modes.

        if (key == ivf::Key::F1 && action == ivf::InputAction::Press)
            m_showDemoWindow = !m_showDemoWindow;

        if (key == ivf::Key::Digit1 && action == ivf::InputAction::Press)
            m_texMgr->setTextureBlendMode(TextureBlendMode::Normal);
        if (key == ivf::Key::Digit2 && action == ivf::InputAction::Press)
            m_texMgr->setTextureBlendMode(TextureBlendMode::Multiply);
        if (key == ivf::Key::Digit3 && action == ivf::InputAction::Press)
            m_texMgr->setTextureBlendMode(TextureBlendMode::Add);
        if (key == ivf::Key::Digit4 && action == ivf::InputAction::Press)
            m_texMgr->setTextureBlendMode(TextureBlendMode::Screen);
        if (key == ivf::Key::Digit5 && action == ivf::InputAction::Press)
            m_texMgr->setTextureBlendMode(TextureBlendMode::Overlay);
        if (key == ivf::Key::Digit6 && action == ivf::InputAction::Press)
            m_texMgr->setTextureBlendMode(TextureBlendMode::Decal);

        if (key == ivf::Key::T && action == ivf::InputAction::Press)
        {
            if (m_texMgr->useTexture())
                m_texMgr->setUseTexture(false);
            else
                m_texMgr->setUseTexture(true);

            m_lightMgr->apply();
        }

        if (key == ivf::Key::Up && action == ivf::InputAction::Press)
        {
            m_blendFactor += 0.1f;
            if (m_blendFactor > 1.0)
                m_blendFactor = 1.0;
            m_texMgr->setBlendFactor(m_blendFactor);
        }

        if (key == ivf::Key::Down && action == ivf::InputAction::Press)
        {
            m_blendFactor -= 0.1f;
            if (m_blendFactor < 0.0)
                m_blendFactor = 0.0;
            m_texMgr->setBlendFactor(m_blendFactor);
        }
    }
};

typedef std::shared_ptr<ExampleWindow> ExampleWindowPtr;

int main()
{
    auto app = GLFWApplication::create();

    app->hint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    app->hint(GLFW_CONTEXT_VERSION_MINOR, 3);
    app->hint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    app->hint(GLFW_SAMPLES, 4);

    auto window = ExampleWindow::create(1280, 800, "Textures");
    window->maximize();

    app->addWindow(window);
    return app->loop();
}
