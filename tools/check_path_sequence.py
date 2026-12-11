#!/usr/bin/env python
"""Independent check of FR-002 on the computations saved in a .loomora project (spec 006, SC-002).

Usage:
  python tools/check_path_sequence.py PROJECT.loomora [--result RID ...]

For each result (results/<rid>/sequence.bin) the sequence is decoded with the record layout of spec
002 contracts/project-format.md section 5.1, and the geometry of every segment is rebuilt from the
frame, the layout, the spool and compute.json. Every segment that breaks FR-002 is reported
(docs/implementation/specs/006-path-computation/spec.md; research D5 and D6):

  - the two nails are different, not at the same place, and their centres are at least the minimum
    step apart (layouts.<lid>.min_distance_mm of compute.json);
  - the tangent between the two effective circles (nail radius + e/2, e the string diameter) exists:
    the two rotations give an external tangent when equal and an internal one when different;
  - the tangent segment widened by e/2 (a rectangle with butt ends) lies inside the outline and
    overlaps no exclusion;
  - no other nail (any kind) lies within its radius + e/2 of the tangent segment.

The rotation bit is 0 for CW and 1 for CCW, seen from the nail tip in the front view: X to the right
and Y up (requirements section 6.3; contract section 5.1). A CW string turns clockwise on the page.

Exit status: 0 when every segment of every result satisfies FR-002 (and nothing else is wrong);
1 when a segment breaks FR-002 or when the file cannot be checked (corrupt sequence, missing entry,
3D frame, ...); 2 when the docs submodule is not checked out (the contract with the record layout is
missing) or the file does not exist, and for a usage error.

The geometry uses integer micrometres (research D3): the coordinates, the nail radii and the
distances are exact, the tangent points are rounded to micrometres, and the nominal FR-002 margins
are applied (the implementation adds 1 micrometre on top, so every step it accepts passes here).

Standard library only (Python 3.8+). It imports no Loomora code.
"""
import argparse
import json
import math
import os
import re
import struct
import sys
import zipfile
import zlib
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CONTRACT_SECTION = "### 5.1 `sequence.bin`"
SEGMENT, START, END = 0, 1, 2
ROTATION_SIGN = {0: 1, 1: -1}          # CW: +1, CCW: -1 (see the module docstring)
EXIT_OK, EXIT_FAIL, EXIT_ENV = 0, 1, 2
EPS = 1e-6                             # micrometres: distance under which a point is on a boundary
CROSS_EPS = 1e-3                       # micrometres squared: orientation tests below it are zero
RESULT_SEQUENCE = re.compile(r"^results/([0-9]+)/sequence\.bin$")


class ProjectError(Exception):
    """The project, or one result of it, cannot be checked (exit status 1)."""


class ContractMissing(Exception):
    """The spec 002 contract with the record layout is not available (exit status 2)."""


# Anything that makes a project or a result unreadable: reported as a failure of that file (exit 1).
MALFORMED = (ProjectError, KeyError, TypeError, ValueError, AttributeError, IndexError,
             zlib.error, zipfile.BadZipFile)


def round_half_away(value):
    """Nearest integer, halves rounded away from zero (research D3)."""
    magnitude = abs(float(value))
    whole = math.floor(magnitude)
    if magnitude - whole >= 0.5:
        whole += 1
    return int(-whole if value < 0 else whole)


def to_um(mm):
    """Millimetres to whole micrometres."""
    return round_half_away(float(mm) * 1000.0)


def load_contract():
    """Path of spec 002 contracts/project-format.md, found in the archived spec folder 002-*."""
    specs = ROOT / "docs" / "implementation" / "specs"
    if specs.is_dir():
        for folder in sorted(specs.iterdir()):
            if folder.name.startswith("002-"):
                path = folder / "contracts" / "project-format.md"
                if path.is_file():
                    text = path.read_text(encoding="utf-8")
                    if CONTRACT_SECTION not in text or "LMSQ" not in text:
                        raise ContractMissing("section 5.1 (sequence.bin) not found in %s; the record layout "
                                              "cannot be read" % path)
                    return path
    raise ContractMissing("the spec 002 contract (docs/implementation/specs/002-*/contracts/project-format.md) "
                          "is not found: the docs submodule is needed; run "
                          "git -c protocol.file.allow=always submodule update --init docs/implementation")


# -- sequence.bin ---------------------------------------------------------------------------------

