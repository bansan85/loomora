#!/usr/bin/env python
"""Independent generator of the shape (outline) reference vectors.

Stub (spec 004, T048): it does nothing yet and is filled by that task.

Usage: python tools/gen_shape_vectors.py [--help]

Exit status: 0 on success, 1 on a failed check, 2 on a usage error or while this tool is a stub
(always 2 for now: nothing is generated or checked).
"""
import argparse
import sys


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_shape_vectors.py",
        description="Independent generator of the shape (outline) reference vectors. Stub: not implemented yet (T048), exits with status 2.")
    parser.parse_args(argv)
    print("gen_shape_vectors.py: not implemented yet (T048)", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
