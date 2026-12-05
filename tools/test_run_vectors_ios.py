#!/usr/bin/env python
"""Tests of the iOS simulator launcher of tools/run_vectors.py: the probe line of a UI that exits
without writing it to the output files is read from the unified log; a launch that simctl refuses,
and a UI still running at the timeout, are reported with simctl's status and output and the state
of the UI process.

Run:  python tools/test_run_vectors_ios.py
Standard library only. No simulator and no build: simctl and the process checks are replaced on the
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
PID = 6285
LAUNCH_STDOUT = "%s: %d\n" % (BUNDLE_ID, PID)  # what simctl launch prints
RECORD = ('2026-12-05 00:17:16.585 Df Loomora[5419:58d7] {"schema":1,"platform_id":"ios-26.5-arm64-simulator",'
          '"ui_variant":"modern","input":"Coucou","message":"Bonjour Coucou","greeting_matches":true}')


class FakeSimulatorLauncher(run_vectors.IOSSimulatorLauncher):
    """A launcher whose simctl answers `launch_reply` (status, stdout, stderr) to `launch` and
    `log_text` to `spawn` (the unified log), and which writes no output file. `running`: whether the
    launched process still exists; `alive`: the number of UI processes the process check finds."""

    def __init__(self, launch_reply, running, alive, log_text=""):
        run_vectors.IOSSimulatorLauncher.__init__(self, argparse.Namespace(exe=None, udid=UDID))
        self.bundle_id = BUNDLE_ID
        self.launch_reply = launch_reply
        self.running = running
        self.alive = alive
        self.log_text = log_text
        self.commands = []
        self.checked_pids = []
        self.hangs = ["diagnostics already taken"]  # the hang report is not under test here

    def _simctl(self, *cmd, **kwargs):
        self.commands.append(cmd[0])
        if cmd[0] == "launch":
            return self.launch_reply
        if cmd[0] == "spawn":
            return 0, self.log_text, ""
        return 0, "", ""

    def _running(self, pid):
        self.checked_pids.append(pid)
        return self.running

    def _alive(self):
        return self.alive


class IOSLaunchReportTest(unittest.TestCase):

    def test_launch_refused_by_simctl_reports_status_and_stderr(self):
        launcher = FakeSimulatorLauncher(
            (1, "", "Unable to launch fr.bansan.loomora.probe.modern: FBSOpenApplicationErrorDomain code 4"),
            running=False, alive=0)
        result = launcher.run("Coucou", timeout=5)
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.error.startswith("simctl launch failed (exit 1)"), result.error)
        self.assertIn("FBSOpenApplicationErrorDomain code 4", result.error)
        self.assertEqual(launcher.commands, ["launch"], "a refused launch waits for nothing and terminates nothing")

    def test_ui_still_running_at_timeout_reports_launch_status_and_state(self):
        launcher = FakeSimulatorLauncher((0, LAUNCH_STDOUT, ""), running=True, alive=1)
        result = launcher.run("", timeout=0.3)
        self.assertIn("the UI did not write its line within 0.3 s", result.error)
        self.assertIn("simctl launch exit 0", result.error)
        self.assertIn(str(PID), result.error, "simctl's stdout names the launched process")
        self.assertIn("UI process alive: yes", result.error)
        self.assertIn("no complete line in the output files", result.error)
        self.assertEqual(set(launcher.checked_pids), {PID}, "the wait follows the launched process")
        self.assertEqual(launcher.commands[-1], "terminate")

    def test_ui_exited_without_file_line_reads_its_line_from_the_log(self):
        launcher = FakeSimulatorLauncher((0, LAUNCH_STDOUT, ""), running=False, alive=0, log_text=RECORD)
        result = launcher.run("Coucou", timeout=5)
        self.assertIsNone(result.error)
        self.assertIn('"message":"Bonjour Coucou"', result.stdout)
        self.assertEqual(launcher.commands, ["launch", "spawn", "terminate"])

    def test_ui_exited_with_no_line_in_files_or_log_reports_it(self):
        launcher = FakeSimulatorLauncher((0, LAUNCH_STDOUT, ""), running=False, alive=0, log_text="")
        result = launcher.run("Coucou", timeout=5)
        self.assertIn("no probe line on the console nor in the log (simctl exit 0)", result.error)
        self.assertIn(str(PID), result.error, "the launch output is part of the report")


if __name__ == "__main__":
    unittest.main()
