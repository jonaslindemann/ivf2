"""Materials, meshes, primitives and effects without a window."""

import numpy as np
import pytest

import ivf2

TRIANGLE = [[0, 0, 0], [1, 0, 0], [0, 1, 0]]

PRIMITIVES = [
    ivf2.Cube,
    ivf2.Box,
    ivf2.RoundedBox,
    ivf2.Sphere,
    ivf2.Capsule,
    ivf2.Cylinder,
    ivf2.CappedCylinder,
    ivf2.Cone,
    ivf2.CappedCone,
    ivf2.Tube,
    ivf2.CappedTube,
    ivf2.Disk,
    ivf2.Plane,
    ivf2.Dodecahedron,
    ivf2.Axis,
    ivf2.Grid,
    ivf2.Arrow,
]
EFFECTS = [
    cls for cls in vars(ivf2).values() if isinstance(cls, type) and issubclass(cls, ivf2.Effect) and cls is not ivf2.Effect
]


def attributes(cls):
    """Names of the properties that can be set."""
    return [n for n in dir(cls) if isinstance(getattr(cls, n), property) and getattr(cls, n).fset]


@pytest.mark.parametrize("cls", PRIMITIVES, ids=lambda cls: cls.__name__)
def test_primitives(cls):
    material = ivf2.Material()
    node = cls(position=(1, 2, 3), euler_angles=(0, 90, 0), scale=2, material=material, name="it")
    np.testing.assert_allclose(node.position, [1, 2, 3])
    np.testing.assert_allclose(node.euler_angles, [0, 90, 0])
    np.testing.assert_allclose(node.scale, [2, 2, 2])
    assert node.material is material
    assert node.name == "it"
    for name in attributes(cls):  # each can be read and written back
        setattr(node, name, getattr(node, name))


def test_changing_a_primitive_changes_its_mesh():
    for node, name in (
        (ivf2.Cube(), "size"),
        (ivf2.Sphere(), "radius"),
        (ivf2.Disk(), "radius"),
        (ivf2.Tube(), "height"),
        (ivf2.CappedCylinder(), "height"),
    ):
        before = np.abs(node.positions).max()
        setattr(node, name, 3 * getattr(node, name))
        assert np.abs(node.positions).max() > 1.4 * before, type(node)


def test_bounding_box():
    low, high = ivf2.Cube(size=2, position=(5, 0, 0)).bounding_box
    np.testing.assert_allclose(low, [4, -1, -1])
    np.testing.assert_allclose(high, [6, 1, 1])
    assert ivf2.CompositeNode().bounding_box is None


def test_transforms():
    group = ivf2.CompositeNode(position=(0, 10, 0))
    cube = ivf2.Cube(position=(1, 2, 3))
    group.add(cube)
    np.testing.assert_allclose(cube.local_transform[:, 3], [1, 2, 3, 1])  # rows first
    np.testing.assert_allclose(cube.global_transform[:3, 3], [1, 12, 3])
    np.testing.assert_allclose(cube.world_position, [1, 12, 3])
    assert cube.parent is group
    half = np.sqrt(0.5)
    cube.quaternion = (0, 0, half, half)  # 90 degrees around z
    np.testing.assert_allclose(cube.local_transform[:3, 0], [0, 1, 0], atol=1e-6)
    np.testing.assert_allclose(cube.quaternion, [0, 0, half, half])


def test_group_cannot_contain_itself():
    group, inner = ivf2.CompositeNode(), ivf2.CompositeNode()
    group.add(inner)
    for node in (group, inner):
        with pytest.raises(ValueError):
            inner.add(node)
    group.remove(inner)
    assert len(group) == 0


def test_mesh_from_arrays():
    mesh = ivf2.MeshNode.from_arrays(TRIANGLE, [[0, 1, 2]], name="triangle")
    np.testing.assert_allclose(mesh.positions, TRIANGLE)
    np.testing.assert_allclose(mesh.normals, [[0, 0, 1]] * 3)
    assert mesh.name == "triangle"
    assert mesh.material is None

    # Any number type and memory order
    positions = np.asfortranarray(np.array(TRIANGLE, dtype=np.int16))
    mesh = ivf2.MeshNode.from_arrays(positions, np.array([[0, 1, 2]], dtype=np.uint8), colors=np.eye(3))
    np.testing.assert_allclose(mesh.positions, TRIANGLE)
    assert mesh.material.use_vertex_color


@pytest.mark.parametrize(
    "arguments, error",
    [
        (([[0, 0], [1, 0], [0, 1]], [[0, 1, 2]]), ValueError),
        ((TRIANGLE, [0, 1, 2]), ValueError),
        ((TRIANGLE, [[0, 1, 3]]), IndexError),
        ((TRIANGLE, [[0, 1, -1]]), IndexError),
        ((TRIANGLE, [[0, 1, 2]], [[0, 0, 1]]), ValueError),
        ((TRIANGLE, np.empty((0, 3))), ValueError),
        (("abc", [[0, 1, 2]]), ValueError),
    ],
)
def test_wrong_arrays(arguments, error):
    with pytest.raises(error):
        ivf2.MeshNode.from_arrays(*arguments)


