"""ivf2.physics: worlds need no OpenGL. attach() and draw_debug() are tested with a window in
test_window.py."""

import gc
import math
import weakref

import numpy as np
import pytest

import ivf2
from ivf2 import physics


def run(world, seconds):
    """Steps of a frame at 60 Hz (one call runs at most max_sub_steps fixed steps)."""
    for _ in range(round(seconds * 60)):
        world.step(1 / 60)


def scene(height=3.0):
    """A world with a static ground and a cube above it."""
    world = physics.World()
    ground = ivf2.Box((5, 0.1, 5), position=(0, -0.1, 0))
    cube = ivf2.Cube(position=(0, height, 0))
    return world, world.add(ground, type="static"), world.add(cube, mass=2.0), cube


def test_bodies_fall_and_move_their_nodes():
    world, ground, body, cube = scene()
    assert body.type is physics.BodyType.DYNAMIC and ground.type is physics.BodyType.STATIC
    assert body.shape.type is physics.ShapeType.BOX and np.allclose(body.shape.half_extents, 0.5)
    assert body.mass == 2.0 and ground.mass == 0.0
    assert world.step(1 / 60) == 4
    run(world, 0.5 - 1 / 60)
    assert world.step_count == 120 and math.isclose(world.time, 0.5)
    assert body.position[1] < 3.0 and np.allclose(cube.position, body.position, atol=1e-3)
    run(world, 2.0)
    assert abs(body.position[1] - 0.5) < 0.01 and body.sleeping
    assert world.awake_body_count == 0 and world.stats.bodies == 2
    world.reset()
    assert world.time == 0 and abs(body.position[1] - 3.0) < 1e-5


def test_world_settings():
    world = physics.World(gravity=(0, -1, 0), fixed_time_step=0.01)
    assert world.fixed_time_step == 0.01 and np.allclose(world.gravity, (0, -1, 0))
    world.gravity = (0, 0, 0)
    world.paused = True
    assert world.step(1.0) == 0
    world.step_once()
    assert world.step_count == 1
    world.time_scale = 0.5
    assert world.time_scale == 0.5
    with pytest.raises(ValueError):
        world.time_scale = -1
    with pytest.raises(ValueError):
        physics.World(fixed_time_step=0)


def test_body_properties():
    world, ground, body, cube = scene()
    for name, value in (("friction", 0.9), ("bounciness", 0.7), ("linear_damping", 0.2), ("angular_damping", 0.3)):
        setattr(body, name, value)
        assert math.isclose(getattr(body, name), value, rel_tol=1e-6), name
    body.gravity = False
    body.linear_velocity = (1, 0, 0)
    run(world, 1.0)
    assert np.allclose(body.position, (1 * (1 - 0.2) ** 0 * 0.9, 3, 0), atol=0.15)  # damped motion along x
    body.position = (0, 5, 0)
    assert np.allclose(cube.position, (0, 5, 0))
    body.quaternion = (0, 0, math.sin(0.25), math.cos(0.25))
    assert np.allclose(body.quaternion, (0, 0, math.sin(0.25), math.cos(0.25)), atol=1e-6)
    body.category, body.collides_with = 2, 0xFFFF & ~2
    assert (body.category, body.collides_with) == (2, 0xFFFD)
    body.can_sleep = False
    assert not body.can_sleep
    body.type = "kinematic"
    assert body.type is physics.BodyType.KINEMATIC
    with pytest.raises(ValueError, match="dynamic"):
        body.type = "flying"
    assert body.node is cube and world.body_of(cube) == body and world.body_of(ivf2.Cube()) is None


def test_forces_and_impulses():
    world = physics.World(gravity=(0, 0, 0))
    body = world.add(ivf2.Sphere(0.5), mass=2.0)
    body.apply_impulse((4, 0, 0))
    assert np.allclose(body.linear_velocity, (2, 0, 0))
    body.apply_force((0, 10, 0))
    world.step_once()
    assert body.linear_velocity[1] > 0
    body.apply_impulse((0, 0, 1), at=(0, 0.5, 0))
    assert np.linalg.norm(body.angular_velocity) > 0
    assert body.kinetic_energy > 0


def test_shapes():
    box = physics.Shape.box((1, 0.05, 0.6), offset=(0, 0.75, 0))
    assert np.allclose(box.offset, (0, 0.75, 0)) and np.allclose(box.bounds[0], (-1, 0.7, -0.6))
    assert math.isclose(box.volume, 2 * 0.1 * 1.2, rel_tol=1e-5)
    assert physics.Shape.sphere(2).radius == 2
    capsule = physics.Shape.capsule(0.5, 2)
    assert (capsule.radius, capsule.height) == (0.5, 2)
    corners = np.array([[x, y, z] for x in (0, 1) for y in (0, 1) for z in (0, 1)], float)
    hull = physics.Shape.convex_hull(corners)
    assert hull.type is physics.ShapeType.CONVEX_HULL and math.isclose(hull.volume, 1, rel_tol=1e-4)
    mesh = physics.Shape.triangle_mesh([(0, 0, 0), (1, 0, 0), (0, 0, 1)], [(0, 2, 1)])
    assert mesh.concave and mesh.triangles.tolist() == [[0, 2, 1]] and mesh.points.shape == (3, 3)
    legs = [physics.Shape.box((0.05, 0.35, 0.05), offset=(x, 0.35, z)) for x in (-0.9, 0.9) for z in (-0.5, 0.5)]
    table = physics.Shape.compound([box, *legs])
    assert table.type is physics.ShapeType.COMPOUND and len(table.parts) == 5
    assert physics.Shape.from_node(ivf2.Cylinder()).type is physics.ShapeType.CONVEX_HULL
    assert physics.Shape.from_node(ivf2.Sphere(0.5, scale=2)).radius == pytest.approx(1.0)
    with pytest.raises(ivf2.Error):
        physics.Shape.convex_hull([(0, 0, 0), (1, 0, 0), (0, 1, 0)])
    with pytest.raises(ValueError):
        physics.Shape.box((1, 0, 1))
    with pytest.raises(ValueError):
        physics.Shape.compound([])


