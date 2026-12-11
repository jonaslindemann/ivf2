"""Figures and notebooks: render(), save(), frames, the PNG of a window and the event loop of IPython.
They need OpenGL, like test_window.py, and run each case in its own process."""

import pathlib
import struct
import zlib

import pytest

from test_window import check

EXAMPLES = pathlib.Path(__file__).resolve().parents[1] / "examples"


def read_png(data):
    """Width, height and the RGB rows of a PNG as ivf2.png() writes it (8-bit RGB, filter 0)."""
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    position, chunks = 8, {}
    while position < len(data):
        (length,) = struct.unpack(">I", data[position : position + 4])
        kind = data[position + 4 : position + 8]
        body = data[position + 8 : position + 8 + length]
        assert struct.unpack(">I", data[position + 8 + length : position + 12 + length])[0] == zlib.crc32(kind + body)
        chunks[kind] = chunks.get(kind, b"") + body
        position += 12 + length
    width, height, depth, color = struct.unpack(">IIBB", chunks[b"IHDR"][:10])
    assert (depth, color) == (8, 2)
    raw = zlib.decompress(chunks[b"IDAT"])
    stride = 3 * width + 1
    rows = [raw[y * stride : (y + 1) * stride] for y in range(height)]
    assert all(row[0] == 0 for row in rows)
    return width, height, [row[1:] for row in rows]


def test_png_of_an_array():
    import numpy as np

    import ivf2

    image = np.zeros((3, 4, 3), np.uint8)
    image[1, 2] = (10, 20, 30)
    width, height, rows = read_png(ivf2.png(image))
    assert (width, height) == (4, 3)
    assert rows[1][6:9] == bytes((10, 20, 30))
    with pytest.raises(ValueError):
        ivf2.png(np.zeros((3, 4), np.uint8))


def test_render_sizes():
    check("""
        import ivf2, numpy as np
        window = ivf2.SceneWindow(320, 240, "test")
        window.add(ivf2.Sphere(material=ivf2.Material(diffuse=(1, 0, 0))))
        assert window.size == (320, 240) and window.pixel_ratio >= 1
        for width, height, shape in ((400, 300, (300, 400, 3)), (500, None, (375, 500, 3)), (None, 120, (120, 160, 3)), (40, 30, (30, 40, 3))):
            image = window.render(width, height, samples=8)
            assert image.shape == shape, (width, height, image.shape)
            r, g, b = image[shape[0] // 2, shape[1] // 2].astype(int)
            assert r > g + 50 and r > b + 50, (r, g, b)
        assert window.size == (320, 240)
        assert window.render().shape == (240, 320, 3)
        try:
            window.render(100000, 100000)
        except ValueError as error:
            assert "larger than this display" in str(error)
        else:
            raise AssertionError("no ValueError")
        assert window.size == (320, 240)
        window.size = (200, 100)
        assert window.render().shape == (100, 200, 3)
        for bad in ((0, 100), (100, -1)):
            try:
                window.size = bad
            except ValueError:
                pass
            else:
                raise AssertionError(bad)
    """)


def test_save(tmp_path):
    check(f"""
        import os, ivf2
        os.chdir({str(tmp_path)!r})
        window = ivf2.SceneWindow(320, 240, "test")
        window.add(ivf2.Sphere())
        window.save("figure.png", 400, 300)
        try:
            window.save("figure.xyz")
        except ValueError:
            pass
        else:
            raise AssertionError("no ValueError")
    """)
    width, height, _ = read_png((tmp_path / "figure.png").read_bytes())
    assert (width, height) == (400, 300)
    assert not (tmp_path / "figure.xyz").exists()


