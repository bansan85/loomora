#!/usr/bin/env python
"""Independent checker of the vector sequences of spec 010 (a test tool, not shipped).

The checker reads one stored sequence and checks its steps against the rules below. The rules come
from the spec text, not from the core code:

  - FR-002 (spec 006, docs/implementation/specs/006-path-computation/spec.md): a string joins two
    different nails at least min_distance_um apart, and no other nail lies closer to the string than
    the nail radius plus half the string diameter (requirements section 3.1).
  - FR-003 (spec 010): a string lies inside the shape or on its outline. The tolerance is one
    micrometre, inclusive (research R-13).
  - FR-009 (spec 010): each step leaves the nail where the previous step reached.

Each violation is printed with its rule and its step index. Exit status: 0 when every step passes,
1 when a step breaks a rule, 2 for a usage error or a file that cannot be read.

Usage:
  python tools/check_vector_sequence.py --selftest

--selftest writes sequence documents with known answers and runs this file on each of them.

Sequence document (JSON, every length an integer number of micrometres):
  {
    "min_distance_um": 1000,
    "string_diameter_um": 200,
    "nail_radius_um": 1000,
    "shape": {"outline": [[x, y], ...], "holes": [[[x, y], ...], ...]},
    "nails": [[x, y], ...],
    "steps": [{"from": 0, "to": 1}, ...]
  }

The nail with index i is the i-th entry of "nails". The steps are in drawing order.
Standard library only (Python 3.8 or later). It imports no Loomora code.
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Final

EXIT_OK: Final = 0
EXIT_FAIL: Final = 1
MIN_DISTANCE_UM: Final = 1000
STRING_DIAMETER_UM: Final = 200
NAIL_RADIUS_UM: Final = 1000
OUTLINE_UM: Final[list[list[int]]] = [[0, 0], [50000, 0], [50000, 50000], [0, 50000]]
HOLE_UM: Final[list[list[int]]] = [[20000, 20000], [30000, 20000], [30000, 30000], [20000, 30000]]
# Corners 0 to 3 of the outline, then nails 4 and 5 inside the square, left of the hole.
SQUARE_NAILS_UM: Final[list[list[int]]] = [
    [0, 0], [50000, 0], [50000, 50000], [0, 50000], [10000, 10000], [10000, 40000]]


class SelftestFailure(Exception):
    """A selftest case got another answer from the checker than the expected one."""


def sequence_document(nails_um: list[list[int]], steps: list[tuple[int, int]]) -> dict[str, object]:
    """Return the sequence document of the square with one hole, with the given nails and steps.

    Each step is a pair (from, to) of nail indices.
    """
    return {
        "min_distance_um": MIN_DISTANCE_UM,
        "string_diameter_um": STRING_DIAMETER_UM,
        "nail_radius_um": NAIL_RADIUS_UM,
        "shape": {"outline": OUTLINE_UM, "holes": [HOLE_UM]},
        "nails": nails_um,
        "steps": [{"from": start, "to": end} for start, end in steps],
    }


def run_checker(workdir: Path, name: str, document: dict[str, object]) -> subprocess.CompletedProcess:
    """Write the document to workdir/name.json and run this file on it."""
    path = workdir / f"{name}.json"
    path.write_text(json.dumps(document), encoding="utf-8")
    # The exit status is the answer under test, so it is read here and not raised.
    return subprocess.run(
        [sys.executable, str(Path(__file__).resolve()), str(path)],
        capture_output=True, encoding="utf-8", errors="replace", check=False)


def output_of(result: subprocess.CompletedProcess) -> str:
    """Return the stripped stdout and stderr of a run, for a failure message."""
    return (result.stdout + result.stderr).strip() or "no output"


def expect_accepted(result: subprocess.CompletedProcess) -> None:
    """Raise SelftestFailure unless the checker accepts the sequence (exit status 0)."""
    if result.returncode != EXIT_OK:
        raise SelftestFailure(f"expected exit status 0, got {result.returncode}: {output_of(result)}")


def expect_rejected(result: subprocess.CompletedProcess, rule: str) -> None:
    """Raise SelftestFailure unless the checker rejects the sequence (exit status 1) and names the rule."""
    if result.returncode != EXIT_FAIL:
        raise SelftestFailure(f"expected exit status 1, got {result.returncode}: {output_of(result)}")
    if rule not in result.stdout + result.stderr:
        raise SelftestFailure(f"no violation of {rule} in the report: {output_of(result)}")


def test_valid_sequence_is_accepted(workdir: Path) -> None:
    """Six strings that stay in the square, outside the hole, and join in order."""
    steps = [(0, 4), (4, 5), (5, 3), (3, 2), (2, 1), (1, 0)]
    expect_accepted(run_checker(workdir, "valid", sequence_document(SQUARE_NAILS_UM, steps)))


def test_string_crossing_hole_is_rejected(workdir: Path) -> None:
    """A string from the left side to the right side passes through the hole (FR-003)."""
    nails = [[0, 25000], [50000, 25000]]
    expect_rejected(run_checker(workdir, "crossing-hole", sequence_document(nails, [(0, 1)])), "FR-003")


def test_string_one_micrometre_outside_is_accepted(workdir: Path) -> None:
    """Nails 1 micrometre below the bottom side: the string is on the outline within the tolerance."""
    nails = [[10000, -1], [40000, -1]]
    expect_accepted(run_checker(workdir, "outside-1um", sequence_document(nails, [(0, 1)])))


def test_string_two_micrometres_outside_is_rejected(workdir: Path) -> None:
    """Nails 2 micrometres below the bottom side: the string is outside the tolerance (FR-003)."""
    nails = [[10000, -2], [40000, -2]]
    expect_rejected(run_checker(workdir, "outside-2um", sequence_document(nails, [(0, 1)])), "FR-003")


def test_broken_continuity_is_rejected(workdir: Path) -> None:
    """The third step starts at nail 3, but the step before it reached nail 5 (FR-009)."""
    steps = [(0, 4), (4, 5), (3, 2)]
    expect_rejected(run_checker(workdir, "continuity", sequence_document(SQUARE_NAILS_UM, steps)), "FR-009")


def test_chord_below_minimum_distance_is_rejected(workdir: Path) -> None:
    """Two nails 500 micrometres apart, under the minimum distance of 1000 micrometres (spec 006 FR-002)."""
    nails = [[10000, 10000], [10500, 10000]]
    expect_rejected(run_checker(workdir, "short-chord", sequence_document(nails, [(0, 1)])), "FR-002")


SELFTEST_CASES: Final = (
    test_valid_sequence_is_accepted,
    test_string_crossing_hole_is_rejected,
    test_string_one_micrometre_outside_is_accepted,
    test_string_two_micrometres_outside_is_rejected,
    test_broken_continuity_is_rejected,
    test_chord_below_minimum_distance_is_rejected,
)


def run_selftest() -> int:
    """Run every case in a temporary folder, print one line per case, and return the exit status."""
    failed = 0
    with tempfile.TemporaryDirectory() as tmp:
        workdir = Path(tmp)
        for case in SELFTEST_CASES:
            try:
                case(workdir)
            except SelftestFailure as exc:
                failed += 1
                print(f"FAIL {case.__name__}: {exc}")
            else:
                print(f"PASS {case.__name__}")
    total = len(SELFTEST_CASES)
    print(f"selftest {'FAILED' if failed else 'ok'}: {total - failed} of {total} cases pass")
    return EXIT_FAIL if failed else EXIT_OK


def main(*, argv: list[str] | None = None) -> int:
    """Parse the command line and run the selftest. Return the exit status."""
    parser = argparse.ArgumentParser(
        description="Independent checker of the vector sequences of spec 010 (see the module docstring).")
    parser.add_argument("--selftest", action="store_true", required=True,
                        help="run the acceptance cases of the checker and exit")
    parser.parse_args(argv)
    return run_selftest()


if __name__ == "__main__":
    raise SystemExit(main())
