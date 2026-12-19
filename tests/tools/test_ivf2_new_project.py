"""Tests of tools/ivf2_new_project.py with a small template made on the fly (no network, no window).

The tests give the script their own list of changes for that template; the real template and
the script's TEMPLATE_CHANGES are tested together by the port workflow, which builds a project
made from ivf2-template.

Run: python -B tests/tools/test_ivf2_new_project.py (ctest runs it as test_new_project).
"""

import builtins
import copy
import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import ivf2_new_project as tool  # noqa: E402

CMAKE = """option(APP_WITH_VIS "Visualisation (ivf2::vis)" OFF)
option(APP_WITH_PHYSICS "Physics (ivf2::physics)" OFF)
project(ivf2_app VERSION 0.1.0 DESCRIPTION "An application built with ivf2" LANGUAGES CXX)
find_package(ivf2 2.0 CONFIG REQUIRED)
add_executable(ivf2_app src/main.cpp)
ivf2_windows_gui_executable(ivf2_app)
"""

README = """# ivf2 application template

Intro.

Use this template.

## Build

build/release/bin/ivf2_app
"""

CHANGES = {
    "defaults": {"description": "An application built with ivf2"},
    "options": [
        {"id": "vis", "cmake": "APP_WITH_VIS", "label": "Visualisation", "description": "Plots"},
        {"id": "physics", "cmake": "APP_WITH_PHYSICS", "label": "Physics", "description": "Bodies"},
    ],
    "optionsFile": "CMakeLists.txt",
    "replace": [
        {"file": "CMakeLists.txt", "old": "ivf2_app", "new": "{name}"},
        {"file": "CMakeLists.txt", "old": '"An application built with ivf2"', "new": '"{description}"'},
        {"file": "vcpkg.json", "old": '"ivf2-app"', "new": '"{vcpkg_name}"'},
        {"file": "src/main.cpp", "old": '"ivf2 application"', "new": '"{title}"'},
        {"file": "README.md", "old": "# ivf2 application template", "new": "# {title}"},
        {"file": "README.md", "old": "Use this template.\n", "new": ""},
        {"file": "README.md", "old": "ivf2_app", "new": "{name}"},
        {"file": "LICENSE", "old": "Copyright (c) 2026 Someone", "new": "Copyright (c) {year} {author}"},
    ],
    "mustVanish": ["ivf2_app", "ivf2-app"],
    "ivf2Source": copy.deepcopy(tool.TEMPLATE_CHANGES["ivf2Source"]),
}

PRESETS = {
    "version": 6,
    "configurePresets": [
        {"name": "base", "hidden": True},
        {"name": "vs", "displayName": "Visual Studio", "inherits": "base"},
        {"name": "release", "inherits": "base"},
    ],
    "buildPresets": [
        {"name": "vs-debug", "configurePreset": "vs", "configuration": "Debug"},
        {"name": "vs-release", "configurePreset": "vs", "configuration": "Release"},
        {"name": "release", "configurePreset": "release"},
    ],
}

VCPKG_CONFIGURATION = """{
  "default-registry": { "kind": "builtin", "baseline": "%s" },
  "registries": [
    { "kind": "git", "repository": "https://github.com/jonaslindemann/ivf2", "baseline": "%s",
      "packages": ["ivf2"] }
  ]
}
""" % ("a" * 40, "b" * 40)


def make_template(root: Path, crlf_readme: bool = False, gitignore_presets: bool = True) -> Path:
    files = {
        "CMakeLists.txt": CMAKE,
        "vcpkg.json": '{\n  "name": "ivf2-app",\n  "dependencies": ["ivf2"]\n}\n',
        "vcpkg-configuration.json": VCPKG_CONFIGURATION,
        "src/main.cpp": 'auto w = make(1280, 720, "ivf2 application");\n',
        "README.md": README,
        "LICENSE": "MIT No Attribution\n\nCopyright (c) 2026 Someone\n",
        "assets/shaders/glow.frag": "void main() {}\n",
        "CMakePresets.json": json.dumps(PRESETS, indent=2),
        ".gitignore": "build/\n" + ("" if not gitignore_presets else "CMakeUserPresets.json\n"),
        "build/vs/junk.txt": "ivf2_app build output\n",  # not copied
        "CMakeUserPresets.json": "{}",  # not copied
    }
    for name, text in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        newline = "\r\n" if crlf_readme and name == "README.md" else "\n"
        path.write_bytes(text.replace("\n", newline).encode("utf-8"))
    return root


