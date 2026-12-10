"""A panel made from a description: SceneWindow.parameters()."""

from __future__ import annotations

import enum
import re
from collections.abc import Callable
from typing import Any

from . import ui

__all__ = ["Parameters"]


def _is_number(value: object) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool)


def _color(text: str) -> tuple[float, ...]:
    return tuple(int(text[i : i + 2], 16) / 255 for i in range(1, len(text), 2))


def _widget(name: str, label: str, value: Any) -> tuple[Any, Callable[[Any], Any]]:
    """The first value of a parameter, and the function that shows it."""
    if isinstance(value, bool):
        return value, lambda v: ui.checkbox(label, v)
    if isinstance(value, tuple) and len(value) == 3 and all(map(_is_number, value)):
        minimum, maximum, start = value
        if not minimum <= start <= maximum:
            raise ValueError(f"{name}: (minimum, maximum, value) expected, but {start} is not in the range")
        return start, lambda v: ui.slider(label, v, minimum, maximum)
    if _is_number(value):
        return value, lambda v: ui.number(label, v)
    if isinstance(value, str):
        if re.fullmatch("#([0-9a-fA-F]{6}|[0-9a-fA-F]{8})", value):
            return _color(value), lambda v: ui.color(label, v)
        return value, lambda v: ui.text_input(label, v)
    if isinstance(value, list) and value:
        return value[0], lambda v: ui.combo(label, v, value)
    if isinstance(value, enum.Enum):
        return value, lambda v: ui.combo(label, v, type(value))
    raise TypeError(
        f"{name}: {value!r} is no description of a parameter. Use (minimum, maximum, value), True or False, "
        "a number, a text, '#rrggbb', a list of choices, an enum member or a function"
    )


class Parameters:
    """Values the user changes in a panel: attributes with the names they were described with."""

    def __init__(self, title: str = "Parameters", /, **values: Any) -> None:
        widgets: dict[str, Callable[[Any], Any]] = {}
        buttons: dict[str, Callable[[], object]] = {}
        current: dict[str, Any] = {}
        order: list[tuple[str, str]] = []
        for name, value in values.items():
            if name.startswith("_") or hasattr(type(self), name):
                raise ValueError(f"A parameter cannot be called {name!r}")
            label = name.replace("_", " ").capitalize()
            order.append((name, label))
            if callable(value):
                buttons[name] = value
            else:
                current[name], widgets[name] = _widget(name, label, value)
        self.__dict__.update(
            _title=title, _order=order, _widgets=widgets, _buttons=buttons, _values=current, _listeners=[]
        )

    def __getattr__(self, name: str) -> Any:
        try:
            return self.__dict__["_values"][name]
        except KeyError:
            raise AttributeError(f"There is no parameter {name!r}") from None

    def __setattr__(self, name: str, value: Any) -> None:
        if name not in self._values:
            raise AttributeError(f"There is no parameter {name!r}")
        if isinstance(value, str) and isinstance(self._values[name], tuple):
            value = _color(value)
        self._values[name] = value

    def __dir__(self) -> list[str]:
        return [*super().__dir__(), *self._values]

    def __repr__(self) -> str:
        return f"Parameters({', '.join(f'{name}={value!r}' for name, value in self._values.items())})"

    def on_change(self, function: Callable[[str, Any], object]) -> Callable[[str, Any], object]:
        """Decorator: call function(name, value) when the user changes a parameter."""
        self._listeners.append(function)
        return function

    def __call__(self) -> None:
        """Show the panel; the window does it in each frame."""
        changed = []
        with ui.window(self._title):
            for name, label in self._order:
                if name in self._buttons:
                    if ui.button(label):
                        self._buttons[name]()
                else:
                    value = self._widgets[name](self._values[name])
                    if ui.changed():
                        self._values[name] = value
                        changed.append(name)
        for name in changed:
            for function in list(self._listeners):
                function(name, self._values[name])
