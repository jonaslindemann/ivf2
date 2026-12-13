"""Scattering on a procedural terrain, after the C++ example proc_scatter1.

A terrain from noise and hydraulic erosion, painted by TerrainMaterial, with rocks on the slopes,
bushes in patches and grass on meadows: four rock, three bush and two grass shapes, each an
InstancedMeshNode with thousands of copies. The panel changes the seed and the spacings.
"""

import numpy as np

import ivf2
from ivf2 import proc, ui

settings = {"seed": 4, "rock_spacing": 2.4, "bush_spacing": 3.2, "grass_spacing": 0.7, "meadows": 0.6}

window = ivf2.SceneWindow(1280, 800, "Scattering")
sun = np.array([-0.5, 0.6, 0.45]) / np.linalg.norm([-0.5, 0.6, 0.45])
environment = ivf2.EnvironmentMap.sky(sun_direction=sun)
window.add(ivf2.Skybox(environment))
window.clear_lights()
window.add_directional_light(
    direction=-sun,
    diffuse=(1.6, 1.5, 1.35),
    specular=(1.6, 1.5, 1.35),
    ambient=(0, 0, 0),
    cast_shadows=True,
    shadow_cascades=3,
    shadow_distance=80.0,
    shadow_map_size=2048,
    shadow_normal_bias=1.5,
)

ground = ivf2.MeshNode(material=proc.TerrainMaterial(5, water_level=-100.0, snow_line=100.0, rock_slope=0.35))
window.add(ground)


def shapes(meshes, albedo, roughness, vertex_colors=False):
    """One InstancedMeshNode per shape, all with one material."""
    material = ivf2.PBRMaterial(
        albedo=albedo, roughness=roughness, use_vertex_colors=vertex_colors, environment=environment
    )
    nodes = [ivf2.InstancedMeshNode(ivf2.MeshNode.from_mesh(mesh), material=material) for mesh in meshes]
    for node in nodes:
        window.add(node)
    return nodes


rocks = shapes([proc.rock(10 + k, roughness=0.5, flatness=0.5) for k in range(4)], (0.55, 0.52, 0.48), 0.85)
bushes = shapes([proc.bush(20 + k, radius=0.7) for k in range(3)], (0.24, 0.36, 0.12), 0.9)
grass = shapes([proc.grass_tuft(30 + k, blades=11, height=0.55) for k in range(2)], (1, 1, 1), 0.8, True)
for node in grass:
    node.cast_shadows = False  # thin blades: shadows would flicker
counts = [0, 0, 0]


def place(nodes, placements, color_variation):
    """Share the placements between the shapes by their random number."""
    kind = np.minimum((placements.random * len(nodes)).astype(int), len(nodes) - 1)
    for k, node in enumerate(nodes):
        node.clear_instances()
        placements[kind == k].add_to(node, color_variation)
    return len(placements)


def build():
    seed = settings["seed"]
    terrain = proc.HeightField(161, 161, 0.5)  # 80 x 80 units
    terrain.add_noise(seed, height=14.0, ridges=0.35, warp=0.4, frequency=0.025)
    terrain.erode_hydraulic(droplets=15000, seed=seed)
    ground.set_mesh(terrain.mesh())
    low, high = terrain.range
    span = high - low
    patches = proc.Noise(seed + 7)

    def bush_density(positions, normals):
        return np.clip(patches.fbm(positions[:, [0, 2]] * 0.06) * 2.0 + 0.3, 0.0, 1.0)

    def meadows(positions, normals):
        n = patches.fbm(positions[:, [0, 2]] * 0.05 + (31.0, 7.0))
        return np.clip((n - 0.4 + 0.8 * settings["meadows"]) * 5.0 + 0.5, 0.0, 1.0)

    counts[0] = place(
        rocks,
        proc.scatter(
            terrain,
            spacing=settings["rock_spacing"],
            slope_range=(0.08, 0.9),
            align_to_normal=0.6,
            tilt=15.0,
            scale=(0.25, 1.1),
            squash=0.3,
            sink=0.2,
            seed=seed + 1,
        ),
        0.15,
    )
    counts[1] = place(
        bushes,
        proc.scatter(
            terrain,
            spacing=settings["bush_spacing"],
            height_range=(low + 0.15 * span, low + 0.75 * span),
            slope_range=(0.0, 0.25),
            density=bush_density,
            scale=(0.6, 1.4),
            squash=0.25,
            sink=0.1,
            seed=seed + 2,
        ),
        0.2,
    )
    counts[2] = place(
        grass,
        proc.scatter(
            terrain,
            spacing=settings["grass_spacing"],
            height_range=(low + 0.05 * span, low + 0.85 * span),
            slope_range=(0.0, 0.3),
            density=meadows,
            align_to_normal=0.5,
            tilt=8.0,
            scale=(0.7, 1.3),
            squash=0.3,
            seed=seed + 3,
        ),
        0.25,
    )


build()
window.camera.position = (30, 16, 34)
window.camera.target = (0, 4, 0)
window.camera.far = 1000.0


@window.on_ui
def panel():
    changed = False
    with ui.window("Scattering"):
        for key, label, low, high in [
            ("seed", "Seed", 1, 50),
            ("rock_spacing", "Rock spacing", 1.0, 8.0),
            ("bush_spacing", "Bush spacing", 1.5, 10.0),
            ("grass_spacing", "Grass spacing", 0.35, 2.0),
            ("meadows", "Meadows", 0.0, 1.0),
        ]:
            value = ui.slider(label, settings[key], low, high)
            changed |= value != settings[key]
            settings[key] = value
        ui.text(f"Rocks {counts[0]}, bushes {counts[1]}, grass {counts[2]}")
        ui.text(f"{sum(counts)} copies in {len(rocks) + len(bushes) + len(grass)} draw calls")
    if changed:
        build()


window.run()
