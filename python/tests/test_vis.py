"""ivf2.vis without a window: data sets, colormaps, views, files."""

import os
import pathlib

import numpy as np
import pytest

import ivf2
from ivf2 import vis

from test_classes import attributes

ASSETS = pathlib.Path(__file__).parents[2] / "examples" / "assets"
BOX = ((-1, -1, -1), (1, 1, 1))


def radius(points):
    return np.linalg.norm(points, axis=-1)


def ball(n=16, **arguments):
    grid = vis.UniformGrid((n, n, n), bounds=BOX, **arguments)
    grid["radius"] = radius
    return grid


# --- Data ---


def test_grid_layout():
    """The last index runs along x."""
    grid = vis.UniformGrid((4, 3, 2), origin=(10, 20, 30), spacing=(1, 2, 3))
    assert grid.shape == (4, 3, 2) and grid.point_count == 24
    assert grid.positions.shape == (4, 3, 2, 3)
    np.testing.assert_allclose(grid.positions[3, 2, 1], (11, 24, 39))
    np.testing.assert_allclose(grid.bounds, ((10, 20, 30), (11, 24, 39)))
    values = np.arange(24.0).reshape(4, 3, 2)
    grid["t"] = values
    np.testing.assert_array_equal(grid["t"], values)
    assert grid.sample("t", (11, 24, 39)) == 23
    assert grid.sample("t", (11, 20, 30)) == 1
    np.testing.assert_allclose(grid.sample("t", [(10.5, 20, 30), (10, 21, 30)]), [0.5, 1])


def test_grid_with_ij_indexing():
    grid = vis.UniformGrid((2, 3, 4), origin=(10, 20, 30), spacing=(1, 2, 3), indexing="ij")
    assert grid.shape == (2, 3, 4) and grid.indexing == "ij"
    np.testing.assert_allclose(grid.positions[1, 2, 3], (11, 24, 39))
    values = np.arange(24.0).reshape(2, 3, 4)
    grid["t"] = values
    np.testing.assert_array_equal(grid["t"], values)
    assert grid.sample("t", (11, 20, 30)) == 12  # one step along x
    vectors = np.arange(72.0).reshape(2, 3, 4, 3)
    grid["v"] = vectors
    np.testing.assert_array_equal(grid["v"], vectors)
    np.testing.assert_allclose(grid.sample("v", (11, 24, 39)), vectors[1, 2, 3])
    grid["x"] = lambda points: points[:, 0]  # functions get points, in any indexing
    np.testing.assert_allclose(grid["x"], grid.positions[..., 0])


def test_grid_from_array():
    values = np.random.default_rng(1).random((4, 3, 2))
    grid = vis.UniformGrid.from_array(values, "t", bounds=BOX)
    np.testing.assert_allclose(grid["t"], values, rtol=1e-6)
    np.testing.assert_allclose(grid.spacing, (2, 1, 2 / 3), rtol=1e-6)
    grid = vis.UniformGrid.from_array(np.zeros((4, 3, 2, 3)), spacing=0.5)
    assert grid.shape == (4, 3, 2) and grid.vector_names == ["values"]
    assert vis.UniformGrid.from_array(np.zeros((1, 4, 3)), bounds=((0, 0, 0), (1, 1, 0))).shape == (1, 4, 3)
    for bad in (np.zeros((3, 4)), np.zeros((2, 3, 4, 2)), np.zeros((0, 3, 4))):
        with pytest.raises(ValueError):
            vis.UniformGrid.from_array(bad)
    with pytest.raises(ValueError, match="indexing"):
        vis.UniformGrid((2, 2, 2), indexing="xyz")
    with pytest.raises(ValueError, match="bounds"):
        vis.UniformGrid((2, 2, 2), bounds=((1, 1, 1), (0, 0, 0)))


@pytest.mark.parametrize("dtype", ["float64", "float32", "int64", "uint8", "bool", ">f8"])
def test_types_of_arrays(dtype):
    values = (np.arange(24).reshape(2, 3, 4) % 2).astype(dtype)
    grid = vis.UniformGrid.from_array(values)
    assert grid["values"].dtype == np.float32
    np.testing.assert_array_equal(grid["values"], values)


