"""Windows need OpenGL (in CI: Xvfb with llvmpipe). Each case runs in its own process, because
what matters most is how the process ends."""

import os
import pathlib
import signal
import subprocess
import sys
import textwrap

import pytest


def run(code, **env):
    result = subprocess.run(
        [sys.executable, "-X", "faulthandler", "-c", textwrap.dedent(code)],
        capture_output=True,
        text=True,
        timeout=120,
        env={**os.environ, "IVF2_HIDE_WINDOWS": "1", **env},
    )
    return result.returncode, result.stdout, result.stderr


def check(code, **env):
    returncode, out, err = run(code, **env)
    assert returncode == 0, f"exit code {returncode}\n{out}\n{err}"
    assert "nanobind: leaked" not in err, err
    return out


def test_render_to_array():
    check("""
        import ivf2, numpy as np
        window = ivf2.SceneWindow(160, 120, "test")
        window.add(ivf2.Sphere(material=ivf2.Material(diffuse=(1, 0, 0))))
        image = window.render()
        assert image.dtype == np.uint8 and image.ndim == 3 and image.shape[2] == 3
        height, width, _ = image.shape
        r, g, b = image[height // 2, width // 2].astype(int)
        assert r > g + 50 and r > b + 50, (r, g, b)
        assert window.render(ui=True).shape == image.shape
    """)


def test_text_finds_the_font_in_the_package(tmp_path):
    check(f"""
        import os
        os.chdir({str(tmp_path)!r})
        import ivf2, numpy as np
        window = ivf2.SceneWindow(160, 120, "test")
        empty = window.render()
        window.add(ivf2.TextNode("ivf2"))
        assert (window.render() != empty).any()
    """)


def test_text_before_the_first_frame():
    check("""
        import ivf2
        empty = ivf2.SceneWindow(160, 120, "a").render()
        window = ivf2.SceneWindow(160, 120, "b")
        window.add(ivf2.TextNode("ivf2"))
        assert (window.render() != empty).any()
    """)


def test_run_and_callbacks():
    out = check("""
        import ivf2
        class Window(ivf2.SceneWindow):
            frames = 0
            def on_setup(self):
                self.cube = ivf2.Cube()
                self.add(self.cube)
            def on_update(self, dt):
                assert dt >= 0
                self.frames += 1
                if self.frames == 5:
                    self.close()
        window = Window(160, 120, "test")
        window.run()
        print(window.frames)
        second = Window(160, 120, "again")
        second.run()
        print(second.frames)
    """)
    assert out.split() == ["5", "5"]


@pytest.mark.parametrize("method", ["on_setup(self)", "on_update(self, dt)"])
def test_exceptions_reach_the_caller(method):
    check(f"""
        import ivf2
        class Window(ivf2.SceneWindow):
            def {method}:
                raise KeyError("from the callback")
        for start in (lambda w: w.run(), lambda w: w.render()):
            try:
                start(Window(160, 120, "test"))
            except KeyError as error:
                assert "from the callback" in str(error)
            else:
                raise AssertionError("no exception")
    """)


def test_failed_window_is_an_exception():
    check("""
        import ivf2
        try:
            ivf2.SceneWindow(0, 0, "empty")
        except RuntimeError as error:
            assert "empty" in str(error)
        else:
            raise AssertionError("no exception")
        assert ivf2.SceneWindow(160, 120, "works").render().any()
    """)


def test_exit_with_windows_alive():
    check("""
        import ivf2
        never_drawn = ivf2.SceneWindow(160, 120, "a")
        drawn = ivf2.SceneWindow(160, 120, "b")
        node = ivf2.Cube()
        drawn.add(node)
        drawn.render()
    """)


def test_exit_with_reference_cycle():
    check("""
        import ivf2
        class Window(ivf2.SceneWindow):
            pass
        window = Window(160, 120, "cycle")
        window.me = window
        window.render()
    """)


def test_windows_are_freed():
    check("""
        import gc, weakref, ivf2
        class Window(ivf2.SceneWindow):
            pass
        window = Window(160, 120, "freed")
        window.render()
        reference = weakref.ref(window)
        del window
        gc.collect()
        assert reference() is None
    """)


def test_other_threads_run():
    check("""
        import threading, ivf2
        class Window(ivf2.SceneWindow):
            frames = 0
            def on_update(self, dt):
                self.frames += 1
                if self.frames == 30:
                    self.close()
        count = 0
        done = threading.Event()
        def work():
            global count
            while not done.is_set():
                count += 1
        thread = threading.Thread(target=work)
        thread.start()
        Window(160, 120, "threads").run()
        done.set()
        thread.join()
        assert count > 0
    """)


@pytest.mark.skipif(sys.platform == "win32", reason="no SIGINT to a single process on Windows")
def test_ctrl_c():
    returncode, _, err = run("""
        import os, signal, ivf2
        class Window(ivf2.SceneWindow):
            frames = 0
            def on_update(self, dt):
                self.frames += 1
                if self.frames == 3:
                    os.kill(os.getpid(), signal.SIGINT)
        Window(160, 120, "ctrl-c").run()
    """)
    assert "KeyboardInterrupt" in err
    assert returncode in (-signal.SIGINT, 130, 1), err


def test_ctrl_c_flag():
    check("""
        import signal, ivf2
        class Window(ivf2.SceneWindow):
            def on_update(self, dt):
                signal.raise_signal(signal.SIGINT)
        try:
            Window(160, 120, "ctrl-c").run()
        except KeyboardInterrupt:
            pass
        else:
            raise AssertionError("not interrupted")
    """)


# --- What needs OpenGL: lights, textures, effects, models -----------------------------------------