def test_update_vertices():
    mesh = ivf2.MeshNode.from_arrays(TRIANGLE, [[0, 1, 2]])
    moved = np.array([[0, 0, 0], [0, 0, 1], [0, 1, 0]])
    mesh.update_vertices(moved)
    np.testing.assert_allclose(mesh.positions, moved)
    np.testing.assert_allclose(mesh.normals, [[-1, 0, 0]] * 3)
    with pytest.raises(ValueError):
        mesh.update_vertices(moved[:2])
    np.testing.assert_allclose(mesh.positions, moved)


def test_instances():
    copies = ivf2.InstancedMeshNode(ivf2.Cube())
    assert copies.add_instance((1, 0, 0), color=(1, 0, 0)) == 0
    copies.set_instances(np.zeros((5, 3)), scales=0.5, colors=np.ones((5, 3)))
    assert len(copies) == 5
    copies.set_instances(np.zeros((5, 3)), scales=np.ones(5))
    copies.set_instances(np.zeros((5, 3)), scales=np.ones((5, 3)))
    copies.set_transforms(np.tile(np.eye(4), (7, 1, 1)))
    assert len(copies) == 7
    with pytest.raises(ValueError):
        copies.set_transforms(np.eye(4))
    with pytest.raises(ValueError):
        copies.set_instances(np.zeros((5, 3)), scales=np.ones(4))
    copies.clear_instances()
    assert len(copies) == 0


def test_lines():
    ivf2.SolidLine((0, 0, 0), (1, 1, 1), radius=0.02)
    line = ivf2.SolidPolyLine([(0, 0, 0), (1, 0, 0), (1, 1, 0)], radius=0.1)
    with pytest.raises(ValueError):
        line.set_points([(0, 0, 0)])
    tube = ivf2.Extrusion(ivf2.ExtrusionProfile.circle(0.2), [(0, 0, 0), (0, 1, 0), (1, 2, 0)], smooth=True)
    assert len(tube.positions) > 100
    ivf2.Extrusion(ivf2.ExtrusionProfile([(0, 0), (1, 0), (0, 1)]), [(0, 0, 0), (0, 1, 0)])


def test_material_fields():
    material = ivf2.Material(diffuse=(1, 0, 0), specular=(0, 1, 0, 1), shininess=10, alpha=0.5)
    np.testing.assert_allclose(material.diffuse_color, [1, 0, 0, 1])
    np.testing.assert_allclose(material.specular_color, [0, 1, 0, 1])
    assert (material.shininess, material.alpha) == (10, 0.5)
    with pytest.raises(TypeError):
        ivf2.Material(colour=(1, 0, 0))
    pbr = ivf2.PBRMaterial(albedo=(0.5, 0.5, 0.5), metallic=1, alpha_mode="mask")
    assert pbr.alpha_mode is ivf2.AlphaMode.MASK
    assert pbr.environment is None
    pbr.normal_map = None
    with pytest.raises(ValueError, match="'opaque', 'mask', 'blend'"):
        pbr.alpha_mode = "glass"


@pytest.mark.parametrize("cls", EFFECTS, ids=lambda cls: cls.__name__)
def test_effects(cls):
    effect = cls()
    for name in attributes(cls):
        if name != "enabled":
            value = getattr(effect, name)
            setattr(effect, name, value)
            assert np.array_equal(getattr(effect, name), value)


def test_effect_keywords():
    assert ivf2.BloomEffect(threshold=0.25).threshold == 0.25
    with pytest.raises(RuntimeError):
        ivf2.BloomEffect().enabled = True


def test_inspector_properties():
    sphere = ivf2.Sphere(2)
    assert sphere.properties()["Radius"] == 2
    sphere.set_property("Radius", 3)
    assert sphere.radius == 3
    assert np.abs(sphere.positions).max() == pytest.approx(3)
    sphere.set_property("Position", (1, 2, 3))
    np.testing.assert_allclose(sphere.position, [1, 2, 3])
    with pytest.raises(KeyError):
        sphere.get_property("Colour")
    with pytest.raises(TypeError):
        sphere.set_property("Radius", "big")


@pytest.mark.parametrize(
    "make",
    [
        lambda: ivf2.Texture("x.png"),
        lambda: ivf2.Texture.from_array(np.zeros((2, 2, 3), np.uint8)),
        lambda: ivf2.EnvironmentMap.sky(),
        lambda: ivf2.GlowMaterial(),
        lambda: ivf2.GltfModel("x.glb"),
    ],
)
def test_needs_a_window(make):
    with pytest.raises(RuntimeError, match="create a SceneWindow first"):
        make()


def test_text():
    text = ivf2.TextNode("ivf2", size=0.5, color=(1, 0, 0), align_x="center")
    assert text.text == "ivf2"
    assert text.align_x is ivf2.TextAlignX.CENTER
    text.text = "Grüße"


def test_everything_is_exported():
    assert "SceneWindow" in ivf2.__all__
    assert not [name for name in ivf2.__all__ if name.startswith("_")]