def test_arrays_in_any_order():
    values = np.arange(24.0).reshape(2, 3, 4)
    for each in (np.asfortranarray(values), values[::-1, :, ::-1], values.tolist()):
        np.testing.assert_array_equal(vis.UniformGrid.from_array(each)["values"], each)


def test_masked_values_are_nan():
    values = np.ma.masked_greater(np.arange(8.0).reshape(2, 2, 2), 5)
    grid = vis.UniformGrid.from_array(values)
    assert np.isnan(grid["values"]).sum() == 2
    assert grid.range("values") == (0, 5)


def test_arrays_of_a_data_set():
    points = vis.PointSet(np.zeros((5, 3)))
    points["a"] = np.arange(5)
    points["v"] = np.ones((5, 3))
    points["constant"] = 2
    assert points.scalar_names == ["a", "constant"] and points.vector_names == ["v"]
    assert list(points) == ["a", "constant", "v"] and "v" in points and "w" not in points
    assert points.range("a") == (0, 4)
    assert points.range("v") == pytest.approx((3**0.5, 3**0.5))
    assert not points["a"].flags.writeable
    points["a"] = np.ones((5, 3))  # from numbers to vectors
    assert points["a"].shape == (5, 3) and points.scalar_names == ["constant"]
    del points["a"]
    for access in (lambda: points["a"], lambda: points.range("a"), lambda: points.__delitem__("a")):
        with pytest.raises(KeyError, match="'constant', 'v'"):
            access()
    points["nothing"] = np.nan
    with pytest.raises(ValueError, match="NaN"):
        points.range("nothing")


def test_wrong_arrays_change_nothing():
    grid = vis.UniformGrid((4, 3, 2))
    grid["t"] = 1
    with pytest.raises(ValueError, match=r"\(2, 3, 4\).*\(4, 3, 2\).*\(4, 3, 2, 3\).*indexing='ij'"):
        grid["t"] = np.zeros((2, 3, 4))
    with pytest.raises(ValueError, match=r"\(24,\)"):
        grid["t"] = np.zeros(24)
    with pytest.raises(TypeError, match="complex"):
        grid["t"] = np.zeros((4, 3, 2), complex)
    with pytest.raises(ValueError, match=r"\(24, 3\).*\(5,\)"):
        grid["t"] = lambda points: np.zeros(5)
    with pytest.raises(ZeroDivisionError):
        grid["t"] = lambda points: 1 / 0
    assert (grid["t"] == 1).all() and list(grid) == ["t"]


def test_point_set():
    positions = np.random.default_rng(1).random((10, 3))
    points = vis.PointSet(positions)
    np.testing.assert_allclose(points.positions, positions, rtol=1e-6)
    np.testing.assert_allclose(points.bounds, (positions.min(axis=0), positions.max(axis=0)), rtol=1e-6)
    points.positions = np.zeros((4, 3))  # without arrays any number is fine
    points["a"] = np.arange(4)
    with pytest.raises(ValueError, match="make a new PointSet"):
        points.positions = np.zeros((5, 3))
    assert vis.PointSet(np.empty((0, 3))).bounds is None
    with pytest.raises(ValueError, match="positions"):
        vis.PointSet(np.zeros((3, 2)))


# --- Colormaps ---


def test_colormap():
    colors = vis.Colormap("plasma", range=(10, 20), steps=4, below=(0, 0, 1), nan_color=(0, 1, 0, 0.5))
    assert colors.name == "plasma" and colors.range == (10, 20) and colors.steps == 4
    np.testing.assert_allclose(colors.below, (0, 0, 1, 1))
    assert colors.above is None
    colors.below = None
    assert colors.below is None
    np.testing.assert_allclose(colors(np.nan), (0, 1, 0, 0.5))
    assert colors(np.full((2, 5), 12)).shape == (2, 5, 4)
    assert len(np.unique(colors(np.linspace(10, 20, 100)), axis=0)) == 4
    colors.scale = "log"
    assert colors.scale is vis.ColormapScale.LOG
    other = colors.copy()
    other.range = (1, 2)
    assert colors.range == (10, 20)
    assert vis.Colormap(colors).range == (10, 20)
    for name in attributes(vis.Colormap):
        setattr(colors, name, getattr(colors, name))


