#!/usr/bin/env python
"""Run the UI test scenarios of tests/ui/scenarios/ against a built Loomora UI (spec 004).

Usage:
  python tools/run_ui_tests.py [--scenarios-dir DIR] [--exe PATH] [--timeout S] [SCENARIO ...]

  SCENARIO   name of a scenario file (without its extension) of the scenarios folder; with none
             given, every scenario of the folder is run
  --scenarios-dir DIR  the scenarios folder (default: tests/ui/scenarios of the repository)
  --exe PATH        the UI executable that runs the scenarios in test mode
  --timeout S       seconds allowed to one scenario (default 60)

Skeleton: it runs nothing yet. With no scenario to run it prints a SKIP line and exits with
status 2 (a gap, never a pass). It will print one result line per check, as in
specs/004-winui3-functional-ui/contracts/ui-test-mode.md:
  PASS <scenario>: <check>
  FAIL <scenario>: <check> - <reason>
  SKIP <reason>

Exit status: 0 when every check passed (and at least one ran), 1 on any failed check or launch
problem, 2 on a usage error or when no scenario could run.
"""
import argparse
import os
import sys

DEFAULT_SCENARIOS = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tests", "ui", "scenarios")


def parse_args(argv=None):
    parser = argparse.ArgumentParser(
        prog="run_ui_tests.py",
        description="Run the UI test scenarios against a built Loomora UI (skeleton: runs nothing yet).",
        epilog="Exit status: 0 all passed, 1 a check failed, 2 usage error or nothing to run.")
    parser.add_argument("scenarios", nargs="*", metavar="SCENARIO",
                        help="scenario name(s); default: every scenario of the folder")
    parser.add_argument("--scenarios-dir", dest="scenarios_dir", default=DEFAULT_SCENARIOS,
                        help="the scenarios folder (default: tests/ui/scenarios)")
    parser.add_argument("--exe", help="the UI executable that runs the scenarios in test mode")
    parser.add_argument("--timeout", type=int, default=60, help="seconds allowed to one scenario")
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(argv)
    if args.timeout <= 0:
        print("run_ui_tests: --timeout must be positive", file=sys.stderr)
        return 2
    print("SKIP run_ui_tests: no scenario to run (skeleton, nothing implemented yet)")
    return 2


if __name__ == "__main__":
    sys.exit(main())
