"""ivf2.proc: the generators need no OpenGL. TerrainMaterial and SdfPreview are tested with a
window in test_window.py."""

import copy
import gc
import math

import numpy as np
import pytest

import ivf2
from ivf2 import proc


def grid_points(n=5):
    x, z = np.meshgrid(np.linspace(-2, 2, n), np.linspace(-2, 2, n))
    return np.stack([x, np.zeros_like(x), z], axis=-1)


# --- MeshData --------------------------------------------------------------------------------------


def test_mesh_data():
    quad = ivf2.MeshData([(0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)], [(0, 2, 1), (0, 3, 2)])
    assert quad.vertex_count == 4 and quad.triangle_count == 2 and len(quad) == 2
    assert np.allclose(quad.normals, (0, 1, 0)) and quad.uvs.shape == (4, 2) and quad.colors is None
    assert quad.triangles.shape == (2, 3) and quad.triangles.dtype == np.uint32
    assert np.allclose(quad.bounds, [(0, 0, 0), (1, 0, 1)])
    quad.colors = [(1, 0, 0)] * 4
    assert quad.colors.shape == (4, 4) and np.allclose(quad.colors[:, 3], 1)
    quad.positions = quad.positions + 1
    assert np.allclose(quad.bounds[0], 1)
    with pytest.raises(ValueError, match="positions has 3 rows, not 4"):
        quad.positions = np.zeros((3, 3))
    with pytest.raises(IndexError):
        quad.triangles = [(0, 1, 4)]
    both = quad + copy.copy(quad)
    assert both.vertex_count == 8 and both.triangles.max() == 7 and both.colors.shape == (8, 4)
    assert "4 vertices, 2 triangles" in repr(quad)
    assert ivf2.MeshData().bounds is None
    node = ivf2.MeshNode.from_mesh(quad, position=(0, 1, 0))
    assert node.positions.shape == (4, 3) and node.material is not None  # colours: a vertex-colour material
    node.set_mesh(proc.rock(1))
    empty = ivf2.MeshNode(name="later")
    with pytest.raises(RuntimeError, match="no mesh"):
        empty.positions
    empty.set_mesh(quad)
    assert empty.positions.shape == (4, 3)
    assert node.positions.shape[0] > 4
    with pytest.raises(ValueError, match="at least one triangle"):
        ivf2.MeshNode.from_mesh(ivf2.MeshData())


# --- Noise -----------------------------------------------------------------------------------------


def test_noise_on_arrays():
    noise = proc.Noise(7)
    assert noise.seed == 7 and "seed=7" in repr(noise)
    points = grid_points()
    values = noise.fbm(points, octaves=5, frequency=0.5)
    assert values.shape == (5, 5) and values.dtype == np.float32 and values.flags.writeable
    assert isinstance(noise.fbm((0.3, 0.1, 0.2)), float)
    assert noise.fbm(points[1, 2]) == pytest.approx(float(noise.fbm(points)[1, 2]))
    # The same seed gives the same numbers, another seed others
    assert np.array_equal(proc.Noise(7).simplex(points), noise.simplex(points))
    assert not np.array_equal(proc.Noise(8).simplex(points), noise.simplex(points))
    assert noise.perlin(np.zeros((3, 4))).shape == (3,)  # 4D
    assert noise.simplex(points[..., :2]).shape == (5, 5)  # 2D
    for function in (noise.ridged, noise.turbulence):
        assert (function(points) >= 0).all()
    assert noise.billow(points, type="perlin").shape == (5, 5)
    assert noise.sample(points, proc.NoiseType.WORLEY).shape == (5, 5)
    values, gradients = noise.perlin(points, gradient=True)
    assert values.shape == (5, 5) and gradients.shape == (5, 5, 3)
    f1, f2, cell = noise.worley(points)
    assert (f2 >= f1).all() and cell.dtype == np.uint32
    assert noise.warp(points, 0.5).shape == (5, 5, 3)
    with pytest.raises(ValueError, match="d = 2 to 3"):
        noise.value(np.zeros((2, 4)))
    with pytest.raises(ValueError, match="octaves"):
        noise.fbm(points, octaves=0)
    with pytest.raises(ValueError):
        noise.fbm(points, type="blue")


