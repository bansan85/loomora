#!/usr/bin/env python
"""Guard of tools/verify.py: the check `tools-tests` runs every Python test and every script self-test of the repository.

Usage:
  python tools/test_verify_tools_tests.py

verify.tools_tests() finds the tests by looking at the files, so a new tools/test_*.py or a new `--selftest` flag is run
without an edit of verify.py. The tests below fail when a test file or a self-test is left out, or when a script that
is left out on purpose is not named in verify.py. Nothing is run: the tests only read the files.
Standard library only (Python 3.8+).
"""
import re
import unittest
from pathlib import Path

import verify

TOOLS = Path(__file__).resolve().parent
EXPLODED_VIEW = TOOLS.parent / "ui" / "assets" / "exploded-view"
SELFTEST_FLAG = re.compile(r'add_argument\("(--self-?test)"|"(--self-?test)" in argv')


def scripts_with_selftest():
    """{file name: flag} of the scripts of tools/ that declare a self-test flag."""
    found = {}
    for path in sorted(TOOLS.glob("*.py")):
        match = SELFTEST_FLAG.search(path.read_text(encoding="utf-8"))
        if match and not path.name.startswith("test_"):
            found[path.name] = match.group(1) or match.group(2)
    return found


class ToolsTestsTest(unittest.TestCase):
    def setUp(self):
        self.tests = verify.tools_tests()

    def test_every_test_file_of_tools_is_run(self):
        run = {t.label for t in self.tests}
        expected = {p.stem for p in TOOLS.glob("test_*.py")} - set(verify.TEST_ELSEWHERE)
        self.assertEqual(sorted(expected - run), [])

    def test_a_test_file_with_a_check_of_its_own_is_not_run_twice(self):
        run = {t.label for t in self.tests}
        for stem, check in verify.TEST_ELSEWHERE.items():
            self.assertNotIn(stem, run)
            self.assertTrue((TOOLS / (stem + ".py")).is_file(), stem + " does not exist")
            self.assertIn(stem, (TOOLS / "verify.py").read_text(encoding="utf-8"), "no check " + check + " runs " + stem)

    def test_the_test_of_the_exploded_view_is_run_from_its_folder(self):
        matching = [t for t in self.tests if t.label == "test_gen_overview"]
        self.assertEqual(len(matching), 1)
        self.assertEqual(matching[0].cwd, EXPLODED_VIEW)
        self.assertEqual(matching[0].args, ("-m", "unittest", "test_gen_overview"))

    def test_every_selftest_flag_is_run_with_the_flag_of_its_script(self):
        run = {t.label: t.args for t in self.tests}
        for name, flag in scripts_with_selftest().items():
            if name in verify.SELFTEST_EXEMPT or name in verify.SELFTEST_ELSEWHERE:
                continue
            label = name[:-3] + " " + flag
            self.assertIn(label, run, name + " declares " + flag + " and is not run")
            self.assertEqual(run[label], (str(TOOLS / name), flag))

    def test_a_script_left_out_is_named_in_verify(self):
        for name in scripts_with_selftest():
            run = any(t.label.startswith(name[:-3] + " ") for t in self.tests)
            named = name in verify.SELFTEST_EXEMPT or name in verify.SELFTEST_ELSEWHERE
            self.assertTrue(run or named, name + " is neither run nor named as left out")
            self.assertFalse(run and named, name + " is run and also named as left out")

    def test_left_out_scripts_exist(self):
        for name in list(verify.SELFTEST_EXEMPT) + list(verify.SELFTEST_ELSEWHERE):
            self.assertTrue((TOOLS / name).is_file(), name + " does not exist")

    def test_no_test_is_run_twice(self):
        labels = [t.label for t in self.tests]
        self.assertEqual(len(labels), len(set(labels)))


if __name__ == "__main__":
    unittest.main()
