#!/usr/bin/env python3
"""Create a new ivf2 application project from the template repository ivf2-template.

The project gets its own name (CMake project and target, vcpkg package, window title), the
optional ivf2 libraries you choose (their CMake options are switched on by default), your name
in the licence and, unless --no-git, a git repository with a first commit.

How it asks depends on what it gets:

  ivf2_new_project.py my_app --with physics,proc   command line, no questions
  ivf2_new_project.py my_app --ivf2-source ../ivf2 also build ivf2 from a clone (presets *-local)
  ivf2_new_project.py                               a window if Qt for Python is installed
                                                    (qtpy, PySide6 or PyQt6) and there is a
                                                    display, otherwise questions in the terminal
  --gui / --no-gui                                  choose the window or the terminal yourself

It needs only Python 3.9 or newer, and downloads the template from GitHub (or takes a local copy
with --template <folder>). What it changes in the template's files is listed in TEMPLATE_CHANGES
below: when the template changes, change that list with it.

Part of ivf2 (MIT licence): https://github.com/jonaslindemann/ivf2
"""

from __future__ import annotations

import argparse
import datetime
import getpass
import importlib
import importlib.util
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
import zipfile
from dataclasses import dataclass, field
from pathlib import Path, PurePosixPath
from types import SimpleNamespace
from typing import Callable, Optional

TEMPLATE_REPO = "jonaslindemann/ivf2-template"
IVF2_REPO = "jonaslindemann/ivf2"
USER_AGENT = "ivf2-new-project"
NETWORK_TIMEOUT = 30

# Not copied from a local template folder (a download has none of them)
IGNORED_NAMES = {".git", "build", "vcpkg_installed", ".vs", ".vscode", ".idea", "CMakeUserPresets.json",
                 "__pycache__"}

# Names a project cannot have: ivf2's own targets and packages, CMake's reserved targets and
# names vcpkg refuses
RESERVED_NAMES = {"ivf2", "ivf", "ivfui", "ivfmath", "ivfvis", "ivfphysics", "ivfproc", "ivfmusic",
                  "ivfgenerator", "all", "clean", "help", "install", "test", "package", "all_build",
                  "zero_check", "run_tests", "edit_cache", "rebuild_cache", "prn", "aux", "nul", "con",
                  "core", "default"}

Log = Callable[[str], None]

# What the script changes in the template's files. Each "old" text must be in its file (the
# script stops otherwise), and no "mustVanish" name may be left anywhere afterwards. Placeholders:
# {name}, {vcpkg_name}, {title}, {description}, {author}, {year}. Replacements run in order; an
# empty "new" removes the text (and the blank lines it leaves); "optional" ones may be missing.
TEMPLATE_CHANGES = {
    "defaults": {"description": "An application built with ivf2"},
    "options": [
        {"id": "vis", "cmake": "APP_WITH_VIS", "label": "Scientific visualisation",
         "description": "Data sets, colormaps, isosurfaces, glyphs, streamlines, volumes, plots (ivf2::vis)"},
        {"id": "physics", "cmake": "APP_WITH_PHYSICS", "label": "Physics",
         "description": "Rigid bodies, joints and collision queries with ReactPhysics3D (ivf2::physics)"},
        {"id": "proc", "cmake": "APP_WITH_PROC", "label": "Procedural generation",
         "description": "Noise, signed distance fields, terrain, plants, shape grammars, WFC (ivf2::proc)"},
        {"id": "music", "cmake": "APP_WITH_MUSIC", "label": "Music scenes",
         "description": "Scenes driven by a song: transport, automation, MIDI controls (ivf2::music)"},
    ],
    "optionsFile": "CMakeLists.txt",
    "replace": [
        {"file": "CMakeLists.txt", "old": "ivf2_app", "new": "{name}"},
        {"file": "CMakeLists.txt", "old": '"An application built with ivf2"', "new": '"{description}"'},
        {"file": "vcpkg.json", "old": '"ivf2-app"', "new": '"{vcpkg_name}"'},
        {"file": "vcpkg.json", "old": '"An application built with ivf2"', "new": '"{description}"'},
        {"file": "src/main.cpp", "old": '"ivf2 application"', "new": '"{title}"'},
        {"file": "README.md", "old": "# ivf2 application template", "new": "# {title}"},
        {"file": "README.md",
         "old": "A starting point for applications built with [ivf2](https://github.com/jonaslindemann/ivf2), "
                "the\nInteractive Visualisation Framework 2: a C++23 scene graph library for OpenGL with "
                "creative\ncoding, scientific visualisation, physics and procedural generation.",
         "new": "{description}, made from [ivf2-template](https://github.com/jonaslindemann/ivf2-template).\n"
                "[ivf2](https://github.com/jonaslindemann/ivf2) is the Interactive Visualisation Framework 2: "
                "a\nC++23 scene graph library for OpenGL with creative coding, scientific visualisation, "
                "physics\nand procedural generation."},
        # Only for the template itself
        {"file": "README.md",
         "old": "Click **Use this template** on GitHub to make a new repository from it, or download it as a "
                "ZIP.\n",
         "new": ""},
        {"file": "README.md", "optional": True,  # in the template's README since December 2026
         "old": "Or let the script `ivf2_new_project.py` from ivf2 make the project: it downloads this "
                "template,\nputs your project name in everything and switches on the optional libraries you "
                "choose. It\nneeds only Python 3.9 or newer, opens a window if Qt for Python is installed and "
                "asks in the\nterminal otherwise; `--help` lists its options, such as `--ivf2-source` for "
                "building ivf2 from a\nclone of its repository:\n\n```\ncurl -O "
                "https://raw.githubusercontent.com/jonaslindemann/ivf2/main/tools/ivf2_new_project.py\n"
                "python ivf2_new_project.py\n```\n",
         "new": ""},
        {"file": "README.md",
         "old": "- Rename the project and the program: `project(ivf2_app ...)` and the `ivf2_app` target "
                "in\n  `CMakeLists.txt`, and `name` in `vcpkg.json`.\n",
         "new": ""},
        {"file": "README.md", "old": "ivf2_app", "new": "{name}"},
        {"file": "LICENSE", "old": "Copyright (c) 2026 Jonas Lindemann", "new": "Copyright (c) {year} {author}"},
    ],
    "mustVanish": ["ivf2_app", "ivf2-app", "ivf2_new_project.py"],
    # --ivf2-source: CMakeLists.txt gets IVF2_SOURCE_BLOCK before "insertBefore", and
    # "findPackage" is replaced by IVF2_SOURCE_FIND; CMakeUserPresets.json gets a "-local"
    # copy of each preset in "presets" with the clone's path.
    "ivf2Source": {
        "file": "CMakeLists.txt",
        "insertBefore": "\nproject(",
        "findPackage": "find_package(ivf2 2.0 CONFIG REQUIRED)",
        "presets": "CMakePresets.json",
        "gitignore": ".gitignore",
    },
}

