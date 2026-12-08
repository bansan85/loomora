#!/usr/bin/env python3
"""Reference generator of the vector path vectors (spec 010, FR-018).

Usage:
  python tools/gen_vector_vectors.py           write core/tests/vectors-010.json
  python tools/gen_vector_vectors.py --check   exit 1 when the committed file differs from the generated one

Python 3.8 or later, standard library only. Test-only code: it is not shipped and not part of the product build.
Every input is a literal of this file. The file holds no clock and no random source.
Exit status: 0 on success, 1 for --check when the file differs, 2 when a case breaks a rule or is degenerate.

For each reference picture and each vector pattern, the vector file holds the placed nails and the unordered set
of admissible pattern strings, as pairs of nail indices. It holds no step order and no count. The Catch2 tests
compare the strings of the backend with these sets.

Rules, written apart from the C++ backend (spec 010 FR-002, FR-003, FR-005, FR-007, research R-03, R-04, R-06,
R-07, R-08, R-10, D5):
  - Admissible string: two different nails, a centre distance of at least the layout minimum distance, a segment
    that lies inside the shape or on its outline (1 um tolerance), and no other nail within the nail radius plus
    half the string diameter plus 1 um of the segment (spec 006 FR-002, D6). Exact integer and Fraction arithmetic.
  - Hatching: lines at the stored angle, offset from the centre of the outer bounding box, N = floor(W / step)
    lines. Each interval between crossings of the even-odd rule is one string. Ends are rounded to um once. The
    outline sides are strings too: the hatching nails on each outline cycle, in order along it, joined pair by pair
    and the last with the first. They are not tested for admissibility, because every outline nail is drawn. A
    string that is both a hatching string and an outline side is listed once.
  - Triangulation: nails at the spacing along each outline cycle with every corner, plus interior nails on a
    jittered grid of the same spacing. The Delaunay triangulation comes from a brute-force test of every triple.
    Every outline side must be a Delaunay edge, which the generator checks, so the constrained triangulation of
    FR-005 equals the Delaunay one. An empty circle through four or more nails is accepted only when every
    diagonal of its polygon lies outside the shape, so the strings inside the shape do not depend on the choice.
  - Polygonal patterns: pure lattices centred on the centre of the outer bounding box (squares, diamonds and
    honeycomb). An edge is a string when it is admissible. The nails are the ends of the kept edges.
  - Eulerian path: nails at 5 mm along each outline cycle with every corner. The strings are the cycle sides.
"""

import argparse
import itertools
import json
import math
import sys
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "core" / "tests" / "vectors-010.json"

MIN_DISTANCE_UM = 2000          # layout minimum distance, 2 mm (quickstart Q-1)
STRING_DIAMETER_UM = 200        # spool string diameter, 0.2 mm (quickstart section 1)
NAIL_DIAMETER_UM = 2000         # nail diameter of the reference runs, radius 1 mm
TOLERANCE_UM = 1                # containment and outline contact tolerance (R-13, K-2)
MARGIN_UM = 1                   # margin of the nail blocking test (spec 006 D3)
INTERIOR_CLEARANCE_UM = 3000    # an interior nail keeps this distance from every outline side
JITTER_UM = 1000                # an interior nail moves at most this far from its grid point
JITTER_SEED = 20261207          # fixed seed of the jitter, a constant of this file and not a project seed
HATCH_ANGLE_DEG = 45
HATCH_STEP_UM = 5000            # 5 mm (Q-1)
TRIANGULATION_SPACING_UM = 10000  # 10 mm, the default spacing_mm of the parameter table
LATTICE_CELL_UM = 10000         # 10 mm, the default cell_size_mm of the parameter table
LATTICE_RANGE = 6               # lattice cells generated on each side of the centre
CONTOUR_SPACING_UM = 5000       # outline nails of the Eulerian path, 40 nails on the 50 mm square (spec US1)


class VectorError(Exception):
    """A case breaks a rule, or the reference geometry is degenerate."""


def square(x0, y0, side):
    """Corners of an axis-aligned square, counter-clockwise."""
    return [(x0, y0), (x0 + side, y0), (x0 + side, y0 + side), (x0, y0 + side)]


