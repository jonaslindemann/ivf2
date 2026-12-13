# Interactive Visualisation Framework 2

![ivf2](images/logo.png)

ivf2 is a modern C++23 library for real-time 3D graphics, visualisation and creative coding, built on OpenGL 3.3+. You build a scene from nodes, such as primitives, models, text and lights, give them materials and effects, and animate them over time. A thin application layer handles windows, input and ImGui panels, so a working interactive scene takes only a few dozen lines.

ivf2 is a complete rewrite of [ivfplusplus](https://github.com/jonaslindemann/ivfplusplus), the C++ OpenGL wrapper behind [ObjectiveFrame](https://jonaslindemann.github.io/objectiveframe/). It aims to be easy to start with and easy to extend, for teaching, research visualisation and generative art alike.

<div class="ivf-cta" markdown>

[See the library in action](https://jonaslindemann.github.io/ivf2/web/){ .md-button .md-button--primary }

</div>

## Highlights

Physically based materials lit by HDR environments, soft shadows from the sun and from lamps, ambient occlusion and reflections, and an HDR image with filmic tone mapping:

<div class="ivf-gallery ivf-gallery-wide" markdown>

- [![Image-based lighting](images/gallery/ibl1.jpg) Image-based lighting](core/pbr_and_ibl.md)
- [![Screen-space reflections](images/gallery/ssr1.jpg) Reflections and SSAO](effects/screen_space.md)
- [![Cascaded shadows](images/gallery/cascaded_shadows1.jpg) Cascaded soft shadows](advanced/shadows.md#cascaded-shadow-maps)
- [![Point and spot light shadows](images/gallery/point_shadows1.jpg) Point and spot light shadows](advanced/shadows.md#point-lights)
- [![HDR and tone mapping](images/gallery/hdr1.jpg) HDR and tone mapping](effects/hdr.md)
- [![Ambient occlusion](images/gallery/ssao1.jpg) Ambient occlusion](effects/screen_space.md#ambient-occlusion)
- [![Bloom, glow and mist](images/gallery/mip_bloom1.jpg) Bloom, glow and mist](effects/blur.md#mipbloomeffect)
- [![Water reflections](images/gallery/reflection1.jpg) Water reflections](core/shader_materials.md#watermaterial)

</div>

Scientific visualisation with [ivfvis](visualisation/index.md): data on grids and at points shown as point clouds, isosurfaces, slices, glyphs, streamlines and volumes, with colormaps, axes, file readers and 2D plots:

<div class="ivf-gallery ivf-gallery-wide" markdown>

- [![Volume rendering](images/gallery/vis_volume1.jpg) Volume rendering](visualisation/volumes.md)
- [![Isosurfaces and slices](images/gallery/vis_scalar1.jpg) Isosurfaces and slices](visualisation/scalar_fields.md)
- [![Glyphs and streamlines](images/gallery/vis_vectors1.jpg) Glyphs and field lines](visualisation/vector_fields.md)
- [![Point clouds](images/gallery/vis_points1.jpg) Point clouds](visualisation/point_clouds.md)

</div>

Rigid-body [physics](physics/index.md) with ivfphysics: bodies on scene nodes that fall, collide and tumble, joints with motors and breakable welds, and dragging and throwing with the mouse:

<div class="ivf-gallery ivf-gallery-wide" markdown>

- [![Physics sandbox](images/gallery/physics_sandbox1.jpg) Physics sandbox](physics/interaction.md)
- [![Joints](images/gallery/physics_joints1.jpg) Joints and compound bodies](physics/joints.md)

</div>

All of these are example programs you can run and change. The [Example Gallery](examples/gallery.md) shows every example; the topics below lead to the guides.

<div class="ivf-gallery" markdown>

- [![Primitives](images/sc_primitives1.png) Primitives](examples/primitives_examples.md)
- [![Lighting](images/sc_lighting1.png) Lighting](examples/lighting_examples.md)
- [![Textures](images/sc_textures1.png) Textures](examples/texture_examples.md)
- [![Shadows and effects](images/sc_shadows1.png) Shadows](examples/effects_examples.md)
- [![Post-processing](images/sc_effects1.png) Effects](examples/effects_examples.md)
- [![Deformers](images/sc_deformer2.png) Deformers](examples/deformer_examples.md)
- [![Animation](images/sc_animation3.png) Animation](examples/animation_examples.md)
- [![Model loading](images/sc_assimp1.png) Models](examples/asset_examples.md)
- [![Visualisation](images/gallery/vis_axes1.jpg) Visualisation](examples/visualisation_examples.md)
- [![Physics](images/gallery/rigid_body1.jpg) Physics](examples/physics_examples.md)

</div>

## Python

The library is also a Python package, with NumPy arrays as data and figures for notebooks
([Python](python/index.md)):

```bash
pip install --pre ivf2
```

```python
import ivf2

window = ivf2.SceneWindow(800, 600, "Hello")
window.add(ivf2.Cube(material=ivf2.Material(diffuse=(1.0, 0.5, 0.2))))
window.run()                     # or: image = window.render()
```

## Features

### Rendering

- [Physically based materials](core/pbr_and_ibl.md) with image-based lighting: an HDR environment (`.hdr` file or a procedural sky) lights the scene with diffuse light and reflections that blur with roughness, and shows as the background
- [HDR rendering](effects/hdr.md): exposure, tone mapping (Reinhard, ACES, AgX), gamma, FXAA and multisampling, for lights far brighter than white
- [Shadows](advanced/shadows.md) from directional, point and spot lights: cascaded shadow maps for large scenes, shadows in all directions around lamps, and soft edges (PCF, or PCSS penumbras that widen with distance)
- [Ambient occlusion and screen-space reflections](effects/screen_space.md) as post-processing effects
- A [render queue](advanced/render_queue.md) that walks the scene once per frame, culls against each view, sorts to save state changes, merges copies of a mesh into instanced draw calls, and counts what it draws
- Several windows, or [ivf inside your own application](advanced/render_context.md) (Qt, SDL, ...), each with its own OpenGL context

### Scene and geometry

- A [scene graph](core/nodes.md) of nodes, transforms and groups, with `create()` factories and `shared_ptr` throughout
- [Basic primitives](primitives/basic_primitives.md) such as cubes, spheres, cylinders and cones, and [complex ones](primitives/complex_primitives.md) such as extrusions, rounded boxes, capsules and polyhedra
- [Procedural geometry](core/procedural_geometry.md): mesh builders for boxes, spheres, tori, lathes and parametric surfaces, and optionally the generator library's 80 composable shapes
- [3D text](primitives/text.md), and [model loading](advanced/model_loading.md): glTF 2.0 with PBR materials, skinning, morph targets and animations, and other formats through Assimp
- [Lighting](core/lighting.md) with point, directional and spot lights

### Materials and effects

- [Materials and textures](core/materials_and_textures.md), including physically based and normal-mapped materials, plus custom GLSL with [`ShaderMaterial`](core/shader_materials.md)
- Additive and alpha blending with `BlendShaderMaterial`, and [ready-made glow, mist, gradient sky and water materials](core/shader_materials.md#ready-made-materials)
- [Over 25 post-processing effects](effects/index.md): bloom, depth of field, fog, ambient occlusion, reflections, colour grading, film grain, chromatic aberration, halftone, kaleidoscope, glitch, video feedback and more, or [your own](effects/custom_effects.md)
- [Mesh deformers](core/deformers.md): twist, bend, scale, wave, turbulence, noise and custom functions
- [Hot reload](advanced/hot_reload.md): textures, models and shaders update while the program runs when their files are saved

### Animation and time

- [Keyframe](animation/keyframe_animation.md) and [spline](animation/spline_animation.md) animation, and procedural motion such as [Lissajous curves](animation/lissajous.md)
- [Camera fly-throughs](animation/camera_animation.md) along splines, with look-at targets and shake
- [Tweens](animation/choosing.md#tweens) with shared easing curves, and a [scene timeline](animation/choosing.md#scene-timelines) for sequencing
- [Global time control](core/time_controller.md): pause, slow motion and time scaling for the whole scene

### Creative coding

- [Flow fields](creative/flow_field.md): curl-noise particle motion that looks organic and fluid
- [Music-driven scenes](creative/music_scenes.md): the song is the clock. Parameters are keyed to bars in a JSON file that reloads while the music plays, notes from Renoise songs drive values, and MIDI controllers can be played live and recorded. Frame export renders the same picture as playback.

### Scientific visualisation

- [Data sets](visualisation/index.md) on regular grids and at scattered points, with named scalar and vector arrays, interpolation and gradients
- [Colormaps](visualisation/colormaps.md) (viridis, magma, cividis, turbo, coolwarm and more, or your own) with linear or log scales and discrete steps, mesh colouring by values, and colour bars over the scene
- [Point clouds](visualisation/point_clouds.md) of millions of points, coloured and sized by their values and picked point by point
- [Isosurfaces and slice planes](visualisation/scalar_fields.md) through 3D fields, with contour lines
- [Glyphs and streamlines](visualisation/vector_fields.md) for vector fields: arrows, field lines and stream tubes
- [Volume rendering](visualisation/volumes.md) with colour and opacity transfer functions, embedded among opaque objects
- [3D axes](visualisation/axes.md) with grid walls, ticks and labels that follow the camera
- [Readers](visualisation/readers.md) for CSV tables, NumPy arrays and VTK files (legacy and XML)
- [2D plots](visualisation/plots.md) with ImPlot next to the 3D view: profiles, histograms and linked controls

### Physics

- [Rigid bodies](physics/bodies_and_shapes.md) attached to scene nodes: static, kinematic and dynamic, with boxes, spheres, capsules, convex hulls, triangle meshes and compound shapes, or the shape taken from the node
- [Fixed steps with interpolation](physics/index.md#how-the-simulation-runs): smooth at any frame rate and the same in every run
- [Raycasts, contact and trigger events](physics/events.md), collision filtering and forces applied every step
- [Joints](physics/joints.md): ball and socket, hinge, slider and fixed, with limits, motors and break thresholds
- [Dragging, throwing and a debug view](physics/interaction.md) of colliders, contacts, joints and velocities

### User interface

- [GLFW windows](ui/scene_window.md) with built-in camera control and input events
- [ImGui panels](ui/ui_windows.md) that you compose into your own tools, [ready-made widgets](ui/widgets.md), and [built-in inspectors](ui/scene_ui_integration.md) for the scene, effects and camera
- Mouse [selection](advanced/selection.md) of objects, by hover, click or rectangle, and [ray picking](advanced/selection.md#ray-picking) with exact surface points and normals

## Getting started

1. [Install](getting_started/installation.md) the dependencies and build the library and examples.
2. Read [Basic Concepts](getting_started/basic_concepts.md) for how scenes, nodes and windows fit together.
3. Build [your first application](getting_started/your_first_app.md).

Then browse the [Example Gallery](examples/gallery.md) or the [Example Index](examples/index.md). Every example is a small, standalone program you can run and change.The [Cheat Sheet](reference/cheat_sheet.md) lists every class on one page. For generative and music-driven work, start with [Creative Programming](creative/index.md).

## API reference

Every class is documented in the [API Reference](api/index.md), which is generated from the source with Doxygen.
