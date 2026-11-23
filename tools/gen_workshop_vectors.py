#!/usr/bin/env python
"""Independent generator of the workshop drawing reference vectors (spec 004, T068).

Writes core/tests/workshop/workshop_vectors.json: the expected description of every step of a few fixed
stored sequences in four winding lines, and the unweaving of known and impossible nail sequences. The
rules are written here, not copied from the C++ code: libloomora (core/src/workshop) must give these lines.

Usage: python tools/gen_workshop_vectors.py [-o PATH] [--check]
  default: writes PATH (default core/tests/workshop/workshop_vectors.json)
  --check: regenerates in memory and compares with PATH (line endings ignored); writes nothing

Exit status: 0 on success (or --check identical), 1 on a failed check (--check differs from the file,
or a rule below is violated by the fixed data), 2 on a usage error or an unreadable file.

Model (docs/requirements-specification.md §6.3; the fields are those of the stored loomora_step):
- A layout holds nails with a 1-based id and (x, y) in millimetres, y pointing up, the board seen from
  the front. No two nails of a layout are at the same distance on both axes (|dx| == |dy| is refused),
  so the side of a nail is never a tie.
- A stored step is (nail, spool, rotation, type). rotation 0 = CW, 1 = CCW: the winding of the thread
  round the nail, read from the nail tip looking toward its base. type 0 = segment, 1 = start, 2 = end.
  A sequence starts with a start step, ends with an end step, and has segments in between.
- The previous nail of a step is the nail of the step before it. The first step has none.

Winding lines, one per convention, for each step:
- "relative" (relative to travel, u = AB / |AB|, A = previous nail, B = this nail): the thread passes
  the nail on the left of u when it wraps CW and on the right when it wraps CCW (a CW wrap runs over
  the left side of the nail as seen by the traveller). Lines: "go around on the left" / "go around on
  the right". The first step has no travel: "start".
- "dial" (clock, absolute): the arrival side is where A lies seen from B, with d = A - B. If |dx| > |dy|
  the arrival is 9 o'clock when dx < 0 and 3 o'clock when dx > 0; otherwise it is 6 o'clock when dy < 0
  and 12 o'clock when dy > 0. The passing point is the arrival hour turned 3 hours clockwise for CW
  and 3 hours counter-clockwise for CCW (an arrival from the left passes over the top with CW; from the
  bottom, on the right with CCW, as in the requirements). Line: "pass <name> (<hour> o'clock)" with
  12 "over the top", 3 "on the right", 6 "at the bottom", 9 "on the left". The first step: "start".
- "technical-cw": the stored names, rotation 0 "CW", rotation 1 "CCW".
  "technical-ccw": the same stored rotation read from the back of the nail, where the names are
  exchanged: rotation 0 "CCW", rotation 1 "CW". Both give a line on the first step too.

Unweaving (the user names nails, last touched first): remembered[0] is the nail of the current step and
remembered[j] the nail of the step j steps before it. The search looks at the last WINDOW steps up to the
current one (never before step 1). A step t matches when every remembered[j] is the nail of step t - j.
A known case must match exactly one step (its position); an impossible case matches none.
"""
import argparse
import json
import os
import sys

VERSION = 1
WINDOW = 20
FRAME_MM = [500, 500]

# Nail id, x, y in millimetres.
NAILS = [
    (1, 180, 60),
    (2, 120, 150),
    (3, -40, 190),
    (4, -170, 80),
    (5, -190, -50),
    (6, -90, -170),
    (7, 30, -180),
    (8, 160, -110),
]

CW = 0
CCW = 1
SEGMENT = 0
START = 1
END = 2

DIAL_NAMES = {12: "over the top", 3: "on the right", 6: "at the bottom", 9: "on the left"}

# Stored sequences of the describe cases: (name, [(nail, spool, rotation, type), ...]), 3 to 6 steps each.
DESCRIBE_CASES = [
    ("mixed-spools", [(1, 0, CW, START), (2, 1, CCW, SEGMENT), (3, 1, CW, SEGMENT),
                      (4, 2, CCW, SEGMENT), (5, 2, CW, SEGMENT), (6, 0, CCW, END)]),
    ("rotation-changes", [(8, 1, CCW, START), (7, 1, CW, SEGMENT), (6, 1, CCW, SEGMENT),
                          (3, 0, CW, SEGMENT), (8, 0, CCW, END)]),
    ("short-run", [(2, 2, CW, START), (7, 0, CW, SEGMENT), (4, 2, CCW, END)]),
    ("crossing", [(5, 0, CCW, START), (1, 2, CCW, SEGMENT), (4, 1, CW, SEGMENT), (8, 1, CW, END)]),
]