def test_colormap_names():
    assert "viridis" in vis.Colormap.builtin_names()
    np.testing.assert_allclose(vis.Colormap("viridis_r")(0.2), vis.Colormap("viridis")(0.8), atol=1e-6)
    with pytest.raises(ValueError, match="'viridis'"):
        vis.Colormap("no such colormap")


def test_colormap_from_colors():
    np.testing.assert_allclose(vis.Colormap([(0, 0, 0), (1, 1, 1)])(0.25), (0.25, 0.25, 0.25, 1))
    stops = vis.Colormap([(0.0, (0, 0, 0)), (0.5, (1, 0, 0)), (1.0, (1, 1, 1, 0))])
    np.testing.assert_allclose(stops([0.25, 1]), [(0.5, 0, 0, 1), (1, 1, 1, 0)])
    for bad in ([(0, 0, 0)], [1, 2, 3], [(0, 1), (1, 0)]):
        with pytest.raises(ValueError):
            vis.Colormap(bad)


def test_colormap_like_matplotlib():
    class Ramp:
        name, N = "ramp", 256

        def __call__(self, t):
            return np.stack([t, t, t, np.ones_like(t)], axis=-1)

    np.testing.assert_allclose(vis.Colormap(Ramp(), range=(0, 2))(1.5), (0.75, 0.75, 0.75, 1), atol=1e-6)


def test_colormap_of_matplotlib():
    matplotlib = pytest.importorskip("matplotlib")
    for name in ("RdBu", "tab10"):
        for colors in (vis.Colormap(name), vis.Colormap(matplotlib.colormaps[name])):
            t = np.linspace(0.01, 0.99, 50)
            np.testing.assert_allclose(colors(t), matplotlib.colormaps[name](t), atol=0.02)


# --- Views ---


def make_views():
    grid = ball(8)
    grid["v"] = lambda points: np.column_stack([points[:, 1], -points[:, 0], points[:, 2]])
    return {
        "PointCloud": vis.PointCloud(np.random.default_rng(1).random((10, 3)), scalars=np.arange(10), sizes=np.arange(10)),
        "Isosurface": vis.Isosurface(grid, 0.7, color_by="radius"),
        "SlicePlane": vis.SlicePlane(grid, contours=3),
        "Glyphs": vis.Glyphs(grid, colormap="viridis"),
        "Streamlines": vis.Streamlines(grid, [(0.5, 0, 0)], colormap="viridis"),
        "Axes3D": vis.Axes3D(grid),
        "ColorBar": vis.ColorBar(vis.Colormap()),
    }


@pytest.mark.parametrize("name", list(make_views()))
def test_properties_of_views(name):
    view = make_views()[name]
    for each in attributes(type(view)):
        setattr(view, each, getattr(view, each))
    material = ivf2.Material()
    if name != "ColorBar":
        cls = type(view)
        first = [np.zeros((1, 3))] if name == "PointCloud" else [BOX] if name == "Axes3D" else [np.ones((2, 2, 2))]
        if name == "Isosurface":
            first.append(0.5)
        if name in ("Glyphs", "Streamlines"):
            first = [np.ones((2, 2, 2, 3))] + [np.zeros((1, 3))] * (name == "Streamlines")
        view = cls(*first, position=(1, 2, 3), scale=2, material=material, name="it")
        np.testing.assert_allclose(view.position, (1, 2, 3))
        np.testing.assert_allclose(view.scale, (2, 2, 2))
        assert view.material is material and view.name == "it"


