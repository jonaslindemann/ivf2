"""The first scene of the guide: a turning cube on a floor. Drag with the mouse to look around."""

import ivf2

window = ivf2.SceneWindow(800, 600, "First scene")

floor = ivf2.Plane(6, 6, material=ivf2.Material(diffuse=(0.6, 0.6, 0.65)))
cube = ivf2.Cube(position=(0, 0.5, 0), material=ivf2.Material(diffuse=(1.0, 0.5, 0.2)))
window.add(floor)
window.add(cube)
window.camera.position = (4, 3, 6)


@window.on_update
def turn(dt):
    cube.euler_angles = cube.euler_angles + (0, 45 * dt, 0)


window.run()