# Inserted before project(): with IVF2_SOURCE_DIR set, vcpkg installs the dependencies from the
# clone's own vcpkg.json (all its features; physics only when the app uses it)
IVF2_SOURCE_BLOCK = """
# ivf2 from a clone instead of the vcpkg package: set IVF2_SOURCE_DIR (the "-local" presets in
# CMakeUserPresets.json do). vcpkg then installs ivf2's dependencies from the clone's own
# vcpkg.json, and ivf2 is built with the project, so changes in the clone are picked up.
set(IVF2_SOURCE_DIR "" CACHE PATH "ivf2 clone to build with the project (empty: the vcpkg package)")
if(IVF2_SOURCE_DIR)
    if(NOT EXISTS "${IVF2_SOURCE_DIR}/vcpkg.json")
        message(FATAL_ERROR "IVF2_SOURCE_DIR=${IVF2_SOURCE_DIR} is not an ivf2 clone (no vcpkg.json)")
    endif()
    set(VCPKG_MANIFEST_DIR "${IVF2_SOURCE_DIR}")
    set(VCPKG_MANIFEST_FEATURES "")
    file(READ "${IVF2_SOURCE_DIR}/vcpkg.json" _ivf2_manifest)
    string(JSON _ivf2_features ERROR_VARIABLE _ivf2_json_error LENGTH "${_ivf2_manifest}" features)
    if(_ivf2_features GREATER 0)
        math(EXPR _ivf2_last "${_ivf2_features} - 1")
        foreach(_i RANGE ${_ivf2_last})
            string(JSON _ivf2_feature MEMBER "${_ivf2_manifest}" features ${_i})
            if(NOT _ivf2_feature STREQUAL "physics" OR APP_WITH_PHYSICS)
                list(APPEND VCPKG_MANIFEST_FEATURES "${_ivf2_feature}")
            endif()
        endforeach()
    endif()
endif()
"""

# Replaces find_package(ivf2 ...): the clone as a subproject, with the libraries the options ask for
IVF2_SOURCE_FIND = """if(IVF2_SOURCE_DIR)
    # ivf2's libraries follow the APP_WITH_* options; no examples, tests or install rules
{build_options}    add_subdirectory("${{IVF2_SOURCE_DIR}}" ivf2 EXCLUDE_FROM_ALL)
else()
    {find_package}
endif()"""

OUT_OF_STEP = ("the template has changed since this script was written: get the latest "
               f"ivf2_new_project.py from {IVF2_REPO}, or use an older template with --ref")


class ProjectError(Exception):
    """An error the user can fix: shown as a message, without a traceback."""


# --------------------------------------------------------------------------------------------
# Names
# --------------------------------------------------------------------------------------------

def check_name(name: str) -> Optional[str]:
    """Returns why name cannot be a project name, or None if it can."""
    if not name:
        return "The project needs a name."
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_-]*", name):
        return "Use letters, digits, '_' and '-', starting with a letter."
    if len(name) > 64:
        return "Use at most 64 characters."
    vcpkg = vcpkg_name(name)
    if (name.lower() in RESERVED_NAMES or vcpkg in RESERVED_NAMES or re.fullmatch(r"(lpt|com)\d", vcpkg)
            or vcpkg.startswith("ivf2-")):
        return f"'{name}' is reserved by ivf2, CMake or vcpkg; choose another name."
    return None


def check_text(label: str, text: str) -> Optional[str]:
    """Returns why text cannot go into a CMake or JSON string, or None if it can."""
    if not text.strip():
        return f"The {label} is empty."
    bad = sorted({c for c in text if c in '"\\$;{}' or ord(c) < 32})
    if bad:
        return f"The {label} cannot contain {' '.join(repr(c) for c in bad)}."
    return None


def vcpkg_name(name: str) -> str:
    """The vcpkg package name for a project name: lower case, words joined by '-'."""
    return re.sub(r"-+", "-", name.lower().replace("_", "-")).strip("-")


def default_title(name: str) -> str:
    """A window title made from the project name: 'my_viewer' gives 'My Viewer'."""
    words = [w for w in re.split(r"[_-]+", name) if w]
    return " ".join(w[:1].upper() + w[1:] for w in words)


def default_author() -> str:
    """git's user.name if git knows it, otherwise the login name."""
    git = shutil.which("git")
    if git:
        try:
            out = subprocess.run([git, "config", "user.name"], capture_output=True, text=True, timeout=10)
            if out.returncode == 0 and out.stdout.strip():
                return out.stdout.strip()
        except (OSError, subprocess.SubprocessError):
            pass
    try:
        return getpass.getuser()
    except Exception:  # getuser raises various errors without a login name
        return "The authors"


# --------------------------------------------------------------------------------------------
# Template
# --------------------------------------------------------------------------------------------

@dataclass
class LibraryOption:
    id: str
    cmake: str
    label: str
    description: str


@dataclass
class Template:
    root: Path  # folder with the template's files
    source: str  # where it came from, for messages
    manifest: dict  # TEMPLATE_CHANGES
    options: list = field(default_factory=list)  # LibraryOption
    tempdir: Optional[tempfile.TemporaryDirectory] = None

    def option_ids(self) -> list:
        return [o.id for o in self.options]

    def cleanup(self) -> None:
        if self.tempdir is not None:
            self.tempdir.cleanup()
            self.tempdir = None


