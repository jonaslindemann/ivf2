# Python

ivf2 can be used from Python: the package `ivf2` contains the whole C++ library in one extension
module, with a Python interface. Scenes are built from constructors and properties, data comes in
as NumPy arrays, and windows can be drawn to images for scripts, notebooks and papers.

```python
--8<-- "docs/docs/python/first_scene.py"
```

The Python interface covers scenes, materials, lights, effects, events, picking, behaviours,
animation and panels (`ivf2`, `ivf2.ui`), scientific visualisation (`ivf2.vis`), rigid body
physics (`ivf2.physics`) and procedural generation (`ivf2.proc`). MIDI control and the
song-driven scenes of `ivfmusic` are C++ only.

The pages of this section:

- [First Scene](first_scene.md): nodes, materials, lights, the camera, events, behaviours,
  animation and panels.
- [NumPy](numpy.md): meshes, textures and images as arrays, and data on grids.
- [Figures and Notebooks](notebooks.md): images and films without a visible window, and windows
  beside Jupyter notebooks.
- [Visualisation, Physics and Procedural Generation](modules.md): the modules `ivf2.vis`,
  `ivf2.physics` and `ivf2.proc`.
- [Differences from C++](differences.md): how the C++ names and patterns appear in Python.
- [Examples](examples.md) and the [API reference](api/ivf2.md), generated from the package.

## Installation

```bash
pip install --pre ivf2
```

`--pre` is needed until 2.0.0: pip installs a beta or release candidate only when it is asked to,
or when no final version exists. The package needs Python 3.10 or later and NumPy, and comes as one wheel per
platform for all of these Python versions:

| System | Wheel |
|--------|-------|
| Windows | x86-64 |
| Linux | x86-64, glibc 2.28 or later (manylinux_2_28: Ubuntu 20.04, Debian 11, RHEL 8 and later) |
| macOS | Apple silicon, macOS 14 or later |

Windows on Arm, Linux on Arm and Intel Macs have no wheel yet; ask for one in an
[issue](https://github.com/jonaslindemann/ivf2/issues) if you need it. On those, pip falls back to
the source distribution (see [Building from source](#building-from-source)).

Check the installation:

```bash
python -c "import ivf2; print(ivf2.__version__)"
```

For notebooks, install the kernel's event loop with the extra `notebook` (it is `ipykernel`):

```bash
pip install --pre "ivf2[notebook]"
```

Optional packages that ivf2 uses when they are installed: **Pillow** to save images in other
formats than PNG, **Matplotlib** for its colormaps in `ivf2.vis`.

### OpenGL

Windows need OpenGL 3.3 or later, which every graphics driver of the last ten years provides.
Where there is none, creating a window raises a `RuntimeError` that says which version was found;
everything that needs no window (building scenes, `ivf2.vis` data sets, `ivf2.physics`,
`ivf2.proc`) still works.

- **Remote desktops and virtual machines** often offer only OpenGL 1.1. Run on the machine
  itself, or install Mesa's software renderer.
- **Linux servers without a display** (and CI): run the script or Jupyter under a virtual display
  with Mesa: `xvfb-run -a python script.py`. On Ubuntu the packages are `xvfb`, `libgl1`,
  `libgl1-mesa-dri` and `libglx-mesa0`.
- **WSL** on Windows 11 has OpenGL through WSLg.

On macOS, windows open only from the main thread; the system's OpenGL 4.1 is enough.

## Versions and deprecations

The package has the version of the C++ library and follows the same rules
([semantic versioning](https://semver.org/)): from 2.0.0 on, names and keywords are not removed or
changed within 2.x. What is renamed keeps working under its old name, which raises a
`DeprecationWarning` until 3.0 (Python shows it when the old name is used in the script itself
or in a notebook, and pytest lists them). New functions come with minor versions (2.1, 2.2, ...): the
next is the MIDI module `ivf2.midi` in 2.1. The [changelog](https://github.com/jonaslindemann/ivf2/blob/main/CHANGELOG.md)
lists the changes of each version.

## Building from source

`pip install .` in a clone of the repository builds the package with CMake through
scikit-build-core. This compiles all of ivf2 and its dependencies, and needs what a C++ build
needs ([Installation](../getting_started/installation.md)): vcpkg (`VCPKG_ROOT`), CMake 3.24+ and
a C++23 compiler. The source distribution on PyPI is the same: it is meant for packagers and for
platforms without a wheel, not for a quick install.

```bash
git clone https://github.com/jonaslindemann/ivf2.git
cd ivf2
pip install .            # the first build takes a while: vcpkg builds the dependencies
pip install pytest && pytest python/tests
```

## Licences

ivf2 is MIT licensed. A wheel contains the libraries ivf2 is linked with (GLFW, Dear ImGui,
Assimp, FreeType, ReactPhysics3D, nanobind and others, under MIT, BSD, zlib and similar
licences); their licence texts are in the folder `licenses` of the installed package
(`python -c "import ivf2, pathlib; print(pathlib.Path(ivf2.__file__).parent / 'licenses')"`).
[THIRD_PARTY_NOTICES.md](https://github.com/jonaslindemann/ivf2/blob/main/THIRD_PARTY_NOTICES.md)
has the details.