def make_clone(root: Path, helpers: bool = True) -> Path:
    """Enough of an ivf2 clone for check_ivf2_source()."""
    (root / "cmake").mkdir(parents=True)
    (root / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.24)\nproject(ivf2\n    VERSION 2.0.0)\n")
    (root / "vcpkg.json").write_text('{"name": "ivf2", "features": {"physics": {}}}')
    if helpers:
        (root / "cmake" / "ivf2Helpers.cmake").write_text("")
    return root


class Base(unittest.TestCase):
    def setUp(self) -> None:
        self._dir = tempfile.TemporaryDirectory()
        self.tmp = Path(self._dir.name)
        self.out = self.tmp / "out"
        self.quiet = lambda message: None
        # main() and load_template() use the test's changes instead of the real template's
        patcher = mock.patch.object(tool, "TEMPLATE_CHANGES", CHANGES)
        patcher.start()
        self.addCleanup(patcher.stop)

    def tearDown(self) -> None:
        self._dir.cleanup()

    def template(self, changes=None, **kwargs) -> "tool.Template":
        return tool.load_template(str(make_template(self.tmp / "template", **kwargs)), changes=changes)

    def spec(self, **kwargs) -> "tool.ProjectSpec":
        values = dict(name="my_viewer", location=self.out, author="Ada", git=False)
        values.update(kwargs)
        return tool.ProjectSpec(**values)


class Names(unittest.TestCase):
    def test_check_name(self) -> None:
        for good in ("app", "my_viewer", "My-App2"):
            self.assertIsNone(tool.check_name(good), good)
        for bad in ("", "2app", "my app", "a/b", "ivf2", "ivfvis", "ALL", "default", "com1", "ivf2-tools", "x" * 65):
            self.assertIsNotNone(tool.check_name(bad), bad)

    def test_derived_names(self) -> None:
        self.assertEqual(tool.vcpkg_name("My_Viewer"), "my-viewer")
        self.assertEqual(tool.vcpkg_name("a__b--c"), "a-b-c")
        self.assertEqual(tool.default_title("my_viewer"), "My Viewer")
        self.assertEqual(tool.default_title("myGL-app"), "MyGL App")

    def test_check_text(self) -> None:
        self.assertIsNone(tool.check_text("title", "A (small) viewer: 3D!"))
        for bad in ('a"b', "a\\b", "${x}", "a;b", "", "a\nb"):
            self.assertIsNotNone(tool.check_text("title", bad), repr(bad))

    def test_template_changes(self) -> None:
        """The script's own list is complete: every placeholder is known, every option has a CMake name."""
        changes = tool.TEMPLATE_CHANGES
        known = {"name", "vcpkg_name", "title", "description", "author", "year"}
        for entry in changes["replace"]:
            self.assertTrue(entry["old"], entry)
            self.assertLessEqual(set(tool.re.findall(r"\{(\w+)\}", entry["new"])), known, entry)
        for option in changes["options"]:
            self.assertRegex(option["cmake"], r"^APP_WITH_[A-Z]+$")
        self.assertIn("ivf2_app", changes["mustVanish"])


