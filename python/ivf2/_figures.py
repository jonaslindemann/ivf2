"""Pictures and films of a window: SceneWindow.save(), frames(), export_frames(), _repr_png_()."""

from __future__ import annotations

import os
import pathlib
import struct
import zlib
from collections.abc import Iterator
from typing import Any

import numpy as np


def png(image: np.ndarray) -> bytes:
    """An image (height, width, 3) of uint8 as a PNG file, without Pillow."""
    height, width, _ = image.shape
    rows = np.concatenate([np.zeros((height, 1), np.uint8), image.reshape(height, -1)], axis=1)  # filter 0

    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)  # 8 bits, RGB
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows.tobytes(), 6)) + chunk(b"IEND", b"")


def write(image: np.ndarray, path: str | os.PathLike) -> None:
    path = pathlib.Path(path)
    if path.suffix.lower() == ".png":
        path.write_bytes(png(image))
        return
    try:
        from PIL import Image
    except ImportError:
        raise ValueError(f"{path.name}: without Pillow only .png can be written") from None
    Image.fromarray(image).save(path)


def save(window: Any, path: str | os.PathLike, width: int | None = None, height: int | None = None, *,
         samples: int | None = None, ui: bool = False) -> None:
    write(window.render(width, height, samples=samples, ui=ui), path)


def frames(window: Any, count: int, *, fps: float = 30.0, width: int | None = None, height: int | None = None,
           samples: int | None = None, ui: bool = False) -> Iterator[np.ndarray]:
    if count < 0 or not fps > 0:
        raise ValueError("count must not be negative, and fps must be positive")
    return _frames(window, count, fps, width, height, samples, ui)


def _frames(window: Any, count: int, fps: float, width: int | None, height: int | None, samples: int | None,
            ui: bool) -> Iterator[np.ndarray]:
    step = window.time_step
    try:
        for _ in range(count):
            window.time_step = 1.0 / fps  # set again: the code using the frames may change it
            yield window.render(width, height, samples=samples, ui=ui)
    finally:
        window.time_step = step


def export_frames(window: Any, directory: str | os.PathLike, count: int, *, fps: float = 30.0,
                  width: int | None = None, height: int | None = None, samples: int | None = None, ui: bool = False,
                  name: str = "frame_{:05d}.png") -> list[pathlib.Path]:
    directory = pathlib.Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    paths = []
    for index, image in enumerate(frames(window, count, fps=fps, width=width, height=height, samples=samples, ui=ui)):
        paths.append(directory / name.format(index))
        write(image, paths[-1])
    return paths


def _repr_png_(window: Any) -> bytes:
    return png(window.render())
