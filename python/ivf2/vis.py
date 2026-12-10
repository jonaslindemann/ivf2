"""Scientific visualisation of NumPy arrays: points, isosurfaces, slices, vectors and volumes.

    values = np.linalg.norm(np.mgrid[-1:1:64j, -1:1:64j, -1:1:64j], axis=0)
    ivf2.show(vis.Isosurface(values, 0.8))

Arrays on a grid have the shape (nz, ny, nx), as images and most files do; a UniformGrid with
indexing="ij" takes (nx, ny, nz). A name of a colormap gives one with the range of the data.
Views follow changes of a Colormap by themselves; after changing data, call their update().
"""

from . import _ivf2

globals().update({name: value for name, value in vars(_ivf2.vis).items() if not name.startswith("_")})
