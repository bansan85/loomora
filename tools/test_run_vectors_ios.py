#!/usr/bin/env python
"""Tests of the iOS simulator launcher of tools/run_vectors.py: a launch that simctl refuses, and a UI
that writes no probe line, are reported with simctl's status and output and the state of the UI process.

Run:  python tools/test_run_vectors_ios.py
Standard library only. No simulator and no build: simctl and the process check are replaced on the
launcher instance, the launch arguments are not checked here.
"""
import argparse
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import run_vectors  # noqa: E402

UDID = "8670E6AF-5319-4748-8377-A0562972F623"
BUNDLE_ID = "fr.bansan.loomora.probe.modern"


class FakeSimulatorLauncher(run_vectors.IOSSimulatorLauncher):
    """A launcher whose `simctl launch` answers `launch_reply` (status, stdout, stderr) and which
    writes no output file; `alive` is the number of UI processes the process check finds."""

    def __init__(self, launch_reply, alive):
        run_vectors.IOSSimulatorLauncher.__init__(self, argparse.Namespace(exe=None, udid=UDID))
        self.bundle_id = BUNDLE_ID
        self.launch_reply = launch_reply
        self.alive = alive
        self.commands = []
        self.hangs = ["diagnostics already taken"]  # the hang report is not under test here

    def _simctl(self, *cmd, **kwargs):
        self.commands.append(cmd[0])
        if cmd[0] == "launch":
            return self.launch_reply
        return 0, "", ""

    def _alive(self):
        return self.alive


class IOSLaunchReportTest(unittest.TestCase):

    def test_launch_refused_by_simctl_reports_status_and_stderr(self):
        launcher = FakeSimulatorLauncher(
            (1, "", "Unable to launch fr.bansan.loomora.probe.modern: FBSOpenApplicationErrorDomain code 4"), 0)
        result = launcher.run("Coucou", timeout=5)
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.error.startswith("simctl launch failed (exit 1)"), result.error)
        self.assertIn("FBSOpenApplicationErrorDomain code 4", result.error)
        self.assertEqual(launcher.commands, ["launch"], "a refused launch waits for nothing and terminates nothing")

    def test_no_probe_line_reports_launch_status_and_ui_gone(self):
        launcher = FakeSimulatorLauncher((0, "%s: 6285\n" % BUNDLE_ID, ""), 0)
        result = launcher.run("", timeout=0.3)
        self.assertIsNotNone(result.error)
        self.assertIn("the UI did not write its line within 0.3 s", result.error)
        self.assertIn("simctl launch exit 0", result.error)
        self.assertIn("6285", result.error, "simctl's stdout names the launched process")
        self.assertIn("UI process alive: no", result.error)
        self.assertIn("no complete line in the output files", result.error)
        self.assertEqual(launcher.commands, ["launch", "terminate"])

    def test_no_probe_line_with_ui_still_alive_says_so(self):
        launcher = FakeSimulatorLauncher((0, "%s: 6285\n" % BUNDLE_ID, ""), 1)
        result = launcher.run("Coucou", timeout=0.3)
        self.assertIn("UI process alive: yes", result.error)


if __name__ == "__main__":
    unittest.main()