# Reference pictures in micrometres. "outer" lists the outer cycles, "holes" the inner cycles.
PICTURES = {
    "square": {"outer": [square(0, 0, 50000)], "holes": []},
    "square_hole": {"outer": [square(0, 0, 50000)], "holes": [square(15000, 15000, 20000)]},
    "two_squares": {"outer": [square(0, 0, 20000), square(30000, 30000, 20000)], "holes": []},
}


def round_um(value):
    """Round a number to the nearest micrometre, halves away from zero."""
    magnitude = int(math.floor(abs(value) + 0.5))
    return magnitude if value >= 0 else -magnitude


def cycle_sides(cycle):
    """Consecutive corners of a cycle, as pairs, the last corner joined to the first."""
    return [(cycle[k], cycle[(k + 1) % len(cycle)]) for k in range(len(cycle))]


def picture_sides(picture):
    """Every outline side of the picture, outer cycles and holes."""
    result = []
    for cycle in picture["outer"] + picture["holes"]:
        result.extend(cycle_sides(cycle))
    return result


def bounding_box(points):
    """Minimum and maximum x and y of the points, as (min_x, min_y, max_x, max_y)."""
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    return min(xs), min(ys), max(xs), max(ys)


def bounding_centre(picture):
    """Centre of the bounding box of the outer outline (R-03, R-07)."""
    min_x, min_y, max_x, max_y = bounding_box([p for cycle in picture["outer"] for p in cycle])
    return (min_x + max_x) / 2, (min_y + max_y) / 2


