"""Procedural generation: noise, distance fields, terrain, scattering, plants, tilings, growth.

    noise = proc.Noise(7)
    heights = noise.fbm(points, octaves=5)             # points (..., 2 or 3) -> (...)

    shape = proc.Sdf.box((1, 0.5, 0.5)) - proc.Sdf.sphere(0.6)
    node = ivf2.MeshNode.from_mesh(shape.mesh(resolution=96))

    terrain = proc.HeightField(257, 257, 0.5)
    terrain.add_noise(3, height=25, ridges=0.5)
    flow = terrain.erode_hydraulic()

Generators are deterministic for a seed on every platform and need no window; they return
MeshData, NumPy arrays or Placements. Functions given as arguments (fields, densities) are
called once with an array of all points.
"""

from . import _ivf2

globals().update({name: value for name, value in vars(_ivf2.proc).items() if not name.startswith("_")})
