# Python Examples

The Python examples are in [python/examples](https://github.com/jonaslindemann/ivf2/tree/main/python/examples)
of the repository. Most are ports of a C++ example of the same name, which shows the same scene in
C++. Run them from a clone, as some load models and textures from `examples/assets`:

```bash
git clone https://github.com/jonaslindemann/ivf2.git
cd ivf2/python/examples
python vis_scalar1.py
```

Hover over a picture for a short description; click it for the source.

## Scenes

<div class="ivf-gallery ivf-gallery-wide" markdown>

- [![hello](../images/python/hello.jpg) hello.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/hello.py "A rotating cube, in a subclass of SceneWindow.")
- [![primitives1](../images/python/primitives1.jpg) primitives1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/primitives1.py "All primitives, with axis and grid.")
- [![textures1](../images/python/textures1.jpg) textures1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/textures1.py "Textures from a file and from a NumPy array.")
- [![gltf1](../images/python/gltf1.jpg) gltf1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/gltf1.py "A glTF model lit by a sky, with shadows (python gltf1.py model.glb for your own).")
- [![mesh1](../images/python/mesh1.jpg) mesh1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/mesh1.py "A moving surface from NumPy arrays.")

</div>

## Interaction and animation

<div class="ivf-gallery ivf-gallery-wide" markdown>

- [![animation1](../images/python/animation1.jpg) animation1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/animation1.py "A turning cube and a sphere in an orbit.")
- [![behaviors1](../images/python/behaviors1.jpg) behaviors1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/behaviors1.py "Nodes that do something by themselves: behaviours.")
- [![picking1](../images/python/picking1.jpg) picking1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/picking1.py "Events and picking: what is under the mouse.")
- [![tweening1](../images/python/tweening1.jpg) tweening1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/tweening1.py "Shapes that fly to new places when clicked.")
- [![scene_ui1](../images/python/scene_ui1.jpg) scene_ui1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/scene_ui1.py "Panels with widgets above a scene (ivf2.ui).")
- [![flow_field1](../images/python/flow_field1.jpg) flow_field1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/flow_field1.py "Particles in a flow of curl noise, steered with NumPy.")

</div>

## Visualisation

<div class="ivf-gallery ivf-gallery-wide" markdown>

- [![vis_points1](../images/python/vis_points1.jpg) vis_points1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/vis_points1.py "Half a million points on the Lorenz attractor.")
- [![vis_scalar1](../images/python/vis_scalar1.jpg) vis_scalar1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/vis_scalar1.py "Isosurfaces and slices of a scalar field.")
- [![vis_vectors1](../images/python/vis_vectors1.jpg) vis_vectors1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/vis_vectors1.py "Arrows and field lines of a magnetic dipole.")
- [![vis_volume1](../images/python/vis_volume1.jpg) vis_volume1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/vis_volume1.py "A volume like a CT scan with solid objects in it.")

</div>

## Physics and procedural generation

<div class="ivf-gallery ivf-gallery-wide" markdown>

- [![physics1](../images/python/physics1.jpg) physics1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/physics1.py "Rigid bodies to drag and throw with the mouse.")
- [![proc_scatter1](../images/python/proc_scatter1.jpg) proc_scatter1.py](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/proc_scatter1.py "Rocks, bushes and grass scattered on a procedural terrain.")

</div>

## Notebook

[notebook1.ipynb](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/notebook1.ipynb) makes figures in Jupyter: an isosurface as a figure,
a study of three values side by side, a window beside the notebook, a large image and a film
([Figures and Notebooks](notebooks.md)).

The pictures are screenshots in `docs/docs/images/python/`, made without showing the windows:

```bash
IVF2_HIDE_WINDOWS=1 IVF2_EXIT_AFTER_FRAMES=60 IVF2_SCREENSHOT_UI=0 IVF2_SCREENSHOT=shot.png python mesh1.py
ffmpeg -i shot.png -vf scale=480:-2 -q:v 4 docs/docs/images/python/mesh1.jpg
```

`docs/tools/make_gallery.py` puts them in the [Example Gallery](../examples/gallery.md), too.
