# First Scene

A window, a lit scene and a camera that the mouse moves need no subclassing:

```python
--8<-- "docs/docs/python/first_scene.py"
```

`SceneWindow` stays hidden until `run()`, which draws frames until the window is closed. The left
mouse button turns the camera around its target, the right one moves it, and the middle one (or
Shift and the right one) zooms. **?** lists the
keys, and the menu button in the top-left corner (or Ctrl+M) shows the menus with the inspectors
of the scene.

## Nodes

Every object in the scene is a node. Its constructor takes the shape's own arguments first, then
keywords that all nodes have: `position`, `euler_angles` (degrees), `scale`, `material`,
`texture` and `name`. The same names are properties:

```python
sphere = ivf2.Sphere(0.5, position=(2, 0.5, 0), name="ball")
sphere.position = (2, 1, 0)
sphere.scale = 1.5
sphere.visible = False
```

Vectors are NumPy arrays when read and accept any sequence when written. Arrays read from a
property are copies: `node.position[1] = 2` changes nothing, `node.position = node.position + (0, 1, 0)` does.

The primitives are `Cube`, `Box`, `RoundedBox`, `Sphere`, `Capsule`, `Cylinder`,
`CappedCylinder`, `Cone`, `CappedCone`, `Tube`, `CappedTube`, `Disk`, `Plane`, `Dodecahedron`,
`Arrow`, `SolidLine`, `SolidPolyLine` and `Extrusion`; `TextNode` draws text, `GltfModel` loads
glTF files and `load_model()` other model formats. `CompositeNode` groups nodes, which then move
with it:

```python
group = ivf2.CompositeNode(position=(0, 1, 0))
group.add(ivf2.Cube())
group.add(ivf2.Sphere(0.3, position=(1, 0, 0)))
window.add(group)
print(len(group), group[0])  # the children
```

`window.scene` is the group at the root of the window's scene.

## Materials and lights

`Material` has the colours of the classic lighting model (`diffuse`, `specular`, `ambient`,
`shininess`, `alpha`); `PBRMaterial` is physically based (`albedo`, `metallic`, `roughness`)
and looks best with an `EnvironmentMap` as light from all directions:

```python
env = ivf2.EnvironmentMap.sky(sun_direction=(0.4, 0.6, 0.3))
gold = ivf2.PBRMaterial(albedo=(1.0, 0.8, 0.3), metallic=1.0, roughness=0.3, environment=env)
window.add(ivf2.Skybox(env))
```

Textures come from files or arrays: `ivf2.Texture("wood.png")`, `ivf2.Texture.from_array(pixels)`.

A new window has one directional light from the camera (`window.headlight`). More come from
`add_directional_light()`, `add_point_light()` and `add_spot_light()`; `cast_shadows=True` gives
shadows:

```python
window.clear_lights()
sun = window.add_directional_light(direction=(-0.4, -1, -0.3), cast_shadows=True, shadow_cascades=3)
```

Effects run after the scene is drawn, in the order added: `window.add_effect(ivf2.BloomEffect())`.
Tone mapping, exposure, gamma and FXAA are properties of the window.

## Events

The window's `on_...` methods are used as decorators, or overridden in a subclass:

```python
@window.on_update
def update(dt):             # each frame; dt in seconds
    ...

@window.on_click
def click(event):
    if event.hit:           # what is under the mouse
        print(event.hit.node.name, event.hit.position)

@window.on_key
def key(event):
    if event.key is ivf2.Key.SPACE and not event.repeat:
        cube.visible = not cube.visible
```

Others: `on_setup`, `on_resize`, `on_close`, `on_key_release`, `on_mouse_press`,
`on_mouse_release`, `on_mouse_move`, `on_mouse_drag`, `on_double_click`, `on_scroll`,
`on_enter_node`, `on_leave_node` and `on_ui`. `window.pick(x, y)` asks what is at a point without
an event.

Larger programs subclass the window and override the methods of the same names; `on_setup()`
runs once the window and its OpenGL context exist:

```python
class Viewer(ivf2.SceneWindow):
    def on_setup(self):
        self.cube = ivf2.Cube()
        self.add(self.cube)

    def on_update(self, dt):
        self.cube.euler_angles = self.cube.euler_angles + (0, 30 * dt, 0)

Viewer(1280, 800, "Viewer").run()
```

An exception in an event function is kept until the frame is over and then raised by `run()`,
with its traceback.

## Behaviours and animation

Behaviours are things a node does by itself. Some are ready (`SpinBehavior`, `PulseBehavior`,
`HoverHighlightBehavior`, `FollowSplineBehavior`); others are subclasses of `Behavior`:

```python
cube.add_behavior(ivf2.SpinBehavior(speed=60))

class Jump(ivf2.Behavior):
    def on_click(self, node, button):
        window.tween(node, "position", (0, 2, 0), 0.5, easing="bounce_out")

cube.add_behavior(Jump())
```

`window.tween(target, attribute, to, duration)` changes any numeric property over time, with an
easing curve; `window.keyframes()` goes through a list of values. Timers call functions later or
regularly:

```python
@window.every(2.0)
def blink():
    cube.visible = not cube.visible

window.after(5.0, window.close)
```

Tweens, keyframes and timers return objects with `cancel()`.

## Panels

`window.parameters()` makes a panel from a description: a range for sliders, booleans for
check boxes, colours as strings, enums for lists. The result has the current values as
attributes:

```python
p = window.parameters(speed=(0.0, 5.0, 1.0), wireframe=False, color="#ff8800")

@window.on_update
def update(dt):
    cube.euler_angles = cube.euler_angles + (0, 45 * p.speed * dt, 0)
```

For anything else, `ivf2.ui` has widgets that return the new value, called in `on_ui` each frame
(Dear ImGui's immediate mode):

```python
from ivf2 import ui

@window.on_ui
def panel():
    with ui.window("Cube"):
        cube.visible = ui.checkbox("Visible", cube.visible)
        cube.position = ui.slider("Position", cube.position, -5, 5)
        if ui.button("Reset"):
            cube.position = (0, 0, 0)
```

`window.add_shortcut_help("Esc", "Quit")` lists your own keys in the window that **?** opens.

## Next

- [NumPy](numpy.md): geometry from arrays, images of the window.
- [Examples](examples.md) in `python/examples` of the repository.
