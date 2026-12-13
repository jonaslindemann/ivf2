"""Rigid body physics, after the C++ example rigid_body1.

A pile of boxes, spheres, capsules and cylinders falls on the ground. Drag bodies with the left
mouse button, Space throws a ball at the mouse, D drops another body, P pauses, N steps once,
R resets and L shows the shapes and contacts.
"""

import random

import ivf2
from ivf2 import physics, ui

random.seed(1)

window = ivf2.SceneWindow(1280, 800, "Physics")
window.clear_lights()
window.add_directional_light(
    direction=(-0.5, -1.0, -0.4),
    diffuse=(1, 1, 1),
    ambient=(0.3, 0.3, 0.3),
    cast_shadows=True,
    shadow_strength=0.6,
)
# Shadows cover the ground: bodies falling off it would otherwise stretch them over a huge space
window.shadow_bounds = ((-12, -1, -12), (12, 12, 12))


def material(r, g, b, shininess=40.0):
    return ivf2.Material(diffuse=(r, g, b), specular=(0.4, 0.4, 0.4), shininess=shininess)


materials = [material(0.85, 0.35, 0.2), material(0.25, 0.55, 0.85), material(0.95, 0.75, 0.2), material(0.4, 0.75, 0.35)]
ball_material = material(0.9, 0.9, 0.95, 80.0)

world = physics.World()

# The ground is a thin box with its top at y = 0: bodies pushed over the edge fall off
ground = ivf2.Box((12, 0.1, 12), position=(0, -0.1, 0), material=material(0.55, 0.55, 0.5))
window.add(ground)
world.add(ground, type="static", friction=0.8)


def add_body(kind, position, euler_angles=(0, 0, 0)):
    """A node of one of four kinds; its shape comes from the node (a cylinder becomes a convex hull)."""
    node = [
        lambda: ivf2.Box((0.4, 0.4, 0.4)),
        lambda: ivf2.Sphere(0.45),
        lambda: ivf2.Capsule(0.3, 0.4),
        lambda: ivf2.CappedCylinder(0.4, 0.8),
    ][kind % 4]()
    node.position = position
    node.euler_angles = euler_angles
    node.material = materials[kind % 4]
    window.add(node)
    return world.add(node, mass=1.0, friction=0.6, bounciness=0.2)


# A loose pile: four layers, slightly offset and tilted so that they tumble
for layer in range(4):
    for i in range(4):
        for j in range(4):
            x = -2.4 + 1.6 * i + 0.2 * (layer % 2)
            z = -2.4 + 1.6 * j + 0.15 * layer
            add_body(i + j + layer, (x, 2.0 + 1.6 * layer, z), (15 * (i - j), 20 * layer, 10 * j))

window.camera.position = (10, 8, 12)
window.camera.target = (0, 1, 0)

drag = world.attach(window)  # steps the world in each frame; the left mouse button drags bodies
show_shapes = False
thrown: list[physics.RigidBody] = []
dropped = 0


@window.on_update
def debug_view(dt):
    if show_shapes:
        world.draw_debug(window)


def throw_ball():
    ball = ivf2.Sphere(0.3, material=ball_material)
    window.add(ball)
    body = world.add(ball, physics.Shape.sphere(0.3), mass=4.0, bounciness=0.3)
    position = window.mouse_position or (window.width / 2, window.height / 2)
    physics.throw_body(body, *window.camera_ray(*position), speed=25)
    thrown.append(body)


def drop_body():
    global dropped
    add_body(dropped, (random.uniform(-2, 2), 9, random.uniform(-2, 2)), (30, 45, 0))
    dropped += 1


def reset():
    drag.release()
    window.camera.blocked = False
    for body in thrown:
        window.remove(body.node)
        world.remove(body)
    thrown.clear()
    world.reset()


@window.on_key
def key(event):
    global show_shapes
    if event.key is ivf2.Key.SPACE:
        throw_ball()
    elif event.key is ivf2.Key.D:
        drop_body()
    elif event.key is ivf2.Key.P:
        world.paused = not world.paused
    elif event.key is ivf2.Key.N:
        world.step_once()
    elif event.key is ivf2.Key.R:
        reset()
    elif event.key is ivf2.Key.L:
        show_shapes = not show_shapes


@window.on_ui
def panel():
    global show_shapes
    with ui.window("Physics"):
        if ui.button("Run (P)" if world.paused else "Pause (P)"):
            world.paused = not world.paused
        ui.same_line()
        if ui.button("Step (N)"):
            world.step_once()
        ui.same_line()
        if ui.button("Reset (R)"):
            reset()
        if ui.button("Drop a body (D)"):
            drop_body()
        ui.same_line()
        if ui.button("Throw a ball (Space)"):
            throw_ball()
        ui.text("Drag bodies with the left mouse button", color=(0.6, 0.6, 0.6))
        world.time_scale = ui.slider("Time scale", world.time_scale, 0.0, 2.0)
        gravity = ui.slider("Gravity", float(world.gravity[1]), -20.0, 0.0)
        world.gravity = (0, gravity, 0)
        show_shapes = ui.checkbox("Shapes and contacts (L)", show_shapes)
        stats = world.stats
        ui.text(f"{stats.bodies} bodies, {stats.awake_bodies} awake, {stats.contacts} contacts")
        ui.text(f"{stats.average_update_time_ms:.2f} ms per frame")


window.run()