class Create(Base):
    def test_project(self) -> None:
        template = self.template()
        folder = tool.create_project(template, self.spec(libraries=["physics"], title="Viewer"), log=self.quiet)
        self.assertEqual(folder, self.out / "my_viewer")
        cmake = (folder / "CMakeLists.txt").read_text()
        self.assertIn('option(APP_WITH_VIS "Visualisation (ivf2::vis)" OFF)', cmake)
        self.assertIn('option(APP_WITH_PHYSICS "Physics (ivf2::physics)" ON)', cmake)
        self.assertIn("add_executable(my_viewer src/main.cpp)", cmake)
        self.assertIn('"An application built with ivf2"', cmake)
        self.assertIn('"name": "my-viewer"', (folder / "vcpkg.json").read_text())
        self.assertIn('"Viewer"', (folder / "src/main.cpp").read_text())
        self.assertIn("Ada", (folder / "LICENSE").read_text())
        readme = (folder / "README.md").read_text()
        self.assertTrue(readme.startswith("# Viewer\n"))
        self.assertNotIn("Use this template", readme)
        self.assertNotIn("\n\n\n", readme)  # removed text leaves no gap
        self.assertIn("bin/my_viewer", readme)
        self.assertTrue((folder / "assets/shaders/glow.frag").is_file())
        self.assertFalse((folder / "build").exists())
        self.assertEqual([p.name for p in self.out.iterdir()], ["my_viewer"])  # no staging folder left

    def test_line_endings_kept(self) -> None:
        folder = tool.create_project(self.template(crlf_readme=True), self.spec(), log=self.quiet)
        readme = (folder / "README.md").read_bytes()
        self.assertIn(b"# My Viewer\r\n", readme)
        self.assertEqual(readme.count(b"\n"), readme.count(b"\r\n"))  # every line end is CRLF
        self.assertNotIn(b"\r\n", (folder / "CMakeLists.txt").read_bytes())

    def test_description(self) -> None:
        folder = tool.create_project(self.template(), self.spec(description="A viewer."), log=self.quiet)
        self.assertIn('DESCRIPTION "A viewer"', (folder / "CMakeLists.txt").read_text())

    def test_errors_leave_nothing(self) -> None:
        changes = copy.deepcopy(CHANGES)
        changes["replace"].append({"file": "src/main.cpp", "old": "not there", "new": "x"})
        with self.assertRaisesRegex(tool.ProjectError, "not there.*has changed"):
            tool.create_project(self.template(changes), self.spec(), log=self.quiet)
        self.assertEqual(list(self.out.iterdir()), [])

    def test_optional(self) -> None:
        changes = copy.deepcopy(CHANGES)
        changes["replace"].insert(0, {"file": "README.md", "old": "Intro.\n", "new": "", "optional": True})
        changes["replace"].insert(0, {"file": "README.md", "old": "Not there.\n", "new": "", "optional": True})
        folder = tool.create_project(self.template(changes), self.spec(), log=self.quiet)
        readme = (folder / "README.md").read_text()
        self.assertNotIn("Intro.", readme)
        self.assertNotIn("\n\n\n", readme)

    def test_name_left_behind(self) -> None:
        changes = copy.deepcopy(CHANGES)
        changes["replace"] = [r for r in changes["replace"] if r["file"] != "README.md" or r["old"] != "ivf2_app"]
        with self.assertRaisesRegex(tool.ProjectError, "README.md"):
            tool.create_project(self.template(changes), self.spec(), log=self.quiet)

    def test_unknown_option(self) -> None:
        changes = copy.deepcopy(CHANGES)
        changes["options"].append({"id": "gpu", "cmake": "APP_WITH_GPU", "label": "GPU"})
        template = self.template(changes)
        with self.assertRaisesRegex(tool.ProjectError, "APP_WITH_GPU"):
            tool.create_project(template, self.spec(libraries=["gpu"]), log=self.quiet)
        with self.assertRaisesRegex(tool.ProjectError, "Unknown library: sound"):
            tool.create_project(template, self.spec(libraries=["sound"]), log=self.quiet)

    def test_existing_folder(self) -> None:
        template = self.template()
        (self.out / "my_viewer").mkdir(parents=True)
        tool.create_project(template, self.spec(), log=self.quiet)  # empty: fine
        with self.assertRaisesRegex(tool.ProjectError, "not an empty folder"):
            tool.create_project(template, self.spec(), log=self.quiet)

    def test_baselines(self) -> None:
        folder = tool.create_project(self.template(), self.spec(), log=self.quiet)
        tool._update_baselines(folder, "c" * 40, "d" * 40, self.quiet)
        config = json.loads((folder / "vcpkg-configuration.json").read_text())
        self.assertEqual(config["default-registry"]["baseline"], "d" * 40)
        self.assertEqual(config["registries"][0]["baseline"], "c" * 40)


