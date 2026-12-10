"""Interactive 3D graphics and scientific visualisation with OpenGL."""

import atexit as _atexit
import pathlib as _pathlib

from . import _ivf2
from ._ivf2 import (
    CompositeNode,
    Cube,
    Error,
    Material,
    MeshNode,
    Node,
    SceneWindow,
    Sphere,
    TextNode,
    TransformNode,
)

# Fonts are part of the package, not of the working directory
_ivf2._set_resource_path(str(_pathlib.Path(__file__).parent / "data"))
_ivf2._set_console_output(False)
_atexit.register(_ivf2._shutdown)

__all__ = [
    "CompositeNode",
    "Cube",
    "Error",
    "Material",
    "MeshNode",
    "Node",
    "SceneWindow",
    "Sphere",
    "TextNode",
    "TransformNode",
]