def dist2_point_segment(p, a, b):
    """Squared distance from p to the segment ab, exact. The segment must not be degenerate."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    length2 = dx * dx + dy * dy
    t = Fraction((p[0] - a[0]) * dx + (p[1] - a[1]) * dy, length2)
    t = min(max(t, Fraction(0)), Fraction(1))
    qx = a[0] + t * dx
    qy = a[1] + t * dy
    return (p[0] - qx) ** 2 + (p[1] - qy) ** 2


def inside_cycle(p, cycle):
    """True when p lies strictly inside the cycle. Ray casting, exact for a point off the boundary."""
    inside = False
    for a, b in cycle_sides(cycle):
        if (a[1] > p[1]) != (b[1] > p[1]):
            crossing_x = Fraction(a[0] * (b[1] - a[1]) + (p[1] - a[1]) * (b[0] - a[0]), b[1] - a[1])
            if p[0] < crossing_x:
                inside = not inside
    return inside


def in_shape(p, picture):
    """True when p lies inside the shape or within the tolerance of its outline."""
    limit = TOLERANCE_UM ** 2
    if any(dist2_point_segment(p, a, b) <= limit for a, b in picture_sides(picture)):
        return True
    inside_outer = any(inside_cycle(p, cycle) for cycle in picture["outer"])
    in_hole = any(inside_cycle(p, cycle) for cycle in picture["holes"])
    return inside_outer and not in_hole


def crossing_parameters(a, b, c, d):
    """Parameters t of the points a + t (b - a) that lie on the segment cd, exact.

    For a parallel overlap, the parameters of the two ends of cd are returned. The caller keeps 0 <= t <= 1.
    """
    rx, ry = b[0] - a[0], b[1] - a[1]
    sx, sy = d[0] - c[0], d[1] - c[1]
    qx, qy = c[0] - a[0], c[1] - a[1]
    denom = rx * sy - ry * sx
    if denom == 0:
        if qx * ry - qy * rx != 0:
            return []
        rr = rx * rx + ry * ry
        return [Fraction(qx * rx + qy * ry, rr), Fraction((d[0] - a[0]) * rx + (d[1] - a[1]) * ry, rr)]
    t = Fraction(qx * sy - qy * sx, denom)
    u = Fraction(qx * ry - qy * rx, denom)
    if 0 <= t <= 1 and 0 <= u <= 1:
        return [t]
    return []


def segment_in_shape(a, b, picture):
    """True when the segment ab lies inside the shape or on its outline (spec 010 FR-003).

    The segment is cut at every point where it meets an outline side. The midpoint of each piece must be in the
    shape, so a piece inside a hole or outside the outline fails the test.
    """
    cuts = {Fraction(0), Fraction(1)}
    for c, d in picture_sides(picture):
        cuts.update(crossing_parameters(a, b, c, d))
    ordered = sorted(t for t in cuts if 0 <= t <= 1)
    for t0, t1 in zip(ordered, ordered[1:]):
        mid = (t0 + t1) / 2
        p = (a[0] + mid * (b[0] - a[0]), a[1] + mid * (b[1] - a[1]))
        if not in_shape(p, picture):
            return False
    return True


def blocked(a, b, nails):
    """True when another nail lies within the widened string ab (spec 006 FR-002, D6)."""
    limit = (NAIL_DIAMETER_UM // 2 + STRING_DIAMETER_UM // 2 + MARGIN_UM) ** 2
    return any(dist2_point_segment(p, a, b) < limit for p in nails if p != a and p != b)


def admissible(a, b, picture, nails):
    """True when the string ab is an admissible pattern string (spec 010 FR-002 and FR-003)."""
    if (b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2 < MIN_DISTANCE_UM ** 2:
        return False
    return segment_in_shape(a, b, picture) and not blocked(a, b, nails)


def admissible_strings(pairs, picture, nails):
    """The candidate pairs that are admissible, in input order."""
    return [(a, b) for a, b in pairs if admissible(a, b, picture, nails)]


def outline_nails(picture, spacing_um):
    """Nails of each outline cycle, in cycle order: every corner and the points at the spacing from each corner."""
    cycles = []
    for cycle in picture["outer"] + picture["holes"]:
        nails = []
        for a, b in cycle_sides(cycle):
            dx, dy = b[0] - a[0], b[1] - a[1]
            if dx != 0 and dy != 0:
                raise VectorError("outline side %s to %s is not axis-aligned" % (a, b))
            length = abs(dx) + abs(dy)
            if length % spacing_um:
                raise VectorError("outline side of %d um is not a multiple of the spacing %d um"
                                  % (length, spacing_um))
            ux = (dx > 0) - (dx < 0)
            uy = (dy > 0) - (dy < 0)
            nails.extend((a[0] + ux * k * spacing_um, a[1] + uy * k * spacing_um)
                         for k in range(length // spacing_um))
        cycles.append(nails)
    return cycles


class Jitter:
    """Integer linear congruential sequence with a fixed seed."""

    def __init__(self, seed):
        self.state = seed

    def next_in(self, low, high):
        """Next value of the sequence, in the closed range [low, high]."""
        self.state = (1103515245 * self.state + 12345) % 2 ** 31
        return low + (self.state >> 8) % (high - low + 1)


def keeps_interior(p, picture):
    """True when p is inside the shape and clear of every outline side by the interior clearance."""
    limit = INTERIOR_CLEARANCE_UM ** 2
    if any(dist2_point_segment(p, a, b) < limit for a, b in picture_sides(picture)):
        return False
    inside_outer = any(inside_cycle(p, cycle) for cycle in picture["outer"])
    in_hole = any(inside_cycle(p, cycle) for cycle in picture["holes"])
    return inside_outer and not in_hole


def interior_nails(picture, spacing_um):
    """Interior nails: a grid of the spacing, offset by half a spacing, each point jittered from a fixed sequence."""
    min_x, min_y, max_x, max_y = bounding_box([p for cycle in picture["outer"] for p in cycle])
    jitter = Jitter(JITTER_SEED)
    nails = []
    for y0 in range(min_y + spacing_um // 2, max_y, spacing_um):
        for x0 in range(min_x + spacing_um // 2, max_x, spacing_um):
            dx = jitter.next_in(-JITTER_UM, JITTER_UM)
            dy = jitter.next_in(-JITTER_UM, JITTER_UM)
            p = (x0 + dx, y0 + dy)
            if keeps_interior(p, picture):
                nails.append(p)
    return nails


def orientation(a, b, c):
    """Twice the signed area of the triangle abc, positive when counter-clockwise."""
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def incircle(a, b, c, d):
    """Positive when d lies inside the circle through a, b and c, which must be counter-clockwise."""
    adx, ady = a[0] - d[0], a[1] - d[1]
    bdx, bdy = b[0] - d[0], b[1] - d[1]
    cdx, cdy = c[0] - d[0], c[1] - d[1]
    ad = adx * adx + ady * ady
    bd = bdx * bdx + bdy * bdy
    cd = cdx * cdx + cdy * cdy
    return adx * (bdy * cd - bd * cdy) - ady * (bdx * cd - bd * cdx) + ad * (bdx * cdy - bdy * cdx)


def delaunay_edges(points):
    """Index pairs of the Delaunay edges, by testing every triple of points (brute force, D5).

    Returns the edges of every triangle with an empty circumcircle, and the groups of indices that lie on one
    empty circle. A group of four or more points makes the triangulation inside its polygon ambiguous.
    """
    edges = set()
    groups = set()
    for i, j, k in itertools.combinations(range(len(points)), 3):
        a, b, c = points[i], points[j], points[k]
        turn = orientation(a, b, c)
        if turn == 0:
            continue
        if turn < 0:
            b, c = c, b
        empty = True
        on_circle = []
        for m, d in enumerate(points):
            if m in (i, j, k):
                continue
            value = incircle(a, b, c, d)
            if value > 0:
                empty = False
                break
            if value == 0:
                on_circle.append(m)
        if not empty:
            continue
        edges.update({tuple(sorted(pair)) for pair in ((i, j), (j, k), (i, k))})
        if on_circle:
            groups.add(tuple(sorted([i, j, k] + on_circle)))
    return edges, sorted(groups)


def check_cocircular_group(group, points, picture):
    """Raise when a diagonal of an empty cocircular group lies in the shape.

    The points of the group are the corners of a convex polygon inscribed in an empty circle. The Delaunay
    triangulation may take any diagonal of that polygon, so the choice is free only when every diagonal lies
    outside the shape. The sides of the polygon are edges of every choice and are not tested.
    """
    cx = sum(points[m][0] for m in group) / len(group)
    cy = sum(points[m][1] for m in group) / len(group)
    ordered = sorted(group, key=lambda m: math.atan2(points[m][1] - cy, points[m][0] - cx))
    sides = {tuple(sorted((ordered[k], ordered[(k + 1) % len(ordered)]))) for k in range(len(ordered))}
    for m, n in itertools.combinations(ordered, 2):
        if tuple(sorted((m, n))) in sides:
            continue
        if segment_in_shape(points[m], points[n], picture):
            raise VectorError("the Delaunay triangulation is ambiguous: the diagonal %s to %s lies in the shape"
                              % (points[m], points[n]))


def triangulation_case(picture):
    """Nails and admissible strings of the triangulation pattern (R-06, FR-005)."""
    cycles = outline_nails(picture, TRIANGULATION_SPACING_UM)
    placed = [p for cycle in cycles for p in cycle] + interior_nails(picture, TRIANGULATION_SPACING_UM)
    if len(set(placed)) != len(placed):
        raise VectorError("two nails of the triangulation share one position")
    index = {p: k for k, p in enumerate(placed)}
    edges, groups = delaunay_edges(placed)
    for group in groups:
        check_cocircular_group(group, placed, picture)
    for cycle in cycles:
        for a, b in cycle_sides(cycle):
            if tuple(sorted((index[a], index[b]))) not in edges:
                raise VectorError("outline side %s to %s is not a Delaunay edge" % (a, b))
    pairs = [(placed[i], placed[j]) for i, j in sorted(edges)]
    return placed, admissible_strings(pairs, picture, placed)


def hatching_intervals(picture, centre, direction, normal, offset):
    """Inside intervals of the line {p : (p - centre) . normal = offset}, as pairs of points in micrometres."""
    cx, cy = centre
    crossings = []
    for a, b in picture_sides(picture):
        fa = (a[0] - cx) * normal[0] + (a[1] - cy) * normal[1] - offset
        fb = (b[0] - cx) * normal[0] + (b[1] - cy) * normal[1] - offset
        if (fa > 0) != (fb > 0):
            u = fa / (fa - fb)
            x = a[0] + u * (b[0] - a[0])
            y = a[1] + u * (b[1] - a[1])
            crossings.append((x - cx) * direction[0] + (y - cy) * direction[1])
    if len(crossings) % 2:
        raise VectorError("a line crosses the outline an odd number of times")
    crossings.sort()
    intervals = []
    for s0, s1 in zip(crossings[0::2], crossings[1::2]):
        if s1 - s0 < MIN_DISTANCE_UM:
            continue
        ends = []
        for s in (s0, s1):
            x = cx + offset * normal[0] + s * direction[0]
            y = cy + offset * normal[1] + s * direction[1]
            ends.append((round_um(x), round_um(y)))
        intervals.append(tuple(ends))
    return intervals


def side_position(p, a, b):
    """Position of the point of the segment ab nearest to p, as a fraction of the segment from 0 to 1. Exact."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    t = Fraction((p[0] - a[0]) * dx + (p[1] - a[1]) * dy, dx * dx + dy * dy)
    return min(max(t, Fraction(0)), Fraction(1))