# --- Signed distance fields ------------------------------------------------------------------------


def test_sdf_shapes_and_meshes():
    sphere = proc.Sdf.sphere(1.0)
    assert sphere((0, 0, 0)) == pytest.approx(-1.0) and sphere((2, 0, 0)) == pytest.approx(1.0)
    distances = sphere(np.array([(0, 0, 0), (0, 3, 0)]))
    assert np.allclose(distances, (-1, 2))
    assert np.allclose(sphere.normal((0, 2, 0)), (0, 1, 0), atol=1e-3)
    assert sphere.gradient(np.zeros((2, 3)) + (1, 0, 0)).shape == (2, 3)
    assert np.allclose(sphere.bounds, [(-1, -1, -1), (1, 1, 1)])

    box = proc.Sdf.box((1, 1, 1))
    cut = box - sphere.translated((1, 1, 1))
    assert cut((0.9, 0.9, 0.9)) > 0 and box((0.9, 0.9, 0.9)) < 0
    assert (box | sphere.translated((3, 0, 0)))((3, 0, 0)) < 0
    assert (box & sphere)((0.9, 0.9, 0.9)) > 0
    assert proc.smooth_union(box, sphere.translated((2, 0, 0)), 0.5)((1.0, 0.6, 0)) < 0
    assert proc.smooth_subtract(box, sphere, 0.1).valid
    assert proc.smooth_intersect(box, sphere, 0.1)((0, 0, 0)) < 0
    turned = proc.Sdf.box((2, 0.5, 0.5)).rotated((0, 1, 0), 90)
    assert turned((0, 0, 1.5)) < 0 and turned((1.5, 0, 0)) > 0
    assert proc.Sdf.box((2, 0.5, 0.5)).rotated((0, 0, 0, 1))((1.5, 0, 0)) < 0  # quaternion (x, y, z, w)
    for shape in (
        proc.Sdf.torus(1, 0.25),
        proc.Sdf.capsule((0, 0, 0), (0, 1, 0), 0.3),
        proc.Sdf.cylinder(0.5, 1),
        proc.Sdf.cone(0.5, 1),
        proc.Sdf.rounded_box((1, 1, 1), 0.2).twisted(0.5).bent(0.1).shell(0.05).rounded(0.01).scaled(2),
        proc.Sdf.metaballs([(0, 0, 0), (0.8, 0, 0)], 1.0),
        sphere.displaced(3, 0.1, octaves=2),
    ):
        assert shape.valid and shape.bounds is not None
    assert sphere.displaced(proc.Noise(3), 0.1).uses_noise and "float ivfSdf(vec3 p)" in sphere.glsl()
    assert "ivfNoise" in proc.NOISE_GLSL or len(proc.NOISE_GLSL) > 100

    mesh = sphere.mesh(resolution=32)
    assert isinstance(mesh, ivf2.MeshData) and mesh.triangle_count > 500
    assert proc.volume(mesh) == pytest.approx(4 / 3 * math.pi, rel=0.03)
    sharp = box.mesh(method="dual_contouring", resolution=16)
    assert proc.volume(sharp) == pytest.approx(8.0, rel=0.02)
    fewer = box.mesh(method=proc.SdfMesher.DUAL_CONTOURING, resolution=16, tolerance=0.01)
    assert fewer.triangle_count < sharp.triangle_count

    endless = sphere.repeated((3, 0, 3))
    assert endless.unbounded
    with pytest.raises(ValueError, match="needs bounds"):
        endless.mesh()
    assert endless.mesh(bounds=((-4, -2, -4), (4, 2, 4)), resolution=40).triangle_count > 0
    assert sphere.repeated((3, 3, 3), count=(2, 1, 1)).bounds is not None
    assert not proc.Sdf().valid and proc.Sdf().bounds is None and repr(proc.Sdf()) == "Sdf()"
    with pytest.raises(ValueError, match="empty shape"):
        proc.Sdf().mesh()