class Ivf2Source(Base):
    def test_check(self) -> None:
        self.assertIn("does not exist", tool.check_ivf2_source(self.tmp / "nothing"))
        (self.tmp / "other").mkdir()
        (self.tmp / "other" / "CMakeLists.txt").write_text("project(other)\n")
        self.assertIn("not an ivf2 clone", tool.check_ivf2_source(self.tmp / "other"))
        self.assertIn("too old", tool.check_ivf2_source(make_clone(self.tmp / "old", helpers=False)))
        self.assertIsNone(tool.check_ivf2_source(make_clone(self.tmp / "ivf2")))
        # The script's own clone, when it runs from one (as in these tests)
        self.assertEqual(tool.this_ivf2_clone(), Path(__file__).resolve().parents[2])

    def test_project(self) -> None:
        clone = make_clone(self.tmp / "ivf2")
        spec = self.spec(libraries=["vis"], ivf2_source=clone)
        folder = tool.create_project(self.template(), spec, log=self.quiet)
        cmake = (folder / "CMakeLists.txt").read_text()
        self.assertLess(cmake.index("set(VCPKG_MANIFEST_DIR"), cmake.index("\nproject("))
        self.assertIn("set(IVF2_BUILD_VIS ${APP_WITH_VIS})", cmake)
        self.assertIn("set(IVF2_BUILD_PHYSICS ${APP_WITH_PHYSICS})", cmake)
        self.assertIn('add_subdirectory("${IVF2_SOURCE_DIR}" ivf2 EXCLUDE_FROM_ALL)', cmake)
        self.assertIn("else()\n    find_package(ivf2 2.0 CONFIG REQUIRED)\nendif()", cmake)
        self.assertNotIn("\n\n\n", cmake)
        presets = json.loads((folder / "CMakeUserPresets.json").read_text())
        configure = {p["name"]: p for p in presets["configurePresets"]}
        self.assertEqual(sorted(configure), ["release-local", "vs-local"])  # not the hidden base
        self.assertEqual(configure["vs-local"]["inherits"], "vs")
        self.assertEqual(configure["vs-local"]["cacheVariables"]["IVF2_SOURCE_DIR"], clone.resolve().as_posix())
        build = {p["name"]: p for p in presets["buildPresets"]}
        self.assertEqual(sorted(build), ["release-local", "vs-local-debug", "vs-local-release"])
        self.assertEqual(build["vs-local-release"], {"name": "vs-local-release", "configurePreset": "vs-local",
                                                     "configuration": "Release"})
        self.assertEqual((folder / ".gitignore").read_text().count("CMakeUserPresets.json"), 1)
        self.assertIn("-local", tool.next_steps(spec))

    def test_gitignore(self) -> None:
        spec = self.spec(ivf2_source=make_clone(self.tmp / "ivf2"))
        folder = tool.create_project(self.template(gitignore_presets=False), spec, log=self.quiet)
        self.assertTrue((folder / ".gitignore").read_text().endswith("build/\nCMakeUserPresets.json\n"))

    def test_without_clone(self) -> None:
        folder = tool.create_project(self.template(), self.spec(), log=self.quiet)
        self.assertNotIn("IVF2_SOURCE_DIR", (folder / "CMakeLists.txt").read_text())
        self.assertFalse((folder / "CMakeUserPresets.json").exists())

    def test_not_a_clone(self) -> None:
        with self.assertRaisesRegex(tool.ProjectError, "does not exist"):
            tool.create_project(self.template(), self.spec(ivf2_source=self.tmp / "nothing"), log=self.quiet)
        self.assertFalse(self.out.exists() and any(self.out.iterdir()))

    def test_questions(self) -> None:
        clone = make_clone(self.tmp / "ivf2")
        template = str(make_template(self.tmp / "template"))
        answers = iter(["asked", "", "", str(self.out), "Ada", "n", "n", "n", "y", str(self.tmp / "nothing"),
                        str(clone), "n", ""])
        out = io.StringIO()
        with mock.patch.object(tool, "load_ivf2", return_value=None), \
                mock.patch.object(sys.stdin, "isatty", return_value=True, create=True), \
                mock.patch.object(builtins, "input", lambda prompt="": next(answers)), redirect_stdout(out):
            code = tool.main(["--template", template])
        self.assertEqual(code, 0, out.getvalue())
        self.assertIn("does not exist", out.getvalue())
        self.assertTrue((self.out / "asked" / "CMakeUserPresets.json").is_file())

    def test_command_line(self) -> None:
        clone = make_clone(self.tmp / "ivf2")
        template = str(make_template(self.tmp / "template"))
        with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
            code = tool.main(["cli", "--template", template, "--dir", str(self.out), "--no-git", "--ivf2-source",
                              str(clone)])
        self.assertEqual(code, 0)
        self.assertTrue((self.out / "cli" / "CMakeUserPresets.json").is_file())


