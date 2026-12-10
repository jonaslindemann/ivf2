"""Scene building: no window and no OpenGL needed."""

import numpy as np
import pytest

import ivf2


def test_constructors_and_properties():
    cube = ivf2.Cube(position=(1, 2, 3))
    np.testing.assert_allclose(cube.position, [1, 2, 3])
    cube.position = np.array([4.0, 5.0, 6.0])
    np.testing.assert_allclose(cube.position, [4, 5, 6])
    cube.name = "box"
    assert cube.name == "box"


def test_vectors_are_read_only_copies():
    cube = ivf2.Cube(position=(1, 2, 3))
    with pytest.raises(ValueError):
        cube.position[0] = 7


@pytest.mark.parametrize("value", [(1, 2), (1, 2, 3, 4), "abc", 5, (1, 2, "x")])
def test_wrong_vectors_are_type_errors(value):
    with pytest.raises(TypeError):
        ivf2.Cube(position=value)


def test_material():
    material = ivf2.Material(diffuse=(1, 0.5, 0.25))
    np.testing.assert_allclose(material.diffuse_color, [1, 0.5, 0.25, 1])
    sphere = ivf2.Sphere(0.5, material=material)
    assert sphere.material is material


def test_groups_keep_identity_and_type():
    group = ivf2.CompositeNode()
    cube = ivf2.Cube()
    group.add(cube)
    group.add(ivf2.Sphere())
    assert len(group) == 2
    assert group[0] is cube
    assert type(group[-1]) is ivf2.Sphere
    with pytest.raises(IndexError):
        group[2]


def test_nodes_are_freed():
    group = ivf2.CompositeNode()
    for _ in range(1000):
        group.add(ivf2.Cube())
    group.clear()
    assert len(group) == 0