def test_lights_and_camera():
    check("""
        import ivf2, numpy as np
        window = ivf2.SceneWindow(160, 120, "lights")
        window.add(ivf2.Sphere())
        assert len(window.lights) == 1
        assert window.lights[0] is window.lights[0]
        window.clear_lights()
        assert window.lights == []
        dark = window.render()[60, 80].max()
        light = window.add_point_light(position=(0, 0, 5), diffuse=(0, 1, 0), specular=(0, 0, 0))
        green = window.render()[60, 80]
        assert green[1] > 100 and green[0] < 60, green
        light.enabled = False
        assert window.render()[60, 80].max() == dark
        sun = window.add_directional_light(direction=(0, -1, 0), cast_shadows=True, shadow_filter="pcf")
        assert window.shadows and sun.shadow_filter is ivf2.ShadowFilter.PCF
        spot = window.add_spot_light(position=(0, 5, 0), direction=(0, -1, 0), inner_cutoff=10, outer_cutoff=20)
        assert (spot.inner_cutoff, spot.outer_cutoff) == (10, 20)
        np.testing.assert_allclose(spot.attenuation, [1, 0, 0])
        assert len(window.lights) == 3
        window.render()
        window.camera.position = (0, 0, 4)
        near = window.render()
        np.testing.assert_allclose(window.camera.position, [0, 0, 4], atol=1e-5)
        window.camera.position = (0, 0, 40)
        assert (window.render() != near).any()
        window.zoom_to_extent()
        assert window.camera.position[2] < 10
        assert window.shadow_bounds is None
        window.shadow_bounds = ((-5, -1, -5), (5, 4, 5))
        np.testing.assert_allclose(window.shadow_bounds, [[-5, -1, -5], [5, 4, 5]])
        window.render()
        try:
            window.shadow_bounds = ((0, 0, 0), (1, 0, 1))
        except ValueError:
            pass
        else:
            raise AssertionError("no ValueError")
        window.shadow_bounds = None
        assert window.shadow_bounds is None
    """)


def test_textures():
    check("""
        import ivf2, numpy as np, pathlib, tempfile
        window = ivf2.SceneWindow(160, 120, "textures")
        window.clear_lights()
        window.add_directional_light(direction=(0, 0, -1), ambient=(1, 1, 1), specular=(0, 0, 0))
        blue = np.zeros((4, 4, 3), np.uint8)
        blue[..., 2] = 255
        texture = ivf2.Texture.from_array(blue, filter="nearest", wrap="clamp")
        box = ivf2.Box(texture=texture, material=ivf2.Material())
        window.add(box)
        r, g, b = window.render()[60, 80].astype(int)
        assert b > 100 and r < 20, (r, g, b)
        texture.update(blue[..., ::-1])
        r, g, b = window.render()[60, 80].astype(int)
        assert r > 100 and b < 20, (r, g, b)
        box.texture = None
        r, g, b = window.render()[60, 80].astype(int)
        assert min(r, g, b) > 100, (r, g, b)
        for wrong in (blue.astype(float), np.zeros((2, 2, 2), np.uint8)):
            try:
                ivf2.Texture.from_array(wrong)
            except (TypeError, ValueError):
                pass
            else:
                raise AssertionError("accepted")
        for error in (ivf2.Error, FileNotFoundError):
            try:
                ivf2.Texture("missing.png")
            except error as e:
                assert "missing.png" in str(e) and e.code == "FILE_NOT_FOUND"
        broken = pathlib.Path(tempfile.mkdtemp()) / "broken.png"
        broken.write_bytes(b"no image")
        try:
            ivf2.Texture(broken)
        except ivf2.Error as e:
            assert e.code == "UNSUPPORTED_FORMAT" and not isinstance(e, FileNotFoundError)
    """)


def test_effects_and_output():
    check("""
        import ivf2
        window = ivf2.SceneWindow(160, 120, "effects")
        window.add(ivf2.Sphere())
        plain = window.render()
        tint = ivf2.TintEffect(tint_color=(1, 0, 0), tint_strength=1)
        window.add_effect(tint)
        assert window.effects == [tint] and tint.enabled
        tinted = window.render()
        r, g, b = tinted[60, 80].astype(int)
        assert r > g + 50, (r, g, b)
        tint.enabled = False
        assert (window.render()[60, 80].astype(int) - plain[60, 80]).max() < 5
        window.clear_effects()
        for cls in vars(ivf2).values():
            if isinstance(cls, type) and issubclass(cls, ivf2.Effect) and cls is not ivf2.Effect:
                window.add_effect(cls())
        window.render()
        window.clear_effects()
        window.tone_mapping = "aces"
        assert window.tone_mapping is ivf2.ToneMapping.ACES
        window.exposure, window.gamma, window.fxaa, window.msaa_samples = 1.5, 2.2, True, 0
        window.clear_color = (0, 0, 1)
        assert window.render()[2, 2, 2] > 100
    """)


def test_environment_and_gltf():
    check("""
        import ivf2, numpy as np, pathlib
        window = ivf2.SceneWindow(160, 120, "environment")
        sky = ivf2.EnvironmentMap.sky(sun_intensity=20)
        ivf2.EnvironmentMap.from_array(np.ones((16, 32, 3)))
        window.add(ivf2.Skybox(sky))
        material = ivf2.PBRMaterial(environment=sky, metallic=1, roughness=0.2)
        assert material.environment is sky
        window.add(ivf2.Sphere(material=material))
        assert window.render()[60, 80].max() > 50
    """)


