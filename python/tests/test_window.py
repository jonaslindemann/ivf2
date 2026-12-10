"""Windows need OpenGL (in CI: Xvfb with llvmpipe). Each case runs in its own process, because
what matters most is how the process ends."""

import os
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