def test_fields():
    def ball(points):
        return np.linalg.norm(points, axis=1) - 1.0

    mesh = proc.mesh_field(ball, ((-1.5, -1.5, -1.5), (1.5, 1.5, 1.5)), resolution=40)
    assert proc.volume(mesh) == pytest.approx(4 / 3 * math.pi, rel=0.05)
    z, y, x = np.mgrid[-1.5:1.5:30j, -1.5:1.5:30j, -1.5:1.5:30j]
    from_array = proc.mesh_field(np.sqrt(x * x + y * y + z * z) - 1, ((-1.5, -1.5, -1.5), (1.5, 1.5, 1.5)))
    assert proc.volume(from_array) == pytest.approx(4 / 3 * math.pi, rel=0.05)
    with pytest.raises(ValueError, match="one number per point"):
        proc.mesh_field(lambda p: p, ((-1, -1, -1), (1, 1, 1)), resolution=8)
    with pytest.raises(ValueError, match="resolution is for functions"):
        proc.mesh_field(np.zeros((4, 4, 4)), ((-1, -1, -1), (1, 1, 1)), resolution=8)
    with pytest.raises(ZeroDivisionError):
        proc.mesh_field(lambda p: 1 / 0, ((-1, -1, -1), (1, 1, 1)), resolution=4)


# --- Meshes, sampling, assets ------------------------------------------------------------------------


def test_mesh_operations():
    rock = proc.rock(3, size=2.0, faceted=False)
    assert rock.bounds[0][1] == pytest.approx(0.0, abs=0.05)
    area = proc.surface_area(rock)
    smooth = proc.subdivide_loop(rock)
    assert smooth.triangle_count == 4 * rock.triangle_count
    assert proc.subdivide_catmull_clark(proc.Sdf.box((1, 1, 1)).mesh(method="dual_contouring", resolution=4)).triangle_count > 0
    moved = rock.copy()
    proc.transform(moved, np.diag([2.0, 2.0, 2.0, 1.0]))
    assert proc.surface_area(moved) == pytest.approx(4 * area, rel=1e-3)
    proc.flip(moved)
    assert proc.volume(moved) < 0
    both = proc.merge([rock, rock])
    assert both.vertex_count == 2 * rock.vertex_count
    removed = proc.weld(both)
    assert removed >= rock.vertex_count and both.vertex_count == 2 * rock.vertex_count - removed
    proc.compute_normals(both, 30)
    assert proc.compute_tangents(both).shape == (both.vertex_count, 4)
    for project in (proc.project_box, proc.project_cylindrical):
        project(both)
    proc.project_planar(both, (0, 1, 0), 2.0)
    proc.project_spherical(both)
    before = rock.positions
    proc.displace(rock, lambda p: np.full(len(p), 0.1), recompute_normals=False)
    assert np.allclose(np.linalg.norm(rock.positions - before, axis=1), 0.1, atol=1e-4)
    proc.displace(rock, np.zeros(rock.vertex_count))
    with pytest.raises(ValueError, match="height gave values"):
        proc.displace(rock, np.zeros(3))
    triangles = proc.triangulate([(0, 0), (2, 0), (2, 2), (1, 1), (0, 2)])
    assert triangles.shape == (3, 3)
    assert proc.polygon_mesh([(0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)], up=(0, 1, 0)).triangle_count == 2


def test_sampling_and_assets():
    points = proc.poisson_disk((0, 0), (10, 10), 1.0, seed=3)
    assert points.shape[1] == 2 and len(points) > 40
    distances = np.linalg.norm(points[:, None] - points[None], axis=-1) + np.eye(len(points)) * 9
    assert distances.min() >= 1.0 - 1e-4
    assert np.array_equal(points, proc.poisson_disk((0, 0), (10, 10), 1.0, seed=3))
    assert proc.poisson_disk((0, 0, 0), (3, 3, 3), 1.0).shape[1] == 3
    with pytest.raises(ValueError, match="positive"):
        proc.poisson_disk((0, 0), (1, 1), 0)
    sphere = proc.Sdf.sphere(1).mesh(resolution=24)
    positions, normals = proc.sample_surface(sphere, 50, seed=2)
    assert positions.shape == normals.shape == (50, 3)
    assert np.allclose(np.linalg.norm(positions, axis=1), 1.0, atol=0.05)
    positions, normals = proc.poisson_sample_surface(sphere, 0.3)
    assert len(positions) > 20
    crown = proc.ellipsoid_points((0, 3, 0), (2, 1, 2), 100, seed=4)
    assert crown.shape == (100, 3) and (crown[:, 1] >= 2).all()
    for mesh in (proc.grass_tuft(2, blades=5), proc.bush(1, resolution=12), proc.leaf(1, curl=0.5)):
        assert mesh.triangle_count > 0 and mesh.vertex_count == len(mesh.normals)
    assert proc.grass_tuft(1).colors is not None