def test_instances_and_vertex_colors():
    check("""
        import ivf2, numpy as np
        window = ivf2.SceneWindow(160, 120, "instances")
        empty = window.render()
        copies = ivf2.InstancedMeshNode(ivf2.Cube(), material=ivf2.Material())
        copies.set_instances([(x, 0, 0) for x in range(-2, 3)], scales=0.5)
        window.add(copies)
        assert (window.render() != empty).any()
        window.remove(copies)
        quad = ivf2.MeshNode.from_arrays(
            [(-9, -9, 0), (9, -9, 0), (9, 9, 0), (-9, 9, 0)], [(0, 1, 2), (0, 2, 3)], colors=[(0, 1, 0)] * 4)
        window.add(quad)
        r, g, b = window.render()[60, 80].astype(int)
        assert g > r + 50, (r, g, b)
        quad.update_vertices(colors=[(1, 0, 0)] * 4)
        r, g, b = window.render()[60, 80].astype(int)
        assert r > g + 50, (r, g, b)
    """)


def test_objects_outlive_their_window():
    check("""
        import gc, ivf2, numpy as np
        first = ivf2.SceneWindow(160, 120, "first")
        camera, light = first.camera, first.add_point_light(cast_shadows=True)
        texture = ivf2.Texture.from_array(np.zeros((2, 2, 3), np.uint8))
        sky = ivf2.EnvironmentMap.sky()
        box = ivf2.Skybox(sky)
        effect = ivf2.BloomEffect()
        copies = ivf2.InstancedMeshNode(ivf2.Cube())
        copies.add_instance((0, 0, 0))
        first.add(box); first.add(copies); first.add_effect(effect)
        first.render()
        second = ivf2.SceneWindow(160, 120, "second")
        second.add(copies)
        before = second.render()
        del first
        camera.position = (1, 2, 3)  # the camera keeps its window
        del camera, texture, sky, box, effect
        gc.collect()
        light.diffuse_color = (1, 0, 0)
        assert (second.render() == before).all()
    """)


def test_closed_window():
    check("""
        import ivf2
        class Window(ivf2.SceneWindow):
            def on_update(self, dt):
                self.close()
        window = Window(160, 120, "closed")
        camera = window.camera
        window.run()
        for use in (lambda: window.lights, lambda: camera.position, lambda: window.run(),
                    lambda: window.add_effect(ivf2.BlurEffect()), lambda: ivf2.EnvironmentMap.sky()):
            try:
                use()
            except RuntimeError as e:
                assert "closed" in str(e) or "SceneWindow" in str(e), e
            else:
                raise AssertionError("no exception")
    """)


def test_shader_material_and_logging():
    check("""
        import logging, ivf2
        records = []
        handler = logging.Handler()
        handler.emit = records.append
        logging.getLogger("ivf2").addHandler(handler)
        window = ivf2.SceneWindow(160, 120, "shader")
        vertex = '''#version 330 core
            layout (location = 0) in vec3 aPos;
            uniform mat4 model;
            layout(std140) uniform IvfCamera { mat4 view; mat4 projection; mat4 viewProjection; vec4 viewPos; };
            void main() { gl_Position = viewProjection * model * vec4(aPos, 1.0); }'''
        fragment = '''#version 330 core
            out vec4 fragColor;
            uniform vec3 tint;
            void main() { fragColor = vec4(tint, 1.0); }'''
        material = ivf2.ShaderMaterial(vertex, fragment)
        material.set_uniform("tint", (0.0, 1.0, 0.0))
        window.add(ivf2.Sphere(material=material))
        assert window.render()[60, 80].tolist() == [0, 255, 0]
        assert not [r for r in records if r.levelno >= logging.WARNING], records
        try:
            ivf2.ShaderMaterial(vertex, "nonsense")
        except ivf2.Error as e:
            assert e.code == "COMPILE_FAILED"
        else:
            raise AssertionError("compiled")
        assert [r for r in records if r.levelno == logging.ERROR]
    """)


# --- Events and picking ---------------------------------------------------------------------------


def test_decorators_and_overrides():
    check("""
        import ivf2
        calls = []
        class Window(ivf2.SceneWindow):
            def on_setup(self):
                super().on_setup()
                calls.append("setup")
            def on_key(self, event):
                super().on_key(event)
                calls.append(("method", event.key.name))
        window = Window(160, 120, "events")

        @window.on_update
        def update(dt):
            calls.append("update")
            if calls.count("update") == 3:
                window.close()
        assert callable(update) and update.__name__ == "update"  # the function is kept

        @window.on_update
        def second(dt):
            calls.append("second")

        @window.on_resize
        def resize(width, height):
            calls.append((width, height))

        @window.on_close
        def closed():
            calls.append("close")

        window._key(ivf2.Key.K)
        window.run()
        assert calls == [("method", "K"), "setup", (160, 120), *["update", "second"] * 2, "update", "close",
                         "second"], calls
    """)


def test_keys():
    check("""
        import ivf2
        window = ivf2.SceneWindow(160, 120, "keys")
        seen = []
        window.on_key(lambda event: seen.append(event))
        window.on_key_release(lambda event: seen.append(event.key))
        window._key(ivf2.Key.UP, 0)  # pressed elsewhere
        window._key(ivf2.Key.UP, 1, 0x01 | 0x02)
        window._key(ivf2.Key.UP, 2)
        window._key(ivf2.Key.UP, 0)
        press, repeat, release = seen
        assert press.key is ivf2.Key.UP and release is ivf2.Key.UP
        assert (press.shift, press.control, press.alt, press.super) == (True, True, False, False)
        assert repeat.repeat and not press.repeat
        assert "UP" in repr(press)
        assert ivf2.Key.DIGIT_7.value == ord("7") and ivf2.Key.Z.value == ord("Z") and ivf2.Key.F12.value == 301
    """)


