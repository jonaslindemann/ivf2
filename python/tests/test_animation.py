"""Timers, tweens and keyframes without a window: what its frames do is called here."""

import numpy as np
import pytest

import ivf2
from ivf2._animation import Animator


class Thing:
    value = 0.0


def test_after_and_every():
    animator, calls = Animator(), []
    animator.after(0.25, lambda: calls.append("after"))

    @animator.every(0.1)
    def tick():
        calls.append("tick")

    for _ in range(5):
        animator(0.1)
    assert calls == ["tick", "tick", "after", "tick", "tick", "tick"]
    timer = animator.every(0.1, calls.clear)
    timer.cancel()
    animator(0.1)
    assert calls


def test_timers_in_timers():
    animator, calls = Animator(), []

    def again():
        calls.append(len(calls))
        if len(calls) < 3:
            animator.after(0.5, again)

    animator.after(0.5, again)
    for _ in range(10):
        animator(0.5)
    assert calls == [0, 1, 2]


def test_tween_numbers():
    animator, thing, done = Animator(), Thing(), []
    animation = animator.tween(thing, "value", 10, 2, easing="linear", delay=1, on_complete=lambda: done.append(1))
    animator(0.5)
    thing.value = 2.0  # the start is read after the delay
    animator(1.5)
    assert thing.value == pytest.approx(6)
    assert type(thing.value) is float
    assert not animation.done
    animator(5)
    assert thing.value == 10 and animation.done and done == [1]
    animator(1)
    assert done == [1]


def test_tween_nodes_and_materials():
    animator, cube = Animator(), ivf2.Cube(material=ivf2.Material(diffuse=(1, 0, 0), alpha=1.0))
    animator.tween(cube, "position", (0, 4, 0), 1, easing=ivf2.Easing.LINEAR)
    animator.tween(cube.material, "diffuse_color", (0, 1, 0), 1, easing=lambda t: t)
    animator(0.5)
    np.testing.assert_allclose(cube.position, [0, 2, 0])
    np.testing.assert_allclose(cube.material.diffuse_color, [0.5, 0.5, 0, 1])

    # A new one takes over from where the property is
    animator.tween(cube, "position", (0, 0, 0), 1, easing="linear")
    animator(0.5)
    np.testing.assert_allclose(cube.position, [0, 1, 0])


def test_tween_loops():
    animator, a, b = Animator(), Thing(), Thing()
    animator.tween(a, "value", 1, 1, easing="linear", loop=True)
    animator.tween(b, "value", 1, 1, easing="linear", loop="ping_pong")
    animator(1.25)
    assert (a.value, b.value) == (pytest.approx(0.25), pytest.approx(0.75))
    animator(1)
    assert (a.value, b.value) == (pytest.approx(0.25), pytest.approx(0.25))


def test_tween_rotation_takes_the_short_way():
    animator, cube = Animator(), ivf2.Cube()
    half = np.sqrt(0.5)
    animator.tween(cube, "quaternion", (0, 0, -half, -half), 1, easing="linear")
    animator(0.5)
    assert np.linalg.norm(cube.quaternion) == pytest.approx(1)
    np.testing.assert_allclose(np.abs(cube.quaternion[2]), np.sin(np.pi / 8), atol=1e-6)


@pytest.mark.parametrize(
    "arguments, error",
    [
        (("nothing", 1), AttributeError),
        (("value", 1, 1, "wobbly"), ValueError),
        (("value", 1, 1, "linear", "sometimes"), ValueError),
    ],
)
def test_wrong_tweens(arguments, error):
    attribute, to, *rest = arguments
    options = dict(zip(("duration", "easing", "loop"), rest))
    with pytest.raises(error):
        Animator().tween(Thing(), attribute, to, **options)


