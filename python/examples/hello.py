"""A rotating cube."""

import ivf2


class Hello(ivf2.SceneWindow):
    def on_setup(self):
        self.angle = 0.0
        self.cube = ivf2.Cube(material=ivf2.Material(diffuse=(1.0, 0.5, 0.2)))
        self.add(self.cube)

    def on_update(self, dt):
        self.angle += 45.0 * dt
        self.cube.euler_angles = (0.0, self.angle, 0.0)


Hello(800, 600, "Hello from Python").run()