def test_mouse():
    check("""
        import ivf2
        window = ivf2.SceneWindow(160, 120, "mouse")
        seen = []
        for name in ("mouse_press", "mouse_release", "mouse_move", "mouse_drag", "click", "double_click", "scroll"):
            getattr(window, "on_" + name)(lambda event, name=name: seen.append((name, event)))
        names = lambda: [name for name, _ in seen]
        left = ivf2.MouseButton.LEFT

        window._mouse_move(80, 60)
        move = seen[0][1]
        assert names() == ["mouse_move"] and (move.x, move.y) == (80, 60) and move.button is None
        assert window.mouse_position == (80, 60)

        # A click: as good as no movement
        seen.clear()
        window._mouse_button(left, 1, 0x02)
        window._mouse_move(81, 61)
        window._mouse_button(left, 0)
        assert names() == ["mouse_press", "mouse_move", "mouse_drag", "mouse_release", "click"], names()
        assert seen[0][1].button is left and seen[0][1].control
        assert (seen[2][1].dx, seen[2][1].dy, seen[2][1].button) == (1, 1, left)

        # The second one soon after it
        seen.clear()
        window._mouse_button(left, 1)
        window._mouse_button(left, 0)
        assert names() == ["mouse_press", "double_click", "mouse_release", "click"], names()

        # Dragging is no click, even back to the start
        seen.clear()
        window._mouse_button(ivf2.MouseButton.RIGHT, 1)
        window._mouse_move(120, 60)
        window._mouse_move(81, 61)
        window._mouse_button(ivf2.MouseButton.RIGHT, 0)
        assert "click" not in names() and names().count("mouse_drag") == 2

        seen.clear()
        window._scroll(0, -1)
        assert names() == ["scroll"] and seen[0][1].dy == -1
        window._mouse_move(500, 60)
        assert window.mouse_position is None
    """)


def test_picking():
    check("""
        import ivf2, numpy as np
        window = ivf2.SceneWindow(160, 120, "picking")
        window.axis_visible = window.grid_visible = True
        assert window.pick(80, 60) is None
        front = ivf2.Box((0.5, 0.5, 0.5), name="front", position=(0, 0, 2))
        back = ivf2.Box((1, 1, 0.5))
        group = ivf2.CompositeNode()
        group.add(front)
        window.add(group)
        window.add(back)
        window.camera.position = (0, 0, 10)
        window.camera.target = (0, 0, 0)
        hit = window.pick(80, 60)
        assert hit.node is front and hit.exact and hit.triangle is not None
        np.testing.assert_allclose(hit.position, (0, 0, 2.5), atol=1e-3)
        np.testing.assert_allclose(hit.normal, (0, 0, 1), atol=1e-5)
        assert abs(hit.distance - (7.5 - window.camera.near)) < 1e-3 and "Box" in repr(hit)
        assert window.pick(80, 60, skip=front).node is back
        assert window.pick(80, 60, skip=group).node is back
        assert window.pick(80, 60, skip=[group, back]) is None
        assert window.pick(80, 60, max_distance=1) is None
        assert window.pick(1, 1) is None
        window.render()
        front.position = (50, 0, 0)  # not drawn there yet
        assert window.pick(80, 60).node is back

        clicked = []
        window.on_click(lambda event: clicked.append(event))
        window._mouse_move(80, 60)
        window._mouse_button(ivf2.MouseButton.LEFT, 1)
        window._mouse_button(ivf2.MouseButton.LEFT, 0)
        event, = clicked
        assert event.hit.node is back and event.hit.node is back
    """)


@pytest.mark.parametrize("style", ["decorator", "override"])
def test_hover(style):
    check(f"""
        import gc, ivf2
        events = []
        if {style!r} == "override":
            class Window(ivf2.SceneWindow):
                def on_enter_node(self, node):
                    events.append(("enter", node.name))
                def on_leave_node(self, node):
                    events.append(("leave", node.name))
            window = Window(160, 120, "hover")
        else:
            window = ivf2.SceneWindow(160, 120, "hover")
            window.on_enter_node(lambda node: events.append(("enter", node.name)))
            window.on_leave_node(lambda node: events.append(("leave", node.name)))
        window.add(ivf2.Cube(name="cube"))
        window.render()
        window._mouse_move(80, 60)
        window.render()
        assert events == [("enter", "cube")], events
        window.scene.clear()  # freed while the mouse is over it
        gc.collect()
        window.add(ivf2.Sphere(name="sphere"))
        window._mouse_move(81, 60)
        window.render()
        assert events[1:] == [("leave", "cube"), ("enter", "sphere")], events
        window._mouse_move(1, 1)
        window.render()
        assert events[-1] == ("leave", "sphere"), events
    """)


def test_exceptions_in_events():
    check("""
        import ivf2
        window = ivf2.SceneWindow(160, 120, "errors")
        calls = []

        @window.on_key
        def fail(event):
            raise KeyError("from on_key")

        @window.on_key
        def after(event):
            calls.append(event)

        for _ in range(2):  # the window goes on working
            try:
                window._key(ivf2.Key.K)
            except KeyError as error:
                assert "from on_key" in str(error)
            else:
                raise AssertionError("no exception")
        assert calls == []

        @window.on_close
        def closing():
            raise ValueError("from on_close")
        try:
            window.close()
        except ValueError:
            pass
        else:
            raise AssertionError("no exception")
    """)


