#!/usr/bin/env python
"""Guard of tools/build.py: the options that select what windows modern builds.

Usage:
  python tools/test_build_options.py

--arch, --net and --target choose the architecture, the .NET target (net8, net10 or net11) and whether the C++
test executables of the backend are built (--target app leaves them out). The options that do not go with
the target asked for are refused. Nothing is built: the tests only read the options and the project files.
Standard library only (Python 3.8+).
"""
import contextlib
import io
import json
import re
import unittest
from pathlib import Path

import build
import run_ui_tests
import verify


class WinuiSelectionTest(unittest.TestCase):
    def test_default_selects_every_architecture_and_target_with_tests(self):
        archs, targets, tests = build.winui_selection("all", "all", "all")
        self.assertEqual([a[0] for a in archs], ["x64", "arm64"])
        self.assertEqual([t[0] for t in targets], ["net8", "net10", "net11"])
        self.assertTrue(tests)

    def test_x64_and_net10_only(self):
        archs, targets, tests = build.winui_selection("x64", "net10", "all")
        self.assertEqual([a[0] for a in archs], ["x64"])
        self.assertEqual([t[0] for t in targets], ["net10"])
        self.assertTrue(tests)

    def test_net11_only(self):
        _archs, targets, _tests = build.winui_selection("all", "net11", "app")
        self.assertEqual([t[0] for t in targets], ["net11"])

    def test_every_target_is_a_target_framework_of_the_project(self):
        text = build.WINUI_PROJECT.read_text(encoding="utf-8")
        listed = re.search(r"<TargetFrameworks>([^<]*)</TargetFrameworks>", text).group(1).split(";")
        for _name, framework in build.WINUI_TARGETS:
            self.assertIn(framework, listed)

    def test_the_pinned_sdk_builds_net11(self):
        pinned = json.loads((build.WINUI_DIR / "global.json").read_text(encoding="utf-8"))["sdk"]["version"]
        self.assertEqual(int(pinned.split(".")[0]), 11)

    def test_the_test_double_is_a_net11_build(self):
        self.assertEqual((build.WINUI_TEST_DOUBLE_TARGET, build.WINUI_TEST_DOUBLE_ARCH), ("net11", "x64"))

    def test_the_runners_look_for_the_double_where_the_build_writes_it(self):
        folder = "%s-%s" % (build.WINUI_TEST_DOUBLE_TARGET, build.WINUI_TEST_DOUBLE_ARCH)
        for exe in (verify.DOUBLE_EXE, Path(run_ui_tests.DEFAULT_DOUBLE_EXE)):
            self.assertEqual((exe.parent.name, exe.parent.parent.name), (folder, build.WINUI_TEST_DOUBLE_FOLDER))

    def test_target_app_leaves_the_tests_out(self):
        _archs, _targets, tests = build.winui_selection("all", "all", "app")
        self.assertFalse(tests)


class ParseOptionsTest(unittest.TestCase):
    def parse(self, *argv):
        # argparse writes its refusals to stderr: keep the test output clean.
        with contextlib.redirect_stderr(io.StringIO()):
            return build.parse_options(list(argv))

    def test_windows_modern_takes_the_three_options(self):
        args = self.parse("windows", "modern", "--arch", "x64", "--net", "net10", "--target", "app")
        self.assertEqual((args.arch, args.net, args.target), ("x64", "net10", "app"))

    def test_the_options_default_to_all(self):
        args = self.parse("windows", "modern")
        self.assertEqual((args.arch, args.net, args.target), ("all", "all", "all"))

    def test_linux_legacy_keeps_its_architectures(self):
        self.assertEqual(self.parse("linux", "legacy", "--arch", "i686").arch, "i686")

    def test_windows_modern_refuses_a_linux_architecture(self):
        with self.assertRaises(SystemExit):
            self.parse("windows", "modern", "--arch", "i686")

    def test_linux_legacy_refuses_a_windows_architecture(self):
        with self.assertRaises(SystemExit):
            self.parse("linux", "legacy", "--arch", "x64")

    def test_net_and_target_are_refused_outside_windows_modern(self):
        with self.assertRaises(SystemExit):
            self.parse("linux", "legacy", "--net", "net10")
        with self.assertRaises(SystemExit):
            self.parse("macos", "modern", "--target", "app")

    def test_the_test_double_takes_none_of_the_three_options(self):
        self.parse("windows", "modern", "--ui-test-double")
        with self.assertRaises(SystemExit):
            self.parse("windows", "modern", "--ui-test-double", "--net", "net8")


if __name__ == "__main__":
    unittest.main()