def test_point_cloud():
    points = vis.PointSet(np.random.default_rng(1).random((10, 3)))
    points["a"] = np.arange(10)
    points["b"] = 10 * np.arange(10)
    cloud = vis.PointCloud(points, scalars="a", colormap="magma", sizes="b", shape="square", size_mode="pixels")
    assert cloud.points is points and cloud.point_count == 10
    assert cloud.scalars == "a" and cloud.sizes == "b"
    assert cloud.colormap.name == "magma" and cloud.colormap.range == (0, 9)
    cloud.color_by("b")
    assert cloud.scalars == "b" and cloud.colormap.range == (0, 9)  # the colormap is kept
    cloud.color_by("b", "viridis")
    assert cloud.colormap.range == (0, 90)
    cloud.colormap = "plasma"
    assert cloud.colormap.name == "plasma" and cloud.colormap.range == (0, 90)
    cloud.color_by(np.linspace(0, 1, 10))
    assert cloud.scalars == "scalars" and "scalars" in points
    cloud.clear_colors()
    cloud.clear_sizes()
    assert cloud.scalars is None and cloud.sizes is None
    with pytest.raises(KeyError, match="'c'"):
        cloud.color_by("c")
    with pytest.raises(ValueError, match=r"\(3,\)"):
        cloud.color_by(np.arange(3))
    with pytest.raises(KeyError, match="scalars"):
        cloud.color_by(np.zeros((10, 3)))
    with pytest.raises(ValueError, match="scalars"):
        vis.PointCloud(points, colormap="magma")


def test_isosurface():
    grid = ball(32)
    surface = vis.Isosurface(grid, 0.8)
    np.testing.assert_allclose(radius(surface.positions), 0.8, atol=0.01)
    surface.value = 0.5
    np.testing.assert_allclose(radius(surface.positions), 0.5, atol=0.01)
    count = surface.triangle_count
    grid["radius"] = 2 * grid["radius"]
    surface.update()
    assert 0 < surface.triangle_count < count
    assert surface.color_by is None
    surface.color_by = "radius"
    assert surface.colormap.range == grid.range("radius")
    surface.colormap = "magma"
    assert surface.colormap.name == "magma"
    surface.color_by = None
    with pytest.raises(ValueError, match="color_by"):
        surface.colormap = "magma"
    grid["other"] = 1
    with pytest.raises(ValueError, match="'other', 'radius'"):
        vis.Isosurface(grid, 0.5)
    with pytest.raises(KeyError, match="'other', 'radius'"):
        vis.Isosurface(grid, 0.5, scalars="x")
    with pytest.raises(KeyError, match="'radius'"):
        surface.grid = vis.UniformGrid.from_array(np.zeros((2, 2, 2)))


def test_views_take_arrays():
    z, y, x = np.mgrid[:4, :5, :6].astype(float)
    surface = vis.Isosurface(x, 2.5)
    np.testing.assert_allclose(surface.positions[:, 0], 2.5)
    assert surface.grid.shape == (4, 5, 6)
    assert vis.SlicePlane(x, axis="z", at=1).colormap.range == (0, 5)
    for wrong in (np.zeros((4, 5)), np.zeros((4, 5, 6, 3))):
        with pytest.raises(ValueError, match=r"\(nz, ny, nx\)"):
            vis.Isosurface(wrong, 0)


def test_slice_plane():
    each = vis.SlicePlane(ball(), axis="y", at=0.25, contours=3)
    np.testing.assert_allclose(each.origin, (0, 0.25, 0), atol=1e-6)
    np.testing.assert_allclose(each.normal, (0, 1, 0))
    np.testing.assert_allclose(each.positions[:, 1], 0.25, atol=1e-6)
    assert len(each.contours) == 3
    each.contours = [0.5, 0.75]
    np.testing.assert_allclose(each.contours, [0.5, 0.75])
    each.set_axis("x")
    np.testing.assert_allclose(each.positions[:, 0], 0, atol=1e-6)
    each = vis.SlicePlane(ball(), origin=(0, 0, 0), normal=(1, 1, 0))
    np.testing.assert_allclose(each.positions[:, 0], -each.positions[:, 1], atol=1e-5)
    for wrong in ({"axis": "x", "normal": (1, 0, 0)}, {"at": 1}, {"normal": (0, 0, 0)}):
        with pytest.raises(ValueError):
            vis.SlicePlane(ball(), **wrong)


def turning(points):
    x, y, z = np.moveaxis(points, -1, 0)
    return np.stack([-y, x, 0 * z], axis=-1)


