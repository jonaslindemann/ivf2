"""World.attach(): a physics world stepped by a window, with bodies dragged by the mouse."""

from __future__ import annotations

from typing import Any

from . import _ivf2


def attach(world: Any, window: Any, *, drag: bool = True, debug: bool = False) -> Any:
    physics = _ivf2.physics
    controller = physics.DragController(world) if drag else None

    @window.on_update
    def _step(dt: float) -> None:
        world.step(dt)
        if debug:
            world.draw_debug(window)
        if controller is not None and controller.dragging:
            controller.draw_debug(window)

    if controller is None:
        return None

    @window.on_mouse_press
    def _grab(event: Any) -> None:
        if event.button is _ivf2.MouseButton.LEFT and controller.grab(*window.camera_ray(event.x, event.y)):
            window.camera.blocked = True  # the mouse drags the body, not the camera

    @window.on_mouse_drag
    def _move(event: Any) -> None:
        if controller.dragging:
            controller.drag(*window.camera_ray(event.x, event.y))

    @window.on_mouse_release
    def _release(event: Any) -> None:
        if controller.dragging and event.button is _ivf2.MouseButton.LEFT:
            controller.release()
            window.camera.blocked = False

    return controller
