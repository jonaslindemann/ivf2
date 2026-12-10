"""Particles in a flow of curl noise, steered with NumPy, after the C++ example flow_field1.

Space pauses.
"""

import pathlib

import ivf2
from ivf2 import ui

assets = pathlib.Path(__file__).parents[2] / "examples" / "assets"

window = ivf2.SceneWindow(1280, 720, "Flow field")
window.camera.position = (0, 28, 8)
window.headlight = True
window.add(ivf2.Sphere(0.15, material=ivf2.Material(diffuse=(1.0, 0.5, 0.1))))

# The offset leads away from the origin of the noise, where it is weak
field = ivf2.FlowField(scale=0.25, strength=3.5, octaves=2, time_scale=0.06, offset=(31.4, 17.3, 57.1))

particles = ivf2.ParticleSystem(
    8000,
    emit_rate=400,
    lifetime=(6, 12),
    gravity=(0, 0, 0),
    initial_velocity=((-0.2, -0.1, -0.2), (0.2, 0.1, 0.2)),
    start_color=(0.2, 0.6, 1.0, 0.85),
    end_color=(0.8, 0.2, 0.9, 0.0),
    start_size=0.12,
    end_size=0.03,
    texture=ivf2.Texture(assets / "particle.jpeg"),
)
particles.emit_from_box((-8, -0.5, -8), (8, 0.5, 8))
particles.start()
window.add(particles)

flow = window.parameters(
    "Flow field",
    scale=(0.05, 2.0, field.scale),
    strength=(0.1, 10.0, field.strength),
    octaves=(1, 4, field.octaves),
    time_scale=(0.0, 0.5, field.time_scale),
    pause=False,
)


@flow.on_change
def change(name, value):
    if name != "pause":
        setattr(field, name, value)


@window.on_update
def update(dt):
    if flow.pause:
        return
    field.time += dt
    # All particles at once: they take the velocity of the field within a third of a second.
    # field.steer(particles, 3) does the same without NumPy.
    velocities = particles.velocities
    particles.velocities = velocities + (field.velocity(particles.positions) - velocities) * min(1, 3 * dt)
    particles.update(dt)


@window.on_ui
def status():
    with ui.window("Particles"):
        ui.text(f"Alive: {len(particles)} / {particles.max_particles}")
        ui.text(f"Time: {field.time:.2f} s")


@window.on_key
def key(event):
    if event.key is ivf2.Key.SPACE:
        flow.pause = not flow.pause


window.add_shortcut_help("Space", "Pause")
window.run()