def outline_sides(picture, nails):
    """Strings along the outline through the nails that lie on it (R-10, the outline before the hatching).

    The cycles are taken outer first, then the holes. A nail belongs to the first cycle it lies on, within the
    tolerance, and is placed by its nearest side (the lowest side on a tie) and its position along that side. The
    nails of a cycle in that order give one string per consecutive pair, the last with the first. A cycle of fewer
    than 3 nails gives no string, as the route skips it.
    """
    limit = TOLERANCE_UM ** 2
    claimed = set()
    strings = []
    for cycle in picture["outer"] + picture["holes"]:
        sides = cycle_sides(cycle)
        found = []
        for k, p in enumerate(nails):
            if k in claimed:
                continue
            distances = [dist2_point_segment(p, a, b) for a, b in sides]
            side = min(range(len(sides)), key=lambda s: distances[s])
            if distances[side] <= limit:
                found.append((side, side_position(p, *sides[side]), k))
        claimed.update(k for _, _, k in found)
        ordered = [nails[k] for _, _, k in sorted(found)]
        if len(ordered) >= 3:
            strings.extend((ordered[i], ordered[(i + 1) % len(ordered)]) for i in range(len(ordered)))
    return strings


def hatching_case(picture):
    """Nails and strings of the hatching pattern (R-03, R-04, R-05): the admissible hatching strings and the outline."""
    theta = math.radians(HATCH_ANGLE_DEG)
    direction = (math.cos(theta), math.sin(theta))
    normal = (-math.sin(theta), math.cos(theta))
    centre = bounding_centre(picture)
    min_x, min_y, max_x, max_y = bounding_box([p for cycle in picture["outer"] for p in cycle])
    corners = [(min_x, min_y), (max_x, min_y), (max_x, max_y), (min_x, max_y)]
    projections = [(x - centre[0]) * normal[0] + (y - centre[1]) * normal[1] for x, y in corners]
    width = max(projections) - min(projections)
    count = int(math.floor(width / HATCH_STEP_UM))
    pairs = []
    for k in range(count):
        offset = (k - (count - 1) / 2) * HATCH_STEP_UM
        pairs.extend(hatching_intervals(picture, centre, direction, normal, offset))
    placed = sorted({p for pair in pairs for p in pair})
    strings = admissible_strings(pairs, picture, placed) + outline_sides(picture, placed)
    return placed, strings