# --- Terrain and scattering --------------------------------------------------------------------------


def test_height_field():
    terrain = proc.HeightField(65, 33, 0.5)
    assert terrain.width == 65 and terrain.depth == 33 and terrain.heights.shape == (33, 65)
    assert np.allclose(terrain.bounds, [(-16, 0, -8), (16, 0, 8)])
    heights = terrain.heights
    heights[0, 0] = 2.0  # a view
    assert terrain.heights[0, 0] == 2.0 and terrain.range == (0.0, 2.0)
    terrain.heights = np.zeros((33, 65))
    with pytest.raises(ValueError, match=r"\(33, 65\)"):
        terrain.heights = np.zeros((65, 33))
    terrain.add_noise(5, height=10, ridges=0.5, octaves=4)
    low, high = terrain.range
    assert 5 < high - low < 15
    assert terrain.sample(0.0, 0.0) == pytest.approx(float(terrain.heights[16, 32]), abs=1e-4)
    assert terrain.sample(np.zeros(4), np.linspace(-1, 1, 4)).shape == (4,)
    assert terrain.normals.shape == (33, 65, 3) and terrain.slopes.max() <= 1
    terrain.terrace(2.0)
    terrain.stamp_crater((0, 0), 3, 2)
    terrain.stamp_plateau((5, 0), 2, high, 1)
    terrain.erode_thermal(5)
    flow = terrain.erode_hydraulic(droplets=2000, seed=2)
    assert flow.shape == (33, 65) and 0 <= flow.min() and flow.max() <= 1
    assert terrain.flow_accumulation().shape == (33, 65)
    mesh = terrain.mesh(wetness=flow)
    assert mesh.vertex_count == 65 * 33 and np.allclose(mesh.colors[:, 0], flow.ravel())
    assert terrain.mesh(skirt=1.0).vertex_count > 65 * 33
    colored = terrain.mesh(colors=[proc.TerrainLayer((1, 0, 0)), proc.TerrainLayer((0, 0, 1), min_height=1e8)])
    assert np.allclose(colored.colors[:, :3], (1, 0, 0))
    plain = terrain.mesh()
    proc.colorize_terrain(plain)
    assert plain.colors is not None
    with pytest.raises(ValueError, match="choose one"):
        terrain.mesh(wetness=flow, colors=True)
    assert terrain.river_mesh(flow, coverage=0.05).triangle_count >= 0
    with pytest.raises(ValueError, match="at least 2 x 2"):
        proc.HeightField(1, 5)

    # The view keeps the height field alive
    view = proc.HeightField(4, 4, height=3.0).heights
    gc.collect()
    assert np.allclose(view, 3.0)


