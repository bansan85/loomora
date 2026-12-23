#!/usr/bin/env python
"""Guard of tools/run_ui_tests.py: the "requires" key of a scenario file (spec 014, decision Q32).

Usage:
  python tools/test_run_ui_tests.py

A scenario that declares "requires": "gpu-engine" is a SKIP line with its reason on a build without the GPU engine,
and runs on a build with it. The build is read through a function that the tests replace: no program is launched and
no library is loaded. Standard library only (Python 3.8+).
"""
import os
import tempfile
import unittest

import run_ui_tests

NAME = "string-engine-gpu-usable"


def with_scenario(text, action):
    """Calls action(path) with the path of a scenario file that holds text, in a temporary folder removed afterwards."""
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, NAME + ".json")
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return action(path)


def no_probe(exe):
    raise AssertionError("the build must not be read for a scenario without requires")


class RequiresKeyTest(unittest.TestCase):
    def requires_of_text(self, text):
        return with_scenario(text, run_ui_tests.requires_of)

    def test_requires_of_reads_the_key(self):
        self.assertEqual(self.requires_of_text('{"name": "x", "requires": "gpu-engine"}'), "gpu-engine")

    def test_requires_of_is_none_without_the_key(self):
        self.assertIsNone(self.requires_of_text('{"name": "x"}'))

    def test_requires_of_is_none_for_an_unreadable_file(self):
        self.assertIsNone(run_ui_tests.requires_of(os.path.join(tempfile.gettempdir(), "no-such-scenario.json")))


class RequirementResultTest(unittest.TestCase):
    def result(self, text, probe):
        return with_scenario(text, lambda path: run_ui_tests.requirement_result(NAME, path, "Loomora.WinUI.exe", probe))

    def test_gpu_scenario_is_skipped_on_a_build_without_the_engine(self):
        status, lines = self.result('{"requires": "gpu-engine"}', lambda exe: False)
        self.assertEqual(status, run_ui_tests.SKIP)
        self.assertEqual(lines, ["SKIP %s/requires needs a build with the GPU engine" % NAME])

    def test_gpu_scenario_runs_on_a_build_with_the_engine(self):
        self.assertIsNone(self.result('{"requires": "gpu-engine"}', lambda exe: True))

    def test_scenario_without_requires_is_not_read_from_the_build(self):
        self.assertIsNone(self.result('{"name": "x"}', no_probe))

    def test_unknown_requirement_is_a_failed_spec(self):
        status, lines = self.result('{"requires": "gpu-engne"}', lambda exe: True)
        self.assertEqual(status, run_ui_tests.FAIL)
        self.assertEqual(len(lines), 1)
        self.assertTrue(lines[0].startswith("FAIL %s/spec " % NAME), lines[0])
        self.assertIn("unknown requirement", lines[0])

    def test_unreadable_build_is_a_skip_with_the_reason(self):
        def unreadable(exe):
            raise OSError("loomora.dll cannot be loaded")

        status, lines = self.result('{"requires": "gpu-engine"}', unreadable)
        self.assertEqual(status, run_ui_tests.SKIP)
        self.assertEqual(len(lines), 1)
        self.assertIn("cannot read the GPU report", lines[0])
        self.assertIn("loomora.dll cannot be loaded", lines[0])


class GpuReportTest(unittest.TestCase):
    def test_build_without_the_engine_reports_no_gpu_engine(self):
        report = '{"usable":false,"adapter":"","software":false,"feature_level":"","dedicated_mb":0,' \
                 '"budget_mb":0,"max_buffer_mb":0,"reason":"This build has no GPU engine."}'
        self.assertFalse(run_ui_tests.gpu_report_has_engine(report))

    def test_build_with_an_unusable_gpu_has_the_engine(self):
        report = '{"usable":false,"reason":"No graphics driver found."}'
        self.assertTrue(run_ui_tests.gpu_report_has_engine(report))

    def test_build_with_a_usable_gpu_has_the_engine(self):
        report = '{"usable":true,"adapter":"Test adapter","reason":""}'
        self.assertTrue(run_ui_tests.gpu_report_has_engine(report))


if __name__ == "__main__":
    unittest.main()
