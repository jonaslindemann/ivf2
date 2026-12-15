# Migrating to 2.0

This page lists what to change in C++ code written for an alpha or beta of ivf2 so that it
builds with 2.0. Go through the sections from the release you used up to 2.0: from beta.4 read
only the first one, from an alpha all of them. The [changelog](https://github.com/jonaslindemann/ivf2/blob/main/CHANGELOG.md)
has every change in detail.

Python code needs no changes: the package `ivf2` keeps its names and keywords from 2.0.0b4 on.

## How to go about it

Most renames in 2.0 keep the old name as a deprecated alias, so code that uses it still builds
and the compiler names the replacement:

```text
warning C4996: 'ivf::PBRMaterial': Use PbrMaterial
```

GCC and Clang show these warnings by default (`-Wdeprecated-declarations`), MSVC with `/W3` or
higher (ivf2's own build adds `/w14996`). Fix what does not compile first (the sections marked
*breaking* below), then work through the warnings. The deprecated names stay until 3.0.

Functions that report failures return [`ivf::Result<T>`](../advanced/error_handling.md), which is
`[[nodiscard]]`: a warning about a discarded result points at a missing check.

```cpp
if (auto loaded = texture->load("assets/brick.png"); !loaded)
    ivf::logError(loaded.error().message);
```

Conditions such as `if (!program->link())` work with a `Result` as they did with a `bool`;
storing it in a `bool` needs `.has_value()`.

## From 2.0.0-beta.4

### Breaking

**Custom materials** override `apply()` and `unapply()` with the render context they are drawn
into, and use it instead of `RenderContext::currentOrFallback()`:

```cpp
// before
void apply() override;
// 2.0
void apply(ivf::RenderContext &context) override;   // context.shaders(), context.lights(), ...
void unapply(ivf::RenderContext &context) override;
```

**Effects** no longer need `load()` before `addEffect()`, which loads them. `Effect::load()`
returns `ivf::Result<void>`; call it yourself only to react to a failure:

```cpp
auto bloom = ivf::BloomEffect::create();
addEffect(bloom);                     // before: bloom->load(); addEffect(bloom);
```

**Shaders and programs:** `Shader::read()`, `Shader::compile()` and `Program::link()` return
`ivf::Result<void>`; errors carry the driver's output. Classes derived from `VertexShader` or
`FragmentShader` that override `compile()` change its return type.

**Hot reload:** `ShaderWatcher::watch()` and `ResourceWatcher::reloadNow()` return
`ivf::Result<void>`. Reload functions return `ivf::Result<void>`, and the `setOnReload()`
callback gets the result, so it can show why a reload failed:

```cpp
watcher->setOnReload([](const std::string &path, const ivf::Result<void> &result) {
    if (!result)
        ivf::logWarning(path + ": " + result.error().message);
});
```

Functions and callbacks with `bool` still work through deprecated overloads.

**GPU procedural textures:** `regenerate()` returns `ivf::Result<void>`. Calling `update()`
every frame regenerates the texture only when a setting changed.

**Debug labels:** `DebugDraw::drawUi()` is gone, because the core library no longer uses ImGui.
`GLFWSceneWindow` draws the labels itself; other hosts draw `DebugDraw::labels()` (window
positions and text) with their own UI.

**Image files:** `ivf::writePng()` and `ivf::writeHdr()` return `ivf::Result<void>`.

**ivfmusic:** `Automation::loadFile()`/`saveFile()`, `LiveControls::loadFile()`, `Score::load()`
and `RenoiseScoreReader::read()` return `ivf::Result<void>`. The forms with a
`std::string *error` are deprecated and no longer have a default argument:

```cpp
// before
std::string error;
if (!automation.loadFile(path, &error)) ivf::logError(error);
// 2.0
if (auto loaded = automation.loadFile(path); !loaded) ivf::logError(loaded.error().message);
```

**Removed:** `PostProcessor::id()` (declared but never defined).

**Const getters:** many getters are now `const`. A subclass that overrides one of them adds
`const` to its override.

### Renamed (old names deprecated)

Abbreviations are spelled as words. `GLFW*` names stay as they are.

| Before | 2.0 |
|--------|-----|
| `PBRMaterial`, `PBRMaterialPtr` | `PbrMaterial`, `PbrMaterialPtr` |
| `PBRMeshNode`, `PBRMeshNodePtr` | `PbrMeshNode`, `PbrMeshNodePtr` |
| `GLBase` | `GlBase` |
| `GPUProceduralTexture`, `GPUCheckerboardTexture`, `GPUNoiseTexture`, `GPUGradientTexture` | `GpuProceduralTexture`, `GpuCheckerboardTexture`, `GpuNoiseTexture`, `GpuGradientTexture` |
| `setPBRMaterial()` | `setPbrMaterial()` |
| `ShaderManager::loadPBRShader()` | `loadPbrShader()` |
| `Program::uniformUInt()` | `uniformUint()` |
| `Billboard::setUVRegion()` | `setUvRegion()` |
| `setAOMap()`, `setAO()` | `setAoMap()`, `setAo()` |
| `Texture::loadHDR()` | `loadHdr()` |
| `lerpHSV()` | `lerpHsv()` |
| `enableGLDebugOutput()`, `disableGLDebugOutput()` | `enableGlDebugOutput()`, `disableGlDebugOutput()` |
| `setAutoCalcBBox()`, `autoCalcBBox()` | `setAutoCalcBoundingBox()`, `autoCalcBoundingBox()` |
| `PointLight`/`SpotLight::linearAttenutation()` | `linearAttenuation()` |

Enum values are CamelCase; the capitalised values are deprecated:

| Enum | Before | 2.0 |
|------|--------|-----|
| `TextAlignX`, `TextAlignY` | `LEFT`, `CENTER`, `TOP`, ... | `Left`, `Center`, `Top`, ... |
| `RandomDeformer::NoiseType` | `UNIFORM`, `GAUSSIAN`, `PERLIN`, ... | `Uniform`, `Gaussian`, `Perlin`, ... |
| `DeformationMode`, `PlacementMode`, `InteractionMode` | `SURFACE_NORMAL`, ... | `SurfaceNormal`, ... |

### Deprecated

- The free functions `smLoadProgramFromFiles()`, `smApply()`, ... (`shader_manager.h`) and
  `mm*()` (`mesh_manager.h`) use the current context implicitly. In a window, write
  `renderContext()->shaders()->...` and `renderContext()->meshes()->...`:

    ```cpp
    renderContext()->meshes()->setDefaultMeshUsage(GL_DYNAMIC_DRAW);
    ```

- `FontManagerPtr`, `LightManagerPtr`, `ShaderManagerPtr`, `TextureManagerPtr`, ... were raw
  pointers despite their names. Write `ivf::LightManager *` instead.

## From 2.0.0-beta.1 to beta.3

These betas changed behaviour more than names:

- `GLFWApplication` and `GLFWWindow` throw `std::runtime_error` when no window or OpenGL context
  can be created, instead of ending the process. Catch it in `main()` if you want your own
  message.
- `GLFWSceneWindow` writes changed lights to the shaders before each frame:
  `LightManager::apply()` is no longer needed in scene windows.
- `GLFWSceneWindow::pick()` tests the scene as it is now, and leaves out the window's own axis,
  grid and cursor.
- `ivfmusic::LiveControls` runs on `ivfmidi`: `IVF2_BUILD_MUSIC` needs `IVF2_BUILD_MIDI`, and
  `reloadIfChanged()` no longer returns the error text (it is logged).

## From the alphas

2.0.0-beta.1 removed what the alphas had deprecated and changed the input and manager APIs.

### Input events

Event functions take `ivf::Key`, `ivf::MouseButton`, `ivf::InputAction` and `ivf::Modifiers`
(`ivf/input.h`) instead of GLFW's integer codes:

```cpp
// before
void onKey(int key, int scancode, int action, int mods) override
{
    if (key == GLFW_KEY_A && action == GLFW_PRESS && (mods & GLFW_MOD_CONTROL)) ...
}
// 2.0
void onKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods) override
{
    if (key == ivf::Key::A && action == ivf::InputAction::Press && mods.control()) ...
}
```

`GLFW_KEY_1` is `ivf::Key::Digit1`, `GLFW_KEY_KP_ADD` `ivf::Key::KeypadAdd`,
`GLFW_MOUSE_BUTTON_LEFT` `ivf::MouseButton::Left`. The same applies to `onMouseButton()`,
`onMouseDrag()`, `onDoubleClick()`, `Behavior::onClick()` and the placement callbacks.

### Managers

`ShaderManager`, `LightManager`, `TextureManager`, `FontManager`, `MeshManager`,
`SelectionManager`, `TransformManager`, `DebugDraw`, `ShaderWatcher` and `ResourceWatcher` have
no `instance()`: they belong to a [render context](../advanced/render_context.md), one per
OpenGL context.

```cpp
// before
ivf::LightManager::instance()->addPointLight();
// 2.0, in a window
renderContext()->lights()->addPointLight();
```

Outside a window, `ivf::RenderContext::current()` returns the context of the current window.

### Removed functions

| Removed | Use instead |
|---------|-------------|
| `get*` getters (`getTexture()`, `getAmplitude()`, `getProperties()`, ...) | the name without `get` (`texture()`, `amplitude()`, `properties()`) |
| `Deformer::getOutput()`, `ProceduralTexture::getPixel()` (also in overrides) | `output()`, `pixel()` |
| `EffectListProvider::getEffect()`, `getEffectCount()` | `effect()`, `effectCount()` |
| `ModelLoader::loadModel()` | `ModelLoader::load()` (returns a `Result`) |
| `SceneSerializer::load()`, `save()` | `loadFile()`, `saveFile()` |
| `ShaderManager::loadProgramFromFiles()`, `loadProgramFromStrings()`, `compileLinkErrors()` | `compileProgramFromFiles()`, `compileProgramFromStrings()` (return a `Result`) |
| `MeshNode::createFromGenerator()` | `createFromMeshData()` with `ivf/geometry_builders.h`, or `ivfgenerator` |

### Build

- Link the libraries by their targets: `ivf2::core` (or `ivf2::ivf`), `ivf2::ui`, `ivf2::vis`,
  `ivf2::physics`, ... The library files are named `ivf2_core`, `ivf2_ui`, ...
- glad comes from vcpkg: link `glad::glad` instead of `ivf2::glad` if you linked it directly.
  `#include <glad/glad.h>` is unchanged.
- ivf no longer uses the generator library: there is no `ivf2::generator` target, and ivf
  headers no longer include `<generator/...>`.
- The CMake option `IVF_WITH_RENOISE` is `IVF2_WITH_RENOISE`.

### Rendering

Textured primitives look different from the alphas: their texture coordinates now show images
upright and unmirrored, seen from outside. If you wrote your own shaders for an alpha before
2.0.0-alpha.3, they keep working with plain `view`/`projection` and light uniforms. The
built-in shaders read the camera and lights from uniform blocks (`IvfCamera`, `IvfLights`), and
shadow maps moved to texture units 8-11. Changes in [Shader Materials](../core/shader_materials.md) and the
changelog of alpha.3 cover the details.