def test_contacts_triggers_and_steps():
    world, ground, body, cube = scene(1.0)
    contacts, steps, triggers = [], [], []

    @world.on_contact
    def contact(c):
        contacts.append((c.phase, c.other(body) == ground, c.impact_speed, len(c.points)))

    assert contact.__name__ == "contact"  # the decorator returns the function
    world.on_step(steps.append)
    zone = world.add(ivf2.Cube(position=(3, 0.5, 0)), type="static", trigger=True)
    world.on_trigger(lambda e: triggers.append((e.phase, e.trigger == zone, e.other == body)))
    run(world, 1.0)
    assert contacts[0][:2] == (physics.Phase.BEGIN, True) and contacts[0][2] > 1 and contacts[0][3] > 0
    assert len(steps) == 240 and all(h == pytest.approx(1 / 240) for h in steps)
    assert world.contact_points.shape[1] == 3
    body.position = (3, 0.6, 0)
    run(world, 0.1)
    assert (physics.Phase.BEGIN, True, True) in triggers


def test_exception_in_a_callback_is_raised_after_the_step():
    world, ground, body, cube = scene(1.0)
    calls = []

    @world.on_contact
    def fail(contact):
        calls.append(contact)
        raise RuntimeError("in a contact")

    with pytest.raises(RuntimeError, match="in a contact"):
        run(world, 1.0)
    assert len(calls) == 1
    run(world, 0.1)  # goes on


def test_raycast():
    world, ground, body, cube = scene()
    world.step_once()
    hit = world.raycast((0, 10, 0), (0, -1, 0))
    assert hit.body == body and hit.distance == pytest.approx(10 - 3.5, abs=0.01)
    assert np.allclose(hit.normal, (0, 1, 0), atol=1e-3)
    assert world.raycast((0, 10, 0), (0, -1, 0), skip=body).body == ground
    assert world.raycast((0, 10, 0), (0, -1, 0), skip=[body, ground]) is None
    assert world.raycast((0, 10, 0), (0, 1, 0)) is None
    assert world.raycast((0, 10, 0), (0, -1, 0), max_distance=5) is None
    assert [h.body for h in world.raycast_all((0, 10, 0), (0, -1, 0))] == [body, ground]


def test_joints():
    world = physics.World()
    a = world.add(ivf2.Cube(position=(0, 2, 0)))
    b = world.add(ivf2.Cube(position=(1.2, 2, 0)))
    hinge = world.add_hinge(a, None, (0, 2.5, 0), (0, 0, 1))
    assert hinge.type is physics.JointType.HINGE and hinge.body1 == a and hinge.body2 is None
    assert hinge.limits is None
    hinge.limits = (-0.5, 0.5)
    assert hinge.limits == (-0.5, 0.5)
    with pytest.raises(ValueError, match="contain 0"):
        hinge.limits = (0.1, 0.5)
    hinge.limits = None
    hinge.set_motor(1.0, 100.0)
    assert hinge.motor_enabled and hinge.motor_speed == 1.0
    weld = world.add_fixed(a, b, (0.6, 2, 0), break_force=1.0)
    broken = []
    world.on_joint_break(broken.append)
    run(world, 0.5)
    assert broken == [weld] and weld.broken and abs(hinge.angle) > 0.1
    ball = world.add_ball_socket(b, None, (1.2, 3, 0))
    ball.cone_limit = 0.3
    assert ball.cone_limit == pytest.approx(0.3)
    slider = world.add_slider(a, b, (0.6, 2, 0), (1, 0, 0))
    assert slider.translation == pytest.approx(0, abs=1e-3)
    assert len(world.joints) == 4
    world.remove(slider)
    assert not slider.valid and len(world.joints) == 3
    world.remove(a)
    assert not a.valid and len(world.joints) == 1  # with its joints
    with pytest.raises(ValueError, match="removed"):
        world.add_hinge(a, b, (0, 0, 0), (0, 0, 1))
    world.reset()


def test_drag_and_throw():
    world, ground, body, cube = scene(0.5)
    run(world, 1.0)
    drag = physics.DragController(world)
    assert not drag.grab((0, 10, 5), (0, 0, -1))  # misses
    assert drag.grab((0, 10, 0), (0, -1, 0)) and drag.dragging and drag.body == body
    drag.target = (0, 3, 0)
    run(world, 1.0)
    assert body.position[1] > 2
    drag.release()
    assert not drag.dragging
    ball = world.add(ivf2.Sphere(0.2), physics.Shape.sphere(0.2))
    physics.throw_body(ball, (0, 1, 5), (0, 0, -1), 10)
    assert np.allclose(ball.linear_velocity, (0, 0, -10)) and np.allclose(ball.position, (0, 1, 5))


def test_functions_referring_to_the_world_are_collected():
    world = physics.World()
    world.on_contact(lambda contact: world.bodies)
    world.on_step(lambda h: world)
    ref = weakref.ref(world)
    del world
    gc.collect()
    assert ref() is None


def test_bodies_outlive_their_world():
    world, ground, body, cube = scene()
    del world, ground
    gc.collect()
    assert not body.valid and body.node is cube
    assert "removed" in repr(body)