def read_varint(data, pos, end):
    """LEB128 value of at most 5 bytes, minimal and at most 32 bits. Returns (value, next position)."""
    value = 0
    for index in range(5):
        if pos >= end:
            raise ProjectError("sequence.bin: a varint is cut short")
        byte = data[pos]
        pos += 1
        value |= (byte & 0x7F) << (7 * index)
        if not byte & 0x80:
            if index > 0 and byte == 0:
                raise ProjectError("sequence.bin: a varint is not minimal")
            if value > 0xFFFFFFFF:
                raise ProjectError("sequence.bin: a varint is above 32 bits")
            return value, pos
    raise ProjectError("sequence.bin: a varint is longer than 5 bytes")


def decode_sequence(data):
    """Records as (nail, type, rotation, spool index, level) tuples, in the order of the file."""
    if len(data) < 11 or data[:4] != b"LMSQ":
        raise ProjectError("sequence.bin: bad magic, or shorter than the header and the CRC")
    if data[4] != 1:
        raise ProjectError("sequence.bin: version %d, expected 1" % data[4])
    if data[5] & ~5:
        raise ProjectError("sequence.bin: reserved header flags are set")
    levels = bool(data[5] & 1)
    kinds = bool(data[5] & 4)
    end = len(data) - 4
    stored = struct.unpack_from("<I", data, end)[0]
    computed = zlib.crc32(data[:end]) & 0xFFFFFFFF
    if stored != computed:
        raise ProjectError("sequence.bin: CRC-32 %08x stored, %08x computed" % (stored, computed))
    count, pos = read_varint(data, 6, end)
    records = []
    for _ in range(count):
        nail, pos = read_varint(data, pos, end)
        if pos >= end:
            raise ProjectError("sequence.bin: the count is %d but the data ends at record %d"
                               % (count, len(records)))
        flags = data[pos]
        pos += 1
        spool = flags >> 3
        if spool == 31:                  # escape: a varint index follows the flags byte
            spool, pos = read_varint(data, pos, end)
            if spool < 31:
                raise ProjectError("sequence.bin: escaped spool index %d is below 31" % spool)
        level = 0
        if levels:
            if pos >= end:
                raise ProjectError("sequence.bin: the count is %d but the data ends at record %d"
                                   % (count, len(records)))
            level = data[pos]
            pos += 1
        if kinds:
            if pos >= end:
                raise ProjectError("sequence.bin: the count is %d but the data ends at record %d"
                                   % (count, len(records)))
            if data[pos] > 2:
                raise ProjectError("sequence.bin: record %d has the unknown string kind %d"
                                   % (len(records), data[pos]))
            pos += 1
        typ = (flags >> 1) & 3
        if typ == 3:
            raise ProjectError("sequence.bin: reserved record type 3 at record %d" % len(records))
        records.append((nail, typ, flags & 1, spool, level))
    if pos != end:
        raise ProjectError("sequence.bin: %d byte(s) after the %d records" % (end - pos, count))
    return records


# -- geometry (integer micrometres, with float tests on the band) ---------------------------------

def orient(ax, ay, bx, by, cx, cy):
    return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)


def sign(value):
    if value > CROSS_EPS:
        return 1
    if value < -CROSS_EPS:
        return -1
    return 0


def edges(ring):
    return [(ring[i], ring[(i + 1) % len(ring)]) for i in range(len(ring))]


def distance_to_segment(px, py, ax, ay, bx, by):
    vx, vy = bx - ax, by - ay
    length2 = vx * vx + vy * vy
    t = 0.0
    if length2 > 0:
        t = max(0.0, min(1.0, ((px - ax) * vx + (py - ay) * vy) / length2))
    return math.hypot(ax + t * vx - px, ay + t * vy - py)


def locate(point, ring):
    """1 strictly inside the polygon, 0 on its boundary, -1 outside (even-odd rule)."""
    px, py = point
    for a, b in edges(ring):
        if distance_to_segment(px, py, a[0], a[1], b[0], b[1]) <= EPS:
            return 0
    inside = False
    for a, b in edges(ring):
        if (a[1] > py) != (b[1] > py):
            x_cross = a[0] + (py - a[1]) * (b[0] - a[0]) / (b[1] - a[1])
            if px < x_cross:
                inside = not inside
    return 1 if inside else -1


