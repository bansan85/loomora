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
  python tools/check_vector_sequence.py SEQUENCE.json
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
The exclusion zones of spec 006 are not part of the document, so they are not checked here.
Standard library only (Python 3.8 or later). It imports no Loomora code.
"""
from __future__ import annotations

import argparse
import json
import math
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from fractions import Fraction
from pathlib import Path
from typing import Final, List, Optional, Sequence as SequenceOf, Tuple

EXIT_OK: Final = 0
EXIT_FAIL: Final = 1
EXIT_USAGE: Final = 2
CONTAINMENT_TOLERANCE_UM: Final = 1
EPSILON: Final = 1e-9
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


Point = Tuple[int, int]
Ring = List[Point]
Interval = Tuple[float, float]


class SequenceError(Exception):
    """The file cannot be read as a sequence document."""


@dataclass(frozen=True)
class Sequence:
    """A stored sequence: the layout parameters, the shape, the nails and the steps."""

    min_distance_um: int
    string_diameter_um: int
    nail_radius_um: int
    outline: Ring
    holes: List[Ring]
    nails: List[Point]
    steps: List[Tuple[int, int]]


def integer_of(value: object, what: str) -> int:
    """Return value when it is an integer (a boolean is not), else raise SequenceError."""
    if isinstance(value, bool) or not isinstance(value, int):
        raise SequenceError(f"{what} must be an integer number of micrometres")
    return value


def point_of(value: object, what: str) -> Point:
    """Return the point [x, y] as a tuple, else raise SequenceError."""
    if not isinstance(value, list) or len(value) != 2:
        raise SequenceError(f"{what} must be a pair [x, y]")
    return (integer_of(value[0], what), integer_of(value[1], what))


def ring_of(value: object, what: str) -> Ring:
    """Return a closed ring of at least three points, else raise SequenceError."""
    if not isinstance(value, list) or len(value) < 3:
        raise SequenceError(f"{what} must be a list of at least 3 points")
    return [point_of(item, what) for item in value]


def member_of(document: object, key: str, what: str) -> object:
    """Return document[key], else raise SequenceError."""
    if not isinstance(document, dict) or key not in document:
        raise SequenceError(f"{what} has no member \"{key}\"")
    return document[key]


def list_of(value: object, what: str) -> list:
    """Return value when it is a list, else raise SequenceError."""
    if not isinstance(value, list):
        raise SequenceError(f"{what} must be a list")
    return value


def parse_sequence(document: object) -> Sequence:
    """Build the Sequence of a parsed JSON document, or raise SequenceError."""
    shape = member_of(document, "shape", "the document")
    steps = []
    for index, step in enumerate(list_of(member_of(document, "steps", "the document"), "steps")):
        what = f"step {index}"
        steps.append((integer_of(member_of(step, "from", what), f"{what} \"from\""),
                      integer_of(member_of(step, "to", what), f"{what} \"to\"")))
    return Sequence(
        min_distance_um=integer_of(member_of(document, "min_distance_um", "the document"), "min_distance_um"),
        string_diameter_um=integer_of(
            member_of(document, "string_diameter_um", "the document"), "string_diameter_um"),
        nail_radius_um=integer_of(member_of(document, "nail_radius_um", "the document"), "nail_radius_um"),
        outline=ring_of(member_of(shape, "outline", "shape"), "the outline"),
        holes=[ring_of(hole, "a hole") for hole in list_of(member_of(shape, "holes", "shape"), "holes")],
        nails=[point_of(nail, "a nail") for nail in list_of(member_of(document, "nails", "the document"), "nails")],
        steps=steps)


def load_sequence(path: Path) -> Sequence:
    """Read and parse one sequence file, or raise SequenceError."""
    try:
        document = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise SequenceError(f"cannot read {path}: {exc}") from exc
    return parse_sequence(document)


def ring_edges(ring: Ring) -> List[Tuple[Point, Point]]:
    """Return the sides of a closed ring."""
    return list(zip(ring, ring[1:] + ring[:1]))


def squared_distance_to_segment(point: Point, start: Point, end: Point) -> Fraction:
    """Return the exact squared distance from a point to the segment start-end."""
    dx, dy = end[0] - start[0], end[1] - start[1]
    wx, wy = point[0] - start[0], point[1] - start[1]
    length_sq = dx * dx + dy * dy
    if length_sq == 0:
        return Fraction(wx * wx + wy * wy)
    along = Fraction(wx * dx + wy * dy, length_sq)
    along = min(Fraction(1), max(Fraction(0), along))
    ex, ey = wx - along * dx, wy - along * dy
    return ex * ex + ey * ey


def admissibility_violations(seq: Sequence, start: int, end: int) -> List[str]:
    """Return the FR-002 violations of one string, as messages (spec 006 FR-002, requirements 3.1)."""
    count = len(seq.nails)
    if not (0 <= start < count and 0 <= end < count):
        return [f"nail index out of the layout (from {start}, to {end}, {count} nails)"]
    if start == end:
        return [f"the string joins nail {start} to itself"]
    violations = []
    a, b = seq.nails[start], seq.nails[end]
    chord_sq = (b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2
    if chord_sq < seq.min_distance_um ** 2:
        violations.append(
            f"nails {start} and {end} are {math.sqrt(chord_sq):.1f} um apart, under the minimum distance "
            f"{seq.min_distance_um} um")
    # A nail is in the way when it lies closer to the string axis than nail radius + half the diameter,
    # that is 4 * distance^2 < (2 * radius + diameter)^2.
    limit_sq = (2 * seq.nail_radius_um + seq.string_diameter_um) ** 2
    for index, nail in enumerate(seq.nails):
        if index in (start, end):
            continue
        if 4 * squared_distance_to_segment(nail, a, b) < limit_sq:
            violations.append(f"nail {index} lies too close to the string from nail {start} to nail {end}")
    return violations


def cross(a: Point, b: Point) -> int:
    """Return the z component of the cross product of two vectors."""
    return a[0] * b[1] - a[1] * b[0]


def crossing_parameters(a: Point, b: Point, e0: Point, e1: Point) -> List[float]:
    """Return the parameters t of the segment a-b (0 to 1) where it meets the side e0-e1.

    The test is exact (integer cross products). A side collinear with the segment gives the
    parameters of its two ends when they fall on the segment.
    """
    d = (b[0] - a[0], b[1] - a[1])
    e = (e1[0] - e0[0], e1[1] - e0[1])
    w = (e0[0] - a[0], e0[1] - a[1])
    denom = cross(d, e)
    if denom != 0:
        t_num, s_num = cross(w, e), cross(w, d)
        if denom < 0:
            denom, t_num, s_num = -denom, -t_num, -s_num
        if 0 <= t_num <= denom and 0 <= s_num <= denom:
            return [t_num / denom]
        return []
    length_sq = d[0] * d[0] + d[1] * d[1]
    if length_sq == 0 or cross(w, d) != 0:
        return []
    found = []
    for end in (e0, e1):
        along = (end[0] - a[0]) * d[0] + (end[1] - a[1]) * d[1]
        if 0 <= along <= length_sq:
            found.append(along / length_sq)
    return found


def inside_ring(x: float, y: float, ring: Ring) -> bool:
    """Even-odd test of a point against a closed ring. A point on the ring may go either way."""
    inside = False
    for (x0, y0), (x1, y1) in ring_edges(ring):
        if (y0 > y) != (y1 > y) and x < x0 + (y - y0) * (x1 - x0) / (y1 - y0):
            inside = not inside
    return inside


def inside_shape(x: float, y: float, seq: Sequence) -> bool:
    """Return True when the point is inside the outline and outside every hole."""
    return inside_ring(x, y, seq.outline) and not any(inside_ring(x, y, hole) for hole in seq.holes)


def meet(first: Optional[Interval], low: float, high: float) -> Optional[Interval]:
    """Intersect an interval with [low, high]. Return None when the result is empty."""
    if first is None:
        return None
    start, stop = max(first[0], low), min(first[1], high)
    return (start, stop) if start <= stop + EPSILON else None


def clip_linear(c0: float, c1: float, low: float, high: float, first: Optional[Interval]) -> Optional[Interval]:
    """Return the part of the interval where low <= c0 + c1 * t <= high."""
    if first is None:
        return None
    if c1 == 0:
        return first if low - EPSILON <= c0 <= high + EPSILON else None
    t_low, t_high = (low - c0) / c1, (high - c0) / c1
    if t_low > t_high:
        t_low, t_high = t_high, t_low
    return meet(first, t_low, t_high)


def disc_interval(a: Point, d: Point, center: Point, radius: float) -> Optional[Interval]:
    """Return the parameters t where the point a + t * d is within radius of the center."""
    wx, wy = a[0] - center[0], a[1] - center[1]
    qa = d[0] * d[0] + d[1] * d[1]
    qb = 2 * (d[0] * wx + d[1] * wy)
    qc = wx * wx + wy * wy - radius * radius
    if qa == 0:
        return (0.0, 1.0) if qc <= EPSILON else None
    disc = qb * qb - 4 * qa * qc
    if disc < 0:
        return None
    root = math.sqrt(disc)
    return meet((0.0, 1.0), (-qb - root) / (2 * qa), (-qb + root) / (2 * qa))


def near_side_intervals(a: Point, b: Point, e0: Point, e1: Point, tolerance: float) -> List[Interval]:
    """Return the parts of the segment a-b that lie within tolerance of the side e0-e1.

    The set is a stadium: a rectangle along the side plus a disc at each end.
    """
    d = (b[0] - a[0], b[1] - a[1])
    found = []
    for end in (e0, e1):
        interval = disc_interval(a, d, end, tolerance)
        if interval:
            found.append(interval)
    e = (e1[0] - e0[0], e1[1] - e0[1])
    length_sq = e[0] * e[0] + e[1] * e[1]
    if length_sq == 0:
        return found
    w = (a[0] - e0[0], a[1] - e0[1])
    band = tolerance * math.sqrt(length_sq)
    rectangle = clip_linear(w[0] * e[0] + w[1] * e[1], d[0] * e[0] + d[1] * e[1], 0, length_sq, (0.0, 1.0))
    rectangle = clip_linear(cross(e, w), cross(e, d), -band, band, rectangle)
    if rectangle:
        found.append(rectangle)
    return found


def covers_unit_interval(intervals: SequenceOf[Interval]) -> bool:
    """Return True when the union of the intervals covers [0, 1], up to EPSILON."""
    reached = 0.0
    for low, high in sorted(intervals):
        if low > reached + EPSILON:
            return False
        reached = max(reached, high)
    return reached >= 1.0 - EPSILON


def string_is_contained(seq: Sequence, a: Point, b: Point) -> bool:
    """Return True when the string a-b lies inside the shape or on its outline (FR-003, R-13).

    The string is cut at every crossing of an outline or hole side. Each piece lies wholly inside
    the shape, or wholly outside it. A piece outside is accepted only where it is within the
    tolerance of a side. The string passes when the inside pieces and the near-side parts cover it.
    """
    rings = [seq.outline] + seq.holes
    sides = [side for ring in rings for side in ring_edges(ring)]
    cuts = {0.0, 1.0}
    for e0, e1 in sides:
        cuts.update(t for t in crossing_parameters(a, b, e0, e1) if 0.0 <= t <= 1.0)
    ordered = sorted(cuts)
    good: List[Interval] = []
    for low, high in zip(ordered, ordered[1:]):
        middle = (low + high) / 2
        if inside_shape(a[0] + middle * (b[0] - a[0]), a[1] + middle * (b[1] - a[1]), seq):
            good.append((low, high))
    for e0, e1 in sides:
        good.extend(near_side_intervals(a, b, e0, e1, float(CONTAINMENT_TOLERANCE_UM)))
    return covers_unit_interval(good)


def check_sequence(seq: Sequence) -> List[Tuple[int, str]]:
    """Return the violations of the whole sequence as (step index, line) pairs, in step order."""
    report: List[Tuple[int, str]] = []
    for index, (start, end) in enumerate(seq.steps):
        if index > 0 and start != seq.steps[index - 1][1]:
            report.append((index, f"FR-009 step {index}: leaves nail {start}, but the previous step "
                                  f"reached nail {seq.steps[index - 1][1]}"))
        problems = admissibility_violations(seq, start, end)
        report.extend((index, f"FR-002 step {index}: {problem}") for problem in problems)
        joins_two_nails = 0 <= start < len(seq.nails) and 0 <= end < len(seq.nails) and start != end
        if joins_two_nails:
            if not string_is_contained(seq, seq.nails[start], seq.nails[end]):
                report.append((index, f"FR-003 step {index}: the string from nail {start} to nail {end} "
                                      f"leaves the shape by more than {CONTAINMENT_TOLERANCE_UM} um"))
    return report


def check_file(path: Path) -> int:
    """Check one sequence file, print each violation, and return the exit status."""
    try:
        seq = load_sequence(path)
    except SequenceError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return EXIT_USAGE
    report = check_sequence(seq)
    for _, line in report:
        print(line)
    if report:
        print(f"FAILED: {len(report)} violation(s) in {len(seq.steps)} step(s)")
        return EXIT_FAIL
    print(f"ok: {len(seq.steps)} step(s) pass FR-002, FR-003 and FR-009")
    return EXIT_OK


def main(*, argv: Optional[List[str]] = None) -> int:
    """Parse the command line, then check one file or run the selftest. Return the exit status."""
    parser = argparse.ArgumentParser(
        description="Independent checker of the vector sequences of spec 010 (see the module docstring).")
    parser.add_argument("sequence", nargs="?", type=Path, help="the sequence file (JSON) to check")
    parser.add_argument("--selftest", action="store_true",
                        help="run the acceptance cases of the checker and exit")
    args = parser.parse_args(argv)
    if args.selftest == (args.sequence is not None):
        parser.error("give either a sequence file or --selftest")
    if args.selftest:
        return run_selftest()
    return check_file(args.sequence)


if __name__ == "__main__":
    raise SystemExit(main())