class Form(Base):
    """The window's form, without the window."""

    def form(self, **kwargs) -> "tool.ProjectForm":
        return tool.ProjectForm(self.template(), self.spec(**kwargs))

    def test_title_follows_name(self) -> None:
        form = self.form(name="")
        self.assertIn("project name", form.problem())
        form.set_name("my_app")
        self.assertEqual(form.title, "My App")
        form.set_title("Mine")
        form.set_name("other")
        self.assertEqual(form.title, "Mine")
        form.set_title("")
        self.assertIn("window title", form.problem())
        form.set_name("another")
        self.assertEqual(form.title, "Another")
        self.assertIsNone(form.problem())

    def test_problems(self) -> None:
        form = self.form()
        self.assertIsNone(form.problem())
        form.location = " "
        self.assertIn("location", form.problem())
        form.location = str(self.out)
        form.use_clone, form.clone = True, ""
        self.assertIn("ivf2 clone", form.problem())
        form.clone = str(self.tmp / "nothing")
        self.assertIn("does not exist", form.problem())
        form.use_clone = False
        (self.out / "my_viewer").mkdir(parents=True)
        (self.out / "my_viewer" / "file").write_text("")
        self.assertIn("not empty", form.problem())
        form.set_name("my_viewer2")
        self.assertIsNone(form.problem())

    def test_create(self) -> None:
        form = self.form()
        form.libraries["vis"] = True
        form.create()
        form.finish()
        self.assertEqual(form.created, self.out / "my_viewer", form.error)
        self.assertIn("cmake --preset", form.steps)
        self.assertIn('(ivf2::vis)" ON', (form.created / "CMakeLists.txt").read_text())

    def test_create_fails(self) -> None:
        form = self.form()
        self.assertIsNone(form.problem())
        (self.out / "my_viewer").mkdir(parents=True)
        (self.out / "my_viewer" / "file").write_text("")
        form.create()
        form.finish()
        self.assertIsNone(form.created)
        self.assertFalse(form.creating)
        self.assertTrue(form.error)
        self.assertIn("not empty", form.problem())

    def test_browse(self) -> None:
        form = self.form()
        form.can_browse = True
        chosen = "import sys; sys.stdout.buffer.write((sys.argv[2] + '/Gr\\u00fc\\u00dfe').encode('utf-8'))"
        for script, location, works in ((chosen, self.out / "Gr\u00fc\u00dfe", True),
                                        ("", self.out / "Gr\u00fc\u00dfe", True),  # cancelled
                                        ("raise SystemExit(1)", self.out / "Gr\u00fc\u00dfe", False)):
            with mock.patch.object(tool, "FOLDER_DIALOG", script):
                form.browse("location", "Title")
                form._worker.join()
            self.assertEqual((Path(form.location), form.can_browse), (location, works))


