#!/usr/bin/env python3
"""Release check of the Python package ivf2 on this computer, with OpenGL.

Installs ivf2 into a new virtual environment (from TestPyPI, PyPI, a wheel file or this
checkout), then runs the tests of python/tests (all of them, including the windows, the
examples and the notebook), the first script of the guide without a window, and, unless
--no-interactive, the same script in a window with a short checklist to answer.

CI cannot run windows on Windows and macOS (no OpenGL on the runners), so this script is run
by hand before a release (CONTRIBUTING.md, "Making a release"), at least on a Mac and on
Windows. Standard library only, Python 3.10 or later.

    python tools/python_release_check.py                  # the version of vcpkg.json from TestPyPI
    python tools/python_release_check.py --source pypi
    python tools/python_release_check.py --source dist/ivf2-2.0.0-cp310-abi3-win_amd64.whl
    python tools/python_release_check.py --source local   # builds this checkout (slow)
"""

from __future__ import annotations

import argparse
import json
import os
import pathlib
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]

TEST_PYPI = "https://test.pypi.org/simple/"
PYPI = "https://pypi.org/simple/"

# What the tests need besides ivf2 (test_figures.py skips the notebook cases without Jupyter)
TEST_PACKAGES = ["pytest", "ipykernel", "jupyter_client", "nbclient", "nbformat"]

CHECKLIST = [
    "A window titled 'First scene' opened with a floor and a turning orange cube.",
    "Dragging with the left mouse button turns the view; the scroll wheel zooms.",
    "The picture is sharp (on a Retina or high-DPI display: not blurred or a quarter of the window).",
    "Closing the window ended the script without errors in the terminal.",
]

CTRL_C_ITEM = "Ctrl+C in the terminal ended the script while the window was open (run it again for this)."


def python_version(semver: str) -> str:
    """vcpkg's version in Python's form (PEP 440): 2.0.0-beta.4 is 2.0.0b4, 2.0.0-rc.1 is 2.0.0rc1."""
    match = re.fullmatch(r"(\d+\.\d+\.\d+)(?:-(alpha|beta|rc)\.(\d+))?", semver)
    if not match:
        raise ValueError(f"not a version of the form 2.0.0 or 2.0.0-beta.4: {semver}")
    release, kind, number = match.groups()
    if not kind:
        return release
    return release + {"alpha": "a", "beta": "b", "rc": "rc"}[kind] + number


def checkout_version() -> str:
    data = json.loads((ROOT / "vcpkg.json").read_text(encoding="utf-8"))
    return python_version(data["version-semver"])


def install_command(source: str, version: str) -> list[str]:
    """The pip arguments that install ivf2 from the given source."""
    if source == "testpypi":
        # Dependencies (numpy, nanobind-backend) come from PyPI: TestPyPI has old or odd copies
        return ["--pre", "--index-url", TEST_PYPI, "--extra-index-url", PYPI, f"ivf2=={version}"]
    if source == "pypi":
        return ["--pre", f"ivf2=={version}"]
    if source == "local":
        return [str(ROOT)]
    wheel = pathlib.Path(source)
    if wheel.suffix != ".whl":
        raise ValueError(f"--source is testpypi, pypi, local or a .whl file, not {source}")
    return ["--only-binary", ":all:", str(wheel.resolve())]


class Check:
    def __init__(self, verbose: bool):
        self.verbose = verbose
        self.results: list[tuple[str, bool, str]] = []

    def run(self, name: str, command: list[str], cwd: pathlib.Path, env: dict | None = None,
            timeout: float = 1800) -> bool:
        print(f"\n== {name}", flush=True)
        if self.verbose:
            print("   " + " ".join(command), flush=True)
        start = time.monotonic()
        try:
            result = subprocess.run(command, cwd=cwd, env={**os.environ, **(env or {})}, timeout=timeout,
                                    stdout=None if self.verbose else subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True)
            ok = result.returncode == 0
            output = result.stdout or ""
        except subprocess.TimeoutExpired:
            ok, output = False, f"timed out after {timeout:.0f} s"
        detail = f"{time.monotonic() - start:.0f} s"
        # pytest's last line: how many passed and were skipped
        last = [line for line in output.splitlines() if line.strip()][-1:] if output else []
        if last and (" passed" in last[0] or " skipped" in last[0]):
            detail = last[0].strip("= ") + ", " + detail
        if not ok and not self.verbose:
            print(output[-6000:])
        print(("   ok" if ok else "   FAILED") + f" ({detail})", flush=True)
        self.results.append((name, ok, detail))
        return ok

    def record(self, name: str, ok: bool, detail: str = ""):
        self.results.append((name, ok, detail))

    def summary(self) -> bool:
        print("\nSummary")
        for name, ok, detail in self.results:
            print(f"  {'ok    ' if ok else 'FAILED'} {name}" + (f" ({detail})" if detail else ""))
        return all(ok for _, ok, _ in self.results)