def properly_crossing(a, b, c, d):
    """The open segments ab and cd cross at one point interior to both."""
    s1 = sign(orient(a[0], a[1], b[0], b[1], c[0], c[1]))
    s2 = sign(orient(a[0], a[1], b[0], b[1], d[0], d[1]))
    s3 = sign(orient(c[0], c[1], d[0], d[1], a[0], a[1]))
    s4 = sign(orient(c[0], c[1], d[0], d[1], b[0], b[1]))
    return s1 * s2 < 0 and s3 * s4 < 0


def strictly_inside_rect(point, rect):
    """rect: four corners in cyclic order (a convex rectangle)."""
    area = 0.0
    for a, b in edges(rect):
        area += a[0] * b[1] - b[0] * a[1]
    orientation = 1 if area > 0 else -1
    for a, b in edges(rect):
        if orient(a[0], a[1], b[0], b[1], point[0], point[1]) * orientation <= CROSS_EPS:
            return False
    return True


def rect_inside_ring(rect, ring):
    """The rectangle lies inside the polygon; touching its boundary is allowed."""
    if any(locate(corner, ring) < 0 for corner in rect):
        return False
    for a, b in edges(ring):
        if any(properly_crossing(a, b, c, d) for c, d in edges(rect)):
            return False
        if strictly_inside_rect(a, rect):
            return False
    return True


def rect_overlaps_ring(rect, ring):
    """The interiors of the rectangle and of the polygon meet."""
    if any(locate(corner, ring) > 0 for corner in rect):
        return True
    if any(strictly_inside_rect(a, rect) for a in ring):
        return True
    for a, b in edges(ring):
        if any(properly_crossing(a, b, c, d) for c, d in edges(rect)):
            return True
    return False


def centre_distance2(centre, p, q):
    """Exact squared distance (Fraction) from an integer point to the integer segment pq."""
    vx, vy = q[0] - p[0], q[1] - p[1]
    wx, wy = centre[0] - p[0], centre[1] - p[1]
    t = wx * vx + wy * vy
    length2 = vx * vx + vy * vy
    if t <= 0:
        return Fraction(wx * wx + wy * wy)
    if t >= length2:
        ex, ey = centre[0] - q[0], centre[1] - q[1]
        return Fraction(ex * ex + ey * ey)
    cross = vx * wy - vy * wx
    return Fraction(cross * cross, length2)


class Layout(object):
    """The geometry of one result, in integer micrometres."""

    def __init__(self, nails, outline, exclusions, min_um):
        self.nails = nails                # id -> (x, y, diameter)
        self.outline = outline            # ring of (x, y)
        self.exclusions = exclusions      # list of rings
        self.min_um = min_um


def check_segment(layout, spool_um, i, ri, j, rj):
    """Reasons why the segment from (nail i, rotation ri) to (nail j, rotation rj) breaks FR-002."""
    if i == j:
        return ["joins nail %d to itself" % i]
    xi, yi, di = layout.nails[i]
    xj, yj, dj = layout.nails[j]
    dx, dy = xj - xi, yj - yi
    d2 = dx * dx + dy * dy
    if d2 == 0:
        return ["nails %d and %d are at the same place" % (i, j)]
    reasons = []
    if d2 < layout.min_um * layout.min_um:
        reasons.append("the nails are closer than the minimum step (%.3f mm, minimum %.3f mm)"
                       % (math.sqrt(d2) / 1000.0, layout.min_um / 1000.0))
    e = spool_um
    si, sj = ROTATION_SIGN[ri], ROTATION_SIGN[rj]
    two_ri, two_rj = di + e, dj + e      # twice the effective radii (nail radius + e/2)
    two_k = sj * two_rj - si * two_ri    # twice k = sj * rj - si * ri (research D5 geometry)
    if 4 * d2 <= two_k * two_k:
        reasons.append("no tangent exists between nails %d and %d with these rotations" % (i, j))
        return reasons
    distance = math.sqrt(d2)
    theta = math.atan2(dy, dx) + math.asin((two_k / 2.0) / distance)
    nx, ny = -math.sin(theta), math.cos(theta)   # left normal of the direction u (rotation CCW)
    p = (round_half_away(xi + si * (two_ri / 2.0) * nx), round_half_away(yi + si * (two_ri / 2.0) * ny))
    q = (round_half_away(xj + sj * (two_rj / 2.0) * nx), round_half_away(yj + sj * (two_rj / 2.0) * ny))
    if p == q:
        reasons.append("the tangent is degenerate")
        return reasons
    seg_len = math.hypot(q[0] - p[0], q[1] - p[1])
    half = e / 2.0
    hx, hy = -(q[1] - p[1]) / seg_len * half, (q[0] - p[0]) / seg_len * half
    rect = [(p[0] + hx, p[1] + hy), (q[0] + hx, q[1] + hy), (q[0] - hx, q[1] - hy), (p[0] - hx, p[1] - hy)]
    if not rect_inside_ring(rect, layout.outline):
        reasons.append("the string leaves the outline")
    for index, ring in enumerate(layout.exclusions):
        if rect_overlaps_ring(rect, ring):
            reasons.append("the string enters exclusion %d" % (index + 1))
    low_x, high_x = min(p[0], q[0]), max(p[0], q[0])
    low_y, high_y = min(p[1], q[1]), max(p[1], q[1])
    for k in sorted(layout.nails):
        if k in (i, j):
            continue
        xk, yk, dk = layout.nails[k]
        reach = dk + e                   # twice the radius nail k + e/2
        if 2 * xk < 2 * low_x - reach or 2 * xk > 2 * high_x + reach:
            continue
        if 2 * yk < 2 * low_y - reach or 2 * yk > 2 * high_y + reach:
            continue
        d2k = centre_distance2((xk, yk), p, q)
        if 4 * d2k < reach * reach:
            reasons.append("passes within nail %d (%.3f mm from its centre, %.3f mm needed)"
                           % (k, math.sqrt(float(d2k)) / 1000.0, reach / 2000.0))
    return reasons


