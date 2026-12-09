# Example Index

ivf2 comes with around 60 small example programs. Each is a standalone executable that shows one feature, and they are the quickest way to learn the library: run one, read its source, change something, run it again.

## Running the examples

The examples are built together with the library. Executables end up in `build/<preset>/bin/` (`build/vs/bin/Release/` with Visual Studio); Debug builds have a `d` suffix, for example `hello_ivfd`.

```
build/release/bin/hello_ivf
```

Run them from that folder, or anywhere else as long as the `shaders/`, `fonts/` and `assets/` folders next to the executable are present. CMake copies them there during the build.

The sources are in `examples/<name>/`. The [Example Gallery](gallery.md) shows a picture of each.

`ivf2_launcher` (built with the examples) shows them all in a museum you can walk through: read each example's description and source code, and run it with Enter. See [Example Launcher](launcher.md).

All examples except `multi_window1`, `embedding1`, `audio_reactive1`, `music_scene1` and `assimp1` also run [in your browser](https://jonaslindemann.github.io/ivf2/web/), built by CI from the current sources (see [Running in the Browser](../getting_started/web.md)).

## Getting started

| Example | Shows | Guide |
|---------|-------|-------|
| `hello_ivf` | A scene built by hand in a plain `GLFWWindow`: shaders, lights, a scene graph and drawing it yourself | [Basic Concepts](../getting_started/basic_concepts.md) |
| `hello_pipeline` | The minimal rendering pipeline, step by step | [Basic Concepts](../getting_started/basic_concepts.md) |

Most other examples use `GLFWSceneWindow`, which does the setup in `hello_ivf` for you. See [Your First Application](../getting_started/your_first_app.md).

## Geometry

| Example | Shows | Guide |
|---------|-------|-------|
| `primitives1` | All the basic primitives | [Primitive Examples](primitives_examples.md) |
| `extrusions1` | Profiles swept along paths | [Primitive Examples](primitives_examples.md) |
| `transforms1` | A grid of arrows with random orientations | [Primitive Examples](primitives_examples.md) |
| `text1` | 3D text with live editing | [Text](../primitives/text.md) |
| `custom_mesh1` | `DynamicMesh` for generated geometry: a Lissajous curve and a Lorenz attractor | |
| `instancing1` | Thousands of copies of a mesh with `InstancedMeshNode` | |
| `auto_instancing1` | `InstanceNode` copies merged into instanced draw calls automatically; on/off switch and statistics | [Nodes](../core/nodes.md#instancenode-class) |
| `bbox1` | Bounding boxes of nested nodes | [Nodes](../core/nodes.md) |
| `deformer1` | Twist and bend deformers with inspectors | [Deformers](../core/deformers.md) |
| `deformer2` | Layered wave deformers for a water surface | [Deformers](../core/deformers.md) |
| `deformer3` | Random and noise deformers | [Deformers](../core/deformers.md) |

## Materials, textures and lighting

| Example | Shows | Guide |
|---------|-------|-------|
| `textures1` | Image textures and texture modes | [Texture Examples](texture_examples.md) |
| `textures2` | Multitexturing with blend modes | [Materials and Textures](../core/materials_and_textures.md) |
| `textures3` | Textures generated on the GPU | |
| `textures4` | `PBRMaterial`: a grid of spheres from rough to smooth and dielectric to metal | [PBR and Image-Based Lighting](../core/pbr_and_ibl.md) |
| `ibl1` | PBR spheres lit by an HDR environment (procedural sky or `.hdr` file), with the environment as skybox | [PBR and Image-Based Lighting](../core/pbr_and_ibl.md) |
| `procedural1` | Textures generated on the CPU: noise, marble, wood | |
| `procedural2` | Animated GPU procedural textures | |
| `bump1` | Normal maps with `BumpMaterial` | |
| `shader_material1` | Your own GLSL shaders on nodes, reloaded on save | [Shader Materials](../core/shader_materials.md) |
| `reflection1` | Reflecting water with `PlanarReflection` and `WaterMaterial` | [Shader Materials](../core/shader_materials.md#watermaterial) |
| `skybox1` | A cubemap sky behind the scene | |
| `lighting1` | Point, directional and spot lights with editing windows | [Lighting](../core/lighting.md) |
| `shadows1` | Shadow mapping from a directional light | [Shadows](../advanced/shadows.md) |
| `cascaded_shadows1` | Cascaded shadow maps and PCF/PCSS soft shadows for a sun over a large scene | [Shadows](../advanced/shadows.md#cascaded-shadow-maps) |
| `point_shadows1` | Point lights casting soft shadows in all directions, and a spot light, onto PBR materials | [Shadows](../advanced/shadows.md#point-lights) |
| `transparency1` | Transparent materials, a transparent group and a glow orb, sorted back to front | [Materials and Textures](../core/materials_and_textures.md#transparency) |

## Effects

| Example | Shows | Guide |
|---------|-------|-------|
| `effects1` | Every stylisation effect, switchable from a panel | [Post-Processing](../effects/index.md) |
| `hdr1` | Lights brighter than white with tone mapping (None, Reinhard, ACES, AgX), exposure, bloom in HDR, FXAA and MSAA | [HDR and Tone Mapping](../effects/hdr.md) |
| `fog1` | Distance and height fog | [Blur, Bloom and Depth](../effects/blur.md#fog) |
| `dof1` | Depth of field | [Blur, Bloom and Depth](../effects/blur.md#depth-of-field) |
| `ssao1` | Screen-space ambient occlusion | [Ambient Occlusion and Reflections](../effects/screen_space.md#ambient-occlusion) |
| `ssr1` | Screen-space reflections on a polished floor, with SSAO | [Ambient Occlusion and Reflections](../effects/screen_space.md#screen-space-reflections) |
| `mip_bloom1` | Wide bloom with glow, mist and sky materials and a guided camera | [Blur, Bloom and Depth](../effects/blur.md#mipbloomeffect) |

## Animation and time

| Example | Shows | Guide |
|---------|-------|-------|
| `animation1` | Animating in `onUpdate()` | [Basic Animation](../animation/basic_animation.md) |
| `animation2` | A Lissajous curve with parameter sliders | [Lissajous Curves](../animation/lissajous.md) |
| `animation3` | Spline and keyframe animation with traces | [Keyframe Animation](../animation/keyframe_animation.md) |
| `tweening1` | Tweens with every easing curve | [Choosing an Animation Tool](../animation/choosing.md#tweens) |
| `timeline1` | A sequence of three scripted scenes | [Choosing an Animation Tool](../animation/choosing.md#scene-timelines) |
| `camera_anim1` | Camera fly-through with shake | [Camera Animation](../animation/camera_animation.md) |
| `time_control1` | Pause, slow motion and time scaling for a whole scene | [Time Control](../core/time_controller.md) |
| `behaviors1` | Reusable behaviours attached to nodes: spin, pulse, follow a spline | |

## Scientific visualisation

The `ivfvis` examples; see [Scientific Visualisation](../visualisation/index.md) and the [Visualisation Examples](visualisation_examples.md).

| Example | Shows | Guide |
|---------|-------|-------|
| `vis_colormaps1` | The built-in colormaps on a height field, vertex colouring from grid data, and a colour bar | [Colormaps](../visualisation/colormaps.md) |
| `vis_points1` | Half a million points of the Lorenz attractor, coloured by speed on the GPU; sizes, shapes, transparency and point picking | [Point Clouds](../visualisation/point_clouds.md) |
| `vis_scalar1` | Isosurfaces (a translucent shell and a surface coloured by height) and contoured slice planes through a 3D field, with live sliders | [Isosurfaces and Slices](../visualisation/scalar_fields.md) |
| `vis_vectors1` | Arrow glyphs and field-line tubes of a magnetic dipole, coloured on a log scale; click an arrow for its vector | [Glyphs and Streamlines](../visualisation/vector_fields.md) |
| `vis_volume1` | Volume rendering of a CT-like scan with an opacity transfer function, mixed with an opaque isosurface and a floor | [Volume Rendering](../visualisation/volumes.md) |
| `vis_axes1` | A surface plot with 3D axes: grid walls, ticks and labels in data units that follow the camera | [Axes and Labels](../visualisation/axes.md) |
| `vis_readers1` | Reading a CSV table as a point cloud, a NumPy array as an isosurface and a VTK XML mesh coloured by curvature | [Reading Data Files](../visualisation/readers.md) |
| `vis_dashboard1` | A 3D slice linked to ImPlot plots: a probe profile and a histogram whose drag lines set the colour range | [2D Plots](../visualisation/plots.md) |

## Physics

The `ivfphysics` examples; see [Physics](../physics/index.md) and the [Physics Examples](physics_examples.md).

| Example | Shows | Guide |
|---------|-------|-------|
| `rigid_body1` | A pile of bodies whose shapes come from their nodes; dragging, throwing, the debug view and statistics | [Physics](../physics/index.md) |
| `physics_joints1` | Joints, motors, breakable welds and compound bodies: a bridge, a chain, a windmill, a piston, a tower and a table | [Joints and Compound Bodies](../physics/joints.md) |
| `physics_sandbox1` | An interactive physics sandbox: presets, throwing, dragging, bodies coloured by speed | [Interaction and Debugging](../physics/interaction.md) |

## Creative coding and sound

| Example | Shows | Guide |
|---------|-------|-------|
| `flow_field1` | 8 000 particles steered by curl noise | [Flow Fields](../creative/flow_field.md) |
| `particles1` | Interactive fire and sparks with `ParticleSystem` | |
| `audio_reactive1` | Visuals reacting to music or the microphone | |
| `music_scene1` | A scene driven by a song, with automation and a camera path | [Music-Driven Scenes](../creative/music_scenes.md) |
| `midi_controls1` | A scene played with a MIDI controller or the on-screen one: effects, deformers, parameters, triggers; MIDI learn | [MIDI Control](../creative/midi_control.md) |
| `midi_snapshots1` | Snapshots recalled by pads and morphed by faders; feedback lights the pads and turns the on-screen knobs | [MIDI Control](../creative/midi_control.md#snapshots) |
| `frame_export1` | Exporting a PNG sequence at an exact frame rate for video | |
| `solar_system` | Planets orbiting several suns: all planets in one instanced draw call, fading orbit trails in one mesh, glowing suns with point lights, bloom | |

## Procedural generation

The `ivfproc` examples; see [Procedural Generation](../procedural/index.md).

| Example | Shows | Guide |
|---------|-------|-------|
| `proc_noise1` | Seeded noise (Perlin, simplex, value, Worley) with fBm, ridged, billow, turbulence and domain warping on a displaced sphere and a terrain, rebuilt on a worker thread; the same noise on the CPU and in a shader | [Procedural Generation](../procedural/index.md) |
| `proc_sdf1` | Signed distance fields: smooth blends, metaballs and a machined part, meshed with marching cubes or dual contouring next to the same shape ray marched on the GPU | [Distance Fields](../procedural/sdf.md) |
| `proc_terrain1` | An eroded island: noise with ridges and warping, a crater, hydraulic and thermal erosion, a terrain material (sand, grass, rock, snow, wet valleys) and reflecting water under a sky | [Terrain](../procedural/terrain.md) |
| `proc_scatter1` | Rocks, bushes and grass scattered by rules (spacing, height, slope, a meadow density) on a terrain; procedural assets drawn with one instanced draw call per variant | [Scattering](../procedural/scatter.md) |
| `proc_lsystem1` | Plants from L-systems written as text (parametric, stochastic, context-sensitive, five presets, edited live; petals as polygons) next to a tree grown by space colonisation; branches as tubes with instanced leaves | [Plants](../procedural/plants.md) |
| `proc_city1` | A city district from a shape grammar: blocks, lots, towers, offices and houses with floors, windows, shop fronts, doors and roofs; modules instanced, trees from space colonisation scattered on parks and along the streets; P walks the streets at eye height | [Shape Grammars](../procedural/grammars.md) |
| `proc_reaction1` | Reaction-diffusion (Gray-Scott) running live: seven presets, feed and kill rates, rates varying across the grid; the pattern as a texture on a panel and displacing a torus | [Growth](../procedural/growth.md) |
| `proc_growth1` | A curve folding by differential growth on a plane or a sphere, drawn as a tube, next to a coral grown by diffusion-limited aggregation, as particles coloured by age or as branches | [Growth](../procedural/growth.md) |
| `proc_sdf2` | A sculpture from distance fields: noise-displaced rock, a twisted column with repeated rings, a pierced dome; PBR, sky and shadows | [Distance Fields](../procedural/sdf.md) |
| `proc_wfc1` | Wave Function Collapse with a 3D tile set: terraces, paths, stairs on their foot blocks and garden walls, filled step by step with backtracking; one instanced module per tile | [Tiles and Voxels](../procedural/wfc.md) |
| `proc_voxels1` | Voxels: a noise island with overhangs meshed as merged blocks (greedy meshing) or smoothly (marching cubes), next to a maze grown from a sample by overlapping Wave Function Collapse | [Tiles and Voxels](../procedural/wfc.md) |

## Interaction and UI

| Example | Shows | Guide |
|---------|-------|-------|
| `selection1` | Highlighting objects under the mouse | [Selection](../advanced/selection.md) |
| `picking1` | Ray picking: hit points, normals and triangles on primitives, instances and an animated glTF model | [Selection](../advanced/selection.md#ray-picking) |
| `cursor1`, `cursor_optimization` | The 3D cursor and its ground projection | [Selection](../advanced/selection.md#the-3d-cursor-position) |
| `editor1` | Starting point for an editor: floor grid and the 3D mouse position | [Selection](../advanced/selection.md#the-3d-cursor-position) |
| `ui1`, `ui2`, `scene_ui1` | ImGui windows combined with a scene | [UI Windows](../ui/ui_windows.md) |
| `multi_window1` | Two windows, each with its own scene, lights and user interface | [Render Context](../advanced/render_context.md) |
| `embedding1` | ivf inside an application that owns its OpenGL context (plain GLFW, as Qt or SDL would) | [Render Context](../advanced/render_context.md) |
| `gltf1` | A glTF 2.0 model with PBR textures, alpha, a skinned tentacle, morph targets and animations (or any `.glb` given on the command line) | [Model Loading](../advanced/model_loading.md#gltf-models) |
| `assimp1` | Opening any model file through a file dialog | [Model Loading](../advanced/model_loading.md) |
| `serialization1` | Saving, loading and clearing a scene as JSON | |
| `hot_reload1` | A model, a texture and a shader that reload when their files are saved | [Hot Reload](../advanced/hot_reload.md) |
| `debug_draw1` | Immediate-mode debug lines and shapes | |