class FrontEnds(Base):
    def run_main(self, *args: str) -> tuple:
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            code = tool.main(list(args))
        return code, out.getvalue(), err.getvalue()

    def test_command_line(self) -> None:
        template = make_template(self.tmp / "template")
        code, out, err = self.run_main("cli_app", "--template", str(template), "--dir", str(self.out), "--with",
                                       "all", "--no-git", "--author", "Ada")
        self.assertEqual(code, 0, err)
        self.assertIn("cmake --preset", out)
        cmake = (self.out / "cli_app" / "CMakeLists.txt").read_text()
        self.assertEqual(cmake.count(" ON)"), 2)

    def test_command_line_errors(self) -> None:
        template = str(make_template(self.tmp / "template"))
        code, _, err = self.run_main("x y", "--template", template, "--dir", str(self.out), "--no-git")
        self.assertEqual(code, 1)
        self.assertIn("starting with a letter", err)
        code, out, _ = self.run_main("--template", template, "--list-libraries")
        self.assertEqual(code, 0)
        self.assertIn("physics", out)
        with mock.patch.object(tool, "load_ivf2", return_value=None), \
                mock.patch.object(tool, "has_display", return_value=True):
            code, _, err = self.run_main("--template", template, "--gui")
        self.assertEqual(code, 1)
        self.assertIn("pip install --pre ivf2", err)
        with mock.patch.object(tool, "has_display", return_value=False):
            code, _, err = self.run_main("--template", template, "--gui")
        self.assertEqual(code, 1)
        self.assertIn("no display", err)

    def test_window_fails(self) -> None:
        template = str(make_template(self.tmp / "template"))
        ivf2 = mock.Mock()
        ivf2.SceneWindow.side_effect = RuntimeError("OpenGL is too old")
        with mock.patch.object(tool, "load_ivf2", return_value=ivf2), \
                mock.patch.object(tool, "has_display", return_value=True), \
                mock.patch.object(sys.stdin, "isatty", return_value=False, create=True):
            code, _, err = self.run_main("--template", template, "--gui")
            self.assertEqual(code, 1)
            self.assertIn("too old", err)
            code, _, err = self.run_main("--template", template)  # goes on to the terminal
        self.assertEqual(code, 1)
        self.assertIn("no terminal", err)

    def test_no_terminal(self) -> None:
        template = str(make_template(self.tmp / "template"))
        with mock.patch.object(tool, "load_ivf2", return_value=None), \
                mock.patch.object(sys.stdin, "isatty", return_value=False, create=True):
            code, _, err = self.run_main("--template", template)
        self.assertEqual(code, 1)
        self.assertIn("no terminal", err)

    def test_questions(self) -> None:
        template = str(make_template(self.tmp / "template"))
        answers = iter(["9bad", "asked", "", "", str(self.out), "Ada", "y", "n", "n", "n", "n", ""])
        with mock.patch.object(tool, "load_ivf2", return_value=None), \
                mock.patch.object(sys.stdin, "isatty", return_value=True, create=True), \
                mock.patch.object(builtins, "input", lambda prompt="": next(answers)):
            code, out, err = self.run_main("--template", template)
        self.assertEqual(code, 0, err + out)
        self.assertIn("starting with a letter", out)
        cmake = (self.out / "asked" / "CMakeLists.txt").read_text()
        self.assertIn('APP_WITH_VIS "Visualisation (ivf2::vis)" ON', cmake)
        self.assertIn('APP_WITH_PHYSICS "Physics (ivf2::physics)" OFF', cmake)
        self.assertIn('"Asked"', (self.out / "asked" / "src/main.cpp").read_text())
        self.assertFalse((self.out / "asked" / ".git").exists())

    def test_questions_declined(self) -> None:
        template = str(make_template(self.tmp / "template"))
        answers = iter(["asked", "", "", str(self.out), "", "n", "n", "n", "n", "n", "n"])
        with mock.patch.object(tool, "load_ivf2", return_value=None), \
                mock.patch.object(sys.stdin, "isatty", return_value=True, create=True), \
                mock.patch.object(builtins, "input", lambda prompt="": next(answers)):
            code, out, _ = self.run_main("--template", template, "--no-gui")
        self.assertEqual(code, 1)
        self.assertIn("Nothing created", out)
        self.assertFalse(self.out.exists())


if __name__ == "__main__":
    unittest.main()