def test_changes_in_callbacks():
    check("""
        import ivf2
        window = ivf2.SceneWindow(160, 120, "first")
        cubes = [ivf2.Cube() for _ in range(3)]
        for cube in cubes:
            window.add(cube)
        frames = []
        others = []

        @window.on_update
        def update(dt):
            frames.append(dt)
            if cubes:
                window.remove(cubes.pop())
            if len(frames) == 2:  # a second window, opened and drawn while the first draws a frame
                other = ivf2.SceneWindow(100, 100, "second")
                other.add(ivf2.Sphere())
                assert other.render().any()
                other.on_update(lambda dt: others.append(dt))
                other.show()
                others.append(other)
            if len(frames) == 4:
                try:
                    window.run()
                except RuntimeError as error:
                    assert "running" in str(error)
                else:
                    raise AssertionError("ran twice")
                window.close()
            window.on_key(lambda event: None)

        @window.on_close
        def close():
            others[0].close()

        window.run()
        assert len(frames) == 4 and len(others) >= 3, (frames, others)

        # A closed window goes at once, the other one stays
        first, second = ivf2.SceneWindow(100, 100, "first"), ivf2.SceneWindow(100, 100, "second")
        first.on_update(lambda dt: first.close())
        frames.clear()

        @second.on_update
        def still_open(dt):
            frames.append(dt)
            if len(frames) == 3:
                try:
                    first.lights
                except RuntimeError as error:
                    assert "closed" in str(error)
                else:
                    raise AssertionError("still there")
                second.close()
        first.show()
        second.run()
        assert len(frames) == 3
    """)


def test_closed_windows_are_freed():
    check("""
        import gc, weakref, ivf2
        references = []
        def use():
            window = ivf2.SceneWindow(160, 120, "freed")
            node = ivf2.Cube()
            window.add(node)
            events = []

            @window.on_update
            def update(dt):
                window.close()
            window.on_mouse_move(events.append)
            window._mouse_move(80, 60)
            references.extend([weakref.ref(window), weakref.ref(update)])
            window.run()
            return events[0]
        event = use()
        gc.collect()
        assert [reference() for reference in references] == [None, None]
        try:
            event.hit
        except RuntimeError as error:
            assert "gone" in str(error)

        # Also without being run: the cycle window, function, window is seen by the collector
        window = ivf2.SceneWindow(160, 120, "cycle")
        window.on_click(lambda event, window=window: window.close())
        reference = weakref.ref(window)
        del window
        gc.collect()
        assert reference() is None
    """)


def test_show():
    check(
        """
        import ivf2
        ivf2.show(ivf2.Cube(), ivf2.Sphere(position=(3, 0, 0)), title="shown", width=160, height=120)
        assert "show" in ivf2.__all__
        """,
        IVF2_EXIT_AFTER_FRAMES="3",
    )


def test_behaviors():
    check("""
        import ivf2
        window = ivf2.SceneWindow(160, 120, "test")
        calls = []
        class Recorder(ivf2.Behavior):
            def __init__(self, name):
                super().__init__()
                self.name = name
            def on_start(self, node): calls.append((self.name, "start", node))
            def on_update(self, node, dt): calls.append((self.name, "update", dt >= 0))
            def on_mouse_enter(self, node): calls.append((self.name, "enter", node))
            def on_mouse_leave(self, node): calls.append((self.name, "leave", node))
            def on_click(self, node, button): calls.append((self.name, "click", button))
        group, cube = ivf2.CompositeNode(), ivf2.Cube()
        group.add(cube)
        window.add(group)
        cube.add_behavior(Recorder("cube"))
        group.add_behavior(Recorder("group"))
        turned = []
        cube.add_behavior(lambda node, dt: turned.append(node))
        window.render()
        assert calls == [("group", "start", group), ("group", "update", True),
                         ("cube", "start", cube), ("cube", "update", True)], calls
        assert turned == [cube]

        def events():
            found = [c for c in calls if c[1] != "update"]
            calls.clear()
            return found
        events()
        left = ivf2.MouseButton.LEFT
        window._mouse_move(80, 60)
        window.render()
        assert events() == [("group", "enter", group), ("cube", "enter", cube)]
        window._mouse_button(left, 1)
        assert events() == []  # a click is a press and a release
        window._mouse_button(left, 0)
        assert events() == [("cube", "click", left), ("group", "click", left)]
        window._mouse_move(1, 1)
        window.render()
        assert {(name, what) for name, what, _ in events()} == {("cube", "leave"), ("group", "leave")}
    """)


def test_behaviors_that_change_things():
    check("""
        import gc, weakref, ivf2
        window = ivf2.SceneWindow(160, 120, "test")
        other = ivf2.SceneWindow(80, 60, "other")
        before = len(window.scene)
        class Once(ivf2.Behavior):
            def on_update(self, node, dt):
                node.remove_behavior(self)
                window.remove(node)
                other.render()  # makes another window current
        cubes = [ivf2.Cube() for _ in range(3)]
        for cube in cubes:
            cube.add_behavior(Once())
            window.add(cube)
        for _ in range(4):
            window.render()
        assert len(window.scene) == before and all(cube.behaviors == [] for cube in cubes)

        # An exception ends the frame and comes out of render()
        def broken(node, dt):
            raise KeyError("behavior")
        cubes[0].add_behavior(broken)
        window.add(cubes[0])
        try:
            window.render()
        except KeyError as error:
            assert "behavior" in str(error)
        else:
            raise AssertionError("no exception")
        cubes[0].clear_behaviors()
        window.render()

        # Closing the window ends the cycle window -> node -> behavior -> window
        class Holder(ivf2.Behavior):
            def __init__(self, window):
                super().__init__()
                self.window = window
        held = ivf2.SceneWindow(80, 60, "held")
        cube = ivf2.Cube()
        cube.add_behavior(Holder(held))
        cube.add_behavior(ivf2.SpinBehavior())
        held.add(cube)
        held.on_update(lambda dt: held.close())
        gone = weakref.ref(held)
        held.run()
        assert [type(b) for b in cube.behaviors] == [ivf2.SpinBehavior]
        del held
        gc.collect()
        assert gone() is None

        # At exit nothing leaks, in a scene or not
        loose = ivf2.Cube()
        loose.add_behavior(Holder(window))
        inside = ivf2.Cube()
        inside.add_behavior(lambda node, dt: inside)
        window.add(inside)
    """)