def test_keyframes():
    times, values = [0, 1, 3], [0.0, 10.0, 0.0]
    for interpolation, expected in (("linear", 5.0), ("step", 0.0), ("smooth", None)):
        animator, thing = Animator(), Thing()
        animator.keyframes(thing, "value", times, values, interpolation=interpolation)
        animator(0.5)
        if expected is not None:
            assert thing.value == pytest.approx(expected)
        else:
            assert 5 < thing.value < 10
        animator(0.5)
        assert thing.value == pytest.approx(10)
        animator(1)
        animator(2)
        assert thing.value == pytest.approx(0)

    animator, cube = Animator(), ivf2.Cube()
    animation = animator.keyframes(cube, "position", times, np.eye(3), loop=True)
    animator(3.5)
    np.testing.assert_allclose(cube.position, [0.5, 0.5, 0])
    animation.paused = True
    animator(1)
    np.testing.assert_allclose(cube.position, [0.5, 0.5, 0])


@pytest.mark.parametrize("times, values", [([0], [1]), ([0, 0], [1, 2]), ([0, 1], [1, 2, 3])])
def test_wrong_keyframes(times, values):
    with pytest.raises(ValueError):
        Animator().keyframes(Thing(), "value", times, values)


def test_easing():
    assert ivf2.ease("quad_in", 0.5) == pytest.approx(0.25)
    for curve in ivf2.Easing:
        assert ivf2.ease(curve, 1) == pytest.approx(1, abs=1e-5)


def test_spline():
    spline = ivf2.Spline([(0, 0, 0), (1, 0, 0), (2, 0, 0)])
    assert spline.length == pytest.approx(2, abs=0.05)
    np.testing.assert_allclose(spline.position(0), [0, 0, 0], atol=1e-5)
    with pytest.raises(ValueError):
        ivf2.Spline([(0, 0, 0)])


def test_particles():
    system = ivf2.ParticleSystem(100, gravity=(0, 0, 0), lifetime=(5, 5), initial_velocity=((1, 0, 0), (1, 0, 0)))
    assert system and len(system) == 0
    assert system.positions.shape == (0, 3)
    system.emit_from_point((0, 1, 0))
    system.emit(10)
    system.update(0.5)
    np.testing.assert_allclose(system.positions, [[0.5, 1, 0]] * 10)
    system.velocities = np.zeros((10, 3))
    system.positions = np.arange(30).reshape(10, 3)
    system.update(1)
    np.testing.assert_allclose(system.positions, np.arange(30).reshape(10, 3))
    with pytest.raises(ValueError, match="10 for the live particles"):
        system.positions = np.zeros((5, 3))
    assert system.lifetime == (5, 5)


def test_flow_field():
    field = ivf2.FlowField(scale=0.5, strength=2)
    points = np.random.default_rng(1).uniform(-5, 5, (50, 3))
    velocities = field.velocity(points)
    assert velocities.shape == (50, 3) and np.abs(velocities).max() > 0.1
    np.testing.assert_allclose(field.velocity(points[7]), velocities[7])

    # Steering in NumPy is what steer() does
    def system():
        result = ivf2.ParticleSystem(10, gravity=(0, 0, 0), initial_velocity=((0, 0, 0), (0, 0, 0)), lifetime=(9, 9))
        result.emit_from_point((1, 2, 3))
        result.emit(1)
        return result

    a, b = system(), system()
    field.steer(a, 5)
    a.update(0.1)
    b.velocities = b.velocities + (field.velocity(b.positions) - b.velocities) * 0.5
    b.update(0.1)
    np.testing.assert_allclose(a.positions, b.positions, rtol=1e-5)


def test_behavior_lists():
    cube = ivf2.Cube()
    spin = ivf2.SpinBehavior((0, 0, 1), 90)
    assert cube.add_behavior(spin) is spin

    class Mine(ivf2.Behavior):
        pass

    mine = cube.add_behavior(Mine())

    @cube.add_behavior
    def by_function(node, dt):
        pass

    assert cube.behaviors == [spin, mine, by_function]
    cube.remove_behavior(by_function)
    cube.remove_behavior(spin)
    assert cube.behaviors == [mine]
    cube.clear_behaviors()
    assert cube.behaviors == []
    with pytest.raises(TypeError):
        cube.add_behavior(3)
    with pytest.raises(TypeError):
        cube.add_behavior(Mine)  # the class, not an object


def test_ui_needs_a_window():
    with pytest.raises(RuntimeError, match="on_ui"):
        ivf2.ui.button("No")
    from ivf2 import ui

    assert ui is ivf2.ui and "window" in dir(ui) and "T" not in dir(ui)