def lattice_graph(shape, centre):
    """Nodes and edges of a polygonal lattice centred on the given point, positions in whole micrometres."""
    cx, cy = centre
    nodes = set()
    edges = set()
    if shape == "honeycomb":
        s = LATTICE_CELL_UM
        step_u = (1.5 * s, math.sqrt(3) / 2 * s)
        step_v = (0.0, math.sqrt(3) * s)
        corners = [(s * math.cos(math.radians(60 * k)), s * math.sin(math.radians(60 * k))) for k in range(6)]
        for i in range(-LATTICE_RANGE, LATTICE_RANGE + 1):
            for j in range(-LATTICE_RANGE, LATTICE_RANGE + 1):
                hx = i * step_u[0] + j * step_v[0]
                hy = i * step_u[1] + j * step_v[1]
                ring = [(round_um(cx + hx + dx), round_um(cy + hy + dy)) for dx, dy in corners]
                nodes.update(ring)
                for k in range(6):
                    edges.add(tuple(sorted((ring[k], ring[(k + 1) % 6]))))
        return nodes, edges
    s = float(LATTICE_CELL_UM)
    if shape == "squares":
        a, b = (s, 0.0), (0.0, s)
    elif shape == "diamonds":
        r = s / math.sqrt(2)
        a, b = (r, r), (-r, r)
    else:
        raise VectorError("unknown polygonal shape %s" % shape)

    def node(i, j):
        return round_um(cx + i * a[0] + j * b[0]), round_um(cy + i * a[1] + j * b[1])

    for i in range(-LATTICE_RANGE, LATTICE_RANGE + 1):
        for j in range(-LATTICE_RANGE, LATTICE_RANGE + 1):
            here = node(i, j)
            nodes.add(here)
            edges.add(tuple(sorted((here, node(i + 1, j)))))
            edges.add(tuple(sorted((here, node(i, j + 1)))))
    return nodes, edges