def test_timers_and_tweens_of_a_window():
    check(
        """
        import gc, weakref, ivf2
        window = ivf2.SceneWindow(160, 120, "test")
        cube = ivf2.Cube()
        window.add(cube)
        order = []
        @window.on_update
        def update(dt):
            order.append("update")
        @window.after(0.15)
        def later():
            order.append("later")
        ticks = []
        timer = window.every(0.1, lambda: ticks.append(1))
        window.tween(cube, "position", (1, 0, 0), 0.4, easing="linear", on_complete=window.close)
        window.tween(window.camera, "position", (0, 0, 20), 0.2)
        window.tween(window.camera, "position", (0, 5, 9), 0.2)
        window.run()
        assert cube.position[0] == 1
        assert order.count("later") == 1 and order[0] == "update"
        assert len(ticks) >= 3, ticks

        window = ivf2.SceneWindow(160, 120, "garbage")
        window.every(1, lambda: window)
        window.tween(window.camera, "position", (0, 0, 20), 0.2)
        gone = weakref.ref(window)
        del window
        gc.collect()
        """,
        IVF2_FIXED_TIMESTEP="0.1",
    )


def test_ui_widgets():
    check("""
        import ivf2
        from ivf2 import ui
        window = ivf2.SceneWindow(640, 480, "test")
        values = dict(check=False, slider=0.0, whole=1, row=(0.0, 0.0), combo="a", radio=ivf2.Easing.LINEAR,
                      color=(0.0, 0.0, 0.0), text="Grüße")
        boxes, changes, pressed = {}, [], []
        def note(name):
            boxes[name] = ui._item_box()
            if ui.changed():
                changes.append(name)
        ui._item_box = ivf2._ivf2.ui._item_box
        @window.on_ui
        def panel():
            with ui.window("Widgets") as block:
                assert block.open or not boxes
                if ui.button("Press"):
                    pressed.append(1)
                note("button")
                ui.tooltip("Explained")
                for name, widget in (
                    ("check", lambda v: ui.checkbox("Check", v)),
                    ("slider", lambda v: ui.slider("Slider", v, 0.0, 10.0)),
                    ("whole", lambda v: ui.slider("Whole", v, 0, 10)),
                    ("row", lambda v: ui.slider("Row", v, -1, 1)),
                    ("combo", lambda v: ui.combo("Combo", v, ["a", "b"])),
                    ("radio", lambda v: ui.radio("Radio", v, [ivf2.Easing.LINEAR, ivf2.Easing.STEP])),
                    ("color", lambda v: ui.color("Color", v)),
                    ("text", lambda v: ui.text_input("Text", v, hint="type")),
                ):
                    values[name] = widget(values[name])
                    note(name)
                ui.text("Some text", color=(1, 0, 0))
                ui.text(3.5, wrap=True)
                ui.separator("Title")
                ui.separator()
                ui.same_line()
                ui.progress(0.5, "half")
                ui.plot_lines("Curve", [0, 1, 4, 9])
                with ui.disabled(), ui.group("again"):
                    ui.button("Press")
                if ui.section("More", open=True):
                    ui.number("Number", 3)
                    ui.number("Numbers", (1.5, 2.5, 3.5), step=0.1, minimum=0)
                assert ui.frame_rate() >= 0
        for _ in range(5):
            window.render(ui=True)
        assert not changes
        def click(name, where=0.5):
            x0, y0, x1, y1 = boxes[name]
            x, y = x0 + where * (x1 - x0), (y0 + y1) / 2
            for down in (False, True, False):
                window._ui_mouse(x, y, down)
                window.render(ui=True)
        click("button")
        assert pressed == [1] and changes == ["button"], (pressed, changes)
        changes.clear()
        click("check", 0.1)
        assert values["check"] is True and changes == ["check"]
        click("slider", 0.35)
        assert 3 < values["slider"] < 8, values
        click("whole", 0.35)
        assert type(values["whole"]) is int and 3 <= values["whole"] <= 8, values
        click("row", 0.05)
        assert type(values["row"]) is tuple and values["row"][0] != 0 and values["row"][1] == 0, values
        assert values["radio"] is ivf2.Easing.LINEAR and values["color"] == (0.0, 0.0, 0.0)
    """)


def test_panels_are_stacked_and_closed():
    check("""
        import ivf2
        from ivf2 import ui
        window = ivf2.SceneWindow(640, 480, "test")
        places, boxes = {}, {}
        @window.on_ui
        def panels():
            for title, lines in (("One", 5), ("Two", 1)):
                with ui.window(title):
                    for i in range(lines):
                        ui.text(i)
                    places[title] = ivf2._ivf2.ui._item_box()
            for place in ui.Placement:
                with ui.window(f"At {place.name}", placement=place, size=(100, 50), title_bar=False):
                    pass
        for _ in range(6):
            window.render(ui=True)
        assert places["Two"][1] > places["One"][3], places

        # Not left open after an exception, or without "with"
        failing = True
        @window.on_ui
        def broken():
            if failing:
                ui.window("Open").__enter__()
                with ui.window("Broken"), ui.group(1):
                    raise KeyError("in a panel")
        for _ in range(2):
            try:
                window.render(ui=True)
            except KeyError:
                pass
            else:
                raise AssertionError("no exception")
        failing = False
        window.render(ui=True)

        @window.on_ui
        def outside():
            ui.text("in no panel")
        try:
            window.render()
        except RuntimeError as error:
            assert "ui.window" in str(error)
        else:
            raise AssertionError("no exception")
    """)


