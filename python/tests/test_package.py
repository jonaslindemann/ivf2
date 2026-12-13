"""The installed package: version and licences (no OpenGL needed)."""

import importlib.metadata
import pathlib
import re

import ivf2


def test_version_is_the_library_version_in_pythons_form():
    # 2.0.0-beta.4 of the library is 2.0.0b4 (PEP 440)
    expected = re.sub(r"-(alpha|beta|rc)\.?", lambda m: {"alpha": "a", "beta": "b", "rc": "rc"}[m.group(1)],
                      ivf2.__cpp_version__)
    assert ivf2.__version__ == expected
    assert importlib.metadata.version("ivf2") == expected


def test_licences_of_everything_in_the_wheel():
    licences = pathlib.Path(ivf2.__file__).parent / "licenses"
    names = {path.stem for path in licences.glob("*.txt")}
    # Linked into the module on every platform (THIRD_PARTY_NOTICES.md, "Python wheels")
    for name in ["nanobind", "glfw3", "glad", "glm", "imgui", "implot", "assimp", "freetype", "stb",
                 "nlohmann-json", "miniaudio", "cgltf", "reactphysics3d", "zlib", "miniz", "pugixml"]:
        assert name in names, f"no licence for {name} in {licences}"
    for path in licences.glob("*.txt"):
        assert path.stat().st_size > 0, path
    # Build tools of vcpkg are not in the wheel, and the LGPL generator library never is
    assert not any(name.startswith("vcpkg-") or name == "generator" for name in names)

    distribution = importlib.metadata.distribution("ivf2")
    files = {pathlib.PurePath(str(f)).name for f in distribution.files or []}
    assert {"LICENSE", "THIRD_PARTY_NOTICES.md", "MIT.txt", "OFL-1.1.txt", "Apache-2.0.txt"} <= files


def test_fonts_are_part_of_the_package():
    fonts = pathlib.Path(ivf2.__file__).parent / "data" / "fonts"
    assert (fonts / "Gidole-Regular.ttf").is_file()
    assert (fonts / "License.txt").is_file()
