# solar_system - planets orbiting several suns

A small gravity simulation: hundreds of planets orbit two (up to eight) suns, leaving fading
trails. The simulation (`solar_system.cpp`, `planet.cpp`, `sun.cpp`) knows nothing about
graphics; it reports new and moved bodies through callbacks that the window turns into scene
updates.

**Instancing.** All planets are one `InstancedMeshNode` with a sphere as its source: a
transform (position and a radius from the mass) and a colour per planet, drawn in one call.
Moving a planet is `setInstanceTransform()`. The 4000 background stars are a second
`InstancedMeshNode` of small unlit spheres; half of them lie in a tilted band.

**Trails.** `OrbitTrails` (`orbit_trails.cpp`) holds the trails of all planets in one
`GL_LINES` mesh. Each planet keeps its last positions in a ring buffer, recorded once per
frame; the vertex colours fade from the planet's colour to black and never change, so only
the positions are updated.

**Lighting and effects.** Each sun is a bright `GlowMaterial` core inside a soft glow halo,
with a point light of the same colour (`ivf::MaxPointLights`, eight, limits the number of
suns). The planets have a `PBRMaterial` lit by those lights. The window renders HDR:
`MipBloomEffect` spreads the suns' light, and ACES tone mapping with gamma 2.2 makes the
output.

**Panel.** Pause, reset and speed; the initial conditions (planets, suns, orbit radii,
speeds, masses), applied on reset; the suns' masses while running; and the look: trails and
their length, sunlight, bloom, exposure and star brightness.

Keys: **P** pauses, **R** resets, **L** toggles the trails. The simulation advances by the
window's frame time in four substeps, and the initial conditions come from `ivf::random()`
seeded with `ivf::randomSeed()`, so `IVF2_RANDOM_SEED` and `IVF2_FIXED_TIMESTEP` make a run
repeatable.
