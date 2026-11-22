#!/usr/bin/env python
"""Independent checker of the exported PDF files.

Stub (spec 004, T069): it does nothing yet and is filled by that task.

Usage: python tools/pdf_check.py [--help]

Exit status: 0 on success, 1 on a failed check, 2 on a usage error or while this tool is a stub
(always 2 for now: nothing is generated or checked).
"""
import argparse
import sys


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="pdf_check.py",
        description="Independent checker of the exported PDF files. Stub: not implemented yet (T069), exits with status 2.")
    parser.parse_args(argv)
    print("pdf_check.py: not implemented yet (T069)", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