def test_scatter():
    terrain = proc.HeightField(65, 65, 0.5)
    terrain.add_noise(1, height=6)
    rocks = proc.scatter(terrain, spacing=1.5, scale=(0.5, 1.0), align_to_normal=0.5, seed=3)
    n = len(rocks)
    assert n > 100 and repr(rocks) == f"Placements({n})"
    assert rocks.positions.shape == (n, 3) and rocks.rotations.shape == (n, 4) and rocks.random.shape == (n,)
    assert rocks.transforms.shape == (n, 4, 4) and np.allclose(rocks.transforms[:, 3], (0, 0, 0, 1))
    assert (rocks.scales >= 0.5 - 1e-6).all() and (rocks.scales <= 1 + 1e-6).all()
    assert np.allclose(rocks.transforms[:, :3, 3], rocks.positions)
    assert np.allclose(np.linalg.norm(rocks.normals, axis=1), 1.0, atol=1e-4)

    # A density function keeps a part, the others where it is 1, none where 0; called once
    calls = []

    def west(positions, normals):
        calls.append(len(positions))
        return (positions[:, 0] < 0).astype(float)

    half = proc.scatter(terrain, spacing=1.5, density=west, scale=(0.5, 1.0), align_to_normal=0.5, seed=3)
    assert len(calls) == 1 and 0 < len(half) < n and (half.positions[:, 0] < 0).all()
    west_of_all = rocks.positions[rocks.positions[:, 0] < 0]
    assert np.allclose(half.positions, west_of_all)  # the same places as without density
    assert len(proc.scatter(terrain, spacing=1.5, density=0.0)) == 0
    high = proc.scatter(terrain, spacing=1.5, height_range=(2, 100), exclusions=[((0, 0), 5)])
    assert (high.positions[:, 1] >= 2 - 1e-4).all() and (np.hypot(high.positions[:, 0], high.positions[:, 2]) >= 5).all()
    on_mesh = proc.scatter(proc.Sdf.sphere(3).mesh(resolution=24), spacing=0.5)
    assert len(on_mesh) > 50 and len(on_mesh + rocks) == len(on_mesh) + n
    assert len(rocks[rocks.random < 0.5]) + len(rocks[rocks.random >= 0.5]) == n
    assert np.allclose(rocks[3:6].positions, rocks.positions[3:6]) and len(rocks[0]) == 1
    assert np.allclose(rocks[[n - 1, 0]].positions, rocks.positions[[n - 1, 0]])
    with pytest.raises(IndexError):
        rocks[n]
    baked = rocks.bake(proc.rock(1), color_variation=0.2)
    assert baked.vertex_count == n * proc.rock(1).vertex_count
    with pytest.raises(TypeError, match="HeightField or a MeshData"):
        proc.scatter("ground")
    with pytest.raises(ValueError, match="one number per point"):
        proc.scatter(terrain, density=lambda p, n: np.ones(3))
    copies = ivf2.InstancedMeshNode(ivf2.Cube())
    rocks.add_to(copies, color_variation=0.1)
    assert len(copies) == n


# --- Plants --------------------------------------------------------------------------------------------

TREE = """
iterations = 4
angle = 28
r = 0.7
axiom: !(0.1) F(1.5) A(1, 0.1)
A(l, w) : l > 0.2 -> !(w) F(l) [&(angle) A(l*r, w*r) L] /(137.5) [&(angle) A(l*r, w*r)]
"""


def test_lsystems_and_plants():
    system = proc.LSystem(TREE)
    assert system.rule_count == 1 and system.constants["r"] == pytest.approx(0.7)
    assert system.constant("missing", 2.0) == 2.0 and system.axiom.startswith("!(0.1)")
    modules = system.derive()
    assert len(modules) > 50 and str(modules).startswith("!(0.1)F(1.5)")
    assert modules[1] == ("F", [1.5]) and modules[-1][0] in "]AL"
    assert len(system.derive(1)) < len(modules)
    assert len(system.step(system.derive(1), seed=1)) == len(system.derive(2))
    plant = proc.interpret(modules, angle=28, tropism=(0, -1, 0), tropism_strength=0.1)
    assert plant.branch_count > 5 and plant.segment_count > 10 and len(plant.leaves) > 0
    assert plant.branches[0].parent == -1 and plant.branches[1].order >= 1 and plant.branches[0].points.shape[1] == 3
    low, high = plant.bounds
    assert high[1] > 2
    plant.pipe_model(0.01)
    assert plant.branches[0].radii[0] > 0.01
    wood = plant.mesh(sides=6)
    assert wood.triangle_count > 100
    with pytest.raises(ivf2.Error, match="line"):
        proc.LSystem("axiom: F\nF(x -> F")
    system.add_rule("L -> L L")
    assert system.rule_count == 2
    with pytest.raises(ValueError, match="iterations"):
        proc.LSystem("axiom: F\nF -> FF").derive()
    flower = proc.interpret(proc.LSystem("axiom: {.f.+f.+f.}").derive(0))
    assert flower.polygon_mesh().triangle_count > 0

    crown = proc.ellipsoid_points((0, 4, 0), (2, 1.5, 2), 300, seed=2)
    tree = proc.colonize(crown, segment_length=0.2)
    assert tree.branch_count > 10
    tree.add_leaves(max_radius=0.05, seed=3)
    assert len(tree.leaves) > 10 and tree.leaves.transforms.shape[1:] == (4, 4)


