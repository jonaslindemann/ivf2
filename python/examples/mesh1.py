"""A surface from NumPy arrays that moves."""

import numpy as np

import ivf2

n = 80
x, z = np.meshgrid(np.linspace(-5, 5, n), np.linspace(-5, 5, n), indexing="ij")
distance = np.hypot(x, z)

# Two triangles for each square of the grid, counter-clockwise seen from above
first = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)).ravel()
triangles = np.concatenate(
    [
        np.stack([first, first + 1, first + n + 1], axis=1),
        np.stack([first, first + n + 1, first + n], axis=1),
    ]
)


def surface(time):
    y = 1.2 * np.cos(2 * distance - 3 * time) * np.exp(-0.3 * distance)
    height = (y - y.min()) / np.ptp(y)
    colors = np.stack([height, 0.3 + 0.4 * height, 1 - height], axis=-1)
    return np.stack([x, y, z], axis=-1).reshape(-1, 3), colors.reshape(-1, 3)


class Surface(ivf2.SceneWindow):
    def on_setup(self):
        positions, colors = surface(0)
        self.time = 0.0
        self.mesh = ivf2.MeshNode.from_arrays(positions, triangles, colors=colors)
        self.add(self.mesh)
        self.camera.position = (0, 6, 10)

    def on_update(self, dt):
        self.time += dt
        positions, colors = surface(self.time)
        self.mesh.update_vertices(positions, colors=colors)


Surface(1280, 800, "Surface").run()