def lattice_case(picture, shape):
    """Nails and admissible strings of a polygonal pattern (R-07, FR-006)."""
    nodes, edges = lattice_graph(shape, bounding_centre(picture))
    inside = sorted(p for p in nodes if in_shape(p, picture))
    inside_set = set(inside)
    candidates = [e for e in sorted(edges) if e[0] in inside_set and e[1] in inside_set]
    kept = admissible_strings(candidates, picture, inside)
    nails = sorted({p for pair in kept for p in pair})
    return nails, kept


def eulerian_case(picture):
    """Nails and strings of the Eulerian path: the sides of the outline cycles (R-08, R-10, FR-007)."""
    cycles = outline_nails(picture, CONTOUR_SPACING_UM)
    placed = [p for cycle in cycles for p in cycle]
    if len(set(placed)) != len(placed):
        raise VectorError("two outline nails share one position")
    candidates = [pair for cycle in cycles for pair in cycle_sides(cycle)]
    strings = admissible_strings(candidates, picture, placed)
    if len(strings) != len(candidates):
        raise VectorError("an outline side is not admissible")
    return placed, strings


def index_case(nails, strings):
    """Sort the nails by (x, y) and express the strings as sorted pairs of nail indices."""
    ordered = sorted(set(nails))
    index = {p: k for k, p in enumerate(ordered)}
    pairs = sorted({tuple(sorted((index[a], index[b]))) for a, b in strings})
    return ordered, [list(pair) for pair in pairs]