def test_vector_field():
    field = vis.VectorField(turning, bounds=((-1, -1, 0), (1, 1, 0.5)), resolution=21)
    np.testing.assert_allclose(field.bounds, ((-1, -1, 0), (1, 1, 0.5)))
    np.testing.assert_allclose(field.sample((0.5, 0.2, 0.1)), (-0.2, 0.5, 0), atol=1e-5)
    assert field.sample(np.zeros((4, 3))).shape == (4, 3)
    flow = ivf2.FlowField()
    np.testing.assert_allclose(vis.VectorField(flow, bounds=BOX).sample((0.1, 0.2, 0.3)), flow.velocity((0.1, 0.2, 0.3)))
    grid = ball()
    with pytest.raises(ValueError, match="vectors"):
        vis.VectorField(grid)
    grid["v"] = turning
    grid["w"] = lambda points: 2 * turning(points)
    with pytest.raises(ValueError, match="'v', 'w'"):
        vis.VectorField(grid)
    np.testing.assert_allclose(vis.VectorField(grid, "w").sample((1, 0, 0)), (0, 2, 0), atol=1e-5)
    for wrong in ({"source": turning}, {"source": flow}, {"source": lambda p: p[:, 0], "bounds": BOX}):
        with pytest.raises(ValueError):
            vis.VectorField(**wrong)


def test_glyphs():
    field = vis.VectorField(turning, bounds=BOX)
    glyphs = vis.Glyphs(field, sample_grid=(3, 3, 1), min_magnitude=0.01, colormap="viridis")
    assert len(glyphs) == 8  # none in the middle, where the vector is zero
    assert glyphs.magnitude_range == pytest.approx((1, 2**0.5), rel=1e-5)
    assert glyphs.colormap.range == pytest.approx((1, 2**0.5), rel=1e-5)
    np.testing.assert_allclose(glyphs.glyph_vectors, turning(glyphs.glyph_positions), atol=1e-5)
    assert glyphs.glyph_index(None) is None
    glyphs.set_positions([(0.5, 0, 0), (0, 0, 0), (0, 0.5, 0)])
    np.testing.assert_allclose(glyphs.glyph_positions, [(0.5, 0, 0), (0, 0.5, 0)])
    assert [glyphs.glyph_index(triangle) for triangle in (0, 49, 50, 99, 100)] == [0, 0, 1, 1, None]
    glyphs.sample_grid = (3, 3, 1)
    assert len(glyphs) == 8

    glyphs = vis.Glyphs(positions=[(0, 0, 0), (1, 0, 0)], vectors=[(0, 1, 0), (0, 3, 0)], length=2)
    np.testing.assert_allclose(glyphs.positions[:, 1].max(), 6)
    assert glyphs.field is None
    glyphs.set_vectors([(0, 0, 0)], [(0, 0, 1)])
    assert len(glyphs) == 1
    with pytest.raises(ValueError, match="1 vectors for 2"):
        glyphs.set_vectors(np.zeros((2, 3)), np.zeros((1, 3)))
    for wrong in ({}, {"positions": [(0, 0, 0)]}, {"field": field, "vectors": [(0, 0, 1)]}, {"field": field, "vectors": "v"}):
        with pytest.raises(ValueError):
            vis.Glyphs(**wrong)
    with pytest.raises(TypeError, match="VectorField"):
        vis.Glyphs(turning)


def test_streamlines():
    field = vis.VectorField(turning, bounds=BOX, resolution=33)
    lines = vis.Streamlines(field, [(0.5, 0, 0), (0, 0.8, 0)], max_length=3, direction="forward", colormap="magma")
    assert len(lines.lines) == len(lines.speeds) == 2
    np.testing.assert_allclose(radius(lines.lines[0]), 0.5, atol=0.01)
    assert lines.speed_range == pytest.approx((0.5, 0.8), abs=0.01)
    assert lines.max_length == 3 and lines.direction is vis.TraceDirection.FORWARD
    before = len(lines.positions)
    lines.tubes = True
    assert len(lines.positions) > before
    lines.seeds = vis.seed_circle((0, 0, 0), (0, 0, 1), 0.5, 5)
    assert len(lines.lines) == 5