# Unweaving: a 24-step sequence of nails (spool 0 throughout; rotation alternates; first start, last end).
UNWEAVE_NAILS = [3, 7, 1, 8, 5, 2, 6, 4, 7, 1, 3, 5, 8, 2, 6, 4, 1, 7, 2, 8, 5, 3, 6, 4]
# Known positions: (name, current step, target step, number of nails remembered); the remembered
# nails are those of the target step and the steps before it, so the answer is the target.
UNWEAVE_KNOWN = [("two nails", 22, 17, 2), ("three nails", 23, 14, 3)]
# Impossible input: (name, current step, remembered nails): no step of the window has this run.
UNWEAVE_IMPOSSIBLE = [("impossible", 23, [1, 2, 3])]


class CheckError(Exception):
    pass


def nails_by_id():
    return {nid: (x, y) for nid, x, y in NAILS}


def check_layout(nails):
    ids = sorted(nails)
    for i, a in enumerate(ids):
        for b in ids[i + 1:]:
            dx = abs(nails[a][0] - nails[b][0])
            dy = abs(nails[a][1] - nails[b][1])
            if dx == dy:
                raise CheckError("layout: nails %d and %d tie on both axes (|dx| == |dy|)" % (a, b))


def arrival_hour(prev_xy, xy):
    dx = prev_xy[0] - xy[0]
    dy = prev_xy[1] - xy[1]
    if abs(dx) > abs(dy):
        return 9 if dx < 0 else 3
    return 6 if dy < 0 else 12


def turn_hour(hour, rotation):
    shift = 3 if rotation == CW else -3
    return (hour - 1 + shift) % 12 + 1


def relative_line(prev_xy, rotation):
    if prev_xy is None:
        return "start"
    return "go around on the left" if rotation == CW else "go around on the right"


def dial_line(prev_xy, xy, rotation):
    if prev_xy is None:
        return "start"
    hour = turn_hour(arrival_hour(prev_xy, xy), rotation)
    return "pass " + DIAL_NAMES[hour] + " (" + str(hour) + " o'clock)"


def technical_line(rotation, reading):
    names = ("CW", "CCW") if reading == "cw" else ("CCW", "CW")
    return names[rotation]


def check_sequence(name, steps, nails):
    if not 3 <= len(steps) <= 6:
        raise CheckError("%s: %d steps, expected 3 to 6" % (name, len(steps)))
    for index, (nail, spool, rotation, kind) in enumerate(steps):
        if nail not in nails:
            raise CheckError("%s: step %d names nail %d, not in the layout" % (name, index + 1, nail))
        if index and steps[index - 1][0] == nail:
            raise CheckError("%s: step %d repeats the nail of the step before" % (name, index + 1))
        if spool not in (0, 1, 2) or rotation not in (CW, CCW):
            raise CheckError("%s: step %d has a spool or rotation out of range" % (name, index + 1))
        expected = START if index == 0 else END if index == len(steps) - 1 else SEGMENT
        if kind != expected:
            raise CheckError("%s: step %d has type %d, expected %d" % (name, index + 1, kind, expected))


def build_describe(nails):
    cases = []
    for name, steps in DESCRIBE_CASES:
        check_sequence(name, steps, nails)
        lines = {"relative": [], "dial": [], "technical-cw": [], "technical-ccw": []}
        for index, (nail, _spool, rotation, _kind) in enumerate(steps):
            prev_xy = None if index == 0 else nails[steps[index - 1][0]]
            xy = nails[nail]
            lines["relative"].append(relative_line(prev_xy, rotation))
            lines["dial"].append(dial_line(prev_xy, xy, rotation))
            lines["technical-cw"].append(technical_line(rotation, "cw"))
            lines["technical-ccw"].append(technical_line(rotation, "ccw"))
        cases.append({
            "name": name,
            "steps": [{"nail": n, "spool": s, "rotation": r, "type": k} for n, s, r, k in steps],
            "lines": lines,
        })
    return cases


def nail_at(seq, step):
    return seq[step - 1]


