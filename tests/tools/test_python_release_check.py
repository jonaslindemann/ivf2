"""Tests of tools/python_release_check.py without installing anything (versions, pip arguments,
--dry-run).

Run: python -B tests/tools/test_python_release_check.py (ctest runs it as test_python_release_check).
"""

import io
import sys
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import python_release_check as tool  # noqa: E402


class PythonReleaseCheckTest(unittest.TestCase):
    def test_versions(self) -> None:
        self.assertEqual(tool.python_version("2.0.0"), "2.0.0")
        self.assertEqual(tool.python_version("2.0.0-alpha.2"), "2.0.0a2")
        self.assertEqual(tool.python_version("2.0.0-beta.4"), "2.0.0b4")
        self.assertEqual(tool.python_version("2.0.0-rc.1"), "2.0.0rc1")
        with self.assertRaises(ValueError):
            tool.python_version("2.0")

    def test_checkout_version_is_valid(self) -> None:
        self.assertRegex(tool.checkout_version(), r"^\d+\.\d+\.\d+((a|b|rc)\d+)?$")

    def test_install_arguments(self) -> None:
        test = tool.install_command("testpypi", "2.0.0rc1")
        self.assertIn(tool.TEST_PYPI, test)
        self.assertIn(tool.PYPI, test)
        self.assertEqual(test[-1], "ivf2==2.0.0rc1")
        self.assertEqual(tool.install_command("pypi", "2.0.0")[-1], "ivf2==2.0.0")
        self.assertEqual(tool.install_command("local", "2.0.0"), [str(tool.ROOT)])
        self.assertTrue(tool.install_command("dist/ivf2.whl", "2.0.0")[-1].endswith("ivf2.whl"))
        with self.assertRaises(ValueError):
            tool.install_command("somewhere", "2.0.0")

    def test_dry_run(self) -> None:
        out = io.StringIO()
        with redirect_stdout(out):
            code = tool.main(["--dry-run", "--version", "2.0.0rc1", "--no-interactive"])
        self.assertEqual(code, 0)
        self.assertIn("ivf2==2.0.0rc1", out.getvalue())
        self.assertIn("pytest", out.getvalue())

    def test_bad_source_is_an_argument_error(self) -> None:
        with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            tool.main(["--dry-run", "--source", "nowhere"])


if __name__ == "__main__":
    unittest.main()