def _http_get(url: str, accept: Optional[str] = None) -> bytes:
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    if accept:
        request.add_header("Accept", accept)
    try:
        with urllib.request.urlopen(request, timeout=NETWORK_TIMEOUT) as response:
            return response.read()
    except urllib.error.HTTPError as e:
        raise ProjectError(f"{url}: HTTP {e.code} {e.reason}") from None
    except (urllib.error.URLError, OSError) as e:
        reason = getattr(e, "reason", e)
        raise ProjectError(f"Cannot download {url}: {reason}") from None


def _extract_zip(data: bytes, target: Path) -> Path:
    """Extracts a GitHub archive (one top-level folder) and returns that folder's contents."""
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        for info in archive.infolist():
            parts = PurePosixPath(info.filename).parts
            if len(parts) < 2:
                continue  # the top-level folder itself
            relative = parts[1:]
            if any(p in ("..", "") for p in relative) or PurePosixPath(info.filename).is_absolute():
                raise ProjectError(f"The template archive has an unsafe path: {info.filename}")
            destination = target.joinpath(*relative)
            if info.is_dir():
                destination.mkdir(parents=True, exist_ok=True)
                continue
            destination.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(info) as source, open(destination, "wb") as out:
                shutil.copyfileobj(source, out)
    return target


def load_template(source: str = TEMPLATE_REPO, ref: str = "main", log: Log = print,
                  changes: Optional[dict] = None) -> Template:
    """Loads a template from a local folder or downloads it from GitHub ('owner/repo' at ref).

    changes replaces TEMPLATE_CHANGES (for tests)."""
    local = Path(source).expanduser()
    tempdir = None
    if local.is_dir():
        root = local.resolve()
        description = str(root)
    else:
        if not re.fullmatch(r"[\w.-]+/[\w.-]+", source):
            raise ProjectError(f"Template '{source}' is neither a folder nor a GitHub repository (owner/name).")
        url = f"https://github.com/{source}/archive/{ref}.zip"
        log(f"Downloading the template {source} ({ref})...")
        data = _http_get(url)
        tempdir = tempfile.TemporaryDirectory(prefix="ivf2-template-")
        try:
            root = _extract_zip(data, Path(tempdir.name))
        except (zipfile.BadZipFile, OSError) as e:
            tempdir.cleanup()
            raise ProjectError(f"Cannot unpack {url}: {e}") from None
        description = f"{source} ({ref})"

    manifest = TEMPLATE_CHANGES if changes is None else changes
    options = [LibraryOption(o["id"], o["cmake"], o.get("label", o["id"]), o.get("description", ""))
               for o in manifest.get("options", [])]
    return Template(root=root, source=description, manifest=manifest, options=options, tempdir=tempdir)


# --------------------------------------------------------------------------------------------
# Project
# --------------------------------------------------------------------------------------------

@dataclass
class ProjectSpec:
    name: str = ""
    title: str = ""  # window title; empty: made from the name
    description: str = ""  # empty: the template's default
    location: Path = field(default_factory=Path.cwd)  # the project is created in location/name
    libraries: list = field(default_factory=list)  # option ids
    author: str = ""  # empty: default_author()
    latest_ivf2: bool = False
    git: bool = True
    ivf2_source: Optional[Path] = None  # an ivf2 clone to build with the project ("-local" presets)

    def destination(self) -> Path:
        return Path(self.location).expanduser() / self.name


def complete_spec(spec: ProjectSpec, template: Template) -> ProjectSpec:
    """Fills in the defaults and checks everything; raises ProjectError on the first problem."""
    spec.name = spec.name.strip()
    problem = check_name(spec.name)
    if problem:
        raise ProjectError(problem)
    spec.title = spec.title.strip() or default_title(spec.name)
    spec.description = (spec.description.strip() or template.manifest.get("defaults", {}).get(
        "description", "An application built with ivf2")).rstrip(".")
    spec.author = spec.author.strip() or default_author()
    for label, text in (("window title", spec.title), ("description", spec.description)):
        problem = check_text(label, text)
        if problem:
            raise ProjectError(problem)
    if "\n" in spec.author or "\r" in spec.author:
        raise ProjectError("The author is one line of text.")
    known = template.option_ids()
    unknown = [lib for lib in spec.libraries if lib not in known]
    if unknown:
        raise ProjectError(f"Unknown {'library' if len(unknown) == 1 else 'libraries'}: {', '.join(unknown)} "
                           f"(choose from {', '.join(known)}).")
    destination = spec.destination()
    if destination.exists() and (not destination.is_dir() or any(destination.iterdir())):
        raise ProjectError(f"{destination} exists and is not an empty folder.")
    if spec.ivf2_source is not None and str(spec.ivf2_source).strip():
        problem = check_ivf2_source(Path(spec.ivf2_source))
        if problem:
            raise ProjectError(problem)
        spec.ivf2_source = Path(spec.ivf2_source).expanduser().resolve()
    else:
        spec.ivf2_source = None
    return spec


def check_ivf2_source(path: Path) -> Optional[str]:
    """Returns why path is not an ivf2 clone the project can build with, or None if it is."""
    path = path.expanduser()
    if not path.is_dir():
        return f"The ivf2 clone {path} does not exist."
    try:
        cmake = (path / "CMakeLists.txt").read_text(encoding="utf-8", errors="replace")
    except OSError:
        cmake = ""
    if not re.search(r"\bproject\(\s*ivf2\b", cmake) or not (path / "vcpkg.json").is_file():
        return f"{path} is not an ivf2 clone (it needs CMakeLists.txt with project(ivf2) and vcpkg.json)."
    if not (path / "cmake" / "ivf2Helpers.cmake").is_file():
        return f"The ivf2 clone {path} is too old for the template (no cmake/ivf2Helpers.cmake); update it."
    return None


