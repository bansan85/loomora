#!/usr/bin/env python
"""Generator of a large .loomora project for the performance checks.

Stub (spec 004, T098): it does nothing yet and is filled by that task.

Usage: python tools/gen_large_project.py [--help]

Exit status: 0 on success, 1 on a failed check, 2 on a usage error or while this tool is a stub
(always 2 for now: nothing is generated or checked).
"""
import argparse
import sys


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_large_project.py",
        description="Generator of a large .loomora project for the performance checks. Stub: not implemented yet (T098), exits with status 2.")
    parser.parse_args(argv)
    print("gen_large_project.py: not implemented yet (T098)", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