# -- the project ----------------------------------------------------------------------------------

def read_json(archive, name):
    try:
        raw = archive.read(name)
    except KeyError:
        raise ProjectError("entry %s is missing" % name)
    except zipfile.BadZipFile as error:
        raise ProjectError("entry %s is damaged (%s)" % (name, error))
    try:
        return json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, ValueError) as error:
        raise ProjectError("entry %s is not valid JSON (%s)" % (name, error))


def ring_of(polyline, name):
    ring = [(to_um(point[0]), to_um(point[1])) for point in polyline]
    if len(ring) > 1 and ring[0] == ring[-1]:
        ring.pop()
    if len(ring) < 3:
        raise ProjectError("%s has fewer than 3 points" % name)
    return ring


def load_layout(archive, frame_id, layout_id, min_um_by_layout, spool_um_by_id, selection):
    frame = read_json(archive, "frames/%d/frame.json" % frame_id)
    if frame.get("kind") != "2d":
        raise ProjectError("frame %d is not 2D: this checker covers 2D frames only" % frame_id)
    nails_document = read_json(archive, "frames/%d/layouts/%d/nails.json" % (frame_id, layout_id))
    nails = {}
    for nail in nails_document.get("nails", []):
        nid = int(nail["id"])
        if nid in nails:
            raise ProjectError("layout %d lists nail %d twice" % (layout_id, nid))
        nails[nid] = (to_um(nail["x"]), to_um(nail["y"]), to_um(nail["diameter"]))
    outline = ring_of(frame["outline"]["polyline"], "the outline of frame %d" % frame_id)
    exclusions = [ring_of(item["polyline"], "exclusion %d of frame %d" % (index + 1, frame_id))
                  for index, item in enumerate(frame.get("exclusions", []))]
    if layout_id not in min_um_by_layout:
        raise ProjectError("compute.json gives no min_distance_mm for layout %d: the minimum step is unknown"
                           % layout_id)
    spool_um = []
    for entry in selection:
        spool = int(entry["spool"])
        if spool not in spool_um_by_id:
            raise ProjectError("result uses spool %d, which spools.json does not hold" % spool)
        spool_um.append(spool_um_by_id[spool])
    return Layout(nails, outline, exclusions, min_um_by_layout[layout_id]), spool_um


def describe(nail, rotation):
    return "nail %d %s" % (nail, "CW" if rotation == 0 else "CCW")


