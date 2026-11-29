#!/usr/bin/env python
"""Guard of tools/check_std.py: its compiles run at the same time, not one after another.

Usage:
  python tools/test_check_std.py

check_std.py runs its independent compiles through run_commands (a thread pool). A change that makes
them sequential again keeps every result right and only makes the check several times slower, so this
test checks the pool itself: four commands that each sleep 0.5 s must overlap when jobs is 4 (they
take about 0.5 s; one after another they would take 2 s or more).
Standard library only (Python 3.8+).
"""
import sys
import time
import unittest

import check_std

SLEEP = [sys.executable, "-c", "import time; time.sleep(0.5)"]
# Four 0.5 s commands run four at a time take about 0.5 s (plus the start of four interpreters);
# one after another they take 2 s or more. The limit is between the two.
LIMIT_SECONDS = 1.5


class RunCommandsTest(unittest.TestCase):
    def test_four_commands_overlap_with_four_jobs(self):
        start = time.monotonic()
        results = list(check_std.run_commands([SLEEP] * 4, 4))
        elapsed = time.monotonic() - start
        self.assertEqual([rc for rc, _ in results], [0, 0, 0, 0])
        self.assertLess(elapsed, LIMIT_SECONDS,
                        "four 0.5 s commands took %.2f s with 4 jobs: the compiles run one at a time"
                        % elapsed)

    def test_results_come_back_in_command_order(self):
        cmds = [[sys.executable, "-c", "import sys; print(sys.argv[1])", str(i)] for i in range(4)]
        outs = [out.strip() for _, out in check_std.run_commands(cmds, 4)]
        self.assertEqual(outs, ["0", "1", "2", "3"])


if __name__ == "__main__":
    unittest.main()
