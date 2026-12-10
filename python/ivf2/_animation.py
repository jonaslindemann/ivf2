"""Timers and animated properties of a window: SceneWindow.after(), every(), tween(), keyframes()."""

from __future__ import annotations

from collections.abc import Callable
from typing import Any

import numpy as np

from ._ivf2 import Camera, ease

__all__ = ["Animation", "Animator", "Timer"]


class Timer:
    """Calls a function after some time."""

    def __init__(self, seconds: float, function: Callable[[], object], repeat: bool) -> None:
        self._seconds = max(float(seconds), 0.0)
        self._left = self._seconds
        self._function = function
        self._repeat = repeat
        self.done = False

    def cancel(self) -> None:
        """Do not call the function any more."""
        self.done = True

    def _advance(self, dt: float) -> None:
        self._left -= dt
        if self._left > 1e-9:
            return
        if self._repeat:
            self._left = max(self._left + self._seconds, 0.0)  # no drift, but also no catching up
        else:
            self.done = True
        self._function()


class Animation:
    """Changes a property of an object over time."""

    def __init__(
        self,
        target: object,
        attribute: str,
        curve: Callable[[Any], tuple[float, Callable[[float], Any]]],
        delay: float,
        loop: bool | str,
        on_complete: Callable[[], object] | None,
    ) -> None:
        if loop not in (False, True, "ping_pong"):
            raise ValueError(f"loop is True, False or 'ping_pong', not {loop!r}")
        getattr(target, attribute)  # an error here and not in the next frame
        self.target = target
        self.attribute = attribute
        self.paused = False
        self.done = False
        #: Seconds since the start; negative during the delay. Can be set.
        self.time = -float(delay)
        #: Seconds it takes once.
        self.duration = 0.0
        self._curve = curve
        self._value: Callable[[float], Any] | None = None
        self._loop = loop
        self._on_complete = on_complete

    def cancel(self) -> None:
        """Stop where the property is now."""
        self.done = True

    def _advance(self, dt: float) -> None:
        if self.paused:
            return
        self.time += dt
        if self.time < 0:
            return
        if self._value is None:  # only now: the property may have changed during the delay
            self.duration, self._value = self._curve(getattr(self.target, self.attribute))
        time, duration = self.time, self.duration
        if not self._loop or duration <= 0:
            self.done = time >= duration
            time = min(time, duration)
        elif self._loop == "ping_pong":
            time = duration - abs(time % (2 * duration) - duration)
        else:
            time %= duration
        setattr(self.target, self.attribute, self._value(time))
        if self.done and self._on_complete:
            self._on_complete()


def _tween(
    to: Any, duration: float, easing: Any, rotation: bool
) -> Callable[[Any], tuple[float, Callable[[float], Any]]]:
    curve: Callable[[float], float] = easing if callable(easing) else lambda t: ease(easing, t)
    curve(0.0)  # an error for unknown names

    def begin(value: Any) -> tuple[float, Callable[[float], Any]]:
        start = np.asarray(value, dtype=float)
        end = np.asarray(to, dtype=float)
        if start.shape == (4,) and end.shape == (3,) and not rotation:
            end = np.append(end, start[3])  # a color without alpha
        if start.shape != end.shape:
            raise ValueError(f"The property has the shape {start.shape}, the value to reach {end.shape}")
        if rotation and start @ end < 0:
            end = -end  # the same rotation, the short way round

        def at(time: float) -> Any:
            s = curve(time / duration) if time < duration else curve(1.0)
            return _plain(start + (end - start) * s, rotation)

        return duration, at

    return begin


def _keyframes(
    times: Any, values: Any, interpolation: str, rotation: bool
) -> Callable[[Any], tuple[float, Callable[[float], Any]]]:
    t = np.asarray(times, dtype=float)
    v = np.array(values, dtype=float)
    if t.ndim != 1 or len(t) < 2 or (np.diff(t) <= 0).any():
        raise ValueError("times must be at least two rising numbers")
    if len(v) != len(t):
        raise ValueError(f"There are {len(v)} values for {len(t)} times")
    if interpolation not in ("linear", "smooth", "step"):
        raise ValueError(f"interpolation is 'linear', 'smooth' or 'step', not {interpolation!r}")
    if rotation:
        for i in range(1, len(v)):
            if v[i - 1] @ v[i] < 0:
                v[i] = -v[i]
    slopes = np.gradient(v, t, axis=0)

    def at(time: float) -> Any:
        if time <= t[0]:
            return _plain(v[0], rotation)
        if time >= t[-1]:
            return _plain(v[-1], rotation)
        i = int(np.searchsorted(t, time, side="right")) - 1
        if interpolation == "step":
            return _plain(v[i], rotation)
        h = t[i + 1] - t[i]
        s = (time - t[i]) / h
        if interpolation == "linear":
            return _plain(v[i] + (v[i + 1] - v[i]) * s, rotation)
        a, b = s * s * (3 - 2 * s), s * (s - 1)  # cubic Hermite
        return _plain(v[i] * (1 - a) + v[i + 1] * a + h * b * ((s - 1) * slopes[i] + s * slopes[i + 1]), rotation)

    return lambda _: (float(t[-1]), at)


def _plain(value: Any, rotation: bool) -> Any:
    if rotation:
        return value / np.linalg.norm(value)
    return float(value) if np.ndim(value) == 0 else value


class Animator:
    """The timers and animations of one window, which calls it before on_update()."""

    def __init__(self) -> None:
        self._tasks: list[Timer | Animation] = []

    def __call__(self, dt: float) -> None:
        for task in list(self._tasks):  # a copy: functions may add and cancel some
            if not task.done:
                task._advance(dt)
        self._tasks = [task for task in self._tasks if not task.done]

    def _timer(self, seconds: float, function: Callable[[], object] | None, repeat: bool) -> Any:
        if function is None:

            def decorate(f: Callable[[], object]) -> Callable[[], object]:
                self._timer(seconds, f, repeat)
                return f

            return decorate
        timer = Timer(seconds, function, repeat)
        self._tasks.append(timer)
        return timer

    def after(self, seconds: float, function: Callable[[], object] | None = None) -> Any:
        return self._timer(seconds, function, False)

    def every(self, seconds: float, function: Callable[[], object] | None = None) -> Any:
        return self._timer(seconds, function, True)

    def _animate(self, animation: Animation) -> Animation:
        for task in self._tasks:
            if (
                isinstance(task, Animation)
                and task.attribute == animation.attribute
                and _same(task.target, animation.target)
            ):
                task.cancel()
        self._tasks.append(animation)
        return animation

    def tween(
        self,
        target: object,
        attribute: str,
        to: Any,
        duration: float = 1.0,
        *,
        easing: Any = "cubic_in_out",
        delay: float = 0.0,
        loop: bool | str = False,
        on_complete: Callable[[], object] | None = None,
    ) -> Animation:
        curve = _tween(to, float(duration), easing, attribute == "quaternion")
        return self._animate(Animation(target, attribute, curve, delay, loop, on_complete))

    def keyframes(
        self,
        target: object,
        attribute: str,
        times: Any,
        values: Any,
        *,
        interpolation: str = "linear",
        delay: float = 0.0,
        loop: bool | str = False,
        on_complete: Callable[[], object] | None = None,
    ) -> Animation:
        curve = _keyframes(times, values, interpolation, attribute == "quaternion")
        return self._animate(Animation(target, attribute, curve, delay, loop, on_complete))


def _same(a: object, b: object) -> bool:
    return a is b or (isinstance(a, Camera) and a == b)  # window.camera is a new object each time