def test_on_ui_draws_another_window():
    check("""
        import ivf2
        from ivf2 import ui
        window, other = ivf2.SceneWindow(320, 240, "a"), ivf2.SceneWindow(160, 120, "b")
        @other.on_ui
        def small():
            with ui.window("Small"):
                ui.text("b")
        @window.on_ui
        def panel():
            with ui.window("Panel"):
                ui.text("a")
                other.render(ui=True)
                ui.text("a")
        empty = ivf2.SceneWindow(320, 240, "c").render(ui=True)
        for _ in range(4):
            image = window.render(ui=True)
        assert (image != empty).any()
    """)


def test_parameters():
    check("""
        import ivf2
        window = ivf2.SceneWindow(320, 240, "test")
        pressed = []
        class Window(ivf2.SceneWindow):
            def on_ui(self):  # overriding it does not turn parameters() off
                pressed.append("ui")
        window = Window(320, 240, "test")
        p = window.parameters(
            "Settings", speed=(0.0, 5.0, 1.0), count=(1, 10, 3), wireframe=False, color="#ff8000", mode=["a", "b"],
            easing=ivf2.Easing.LINEAR, size=2.5, label="text", reset=lambda: pressed.append("reset"))
        assert (p.speed, p.count, p.wireframe, p.mode, p.size, p.label) == (1.0, 3, False, "a", 2.5, "text")
        assert p.color == (1.0, 128 / 255, 0.0) and p.easing is ivf2.Easing.LINEAR
        for _ in range(4):
            window.render(ui=True)
        assert "ui" in pressed and "reset" not in pressed
        p.speed = 2.0
        p.color = "#000000"
        assert p.speed == 2.0 and p.color == (0.0, 0.0, 0.0)
        window.render(ui=True)
        assert "speed=2.0" in repr(p) and "speed" in dir(p)

        changes = []
        @p.on_change
        def changed(name, value):
            changes.append((name, value))
        # The check box is somewhere on the left of the panel
        for y in range(60, 235, 3):
            for down in (False, True, False):
                window._ui_mouse(30, y, down)
                window.render(ui=True)
            if any(name == "wireframe" for name, _ in changes):
                break
        assert ("wireframe", True) in changes and p.wireframe is True, changes

        for wrong in (dict(x=(0, 1)), dict(x=(0, 1, 2)), dict(x=[]), dict(on_change=1), dict(x=None)):
            try:
                window.parameters(**wrong)
            except (TypeError, ValueError):
                pass
            else:
                raise AssertionError(wrong)
        for change in (lambda: p.nothing, lambda: setattr(p, "nothing", 1)):
            try:
                change()
            except AttributeError:
                pass
            else:
                raise AssertionError("no exception")
        window.add_shortcut_help("Space", "Pause")
    """)


def test_no_settings_file(tmp_path):
    check(f"""
        import os
        os.chdir({str(tmp_path)!r})
        import ivf2
        window = ivf2.SceneWindow(160, 120, "test")
        window.parameters(speed=1.0)
        for _ in range(3):
            window.render()
    """)
    assert not list(tmp_path.iterdir())


def test_views_of_data():
    check("""
        import ivf2, numpy as np
        from ivf2 import vis
        window = ivf2.SceneWindow(160, 120, "test")
        empty = window.render()
        grid = vis.UniformGrid((16, 16, 16), bounds=((-1, -1, -1), (1, 1, 1)))
        grid["r"] = lambda p: np.linalg.norm(p, axis=1)
        grid["v"] = lambda p: np.column_stack([p[:, 1], -p[:, 0], 0 * p[:, 2]])
        window.camera.position = (0, 0, 4)
        window.camera.target = (0, 0, 0)
        colors = vis.Colormap("viridis", range=(0, 1.5))
        for view in (
            vis.PointCloud(grid.positions.reshape(-1, 3), scalars=grid["r"].ravel(), colormap=colors),
            vis.Isosurface(grid, 0.8, scalars="r", color_by="r", colormap=colors),
            vis.SlicePlane(grid, scalars="r", colormap=colors, contours=4),
            vis.Volume(grid, scalars="r", colormap=colors),
            vis.Glyphs(grid, colormap=colors),
            vis.Streamlines(grid, [(0.5, 0, 0), (0.8, 0, 0)], colormap=colors),
            vis.Axes3D(grid),
            vis.ColorBar(colors),
        ):
            window.add(view)
            image = window.render()
            assert (image != empty).any(), view
            if not isinstance(view, vis.Axes3D):  # follows its colormap
                colors.reversed = True
                assert (window.render() != image).any(), view
                colors.reversed = False
            window.remove(view)
        assert (window.render() == empty).all()
    """)


def test_changed_data_is_drawn():
    check("""
        import ivf2, numpy as np
        from ivf2 import vis
        window = ivf2.SceneWindow(160, 120, "test")
        window.camera.position = (0, 0, 30)
        window.camera.target = (0, 0, 0)
        z, y, x = np.mgrid[-8:8, -8:8, -8:8].astype(float)
        grid = vis.UniformGrid.from_array(x, "t", origin=(-8, -8, -8))
        colors = vis.Colormap(range=(-8, 8))
        for view in (vis.SlicePlane(grid, colormap=colors), vis.Volume(grid, colormap=colors)):
            grid["t"] = x
            view.update()
            window.add(view)
            before = window.render()
            grid["t"] = y
            view.update()
            assert (window.render() != before).any(), view
            window.remove(view)
    """)