def venv_python(venv: pathlib.Path) -> pathlib.Path:
    return venv / ("Scripts/python.exe" if os.name == "nt" else "bin/python")


def ask(question: str) -> bool:
    while True:
        answer = input(f"   {question} [y/n] ").strip().lower()
        if answer in ("y", "yes", "n", "no"):
            return answer.startswith("y")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--source", default="testpypi",
                        help="testpypi (default), pypi, local (this checkout) or the path of a wheel")
    parser.add_argument("--version", help="version to install from an index (default: vcpkg.json, "
                        f"now {checkout_version()})")
    parser.add_argument("--python", default=sys.executable, help="Python for the virtual environment")
    parser.add_argument("--keep", action="store_true", help="keep the virtual environment")
    parser.add_argument("--no-interactive", action="store_true", help="skip the window and checklist")
    parser.add_argument("--wait", type=float, default=0, metavar="MINUTES",
                        help="retry the installation this long (a fresh upload takes a while to appear)")
    parser.add_argument("--verbose", "-v", action="store_true", help="show all output")
    parser.add_argument("--dry-run", action="store_true", help="print the steps and stop")
    args = parser.parse_args(argv)

    try:
        version = args.version or checkout_version()
        install = install_command(args.source, version)
    except ValueError as error:
        parser.error(str(error))

    tests = ROOT / "python" / "tests"
    first_scene = ROOT / "docs" / "docs" / "python" / "first_scene.py"
    print(f"ivf2 {version} from {args.source}, {platform.system()} {platform.machine()}, "
          f"Python {args.python}")
    if args.dry_run:
        print("pip install " + " ".join(install))
        print("pip install " + " ".join(TEST_PACKAGES))
        print(f"pytest {tests}")
        print(f"{first_scene} (hidden, then in a window)" if not args.no_interactive else f"{first_scene} (hidden)")
        return 0

    work = pathlib.Path(tempfile.mkdtemp(prefix="ivf2-release-check-"))
    venv = work / "venv"
    check = Check(args.verbose)
    try:
        if not check.run("Virtual environment", [args.python, "-m", "venv", str(venv)], work):
            check.summary()
            return 1
        py = str(venv_python(venv))
        check.run("pip upgrade", [py, "-m", "pip", "install", "--quiet", "--upgrade", "pip"], work)

        deadline = time.monotonic() + args.wait * 60
        while not check.run(f"Install ivf2 ({args.source})", [py, "-m", "pip", "install", *install], work):
            if time.monotonic() >= deadline:
                check.summary()
                return 1
            check.results.pop()
            print("   not there yet, trying again in a minute", flush=True)
            time.sleep(60)

        check.run("Test packages", [py, "-m", "pip", "install", "--quiet", *TEST_PACKAGES], work)
        check.run("pip check", [py, "-m", "pip", "check"], work)

        # The installed version, from another directory so that the checkout is not imported
        result = subprocess.run([py, "-c", "import ivf2; print(ivf2.__version__)"], cwd=work,
                                capture_output=True, text=True)
        installed = result.stdout.strip()
        expected = version if args.source in ("testpypi", "pypi") else None
        check.record("Import ivf2", result.returncode == 0 and (expected is None or installed == expected),
                     installed or result.stderr.strip()[-300:])

        check.run("python/tests (all, with OpenGL)", [py, "-m", "pytest", str(tests), "-q", "-rs",
                                                      "-p", "no:cacheprovider"], work)

        image = work / "first.png"
        ok = check.run("First scene, hidden", [py, str(first_scene)], work,
                       env={"IVF2_HIDE_WINDOWS": "1", "IVF2_EXIT_AFTER_FRAMES": "30",
                            "IVF2_SCREENSHOT": str(image)}, timeout=120)
        if ok and not (image.exists() and image.stat().st_size > 0):
            check.results[-1] = ("First scene, hidden", False, "no screenshot")

        if not args.no_interactive:
            print("\n== First scene in a window: look at it, then close it")
            result = subprocess.run([py, str(first_scene)], cwd=work)
            check.record("First scene in a window (exit code)", result.returncode == 0, str(result.returncode))
            for item in CHECKLIST:
                check.record(item, ask(item))
            if ask("Try Ctrl+C now? (the window opens again; press Ctrl+C in this terminal)"):
                try:
                    subprocess.run([py, str(first_scene)], cwd=work)
                except KeyboardInterrupt:
                    pass
                check.record(CTRL_C_ITEM, ask(CTRL_C_ITEM))
    finally:
        if args.keep:
            print(f"\nVirtual environment kept: {venv}")
        else:
            shutil.rmtree(work, ignore_errors=True)

    return 0 if check.summary() else 1


if __name__ == "__main__":
    sys.exit(main())