def this_ivf2_clone() -> Optional[Path]:
    """The ivf2 clone this script is in (tools/ of a clone), if it is in one."""
    try:
        root = Path(__file__).resolve().parents[1]
    except IndexError:
        return None
    return root if check_ivf2_source(root) is None else None


def _read_text(path: Path) -> tuple:
    """Returns (text with '\\n' line ends, original line end)."""
    raw = path.read_bytes().decode("utf-8")
    newline = "\r\n" if "\r\n" in raw else "\n"
    return raw.replace("\r\n", "\n"), newline


def _write_text(path: Path, text: str, newline: str) -> None:
    path.write_bytes(text.replace("\n", newline).encode("utf-8"))


def _fill(text: str, values: dict) -> str:
    def value(match: re.Match) -> str:
        key = match.group(1)
        if key not in values:
            raise ProjectError(f"TEMPLATE_CHANGES uses the unknown placeholder {{{key}}}.")
        return values[key]

    return re.sub(r"\{(\w+)\}", value, text)


def _copy_template(template: Template, target: Path) -> None:
    def ignore(_folder: str, names: list) -> list:
        return [n for n in names if n in IGNORED_NAMES]

    shutil.copytree(template.root, target, ignore=ignore, dirs_exist_ok=True)


def _apply_replacements(manifest: dict, project: Path, values: dict) -> None:
    for entry in manifest.get("replace", []):
        path = project / entry["file"]
        if not path.is_file():
            raise ProjectError(f"The template has no {entry['file']}; {OUT_OF_STEP}.")
        text, newline = _read_text(path)
        old = entry["old"]
        found = text.count(old)
        expected = entry.get("count")
        if found == 0 and entry.get("optional"):
            continue  # text only some versions of the template have
        if found == 0 or (expected is not None and found != expected):
            raise ProjectError(f"{entry['file']} has {found} times {old!r}"
                               + (f" instead of {expected}" if expected is not None else "")
                               + f"; {OUT_OF_STEP}.")
        text = text.replace(old, _fill(entry["new"], values))
        if not entry["new"]:
            text = re.sub(r"\n{3,}", "\n\n", text)
        _write_text(path, text, newline)


def _enable_options(template: Template, project: Path, libraries: list) -> None:
    if not libraries:
        return
    path = project / template.manifest.get("optionsFile", "CMakeLists.txt")
    text, newline = _read_text(path)
    for option in template.options:
        if option.id not in libraries:
            continue
        pattern = re.compile(r"^(option\(\s*" + re.escape(option.cmake) + r"\s+\"[^\"]*\"\s+)OFF(\s*\))", re.M)
        text, count = pattern.subn(r"\1ON\2", text)
        if count != 1:
            raise ProjectError(f"{path.name} has no 'option({option.cmake} \"...\" OFF)'; {OUT_OF_STEP}.")
    _write_text(path, text, newline)


def _check_vanished(manifest: dict, project: Path) -> None:
    tokens = manifest.get("mustVanish", [])
    if not tokens:
        return
    left = []
    for path in sorted(project.rglob("*")):
        if not path.is_file() or ".git" in path.relative_to(project).parts:
            continue
        try:
            text = path.read_bytes().decode("utf-8")
        except UnicodeDecodeError:
            continue  # binary
        for token in tokens:
            if token in text:
                left.append(f"{path.relative_to(project).as_posix()} ({token})")
    if left:
        raise ProjectError("The template's name is left in " + ", ".join(left)
                           + f"; {OUT_OF_STEP}.")


def latest_ivf2_baselines(log: Log = print) -> tuple:
    """Returns (latest commit of ivf2's main branch, the vcpkg baseline ivf2 uses there)."""
    log(f"Looking up the latest ivf2 on GitHub ({IVF2_REPO})...")
    sha = _http_get(f"https://api.github.com/repos/{IVF2_REPO}/commits/main",
                    accept="application/vnd.github.sha").decode("ascii").strip()
    if not re.fullmatch(r"[0-9a-f]{40}", sha):
        raise ProjectError(f"GitHub answered '{sha[:60]}' instead of a commit of {IVF2_REPO}.")
    manifest = json.loads(_http_get(f"https://raw.githubusercontent.com/{IVF2_REPO}/{sha}/vcpkg.json"))
    builtin = manifest.get("builtin-baseline", "")
    if not re.fullmatch(r"[0-9a-f]{40}", builtin):
        raise ProjectError(f"ivf2's vcpkg.json at {sha[:10]} has no builtin-baseline.")
    return sha, builtin


def _update_baselines(project: Path, ivf2_sha: str, builtin: str, log: Log) -> None:
    path = project / "vcpkg-configuration.json"
    if not path.is_file():
        log("  The template has no vcpkg-configuration.json; nothing to update.")
        return
    text, newline = _read_text(path)
    config = json.loads(text)
    changes = []
    default = config.get("default-registry", {}).get("baseline")
    if default:
        changes.append((default, builtin))
    for registry in config.get("registries", []):
        if IVF2_REPO in registry.get("repository", "") and registry.get("baseline"):
            changes.append((registry["baseline"], ivf2_sha))
    for old, new in changes:
        if text.count(f'"{old}"') != 1:
            raise ProjectError(f"Cannot update the baseline {old} in vcpkg-configuration.json.")
        text = text.replace(f'"{old}"', f'"{new}"')
    _write_text(path, text, newline)
    log(f"  ivf2 from commit {ivf2_sha[:10]}, other packages from vcpkg {builtin[:10]}")


