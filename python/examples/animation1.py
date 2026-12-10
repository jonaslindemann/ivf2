"""A turning cube and a sphere in an orbit, after the C++ example animation1."""

import ivf2

window = ivf2.SceneWindow(1280, 800, "Animation")
window.add(ivf2.Axis())

cube = ivf2.Cube(material=ivf2.Material(diffuse=(1, 0, 0)))
cube.rotation_axis = (1, 1, 1)
window.add(cube)

# The sphere moves with the group around it
orbit = ivf2.CompositeNode()
orbit.rotation_axis = (0, 1, 0)
orbit.add(ivf2.Sphere(0.25, position=(2, 0, 0), material=ivf2.Material(diffuse=(1, 1, 0))))
window.add(orbit)


@window.on_update
def turn(dt):
    cube.rotation_angle += 20 * dt
    orbit.rotation_angle += 20 * dt


window.run()
