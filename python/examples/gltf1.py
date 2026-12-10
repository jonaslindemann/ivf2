"""A glTF model lit by a sky, with shadows: python gltf1.py [model.glb]"""

import pathlib
import sys

import numpy as np

import ivf2

assets = pathlib.Path(__file__).parents[2] / "examples" / "assets"
file = sys.argv[1] if len(sys.argv) > 1 else assets / "models" / "showcase.glb"


class ModelWindow(ivf2.SceneWindow):
    def on_setup(self):
        sun = np.array([0.6, 0.55, 0.5])
        sky = ivf2.EnvironmentMap.sky(sun_direction=sun, sun_intensity=40)
        self.add(ivf2.Skybox(sky))
        self.clear_lights()
        self.add_directional_light(
            direction=-sun,
            diffuse=(2.2, 2.0, 1.8),
            ambient=(0, 0, 0),
            cast_shadows=True,
            shadow_filter="pcss",
            shadow_softness=0.01,
            shadow_normal_bias=1,
        )

        self.model = ivf2.GltfModel(file)
        for material in self.model.materials:
            material.environment = sky
            material.tone_mapping = False  # the window does it
        if self.model.animations:
            self.model.animation = 0
        self.add(self.model)

        low, high = self.model.bounding_box
        center = (low + high) / 2
        radius = np.linalg.norm(high - low) / 2
        self.add(
            ivf2.Box(
                (2 * radius, 0.02, 2 * radius),
                position=(center[0], low[1] - 0.021, center[2]),
                material=ivf2.PBRMaterial(
                    albedo=(0.55, 0.55, 0.57), roughness=0.85, environment=sky, tone_mapping=False
                ),
            )
        )

        self.tone_mapping = "aces"
        self.gamma = 2.2
        self.camera.target = center
        self.camera.position = center + np.array([0.55, 0.5, 1.0]) * radius * 1.25
        self.camera.near = radius * 0.01
        self.camera.far = radius * 50

    def on_update(self, dt):
        self.model.time += dt


ModelWindow(1280, 800, "glTF model").run()