# --- Wave Function Collapse ----------------------------------------------------------------------------


def road_tiles():
    tiles = proc.WfcTileSet()
    tiles.add("grass", ["g", "g", "up", "down", "g", "g"])
    tiles.add("road", ["r", "r", "up", "down", "g", "g"], rotations=2)
    tiles.add("bend", ["r", "g", "up", "down", "r", "g"], rotations=4)
    return tiles


def test_wfc_tiles():
    tiles = road_tiles()
    assert tiles.tiles == ["grass", "road", "bend"] and len(tiles.variants) == 7
    assert tiles.variants[0] == ("grass", 0) and tiles.tile_index("bend") == 2
    grid = proc.solve_tiles(tiles, (6, 1, 8), seed=3)
    assert grid.shape == (6, 1, 8) and grid.values.shape == (6, 1, 8)
    assert (grid.values >= 0).all() and grid.values.max() < 7
    assert np.array_equal(grid.values, proc.solve_tiles(tiles, (6, 1, 8), seed=3).values)
    placed = proc.tile_instances(grid, tiles, cell_size=2.0)
    assert sum(len(p) for p in placed.values()) == 48 and set(placed) <= {"grass", "road", "bend"}
    assert np.allclose(placed[next(iter(placed))].positions[:, 1], 1.0)

    solver = proc.WfcSolver(tiles, (4, 1, 4), seed=1)
    assert solver.status is proc.WfcStatus.RUNNING and solver.cell_count == 16
    assert solver.restrict((0, 0, 0), [tiles.variants.index(("road", 0))])
    assert solver.value((0, 0, 0)) == tiles.variants.index(("road", 0))
    solver.step()
    assert solver.decided_count >= 2
    assert solver.run() is proc.WfcStatus.DONE and (solver.grid.values >= 0).all()
    with pytest.raises(IndexError):
        solver.value((0, 0, 4))

    impossible = proc.WfcTileSet()
    impossible.add("a", ["a", "b", "a", "a", "a", "a"])
    with pytest.raises(ivf2.Error):
        proc.solve_tiles(impossible, (1, 1, 3), max_backtracks=10)


def test_wfc_overlapping_and_voxels():
    sample = np.zeros((8, 8), dtype=int)
    sample[2:6, 2:6] = 1
    sample[3:5, 3:5] = 2
    result = proc.solve_overlapping(sample, (12, 16), n=3, seed=2, periodic=True)
    assert result.shape == (12, 16) and set(np.unique(result)) <= {0, 1, 2}
    model = proc.WfcOverlapModel(sample, n=3)
    assert model.pattern_count > 3
    solver = model.solver((6, 6), seed=1)
    solver.run()
    assert model.values(solver).shape == (6, 6)
    with pytest.raises(ValueError, match="2 numbers"):
        model.solver((6, 1, 6))

    tiles = road_tiles()
    grid = proc.solve_tiles(tiles, (3, 1, 3))
    voxels = proc.voxelize_tiles(grid, [1, 2, 2, 3, 3, 3, 3], voxel_size=0.5)
    assert voxels.shape == (3, 1, 3) and voxels.filled == 9

    ball = proc.voxelize(lambda p: np.linalg.norm(p, axis=1) - 2, ((-3, -3, -3), (3, 3, 3)), 0.5,
                         material=lambda p: 1 + (p[:, 1] > 0))
    assert ball.shape == (12, 12, 12) and ball.voxel_size == 0.5 and np.allclose(ball.origin, -3)
    assert set(np.unique(ball.voxels)) == {0, 1, 2} and ball.filled == np.count_nonzero(ball.voxels)
    blocks = ball.greedy_mesh(palette=[(0, 0, 0), (0.5, 0.5, 0.5), (0.2, 0.8, 0.2)])
    assert blocks.triangle_count < 2 * ball.face_count and blocks.colors is not None
    assert ball.smooth_mesh(2).triangle_count > 0
    empty = proc.VoxelGrid((2, 3, 4))
    assert empty.voxels.shape == (2, 3, 4) and empty.filled == 0
    empty.voxels[1, 2, 3] = 5
    assert empty.filled == 1 and "filled=1" in repr(empty)
    empty.voxels = np.ones((2, 3, 4))
    assert empty.filled == 24