def test_frames_have_a_fixed_time_step(tmp_path):
    check(f"""
        import os, ivf2
        window = ivf2.SceneWindow(160, 120, "test")
        sphere = ivf2.Sphere()
        window.add(sphere)
        steps = []
        @window.on_update
        def move(dt):
            steps.append(dt)
            sphere.position = sphere.position + (dt, 0, 0)
        images = list(window.frames(5, fps=10))
        assert len(images) == 5 and all(image.shape == (120, 160, 3) for image in images)
        assert all(abs(step - 0.1) < 1e-6 for step in steps[-5:]), steps
        assert window.time_step == 0
        assert not (images[0] == images[-1]).all()
        window.time_step = 0.25
        paths = window.export_frames({str(tmp_path / "frames")!r}, 3, fps=25, width=80)
        assert window.time_step == 0.25
        assert [os.path.basename(path) for path in paths] == ["frame_00000.png", "frame_00001.png", "frame_00002.png"]
        for bad in (lambda: window.frames(-1), lambda: window.frames(2, fps=0)):
            try:
                list(bad())
            except ValueError:
                pass
            else:
                raise AssertionError("no ValueError")
        try:
            window.time_step = -1
        except ValueError:
            pass
        else:
            raise AssertionError("no ValueError")
    """)
    width, height, _ = read_png((tmp_path / "frames" / "frame_00002.png").read_bytes())
    assert (width, height) == (80, 60)


def test_repr_png():
    out = check("""
        import ivf2
        window = ivf2.SceneWindow(160, 120, "test")
        window.add(ivf2.Sphere())
        data = window._repr_png_()
        print(len(data), data[:8] == b"\\x89PNG\\r\\n\\x1a\\n")
    """)
    assert out.split()[1] == "True"


def test_inputhook_draws_until_input():
    out = check("""
        import ivf2
        from ivf2 import _notebook
        window = ivf2.SceneWindow(160, 120, "test")
        window.show()
        frames = []
        window.on_update(lambda dt: frames.append(dt))
        class Context:
            calls = 0
            def input_is_ready(self):
                self.calls += 1
                return self.calls > 10
        _notebook.inputhook(Context())
        assert len(frames) >= 9, len(frames)
        @window.on_update
        def fail(dt):
            raise ZeroDivisionError("in a frame")
        import contextlib, io
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors):
            assert _notebook.draw() and _notebook.draw() and _notebook.draw()
        assert errors.getvalue().count("ZeroDivisionError: in a frame") == 1, errors.getvalue()
        window.close()
        _notebook.draw()
        assert not _notebook.draw()
    """)


def kernel_client():
    pytest.importorskip("ipykernel")
    jupyter_client = pytest.importorskip("jupyter_client")
    return jupyter_client


def test_kernel_draws_between_cells(tmp_path, monkeypatch):
    jupyter_client = kernel_client()
    monkeypatch.setenv("IVF2_HIDE_WINDOWS", "1")
    manager, client = jupyter_client.manager.start_new_kernel(kernel_name="python3", cwd=str(tmp_path))
    try:

        def execute(code):
            outputs = []

            def output(message):
                if message["msg_type"] in ("execute_result", "display_data", "error", "stream"):
                    outputs.append(message["content"])

            reply = client.execute_interactive(code, output_hook=output, timeout=60)
            assert reply["content"]["status"] == "ok", (reply["content"], outputs)
            return outputs

        execute(
            "import ivf2, time\n"
            "window = ivf2.SceneWindow(160, 120, 'kernel')\n"
            "frames = []\n"
            "window.on_update(lambda dt: frames.append(dt))\n"
            "window.show()"
        )
        execute("time.sleep(0)")
        start = execute("len(frames)")[0]["data"]["text/plain"]
        import time

        time.sleep(1.0)
        later = execute("len(frames)")[0]["data"]["text/plain"]
        assert int(later) > int(start) + 5, (start, later)
        shown = execute("window")
        assert "image/png" in shown[0]["data"]
        execute("window.close()")
    finally:
        client.stop_channels()
        manager.shutdown_kernel(now=True)


def test_notebook_example(tmp_path, monkeypatch):
    kernel_client()
    nbformat = pytest.importorskip("nbformat")
    nbclient = pytest.importorskip("nbclient")
    monkeypatch.setenv("IVF2_HIDE_WINDOWS", "1")
    notebook = nbformat.read(EXAMPLES / "notebook1.ipynb", as_version=4)
    nbclient.NotebookClient(notebook, timeout=120, resources={"metadata": {"path": str(tmp_path)}}).execute()
    images = [
        output
        for cell in notebook.cells
        for output in cell.get("outputs", [])
        if "image/png" in output.get("data", {})
    ]
    assert len(images) == 2
    assert (tmp_path / "figure.png").exists() and len(list((tmp_path / "frames").iterdir())) == 60