def unweave_matches(seq, current, remembered):
    first = max(1, current - WINDOW + 1)
    found = []
    for step in range(first, current + 1):
        if all(step - j >= 1 and nail_at(seq, step - j) == nail for j, nail in enumerate(remembered)):
            found.append(step)
    return found


def build_unweave(nails):
    seq = UNWEAVE_NAILS
    for index, nail in enumerate(seq):
        if nail not in nails:
            raise CheckError("unweave: nail %d is not in the layout" % nail)
        if index and seq[index - 1] == nail:
            raise CheckError("unweave: step %d repeats the nail of the step before" % (index + 1))
    cases = []
    for name, current, target, count in UNWEAVE_KNOWN:
        if current > len(seq) or target > current:
            raise CheckError("%s: bad positions" % name)
        remembered = [nail_at(seq, target - j) for j in range(count)]
        matches = unweave_matches(seq, current, remembered)
        if matches != [target]:
            raise CheckError("%s: expected the unique match %d, got %s" % (name, target, matches))
        cases.append({"name": name, "current_step": current, "nails": remembered, "found": target})
    for name, current, remembered in UNWEAVE_IMPOSSIBLE:
        matches = unweave_matches(seq, current, remembered)
        if matches:
            raise CheckError("%s: expected no match, got %s" % (name, matches))
        cases.append({"name": name, "current_step": current, "nails": list(remembered), "found": None})
    steps = []
    for index, nail in enumerate(seq):
        kind = START if index == 0 else END if index == len(seq) - 1 else SEGMENT
        steps.append({"nail": nail, "spool": 0, "rotation": index % 2, "type": kind})
    return {"window_steps": WINDOW, "steps": steps, "cases": cases}


def build_document():
    nails = nails_by_id()
    check_layout(nails)
    return {
        "version": VERSION,
        "description": "Expected workshop lines and unweaving results (spec 004, T068). Generated by "
                       "tools/gen_workshop_vectors.py: do not edit by hand.",
        "layout": {"frame_mm": FRAME_MM, "nails": [[nid, x, y] for nid, x, y in NAILS]},
        "describe": build_describe(nails),
        "unweave": build_unweave(nails),
    }


def render(value, level=0):
    """JSON with two-space indentation; lists of scalars and objects of scalars stay on one line."""
    pad = "  " * level
    if isinstance(value, dict):
        if all(not isinstance(item, (dict, list)) for item in value.values()):
            return "{" + ", ".join(json.dumps(k) + ": " + json.dumps(v) for k, v in value.items()) + "}"
        items = [pad + "  " + json.dumps(k) + ": " + render(v, level + 1) for k, v in value.items()]
        return "{\n" + ",\n".join(items) + "\n" + pad + "}"
    if isinstance(value, list):
        if all(not isinstance(item, (dict, list)) for item in value):
            return "[" + ", ".join(render(item) for item in value) + "]"
        items = [pad + "  " + render(item, level + 1) for item in value]
        return "[\n" + ",\n".join(items) + "\n" + pad + "]"
    return json.dumps(value)


def default_path():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    return os.path.join(root, "core", "tests", "workshop", "workshop_vectors.json")


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_workshop_vectors.py",
        description="Independent generator of the workshop drawing reference vectors (spec 004, T068): "
                    "writes core/tests/workshop/workshop_vectors.json.")
    parser.add_argument("-o", "--output", default=None,
                        help="file to write or check (default core/tests/workshop/workshop_vectors.json)")
    parser.add_argument("--check", action="store_true",
                        help="regenerate in memory and compare with the file; write nothing")
    args = parser.parse_args(argv)
    path = args.output or default_path()
    try:
        text = render(build_document()) + "\n"
    except CheckError as error:
        print("gen_workshop_vectors.py: rule violated: %s" % error, file=sys.stderr)
        return 1
    if not args.check:
        with open(path, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
        print("gen_workshop_vectors.py: wrote %s" % path)
        return 0
    try:
        with open(path, "r", encoding="utf-8") as handle:
            current = handle.read()
    except OSError as error:
        print("gen_workshop_vectors.py: cannot read %s: %s" % (path, error), file=sys.stderr)
        return 1
    if current != text:
        print("gen_workshop_vectors.py: %s differs from the generator (run without --check)" % path,
              file=sys.stderr)
        return 1
    print("gen_workshop_vectors.py: %s is up to date" % path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