def test_picking_a_point():
    check("""
        import ivf2
        from ivf2 import vis
        window = ivf2.SceneWindow(160, 120, "test")
        cloud = vis.PointCloud([(-1, 0, 0), (0, 0, 0), (1, 0, 0)], point_size=0.5)
        window.add(cloud)
        window.camera.position = (0, 0, 5)
        window.camera.target = (0, 0, 0)
        window.render()
        hit = window.pick(80, 60)
        assert hit.node is cloud and hit.point == 1, hit
        window.add(ivf2.Cube())
        window.render()
        assert window.pick(80, 60).point is None
    """)


def test_attach_and_drag_with_the_mouse():
    check("""
        import ivf2
        from ivf2 import physics
        window = ivf2.SceneWindow(320, 240, "physics")
        world = physics.World()
        ground = ivf2.Box((5, 0.1, 5), position=(0, -0.1, 0))
        cube = ivf2.Cube(position=(0, 0.5, 0))
        window.add(ground)
        window.add(cube)
        world.add(ground, type="static")
        body = world.add(cube)
        window.camera.position = (0, 2, 6)
        window.camera.target = (0, 0.5, 0)
        drag = world.attach(window, debug=True)
        window.time_step = 1 / 30
        window.render()
        window.render()
        assert world.step_count == 16, world.step_count  # 1/30 s: 8 steps a frame
        left = ivf2.MouseButton.LEFT
        window._mouse_move(160, 120)
        window._mouse_button(left, 1)
        assert drag.dragging and drag.body == body and window.camera.blocked
        window._mouse_move(160, 40)
        for _ in range(20):
            window.render()
        assert body.position[1] > 1, body.position
        window._mouse_button(left, 0)
        assert not drag.dragging and not window.camera.blocked
        window._mouse_move(10, 10)
        window._mouse_button(left, 1)  # nothing there: the camera turns
        assert not drag.dragging and not window.camera.blocked
        window._mouse_button(left, 0)
        origin, direction = window.camera_ray(160, 120)
        assert abs(sum(d * d for d in direction) - 1) < 1e-5
    """)


EXAMPLES = pathlib.Path(__file__).parents[1] / "examples"


@pytest.mark.parametrize("example", sorted(p.name for p in EXAMPLES.glob("*.py")))
def test_examples(example, tmp_path):
    image = tmp_path / "image.png"
    environment = {
        **os.environ,
        "IVF2_HIDE_WINDOWS": "1",
        "IVF2_EXIT_AFTER_FRAMES": "5",
        "IVF2_FIXED_TIMESTEP": "0.1",
        "IVF2_SCREENSHOT": str(image),
    }
    if "IVF2_EXAMPLE_IMAGES" in os.environ:
        environment["IVF2_SCREENSHOT"] = str(pathlib.Path(os.environ["IVF2_EXAMPLE_IMAGES"]) / f"{example}.png")
    result = subprocess.run(
        [sys.executable, str(EXAMPLES / example)], capture_output=True, text=True, timeout=120, env=environment
    )
    assert result.returncode == 0, result.stderr
    assert result.stderr == ""
    assert pathlib.Path(environment["IVF2_SCREENSHOT"]).exists()


def test_procedural_nodes():
    check("""
        import ivf2, numpy as np
        from ivf2 import proc
        window = ivf2.SceneWindow(160, 120, "proc")
        window.camera.position = (0, 4, 8)
        empty = window.render()
        preview = proc.SdfPreview(proc.Sdf.sphere(1.5), color=(1, 0, 0))
        assert np.allclose(preview.color, (1, 0, 0)) and preview.max_steps == 160 and preview.sdf.valid
        window.add(preview)
        r, g, b = window.render()[60, 80].astype(int)
        assert r > g + 40 and r > b + 40, (r, g, b)
        preview.sdf = proc.Sdf.box((1, 1, 1)) - proc.Sdf.sphere(1.3)
        preview.step_scale = 0.8
        window.remove(preview)

        terrain = proc.HeightField(33, 33, 0.5)
        terrain.add_noise(1, height=3)
        material = proc.TerrainMaterial(snow_line=100.0, rock_slope=1.0, water_level=-100.0)
        assert material.snow_line == 100.0 and not material.use_wetness
        assert np.allclose(material.grass_color, (0.27, 0.42, 0.17))
        material.use_wetness = True
        assert material.use_wetness
        ground = ivf2.MeshNode.from_mesh(terrain.mesh(wetness=terrain.erode_hydraulic(droplets=500)), material=material)
        window.add(ground)
        r, g, b = window.render()[100, 80].astype(int)
        assert g > r and g > b, (r, g, b)  # grass
        rocks = ivf2.InstancedMeshNode(ivf2.MeshNode.from_mesh(proc.rock(1)))
        proc.scatter(terrain, spacing=2.0, scale=0.3).add_to(rocks)
        window.add(rocks)
        assert len(rocks) > 10 and (window.render() != empty).any()
    """)


def test_procedural_classes_need_a_window():
    check("""
        import ivf2
        from ivf2 import proc
        for make in (lambda: proc.TerrainMaterial(), lambda: proc.SdfPreview(proc.Sdf.sphere(1))):
            try:
                make()
            except RuntimeError as error:
                assert "create a SceneWindow first" in str(error)
            else:
                raise AssertionError("no error")
    """)