# Pattern entries of the file: (case slug, pattern token, layout, parameters, builder).
PATTERNS = [
    ("hatching", "hatching", "motif", {"angle_deg": HATCH_ANGLE_DEG, "step_mm": HATCH_STEP_UM // 1000},
     hatching_case),
    ("triangulation", "triangulation", "motif", {"spacing_mm": TRIANGULATION_SPACING_UM // 1000},
     triangulation_case),
    ("polygonal_squares", "polygonal_patterns", "motif",
     {"shape": "squares", "cell_size_mm": LATTICE_CELL_UM // 1000},
     lambda picture: lattice_case(picture, "squares")),
    ("polygonal_diamonds", "polygonal_patterns", "motif",
     {"shape": "diamonds", "cell_size_mm": LATTICE_CELL_UM // 1000},
     lambda picture: lattice_case(picture, "diamonds")),
    ("polygonal_honeycomb", "polygonal_patterns", "motif",
     {"shape": "honeycomb", "cell_size_mm": LATTICE_CELL_UM // 1000},
     lambda picture: lattice_case(picture, "honeycomb")),
    ("eulerian_path", "eulerian_path", "contour", {},
     eulerian_case),
]


def picture_document(picture):
    """The outline of a picture in micrometres, with its bounding box."""
    min_x, min_y, max_x, max_y = bounding_box([p for cycle in picture["outer"] for p in cycle])
    return {
        "outer": [[list(p) for p in cycle] for cycle in picture["outer"]],
        "holes": [[list(p) for p in cycle] for cycle in picture["holes"]],
        "bounding_box_um": [min_x, min_y, max_x, max_y],
    }


def build_document():
    """The whole vector file as a dictionary."""
    cases = []
    for picture_name, picture in PICTURES.items():
        for slug, token, layout, parameters, builder in PATTERNS:
            nails, strings = builder(picture)
            ordered, index_pairs = index_case(nails, strings)
            case = {
                "id": "%s-%s" % (slug, picture_name),
                "picture": picture_name,
                "pattern": token,
                "parameters": parameters,
                "layout": layout,
            }
            if layout == "contour":
                case["layout_parameters"] = {"outline_spacing_mm": CONTOUR_SPACING_UM // 1000}
            case["nails"] = [{"index": k, "x_um": p[0], "y_um": p[1]} for k, p in enumerate(ordered)]
            case["strings"] = index_pairs
            cases.append(case)
    return {
        "format": "loomora-vector-vectors",
        "version": 1,
        "spec": "010-vector-path-cpu",
        "generator": "tools/gen_vector_vectors.py",
        "conventions": {
            "units": "integer micrometres. The parameters are millimetres, as the project stores them",
            "frame": "the picture coordinates are the layout frame in micrometres",
            "nails": "index is the position in the list, which is sorted by (x_um, y_um)",
            "strings": "unordered pairs of nail indices, each pair sorted, the list sorted",
            "admissibility": "spec 010 FR-002 and FR-003 with spec 006 FR-002: distinct nails, centre distance at "
                             "least min_distance_um, segment inside the shape or on its outline (tolerance_um), "
                             "no other nail within nail radius + string radius + blocking_margin_um of the segment",
            "hatching": "lines at angle_deg from the horizontal axis, offsets from the centre of the outer "
                        "bounding box, N = floor(W / step), one string per inside interval of the even-odd rule. "
                        "The strings also hold the outline sides: one string per consecutive pair of the hatching "
                        "nails along each outline cycle (outer first, then holes), the last with the first, not "
                        "tested for admissibility. A string that is both is listed once",
            "triangulation": "outline nails at spacing_mm along each cycle with every corner, plus interior nails "
                             "on a grid of the same spacing, jittered by a fixed integer sequence. Strings are the "
                             "Delaunay edges that pass the admissibility rule",
            "polygonal_patterns": "lattice centred on the centre of the outer bounding box. Strings are the "
                                  "admissible lattice edges with both ends in the shape. Nails are the ends of "
                                  "the kept edges",
            "eulerian_path": "contour layout with nails at 5 mm along each outline cycle. Strings are the sides of "
                             "the cycles, one per pair of consecutive nails",
        },
        "parameters": {
            "min_distance_um": MIN_DISTANCE_UM,
            "string_diameter_um": STRING_DIAMETER_UM,
            "nail_diameter_um": NAIL_DIAMETER_UM,
            "tolerance_um": TOLERANCE_UM,
            "blocking_margin_um": MARGIN_UM,
        },
        "pictures": {name: picture_document(picture) for name, picture in PICTURES.items()},
        "cases": cases,
    }


def render_value(value, depth):
    """JSON text of a value. Lists of scalars, and objects of scalars at depth 2 or below, stay on one line."""
    if isinstance(value, dict):
        if depth >= 2 and all(not isinstance(v, (dict, list)) for v in value.values()):
            return "{" + ", ".join("%s: %s" % (json.dumps(k), json.dumps(v)) for k, v in value.items()) + "}"
        pad = "  " * (depth + 1)
        body = ",\n".join("%s%s: %s" % (pad, json.dumps(k), render_value(v, depth + 1)) for k, v in value.items())
        return "{\n" + body + "\n" + "  " * depth + "}"
    if isinstance(value, list):
        if all(not isinstance(v, (dict, list)) for v in value):
            return "[" + ", ".join(json.dumps(v) for v in value) + "]"
        pad = "  " * (depth + 1)
        body = ",\n".join(pad + render_value(v, depth + 1) for v in value)
        return "[\n" + body + "\n" + "  " * depth + "]"
    return json.dumps(value)


def render(document):
    return render_value(document, 0) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_vector_vectors.py",
        description="Independent generator of the vector path vectors (core/tests/vectors-010.json).")
    parser.add_argument("--check", action="store_true",
                        help="exit 1 when the committed vector file differs from what would be written; "
                             "writes nothing")
    parser.add_argument("--output", default=str(OUTPUT), help="the vector file (default: %(default)s)")
    args = parser.parse_args(argv)
    try:
        text = render(build_document())
    except VectorError as err:
        print("FAIL gen_vector_vectors.py: %s" % err, file=sys.stderr)
        return 2
    if args.check:
        try:
            with open(args.output, "r", encoding="utf-8", newline="") as f:
                current = f.read()
        except OSError:
            current = None
        if current is None or current.replace("\r\n", "\n") != text:
            print("FAIL %s differs from the generated vectors: run python tools/gen_vector_vectors.py"
                  % args.output, file=sys.stderr)
            return 1
        print("ok: %s is current" % args.output)
        return 0
    with open(args.output, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("wrote %s" % args.output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
