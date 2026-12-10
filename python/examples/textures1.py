"""Textures from a file and from a NumPy array."""

import pathlib

import numpy as np

import ivf2

assets = pathlib.Path(__file__).parents[2] / "examples" / "assets"

window = ivf2.SceneWindow(1280, 800, "Textures")
window.clear_lights()
window.add_point_light(position=(5, 5, 5))

brick = ivf2.Texture(assets / "brick.png")
window.add(ivf2.Box(position=(3, 0, 0), texture=brick, material=ivf2.Material()))

# A checkerboard: an array (height, width, 3) of uint8
squares = np.indices((8, 8)).sum(axis=0) % 2
pixels = np.where(squares[..., None], (255, 255, 255), (200, 40, 40)).astype(np.uint8)
checkers = ivf2.Texture.from_array(pixels, filter="nearest")
window.add(ivf2.Sphere(position=(-3, 0, 0), texture=checkers, material=ivf2.Material()))

window.camera.position = (0, 3, 10)
window.run()
