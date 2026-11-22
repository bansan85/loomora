#!/usr/bin/env python
"""Generator of the UI test scenarios of tests/ui/scenarios/.

Stub (spec 004, T035): it does nothing yet and is filled by that task.

Usage: python tools/gen_ui_scenarios.py [--help]

Exit status: 0 on success, 1 on a failed check, 2 on a usage error or while this tool is a stub
(always 2 for now: nothing is generated or checked).
"""
import argparse
import sys


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_ui_scenarios.py",
        description="Generator of the UI test scenarios of tests/ui/scenarios/. Stub: not implemented yet (T035), exits with status 2.")
    parser.parse_args(argv)
    print("gen_ui_scenarios.py: not implemented yet (T035)", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