# --- Growth ----------------------------------------------------------------------------------------------


def test_growth():
    rd = proc.ReactionDiffusion(48, 32, "spots")
    assert rd.width == 48 and rd.height == 32 and rd.a.shape == (32, 48)
    assert rd.feed == pytest.approx(rd.feed) and rd.time_step == 1.0
    rd.seed_random(4, 3.0, seed=2)
    rd.add_spot((10, 10), 2.0)
    rd.step(200)
    # The simulation is chaotic: rounding differs between compilers (fused multiply-add), so
    # only the same platform repeats it exactly
    assert rd.iterations == 200 and rd.b.max() > 0.01
    again = proc.ReactionDiffusion(48, 32, "spots")
    again.seed_random(4, 3.0, seed=2)
    again.add_spot((10, 10), 2.0)
    again.step(200)
    assert np.array_equal(again.b, rd.b)
    image = rd.to_rgba((0, 0, 0), (1, 1, 1))
    assert image.shape == (32, 48, 4) and image.dtype == np.uint8
    rd.feed = 0.03
    assert rd.feed == pytest.approx(0.03)
    rd.set_variation(lambda uv: np.stack([0.02 + 0.04 * uv[:, 0], np.full(len(uv), 0.06)], axis=1))
    rd.step(10)
    rd.set_variation(None)
    rd.reset()
    assert rd.b.max() == 0.0
    with pytest.raises(ValueError, match=r"\(n, 2\)"):
        rd.set_variation(lambda uv: uv[:3])

    angles = np.linspace(0, 2 * np.pi, 12, endpoint=False)
    circle = np.stack([np.cos(angles), np.zeros(12), np.sin(angles)], axis=1)
    curve = proc.DifferentialGrowth(circle, split_length=0.4, repulsion_radius=0.8)
    curve.constrain_to_plane()
    before = curve.length
    curve.step(60)
    assert curve.iterations == 60 and curve.length > before and len(curve.points) > 12
    assert np.allclose(curve.points[:, 1], 0.0, atol=1e-5)
    curve.constrain_to_sphere(3.0)
    curve.step(2)
    assert np.allclose(np.linalg.norm(curve.points, axis=1), 3.0, atol=1e-4)
    curve.clear_constraint()
    assert curve.mesh(0.05).triangle_count > 0 and proc.curve_mesh(circle, True, 0.1).triangle_count > 0

    dla = proc.Dla(planar=True, seed=3)
    dla.grow(150)
    assert len(dla.points) == 151 and dla.parents[0] == -1 and (dla.parents[1:] >= 0).all()
    assert np.allclose(dla.points[:, 1], 0.0) and dla.extent > 1 and not dla.stalled
    coral = dla.skeleton(0.05)
    assert coral.branch_count > 1 and coral.mesh().triangle_count > 0


def test_long_computations_let_other_threads_run():
    import threading

    ticks = []
    stop = threading.Event()

    def tick():
        while not stop.is_set():
            ticks.append(1)
            stop.wait(0.001)

    thread = threading.Thread(target=tick)
    thread.start()
    terrain = proc.HeightField(257, 257)
    terrain.add_noise(2, height=30, frequency=0.03)
    terrain.erode_hydraulic(droplets=150000)
    stop.set()
    thread.join()
    assert len(ticks) > 5