def check_result(archive, rid, compute_min, spool_diameters):
    """Returns (segments checked, list of problem lines). Raises ProjectError when it cannot check."""
    result = read_json(archive, "results/%d/result.json" % rid)
    frame_id, layout_id = int(result["frame"]), int(result["layout"])
    layout, spool_um = load_layout(archive, frame_id, layout_id, compute_min, spool_diameters,
                                   result.get("spools", []))
    try:
        data = archive.read("results/%d/sequence.bin" % rid)
    except KeyError:
        raise ProjectError("results/%d/sequence.bin is missing" % rid)
    except zipfile.BadZipFile as error:
        raise ProjectError("results/%d/sequence.bin is damaged (%s)" % (rid, error))
    records = decode_sequence(data)
    lines = []
    if len(records) != int(result["steps"]):
        lines.append("result %d: the sequence holds %d records, result.steps is %s"
                     % (rid, len(records), result["steps"]))
    open_strings = {}                    # spool index -> (nail, rotation) of its last record
    segments = 0
    for index, (nail, typ, rotation, spool, level) in enumerate(records):
        where = "result %d, record %d" % (rid, index)
        if nail not in layout.nails:
            lines.append("%s: nail %d is not in the layout" % (where, nail))
            continue
        if spool >= len(spool_um):
            lines.append("%s: spool index %d is outside the selection of %d spool(s)"
                         % (where, spool, len(spool_um)))
            continue
        if level != 0:
            lines.append("%s: level %d, levels are not checked here (the path computation is at level 0)"
                         % (where, level))
            continue
        if typ == START:
            open_strings[spool] = (nail, rotation)
        elif typ == END:
            if spool not in open_strings:
                lines.append("%s: end without an attached string on spool index %d" % (where, spool))
            open_strings.pop(spool, None)
        else:
            if spool not in open_strings:
                lines.append("%s: segment without an attached string on spool index %d" % (where, spool))
                continue
            previous_nail, previous_rotation = open_strings[spool]
            segments += 1
            reasons = check_segment(layout, spool_um[spool], previous_nail, previous_rotation, nail, rotation)
            if reasons:
                lines.append("%s: segment from %s to %s breaks FR-002: %s"
                             % (where, describe(previous_nail, previous_rotation), describe(nail, rotation),
                                "; ".join(reasons)))
            open_strings[spool] = (nail, rotation)
    return segments, lines


def load_compute_and_spools(archive):
    compute = read_json(archive, "compute.json")
    min_um = {}
    for key, value in compute.get("layouts", {}).items():
        min_um[int(key)] = to_um(value["min_distance_mm"])
    spools = read_json(archive, "spools.json")
    diameters = {}
    for spool in spools.get("spools", []):
        diameters[int(spool["id"])] = to_um(spool["diameter_mm"])
    return min_um, diameters


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Check FR-002 (admissible segments) of the computations saved in a .loomora project.")
    parser.add_argument("project", help="the saved .loomora file")
    parser.add_argument("--result", type=int, action="append", metavar="RID",
                        help="check only this result (repeatable); default: every result of the project")
    args = parser.parse_args(argv)
    try:
        load_contract()
    except ContractMissing as error:
        print("error: %s" % error, file=sys.stderr)
        return EXIT_ENV
    if not os.path.isfile(args.project):
        print("error: no such file: %s" % args.project, file=sys.stderr)
        return EXIT_ENV
    try:
        archive = zipfile.ZipFile(args.project)
    except zipfile.BadZipFile:
        print("FAIL: %s is not a zip archive" % args.project)
        return EXIT_FAIL
    failures = 0
    segments_total = 0
    results_total = 0
    with archive:
        rids = sorted(int(m.group(1)) for m in
                      (RESULT_SEQUENCE.match(name) for name in archive.namelist()) if m)
        if args.result:
            for rid in args.result:
                if rid not in rids:
                    print("FAIL: result %d is not in the project" % rid)
                    failures += 1
            rids = [rid for rid in rids if rid in args.result]
        try:
            compute_min, spool_diameters = load_compute_and_spools(archive)
        except MALFORMED as error:
            print("FAIL: compute.json or spools.json is malformed (%s)" % error)
            return EXIT_FAIL
        for rid in rids:
            results_total += 1
            try:
                segments, lines = check_result(archive, rid, compute_min, spool_diameters)
            except MALFORMED as error:
                print("FAIL: result %d: %s" % (rid, error))
                failures += 1
                continue
            segments_total += segments
            for line in lines:
                print(line)
                failures += 1
            print("result %d: %d segment(s) checked, %d problem(s)" % (rid, segments, len(lines)))
    if results_total == 0 and failures == 0:
        print("OK: the project holds no result to check")
        return EXIT_OK
    if failures:
        print("FAIL: %d problem(s) in %d result(s), %d segment(s) checked" % (failures, results_total, segments_total))
        return EXIT_FAIL
    print("OK: %d segment(s) of %d result(s) satisfy FR-002" % (segments_total, results_total))
    return EXIT_OK


if __name__ == "__main__":
    sys.exit(main())