def test_seeds():
    np.testing.assert_allclose(vis.seed_line((0, 0, 0), (1, 0, 0), 3)[:, 0], (0, 0.5, 1))
    assert vis.seed_plane((0, 0, 0), (1, 0, 0), (0, 1, 0), (3, 4)).shape == (12, 3)
    np.testing.assert_allclose(radius(vis.seed_circle((0, 0, 0), (0, 1, 0), 2, 7)), 2, rtol=1e-5)
    points = vis.seed_random(BOX, 100)
    assert points.shape == (100, 3) and np.abs(points).max() <= 1
    np.testing.assert_array_equal(points, vis.seed_random(BOX, 100, 1))


def test_axes_and_color_bar():
    axes = vis.Axes3D(((0, 0, 0), (1, 2, 3)), titles=("a", "b", "c"), grid=False)
    assert tuple(axes.titles) == ("a", "b", "c") and not axes.grid
    axes.bounds = vis.PointSet([(0, 0, 0), (4, 4, 4)])
    np.testing.assert_allclose(axes.bounds, ((0, 0, 0), (4, 4, 4)))
    colors = vis.Colormap()
    bar = vis.ColorBar(colors, title="T", placement="bottom", ticks=[0, 0.5])
    assert bar.colormap is colors and bar.placement is vis.ColorBarPlacement.BOTTOM and bar.ticks == [0, 0.5]


def test_volume_needs_a_window():
    with pytest.raises(RuntimeError, match="SceneWindow"):
        vis.Volume(np.zeros((2, 2, 2)))


def test_color_vertices():
    node = ivf2.Sphere()
    colors = vis.color_vertices(node, lambda points: points[:, 1], "coolwarm")
    assert colors.range == pytest.approx((-node.radius, node.radius), rel=1e-5)
    assert vis.color_vertices(node, node.positions[:, 0], colors) is colors
    with pytest.raises(ValueError, match="vertices"):
        vis.color_vertices(node, np.zeros(3))


# --- Files ---


def test_read_csv(tmp_path):
    path = tmp_path / "data.csv"
    path.write_text("x;y\n1;2.5\n3;\n")
    table = vis.read_csv(path)
    assert list(table) == ["x", "y"]
    np.testing.assert_array_equal(table["x"], (1, 3))
    np.testing.assert_array_equal(table["y"], (2.5, np.nan))
    assert len(vis.read_csv(path, header=True, delimiter=";")["x"]) == 2
    with pytest.raises(FileNotFoundError):
        vis.read_csv(tmp_path / "none.csv")
    with pytest.raises(ValueError, match="one character"):
        vis.read_csv(path, delimiter=";;")


def test_read_vtk(tmp_path):
    path = tmp_path / "grid.vtk"
    path.write_text(
        "# vtk DataFile Version 3.0\ntest\nASCII\nDATASET STRUCTURED_POINTS\nDIMENSIONS 2 3 4\nORIGIN 0 0 0\n"
        "SPACING 1 1 1\nPOINT_DATA 24\nSCALARS t float 1\nLOOKUP_TABLE default\n" + " ".join(map(str, range(24))) + "\n"
    )
    data = vis.read_vtk(path)
    assert data.grid.shape == (4, 3, 2) and data.points is None and len(data.triangles) == 0
    np.testing.assert_array_equal(data.grid["t"], np.arange(24).reshape(4, 3, 2))
    with pytest.raises(ValueError, match="triangles"):
        data.mesh()

    path.write_text(
        "# vtk DataFile Version 3.0\ntest\nASCII\nDATASET POLYDATA\nPOINTS 3 float\n0 0 0 1 0 0 0 1 0\n"
        "POLYGONS 1 4\n3 0 1 2\nPOINT_DATA 3\nSCALARS t float 1\nLOOKUP_TABLE default\n0 1 2\n"
    )
    data = vis.read_vtk(os.fspath(path))
    assert data.grid is None
    np.testing.assert_array_equal(data.triangles, [(0, 1, 2)])
    assert len(data.mesh(scalars="t", colormap="magma").positions) == 3