def _use_ivf2_source(template: Template, project: Path, clone: Path, log: Log) -> None:
    """CMakeLists.txt can build ivf2 from a clone; CMakeUserPresets.json has presets that do."""
    changes = template.manifest.get("ivf2Source")
    if not changes:
        raise ProjectError("This template cannot build ivf2 from a clone.")

    # CMakeLists.txt: the clone's dependencies before project(), the clone instead of find_package()
    path = project / changes["file"]
    text, newline = _read_text(path)
    anchor, find = changes["insertBefore"], changes["findPackage"]
    for old in (anchor, find):
        if text.count(old) != 1:
            raise ProjectError(f"{path.name} has {text.count(old)} times {old.strip()!r}; {OUT_OF_STEP}.")
    build_options = "".join(f"    set(IVF2_BUILD_{option.id.upper()} ${{{option.cmake}}})\n"
                            for option in template.options)
    text = text.replace(anchor, IVF2_SOURCE_BLOCK + anchor)
    text = text.replace(find, IVF2_SOURCE_FIND.format(build_options=build_options, find_package=find))
    _write_text(path, text, newline)

    # CMakeUserPresets.json: "<preset>-local" for each visible configure preset, and build presets
    presets_path = project / changes["presets"]
    try:
        presets = json.loads(presets_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as e:
        raise ProjectError(f"Cannot read {presets_path.name}: {e}; {OUT_OF_STEP}.") from None
    clone_path = clone.as_posix()
    configure, local_names = [], {}
    for preset in presets.get("configurePresets", []):
        if preset.get("hidden"):
            continue
        name = preset["name"]
        local_names[name] = f"{name}-local"
        configure.append({
            "name": f"{name}-local",
            "displayName": f"{preset.get('displayName', name)}, ivf2 from {clone_path}",
            "inherits": name,
            "cacheVariables": {"IVF2_SOURCE_DIR": clone_path},
        })
    if not configure:
        raise ProjectError(f"{presets_path.name} has no presets; {OUT_OF_STEP}.")
    build = []
    for preset in presets.get("buildPresets", []):
        base = preset.get("configurePreset")
        if base not in local_names:
            continue
        name = preset["name"]
        local = local_names[base] + name[len(base):] if name.startswith(base) else f"{name}-local"
        entry = {"name": local, "configurePreset": local_names[base]}
        if "configuration" in preset:
            entry["configuration"] = preset["configuration"]
        build.append(entry)
    user_presets = {"version": presets.get("version", 6), "configurePresets": configure, "buildPresets": build}
    (project / "CMakeUserPresets.json").write_text(json.dumps(user_presets, indent=2) + "\n", encoding="utf-8")

    # The presets hold a path of this machine: keep them out of the repository
    gitignore = project / changes["gitignore"]
    text = gitignore.read_text(encoding="utf-8") if gitignore.is_file() else ""
    if "CMakeUserPresets.json" not in (line.strip().lstrip("/") for line in text.splitlines()):
        with open(gitignore, "a", encoding="utf-8", newline="") as out:
            out.write(("" if not text or text.endswith("\n") else "\n") + "CMakeUserPresets.json\n")
    log(f"  ivf2 from {clone_path} with the presets " + ", ".join(p["name"] for p in configure))


def _init_git(project: Path, log: Log) -> None:
    git = shutil.which("git")
    if not git:
        log("git was not found; the project has no repository.")
        return

    def run(*args: str) -> subprocess.CompletedProcess:
        return subprocess.run([git, *args], cwd=project, capture_output=True, text=True, timeout=60)

    try:
        if run("init", "-q", "-b", "main").returncode != 0 and run("init", "-q").returncode != 0:
            log("git init failed; the project has no repository.")
            return
        run("add", "-A")
        commit = run("commit", "-q", "-m", "New project from ivf2-template")
        if commit.returncode == 0:
            log("Created a git repository with a first commit.")
        else:
            log("Created a git repository; the first commit failed (" + (commit.stderr.strip().splitlines() or
                                                                       ["unknown error"])[-1]
                + "), so commit the files yourself.")
    except (OSError, subprocess.SubprocessError) as e:
        log(f"git failed ({e}); the project may have no repository.")


def create_project(template: Template, spec: ProjectSpec, log: Log = print) -> Path:
    """Makes the project described by spec. Returns its folder; raises ProjectError."""
    spec = complete_spec(spec, template)
    destination = spec.destination()
    values = {
        "name": spec.name,
        "vcpkg_name": vcpkg_name(spec.name),
        "title": spec.title,
        "description": spec.description,
        "author": spec.author,
        "year": str(datetime.date.today().year),
    }
    baselines = latest_ivf2_baselines(log) if spec.latest_ivf2 else None

    # Built next to its destination and renamed at the end, so a failure leaves nothing behind
    destination.parent.mkdir(parents=True, exist_ok=True)
    staging = Path(tempfile.mkdtemp(prefix=f".{spec.name}-", dir=destination.parent))
    try:
        log(f"Creating {destination}")
        _copy_template(template, staging)
        _apply_replacements(template.manifest, staging, values)
        _enable_options(template, staging, spec.libraries)
        _check_vanished(template.manifest, staging)
        if baselines:
            _update_baselines(staging, *baselines, log)
        if spec.ivf2_source is not None:
            _use_ivf2_source(template, staging, spec.ivf2_source, log)
        if destination.exists():
            destination.rmdir()  # checked to be empty
        staging.rename(destination)
    except BaseException:
        shutil.rmtree(staging, ignore_errors=True)
        raise
    chosen = [o.label for o in template.options if o.id in spec.libraries]
    log("  Libraries: ivf2" + "".join(f", {label}" for label in chosen))
    if spec.git:
        _init_git(destination, log)
    return destination


def next_steps(spec: ProjectSpec) -> str:
    folder = spec.destination()
    local = "-local" if spec.ivf2_source is not None else ""
    if sys.platform == "win32":
        build = (f"  cmake --preset vs{local}\n  cmake --build --preset vs{local}-release\n"
                 f"  build\\vs{local}\\bin\\Release\\{spec.name}.exe")
    else:
        build = (f"  cmake --preset release{local}\n  cmake --build --preset release{local}\n"
                 f"  ./build/release{local}/bin/{spec.name}")
    first = ("the first configure builds ivf2's dependencies" if local
             else "the first configure builds ivf2 and takes a while")
    steps = f"Next steps (with VCPKG_ROOT set; {first}):\n  cd {folder}\n{build}"
    if local:
        steps += ("\nThe presets without -local use the vcpkg package instead of the clone "
                  "(for others who build the project).")
    return steps


# --------------------------------------------------------------------------------------------
# Terminal
# --------------------------------------------------------------------------------------------

def _ask(question: str, default: str = "") -> str:
    suffix = f" [{default}]" if default else ""
    answer = input(f"{question}{suffix}: ").strip()
    return answer or default


def _ask_yes(question: str, default: bool) -> bool:
    hint = "Y/n" if default else "y/N"
    while True:
        answer = input(f"{question} [{hint}]: ").strip().lower()
        if not answer:
            return default
        if answer in ("y", "yes"):
            return True
        if answer in ("n", "no"):
            return False
        print("  Answer y or n.")


def ask_in_terminal(template: Template, spec: ProjectSpec) -> Optional[ProjectSpec]:
    """Asks for what spec leaves open. Returns None if the user says no at the end."""
    print(f"New ivf2 project from {template.source}\n")
    while True:
        spec.name = _ask("Project name (letters, digits, _ and -)", spec.name)
        problem = check_name(spec.name)
        if not problem:
            break
        print(f"  {problem}")
    while True:
        spec.title = _ask("Window title", spec.title or default_title(spec.name))
        problem = check_text("window title", spec.title)
        if not problem:
            break
        print(f"  {problem}")
    while True:
        spec.description = _ask("Description", spec.description or template.manifest.get("defaults", {}).get(
            "description", ""))
        problem = check_text("description", spec.description)
        if not problem:
            break
        print(f"  {problem}")
    spec.location = Path(_ask("Create it in the folder", str(spec.location)))
    spec.author = _ask("Author (for the licence)", spec.author or default_author())

    if template.options:
        print("\nOptional ivf2 libraries (each can be switched on later with its CMake option):")
        chosen = []
        for option in template.options:
            print(f"  {option.label}: {option.description}")
            if _ask_yes(f"  Use {option.label.lower()} ({option.cmake})?", option.id in spec.libraries):
                chosen.append(option.id)
        spec.libraries = chosen
    print()
    spec.latest_ivf2 = _ask_yes("Use the latest ivf2 release instead of the template's", spec.latest_ivf2)
    if _ask_yes("Also build ivf2 from a local clone (presets *-local)", spec.ivf2_source is not None):
        suggestion = spec.ivf2_source or this_ivf2_clone()
        while True:
            answer = _ask("  Folder of the ivf2 clone", str(suggestion) if suggestion else "")
            problem = check_ivf2_source(Path(answer)) if answer else "Enter the folder of an ivf2 clone."
            if not problem:
                spec.ivf2_source = Path(answer)
                break
            print(f"  {problem}")
    else:
        spec.ivf2_source = None
    spec.git = _ask_yes("Create a git repository", spec.git)
    print()
    return spec if _ask_yes(f"Create {spec.destination()}", True) else None


# --------------------------------------------------------------------------------------------
# Qt
# --------------------------------------------------------------------------------------------

def load_qt() -> Optional[SimpleNamespace]:
    """qtpy (any binding), PySide6 or PyQt6, whichever imports first; None without Qt."""
    for package in ("qtpy", "PySide6", "PyQt6"):
        if importlib.util.find_spec(package) is None:
            continue
        try:
            core = importlib.import_module(f"{package}.QtCore")
            gui = importlib.import_module(f"{package}.QtGui")
            widgets = importlib.import_module(f"{package}.QtWidgets")
        except Exception:  # installed but broken, or qtpy without a binding
            continue
        return SimpleNamespace(QtCore=core, QtGui=gui, QtWidgets=widgets, binding=package)
    return None


def has_display() -> bool:
    """False where Qt could not open a window (Linux without X11 or Wayland, as over SSH)."""
    if sys.platform.startswith("linux") or sys.platform.startswith("freebsd"):
        return bool(os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")
                    or os.environ.get("QT_QPA_PLATFORM"))
    return True


def _qenum(scope, group: str, name: str):
    """Qt 6 scoped enum (scope.group.name), or the Qt 5 spelling (scope.name) under qtpy."""
    holder = getattr(scope, group, None)
    if holder is not None and hasattr(holder, name):
        return getattr(holder, name)
    return getattr(scope, name)


def make_qt_dialog(qt: SimpleNamespace, template: Template, spec: ProjectSpec):
    """The dialog: fields for spec, a Create button and a log. Created after QApplication."""
    QtCore, QtGui, QtWidgets = qt.QtCore, qt.QtGui, qt.QtWidgets

    class NewProjectDialog(QtWidgets.QDialog):
        def __init__(self) -> None:
            super().__init__()
            self.created: Optional[Path] = None
            self.title_edited = bool(spec.title)
            self.setWindowTitle("New ivf2 project")
            self.setMinimumWidth(560)

            layout = QtWidgets.QVBoxLayout(self)
            heading = QtWidgets.QLabel("<b>New ivf2 project</b><br>"
                                       f"<span style='color:gray'>From {template.source}</span>")
            layout.addWidget(heading)

            form = QtWidgets.QFormLayout()
            self.name = QtWidgets.QLineEdit(spec.name)
            self.name.setPlaceholderText("my_app")
            self.title = QtWidgets.QLineEdit(spec.title)
            self.description = QtWidgets.QLineEdit(spec.description or template.manifest.get("defaults", {}).get(
                "description", ""))
            self.location = QtWidgets.QLineEdit(str(spec.location))
            self.browse_button = QtWidgets.QPushButton("Browse...")
            self.browse_button.clicked.connect(self.browse)
            row = QtWidgets.QHBoxLayout()
            row.addWidget(self.location, 1)
            row.addWidget(self.browse_button)
            self.author = QtWidgets.QLineEdit(spec.author or default_author())
            form.addRow("Project name:", self.name)
            form.addRow("Window title:", self.title)
            form.addRow("Description:", self.description)
            form.addRow("Location:", row)
            form.addRow("Author:", self.author)
            layout.addLayout(form)

            self.libraries = {}
            if template.options:
                group = QtWidgets.QGroupBox("Optional ivf2 libraries")
                grid = QtWidgets.QVBoxLayout(group)
                for option in template.options:
                    box = QtWidgets.QCheckBox(option.label)
                    box.setChecked(option.id in spec.libraries)
                    box.setToolTip(f"CMake option {option.cmake}")
                    note = QtWidgets.QLabel(option.description)
                    note.setStyleSheet("color: gray; margin-left: 22px")
                    note.setWordWrap(True)
                    grid.addWidget(box)
                    grid.addWidget(note)
                    self.libraries[option.id] = box
                layout.addWidget(group)

            group = QtWidgets.QGroupBox("Project")
            column = QtWidgets.QVBoxLayout(group)
            self.latest = QtWidgets.QCheckBox("Use the latest ivf2 release instead of the template's (looks it up "
                                              "on GitHub)")
            self.latest.setChecked(spec.latest_ivf2)
            self.git = QtWidgets.QCheckBox("Create a git repository with a first commit")
            self.git.setChecked(spec.git and shutil.which("git") is not None)
            self.git.setEnabled(shutil.which("git") is not None)
            clone = spec.ivf2_source or this_ivf2_clone()
            self.use_clone = QtWidgets.QCheckBox("Also build ivf2 from a local clone (presets *-local):")
            self.use_clone.setChecked(spec.ivf2_source is not None)
            self.use_clone.setToolTip("ivf2 is built with the project from this folder, so changes in the clone "
                                      "are picked up. The normal presets still use the vcpkg package.")
            self.clone = QtWidgets.QLineEdit(str(clone) if clone else "")
            self.clone.setPlaceholderText("Folder of an ivf2 clone")
            self.clone_button = QtWidgets.QPushButton("Browse...")
            self.clone_button.clicked.connect(self.browse_clone)
            clone_row = QtWidgets.QHBoxLayout()
            clone_row.setContentsMargins(22, 0, 0, 0)
            clone_row.addWidget(self.clone, 1)
            clone_row.addWidget(self.clone_button)
            column.addWidget(self.latest)
            column.addWidget(self.use_clone)
            column.addLayout(clone_row)
            column.addWidget(self.git)
            layout.addWidget(group)

            self.status = QtWidgets.QLabel()
            self.status.setWordWrap(True)
            layout.addWidget(self.status)

            self.log = QtWidgets.QPlainTextEdit()
            self.log.setReadOnly(True)
            self.log.setFont(QtGui.QFontDatabase.systemFont(_qenum(QtGui.QFontDatabase, "SystemFont", "FixedFont")))
            self.log.setVisible(False)
            self.log.setMinimumHeight(140)
            layout.addWidget(self.log)

            buttons = QtWidgets.QDialogButtonBox()
            self.create = buttons.addButton("Create", _qenum(QtWidgets.QDialogButtonBox, "ButtonRole", "AcceptRole"))
            self.open = buttons.addButton("Open folder", _qenum(QtWidgets.QDialogButtonBox, "ButtonRole",
                                                                "ActionRole"))
            self.open.setVisible(False)
            close = buttons.addButton(_qenum(QtWidgets.QDialogButtonBox, "StandardButton", "Close"))
            self.create.setDefault(True)
            self.create.clicked.connect(self.create_project)
            self.open.clicked.connect(self.open_folder)
            close.clicked.connect(self.reject)
            layout.addWidget(buttons)

            self.name.textChanged.connect(self.name_changed)
            self.title.textEdited.connect(self.title_changed)
            for edit in (self.title, self.description, self.location, self.clone):
                edit.textChanged.connect(self.validate)
            self.use_clone.toggled.connect(self.clone_toggled)
            self.clone_toggled(self.use_clone.isChecked())
            self.name_changed(self.name.text())

        def name_changed(self, text: str) -> None:
            if not self.title_edited:
                self.title.setText(default_title(text.strip()))
            self.validate()

        def title_changed(self, text: str) -> None:
            self.title_edited = bool(text)

        def browse(self) -> None:
            folder = QtWidgets.QFileDialog.getExistingDirectory(self, "Create the project in", self.location.text())
            if folder:
                self.location.setText(folder)

        def clone_toggled(self, on: bool) -> None:
            self.clone.setEnabled(on)
            self.clone_button.setEnabled(on)
            self.validate()

        def browse_clone(self) -> None:
            folder = QtWidgets.QFileDialog.getExistingDirectory(self, "ivf2 clone", self.clone.text())
            if folder:
                self.clone.setText(folder)

        def current_spec(self) -> ProjectSpec:
            return ProjectSpec(name=self.name.text().strip(), title=self.title.text(),
                               description=self.description.text(), location=Path(self.location.text().strip()),
                               libraries=[k for k, box in self.libraries.items() if box.isChecked()],
                               author=self.author.text(), latest_ivf2=self.latest.isChecked(),
                               git=self.git.isChecked(),
                               ivf2_source=Path(self.clone.text().strip()) if self.use_clone.isChecked()
                               and self.clone.text().strip() else None)

        def problem(self) -> Optional[str]:
            s = self.current_spec()
            if self.created is not None:
                return None
            problem = check_name(s.name) if s.name else "Enter a project name."
            problem = problem or check_text("window title", s.title) or check_text("description", s.description)
            if not problem and not str(s.location).strip():
                problem = "Choose a location."
            if not problem and self.use_clone.isChecked():
                problem = (check_ivf2_source(s.ivf2_source) if s.ivf2_source is not None
                           else "Choose the folder of the ivf2 clone.")
            if not problem:
                d = s.destination()
                if d.exists() and (not d.is_dir() or any(d.iterdir())):
                    problem = f"{d} exists and is not empty."
            return problem

        def validate(self) -> None:
            if self.created is not None:
                return
            problem = self.problem()
            self.create.setEnabled(problem is None)
            if problem:
                self.status.setStyleSheet("color: #c0392b")
                self.status.setText(problem)
            else:
                self.status.setStyleSheet("color: gray")
                self.status.setText(f"Creates {self.current_spec().destination()}")

        def inputs(self) -> list:
            return [self.name, self.title, self.description, self.location, self.browse_button, self.author,
                    self.latest, self.use_clone, self.clone, self.clone_button, self.git, *self.libraries.values()]

        def append(self, text: str) -> None:
            self.log.setVisible(True)
            self.log.appendPlainText(text)
            QtWidgets.QApplication.processEvents()

        def create_project(self) -> None:
            if self.problem():
                return
            s = self.current_spec()
            for widget in self.inputs():
                widget.setEnabled(False)
            self.create.setEnabled(False)
            QtWidgets.QApplication.setOverrideCursor(_qenum(QtCore.Qt, "CursorShape", "WaitCursor"))
            try:
                self.created = create_project(template, s, log=self.append)
            except ProjectError as e:
                self.append(f"Error: {e}")
                for widget in self.inputs():
                    widget.setEnabled(widget is not self.git or shutil.which("git") is not None)
                self.clone_toggled(self.use_clone.isChecked())
                return
            finally:
                QtWidgets.QApplication.restoreOverrideCursor()
            self.append("")
            self.append(next_steps(s))
            self.status.setStyleSheet("color: #27ae60")
            self.status.setText(f"Created {self.created}")
            self.create.setVisible(False)
            self.open.setVisible(True)
            self.open.setDefault(True)

        def open_folder(self) -> None:
            if self.created is not None:
                QtGui.QDesktopServices.openUrl(QtCore.QUrl.fromLocalFile(str(self.created)))

    return NewProjectDialog()


def run_qt(qt: SimpleNamespace, template: Template, spec: ProjectSpec) -> int:
    app = qt.QtWidgets.QApplication.instance() or qt.QtWidgets.QApplication(sys.argv[:1])
    dialog = make_qt_dialog(qt, template, spec)
    exec_dialog = getattr(dialog, "exec", None) or getattr(dialog, "exec_")
    exec_dialog()
    app.processEvents()
    if dialog.created is None:
        return 1
    print(f"Created {dialog.created}")
    return 0


# --------------------------------------------------------------------------------------------
# Command line
# --------------------------------------------------------------------------------------------

def parse_args(argv: Optional[list]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        prog="ivf2_new_project.py",
        description="Create an ivf2 application project from the template ivf2-template. Without a "
                    "name it opens a window (with Qt for Python) or asks in the terminal.",
        epilog="Example: ivf2_new_project.py my_viewer --with vis,proc --dir ~/projects")
    parser.add_argument("name", nargs="?", default="", help="project name: CMake project, program and folder")
    parser.add_argument("--title", default="", help="window title (default: made from the name)")
    parser.add_argument("--description", default="", help="one-line description for CMake and vcpkg")
    parser.add_argument("--dir", default=".", help="folder to create the project in (default: here)")
    parser.add_argument("--with", dest="libraries", action="append", default=[], metavar="LIBS",
                        help="optional ivf2 libraries, comma-separated or repeated, or 'all' "
                             "(see --list-libraries)")
    parser.add_argument("--author", default="", help="name in the licence (default: git's user.name)")
    parser.add_argument("--latest-ivf2", action="store_true",
                        help="use the latest ivf2 release (ivf2's main branch) instead of the template's")
    parser.add_argument("--ivf2-source", default="", metavar="DIR",
                        help="also build ivf2 from this clone: presets *-local in CMakeUserPresets.json "
                             "(the other presets keep using the vcpkg package)")
    parser.add_argument("--no-git", action="store_true", help="don't create a git repository")
    parser.add_argument("--template", default=TEMPLATE_REPO,
                        help=f"template folder or GitHub repository (default: {TEMPLATE_REPO})")
    parser.add_argument("--ref", default="main", help="branch, tag or commit of the template (default: main)")
    parser.add_argument("--list-libraries", action="store_true", help="list the optional libraries and exit")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--gui", action="store_true", help="open the window (needs qtpy, PySide6 or PyQt6)")
    mode.add_argument("--no-gui", action="store_true", help="never open a window")
    return parser.parse_args(argv)


def _libraries(values: list, template: Template) -> list:
    chosen = []
    for value in values:
        for item in value.split(","):
            item = item.strip().lower()
            if item == "all":
                chosen.extend(template.option_ids())
            elif item:
                chosen.append(item)
    return list(dict.fromkeys(chosen))


def main(argv: Optional[list] = None) -> int:
    args = parse_args(argv)
    try:
        template = load_template(args.template, args.ref, log=lambda m: print(m, file=sys.stderr))
    except ProjectError as e:
        print(f"Error: {e}", file=sys.stderr)
        return 1
    try:
        if args.list_libraries:
            for option in template.options:
                print(f"{option.id:10} {option.label}: {option.description}")
            return 0
        spec = ProjectSpec(name=args.name, title=args.title, description=args.description,
                           location=Path(args.dir).expanduser().resolve(),
                           libraries=_libraries(args.libraries, template), author=args.author,
                           latest_ivf2=args.latest_ivf2, git=not args.no_git,
                           ivf2_source=Path(args.ivf2_source) if args.ivf2_source else None)

        if args.gui or (not args.name and not args.no_gui):
            qt = load_qt()
            if qt is not None and has_display():
                return run_qt(qt, template, spec)
            if args.gui:
                print("Error: the window needs Qt for Python and a display: pip install PySide6"
                      if qt is None else "Error: there is no display to open the window on.", file=sys.stderr)
                return 1
        if not args.name:
            if not sys.stdin.isatty():
                print("Error: no project name, and no terminal to ask in; see --help.", file=sys.stderr)
                return 1
            answered = ask_in_terminal(template, spec)
            if answered is None:
                print("Nothing created.")
                return 1
            spec = answered
        folder = create_project(template, spec)
        print(f"\nCreated {folder}\n")
        print(next_steps(spec))
        return 0
    except ProjectError as e:
        print(f"Error: {e}", file=sys.stderr)
        return 1
    except (KeyboardInterrupt, EOFError):
        print("\nCancelled; nothing created.", file=sys.stderr)
        return 1
    finally:
        template.cleanup()


if __name__ == "__main__":
    sys.exit(main())
