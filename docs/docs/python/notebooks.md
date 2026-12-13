# Figures and Notebooks

A window can be drawn to an image without being shown, which makes figures for papers, films,
tests and notebooks.

## Images

```python
window = ivf2.SceneWindow(800, 600, "Figure")
window.add(...)

image = window.render()                              # (600, 800, 3) uint8, the window's size
image = window.render(1600, 1000, samples=8)         # another size, smoother edges
window.save("figure.png", 1600, 1000, samples=8)     # PNG without Pillow, other formats with it
```

`render()` draws one frame at the size asked for and puts the window back as it was. One size
keeps the window's shape; `samples` is the multisampling (smooth edges); `ui=True` includes the
panels. Sizes are pixels. An image is limited to what fits on the display, because the window is
resized for it: a larger one is a `ValueError`.

`ivf2.png(image)` gives the bytes of a PNG file of any image array.

## Films

`frames()` is a generator of images with a fixed time step, so that animations, tweens and
physics advance by `1/fps` per image however long drawing takes:

```python
for image in window.frames(90, fps=30):
    ...                                              # 90 images, 3 seconds of animation

paths = window.export_frames("frames", 90, fps=30)   # frames/frame_00000.png, ...
```

ffmpeg makes a film of the files: `ffmpeg -framerate 30 -i frames/frame_%05d.png -pix_fmt yuv420p film.mp4`.
`window.time_step` sets the fixed step for interactive use, too (0 is real time).

## Jupyter notebooks

In a notebook, a window as the last expression of a cell shows its picture:

```python
window = ivf2.SceneWindow(800, 600, "Notebook")
window.add(ivf2.Sphere(material=ivf2.Material(diffuse=(0.2, 0.6, 1.0))))
window                                               # the picture of the window
```

`window.show()` opens the window beside the notebook. It is drawn and answers the mouse between
cells, without `run()`, so cells can change the scene while it is open:

```python
window.show()
```

```python
window.add(ivf2.Cube(position=(2, 0, 0)))            # appears in the open window
```

This needs ipykernel's event loop `ivf2`, which `show()` turns on by itself (`%gui ivf2` does the
same, also in an IPython terminal). An exception in a callback is printed once, and the window
raises it at the next call from a cell.

A notebook to start from is
[python/examples/notebook1.ipynb](https://github.com/jonaslindemann/ivf2/blob/main/python/examples/notebook1.ipynb):
an isosurface as a figure, a study of three values side by side with NumPy, a window beside the
notebook, a large image and a film.

## Without a display

On a Linux server, start the script or Jupyter under a virtual display with Mesa's software
renderer:

```bash
xvfb-run -a python figures.py
xvfb-run -a jupyter lab
```

The environment variables of the C++ library work in Python, too: `IVF2_HIDE_WINDOWS=1` keeps
windows hidden, `IVF2_EXIT_AFTER_FRAMES=n` closes them after n frames and `IVF2_SCREENSHOT=file.png`
saves the last frame ([Diagnostics](../advanced/diagnostics.md)).
