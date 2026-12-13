"""Rigid bodies on scene nodes: worlds, shapes, joints and queries.

    world = physics.World()
    world.add(ground, type="static")
    world.add(cube, mass=2.0)  # the shape comes from the node
    world.attach(window)       # steps in each frame; the left mouse button drags bodies

Positions are world coordinates, so nodes with bodies should have no transformed parents.
Events (on_contact, on_trigger, on_joint_break) are called after each fixed step.
"""

from . import _ivf2

globals().update({name: value for name, value in vars(_ivf2.physics).items() if not name.startswith("_")})
