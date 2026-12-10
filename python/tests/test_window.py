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
