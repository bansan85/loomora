#!/usr/bin/env python3
"""Reference generator of the vector path vectors (spec 010, FR-018).

Usage:
  python tools/gen_vector_vectors.py           write core/tests/vectors-010.json
  python tools/gen_vector_vectors.py --check   exit 1 when the committed file differs from the generated one

Python 3.8 or later, standard library only. Test-only code: it is not shipped and not part of the product build.
Every input is a literal of this file. The file holds no clock and no random source.
Exit status: 0 on success, 1 for --check when the file differs, 2 when a case breaks a rule or is degenerate.

For each reference image and each vector pattern, the vector file holds the placed nails and the unordered set
of admissible pattern strings, as pairs of nail indices. It holds no step order and no count. The Catch2 tests
compare the strings of the backend with these sets.

Rules, written apart from the C++ backend (spec 010 FR-002, FR-003, FR-005, FR-007, research R-03, R-04, R-06,
R-07, R-08, R-10, D5):
  - Admissible string: two different nails, a center distance of at least the layout minimum distance, a segment
    that lies inside the shape or on its outline (1 um tolerance), and no other nail within the nail radius plus
    half the string diameter plus 1 um of at least one of the segments the string can follow: the tangents of the
    end nails, one per pair of winding directions (spec 006 FR-002, D4 and D6). Their ends are rounded to um, and the
    other tests use exact integer and Fraction arithmetic.
  - Corner nails: the sharp corners of the outlines, traced from the 100 pixel gray raster of the test scene
    (threshold 128, the pixel walk of the vector run, the turn test with an arm of 4 pixels and 30 degrees). A
    corner is a nail unless it is strictly nearer than the minimum distance to a motif nail or to an earlier kept
    corner. Outer corners come first, then hole corners. The corner nails are layout nails: they block the strings
    and are outline nodes, and they take no hatching part.
  - Support edge: the support is the unclipped frame of FRAME_UM, centered on the origin (SUPPORT_UM). A motif nail
    or a corner strictly nearer than the minimum distance to its outline is dropped first, with the strings that end
    on it (run_motif, nails_clear_of_edge). A dropped nail blocks nothing: the corners and the strings are made from
    the kept nails. A layout nail of the Eulerian path that is strictly nearer is refused: it cuts its cycle, and the
    sides that end on it are left out (plan_eulerian, cut_cycle_at_refused).
  - Hatching: lines at the stored angle, offset from the center of the outer bounding box, N = floor(W / step)
    lines. Each interval between crossings of the even-odd rule is one string. Ends are rounded to um once. The
    outline sides are strings too: the hatching and corner nails on each outline cycle, in order along it, joined
    pair by pair and the last with the first. They are not tested for admissibility, because every outline nail is
    drawn. A string that is both a hatching string and an outline side is listed once.
  - Triangulation: nails along each outline cycle with every corner, each side cut into floor(L / spacing) equal
    parts (outline_points), plus interior nails on a jittered grid of the same spacing. The Delaunay triangulation
    comes from a brute-force test of every triple.
    Every outline side must be a Delaunay edge, which the generator checks, so the constrained triangulation of
    FR-005 equals the Delaunay one. An empty circle through four or more nails is accepted only when every
    diagonal of its polygon lies outside the shape, so the strings inside the shape do not depend on the choice.
  - Polygonal patterns: pure lattices centered on the center of the outer bounding box (squares, diamonds and
    honeycomb). A candidate edge is a pair of nails one cell apart (within 3 um), and it is a string when it is
    admissible. The nails are the ends of the kept edges and the corner nails, and the corner nails block the edges.
  - Eulerian path: nails along each outline cycle with every corner, each side cut into equal parts of at least
    5 mm. All of them are the layout, and the file keeps them all. The strings are the sides with both ends kept.
    A cycle of fewer than 3 nails has no side. The joining strings of the backend are not pattern strings, so they
    are not listed.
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
LATTICE_RANGE = 6               # lattice cells generated on each side of the center
LATTICE_TOLERANCE_UM = 3        # rounding of two lattice nodes to micrometers (job.cpp kLatticeToleranceUm)
CONTOUR_SPACING_UM = 5000       # outline nails of the Eulerian path, parts of at least 5 mm (spec US1)
RASTER_PX = 100                 # side of the gray raster of a test scene, 1 px per mm (test_vector_run.cpp kSidePx)
FRAME_UM = 100000               # side of the frame of the raster, centered on the origin (test_vector_run.cpp kSideMm)
CORNER_ARM = 4                  # arm of the sharp corner test, in pixels (singular.hpp kCornerArm)
CORNER_COS2_NUM = 3             # cos^2 of the 30 degree corner angle is 3 / 4 (singular.hpp kCornerCos2Num, Den)
CORNER_COS2_DEN = 4
WALK_STEPS = [(1, 0), (0, 1), (-1, 0), (0, -1)]  # unit steps of the pixel walk: east, north, west, south


class VectorError(Exception):
    """A case breaks a rule, or the reference geometry is degenerate."""


def square(x0, y0, side):
    """Corners of an axis-aligned square, counter-clockwise."""
    return [(x0, y0), (x0 + side, y0), (x0 + side, y0 + side), (x0, y0 + side)]


# Far side of an image on the frame edge (50 mm), moved inward by the minimum distance. A nail at exactly
# MIN_DISTANCE_UM from the edge is kept, so no reference nail is refused (48 mm).
IMAGE_EDGE_UM = FRAME_UM // 2 - MIN_DISTANCE_UM

# Reference images in micrometers. "outer" lists the outer cycles, "holes" the inner cycles.
IMAGES = {
    "square": {"outer": [square(0, 0, IMAGE_EDGE_UM)], "holes": []},
    # Triangulation grid at 4 mm: at 5 mm a column 3 mm from the outer side left a cocircular diagonal in the ring.
    "square_hole": {"outer": [square(0, 0, IMAGE_EDGE_UM)], "holes": [square(15000, 15000, 20000)],
                    "grid_offset_um": 4000},
    "two_squares": {"outer": [square(0, 0, 20000), square(30000, 30000, IMAGE_EDGE_UM - 30000)], "holes": []},
}

# The unclipped support: the 100 mm frame centered on the origin (test_vector_run.cpp kFrameHalfMm). Its sides are
# the support outline of the edge rule.
SUPPORT_UM = square(-(FRAME_UM // 2), -(FRAME_UM // 2), FRAME_UM)


def round_um(value):
    """Round a number to the nearest micrometer, halves away from zero."""
    magnitude = int(math.floor(abs(value) + 0.5))
    return magnitude if value >= 0 else -magnitude


def cycle_sides(cycle):
    """Consecutive corners of a cycle, as pairs, the last corner joined to the first."""
    return [(cycle[k], cycle[(k + 1) % len(cycle)]) for k in range(len(cycle))]


def image_sides(image):
    """Every outline side of the image, outer cycles and holes."""
    result = []
    for cycle in image["outer"] + image["holes"]:
        result.extend(cycle_sides(cycle))
    return result


def bounding_box(points):
    """Minimum and maximum x and y of the points, as (min_x, min_y, max_x, max_y)."""
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    return min(xs), min(ys), max(xs), max(ys)


def bounding_center(image):
    """Center of the bounding box of the outer outline (R-03, R-07)."""
    min_x, min_y, max_x, max_y = bounding_box([p for cycle in image["outer"] for p in cycle])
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


def in_shape(p, image):
    """True when p lies inside the shape or within the tolerance of its outline."""
    limit = TOLERANCE_UM ** 2
    if any(dist2_point_segment(p, a, b) <= limit for a, b in image_sides(image)):
        return True
    inside_outer = any(inside_cycle(p, cycle) for cycle in image["outer"])
    in_hole = any(inside_cycle(p, cycle) for cycle in image["holes"])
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


def segment_in_shape(a, b, image):
    """True when the segment ab lies inside the shape or on its outline (spec 010 FR-003).

    The segment is cut at every point where it meets an outline side. The midpoint of each piece must be in the
    shape, so a piece inside a hole or outside the outline fails the test.
    """
    cuts = {Fraction(0), Fraction(1)}
    for c, d in image_sides(image):
        cuts.update(crossing_parameters(a, b, c, d))
    ordered = sorted(t for t in cuts if 0 <= t <= 1)
    for t0, t1 in zip(ordered, ordered[1:]):
        mid = (t0 + t1) / 2
        p = (a[0] + mid * (b[0] - a[0]), a[1] + mid * (b[1] - a[1]))
        if not in_shape(p, image):
            return False
    return True


def tangent_segments(a, b):
    """The segments a string from nail a to nail b can follow (spec 006 D4 and D6).

    Both circles have the radius of the nail plus half the string diameter. Each pair of winding directions gives
    one tangent: equal directions an external one, opposite directions an internal one, which needs the circles apart.
    """
    radius = NAIL_DIAMETER_UM // 2 + STRING_DIAMETER_UM // 2
    dx, dy = b[0] - a[0], b[1] - a[1]
    distance = math.sqrt(dx * dx + dy * dy)
    ux, uy = dx / distance, dy / distance
    for first, second in itertools.product((1, -1), repeat=2):
        sign = 1 if first == second else -1
        offset = 0 if first == second else 2 * radius
        length2 = distance * distance - offset * offset
        if length2 <= 0:
            continue
        k = offset / distance
        h = first * math.sqrt(length2) / distance
        mx, my = k * ux - h * uy, k * uy + h * ux
        yield ((a[0] + round_um(radius * mx), a[1] + round_um(radius * my)),
               (b[0] + round_um(sign * radius * mx), b[1] + round_um(sign * radius * my)))


def blocked(a, b, nails):
    """True when another nail lies within the widening of every segment of the string ab (spec 006 FR-002, D6)."""
    limit = (NAIL_DIAMETER_UM // 2 + STRING_DIAMETER_UM // 2 + MARGIN_UM) ** 2
    others = [p for p in nails if p != a and p != b]
    return all(any(dist2_point_segment(p, start, end) < limit for p in others)
               for start, end in tangent_segments(a, b))


def admissible(a, b, image, nails):
    """True when the string ab is an admissible pattern string (spec 010 FR-002 and FR-003)."""
    if (b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2 < MIN_DISTANCE_UM ** 2:
        return False
    return segment_in_shape(a, b, image) and not blocked(a, b, nails)


def admissible_strings(pairs, image, nails):
    """The candidate pairs that are admissible, in input order."""
    return [(a, b) for a, b in pairs if admissible(a, b, image, nails)]


def outline_nails(image, spacing_um):
    """Nails of each outline cycle, in cycle order: every corner and the equal parts of each side.

    A side of length L is cut into max(1, floor(L / spacing_um)) equal parts, and each part starts at a nail, as the
    backend cuts the outline of the triangulation (outline_points). Positions are rounded to whole micrometers.
    """
    cycles = []
    for cycle in image["outer"] + image["holes"]:
        nails = []
        for a, b in cycle_sides(cycle):
            dx, dy = b[0] - a[0], b[1] - a[1]
            if dx != 0 and dy != 0:
                raise VectorError("outline side %s to %s is not axis-aligned" % (a, b))
            parts = max(1, (abs(dx) + abs(dy)) // spacing_um)
            nails.extend((round_um(a[0] + Fraction(dx * k, parts)), round_um(a[1] + Fraction(dy * k, parts)))
                         for k in range(parts))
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


def keeps_interior(p, image):
    """True when p is inside the shape and clear of every outline side by the interior clearance."""
    limit = INTERIOR_CLEARANCE_UM ** 2
    if any(dist2_point_segment(p, a, b) < limit for a, b in image_sides(image)):
        return False
    inside_outer = any(inside_cycle(p, cycle) for cycle in image["outer"])
    in_hole = any(inside_cycle(p, cycle) for cycle in image["holes"])
    return inside_outer and not in_hole


def interior_nails(image, spacing_um, offset_um):
    """Interior nails: a grid of the spacing starting at offset_um, each point jittered from a fixed sequence."""
    min_x, min_y, max_x, max_y = bounding_box([p for cycle in image["outer"] for p in cycle])
    jitter = Jitter(JITTER_SEED)
    nails = []
    for y0 in range(min_y + offset_um, max_y, spacing_um):
        for x0 in range(min_x + offset_um, max_x, spacing_um):
            dx = jitter.next_in(-JITTER_UM, JITTER_UM)
            dy = jitter.next_in(-JITTER_UM, JITTER_UM)
            p = (x0 + dx, y0 + dy)
            if keeps_interior(p, image):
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


def check_cocircular_group(group, points, image):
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
        if segment_in_shape(points[m], points[n], image):
            raise VectorError("the Delaunay triangulation is ambiguous: the diagonal %s to %s lies in the shape"
                              % (points[m], points[n]))


def triangulation_case(image):
    """Nails and admissible strings of the triangulation pattern (R-06, FR-005)."""
    offset_um = image.get("grid_offset_um", TRIANGULATION_SPACING_UM // 2)
    cycles = outline_nails(image, TRIANGULATION_SPACING_UM)
    placed = [p for cycle in cycles for p in cycle] + interior_nails(image, TRIANGULATION_SPACING_UM, offset_um)
    if len(set(placed)) != len(placed):
        raise VectorError("two nails of the triangulation share one position")
    placed = clear_of_support(placed)
    nails = placed + corner_nails(image, placed)
    index = {p: k for k, p in enumerate(nails)}
    edges, groups = delaunay_edges(nails)
    for group in groups:
        check_cocircular_group(group, nails, image)
    # A side with a dropped end is no side of the run: only the sides between kept nails are checked.
    for cycle in cycles:
        for a, b in cycle_sides(cycle):
            if a in index and b in index and tuple(sorted((index[a], index[b]))) not in edges:
                raise VectorError("outline side %s to %s is not a Delaunay edge" % (a, b))
    pairs = [(nails[i], nails[j]) for i, j in sorted(edges)]
    return nails, admissible_strings(pairs, image, nails)


def hatching_intervals(image, center, direction, normal, offset):
    """Inside intervals of the line {p : (p - center) . normal = offset}, as pairs of points in micrometers."""
    cx, cy = center
    crossings = []
    for a, b in image_sides(image):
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


def outline_sides(image, nails):
    """Strings along the outline through the nails that lie on it (R-10, the outline before the hatching).

    The cycles are taken outer first, then the holes. A nail belongs to the first cycle it lies on, within the
    tolerance, and is placed by its nearest side (the lowest side on a tie) and its position along that side. The
    nails of a cycle in that order give one string per consecutive pair, the last with the first. A cycle of fewer
    than 3 nails gives no string, as the route skips it.
    """
    limit = TOLERANCE_UM ** 2
    claimed = set()
    strings = []
    for cycle in image["outer"] + image["holes"]:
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


def gray_dark_pixels(image):
    """Dark pixels of the gray raster of the image, rows from the bottom: row[y][x] is True inside the shape.

    The raster is the test scene of the C++ run: RASTER_PX by RASTER_PX pixels laid over the frame, each pixel
    sampled at its center. The scene is black inside the shape and white outside, so the threshold of the run
    keeps the inside pixels. The rings count by the even-odd rule. A center never lies on a side of a reference
    image (the sides lie on whole millimeters, the centers on half millimeters), so the sampling is exact.
    """
    rings = image["outer"] + image["holes"]
    pixel = FRAME_UM // RASTER_PX
    origin = -(FRAME_UM // 2)
    rows = []
    for y in range(RASTER_PX):
        row = []
        for x in range(RASTER_PX):
            center = (origin + x * pixel + pixel // 2, origin + y * pixel + pixel // 2)
            row.append(sum(inside_cycle(center, ring) for ring in rings) % 2 == 1)
        rows.append(row)
    return rows


def walk_loop(start, direction, sides, used):
    """One closed loop from the side that leaves `start` in `direction` (image_shapes.cpp walk_loops).

    `sides[y][x]` holds bit d when an edge leaves the vertex (x, y) in direction d, and `used` marks the edges taken.
    At each vertex the walk takes the first edge in the order left, straight, right. The loop stops when it is
    closed or meets an edge already taken.
    """
    loop = []
    vertex, step = start, direction
    while True:
        x, y = vertex
        used[y][x] |= 1 << step
        loop.append((vertex, step))
        dx, dy = WALK_STEPS[step]
        ahead = (x + dx, y + dy)
        turn = next((t for t in ((step + 1) % 4, step, (step + 3) % 4)
                     if (sides[ahead[1]][ahead[0]] >> t) & 1), None)
        if turn is None:
            return loop
        vertex, step = ahead, turn
        if (vertex == start and step == direction) or (used[vertex[1]][vertex[0]] >> step) & 1:
            return loop


def pixel_loops(dark):
    """Closed loops of the walk around the dark pixels, in the order of their first side.

    A vertex is a pixel corner (x, y). Each side between a dark and a light pixel is walked with the dark pixel on
    the left, and the image border counts as light. Each loop is a list of (vertex, direction) pairs.
    """
    size = RASTER_PX

    def is_dark(x, y):
        return 0 <= x < size and 0 <= y < size and dark[y][x]

    sides = [[0] * (size + 1) for _ in range(size + 1)]
    for y in range(size):
        for x in range(size):
            if not dark[y][x]:
                continue
            if not is_dark(x, y - 1):
                sides[y][x] |= 1 << 0
            if not is_dark(x + 1, y):
                sides[y][x + 1] |= 1 << 1
            if not is_dark(x, y + 1):
                sides[y + 1][x + 1] |= 1 << 2
            if not is_dark(x - 1, y):
                sides[y + 1][x] |= 1 << 3
    used = [[0] * (size + 1) for _ in range(size + 1)]
    loops = []
    for y in range(size + 1):
        for x in range(size + 1):
            for d in range(4):
                if ((sides[y][x] >> d) & 1) and not ((used[y][x] >> d) & 1):
                    loops.append(walk_loop((x, y), d, sides, used))
    return loops


def pixel_um(vertex):
    """Micrometer position of a pixel corner. A pixel is 1000 um, so the position is exact."""
    pixel = FRAME_UM // RASTER_PX
    origin = -(FRAME_UM // 2)
    return origin + vertex[0] * pixel, origin + vertex[1] * pixel


def loop_ring(loop):
    """The ring of a loop in micrometers: its corners where the direction changes, collinear points dropped."""
    count = len(loop)
    return [pixel_um(loop[k][0]) for k in range(count) if loop[k][1] != loop[k - 1][1]]


def twice_area(ring):
    """Twice the signed area of a ring, positive when counter-clockwise."""
    total = 0
    for k in range(len(ring)):
        ax, ay = ring[k]
        bx, by = ring[(k + 1) % len(ring)]
        total += ax * by - bx * ay
    return total


def sharp_corners(vertices):
    """Sharp corners of a closed pixel outline, in the order of the outline (singular.cpp collect_corners).

    A vertex is a corner when the outline turns by more than 30 degrees over CORNER_ARM pixels on each side. The
    test is exact: the turn is not sharp when dot >= 0 and 4 dot^2 >= 3 |a|^2 |b|^2. Of a run of corners within
    one arm, only the strongest is kept, and on a tie both are kept.
    """
    count = len(vertices)
    arm = CORNER_ARM
    if count < 4 * arm:
        return []
    sharp = [False] * count
    turn = [0] * count  # the strength without its class base, which every corner shares: -dot
    for i in range(count):
        px, py = vertices[i]
        bx0, by0 = vertices[(i - arm) % count]
        ax0, ay0 = vertices[(i + arm) % count]
        ax, ay = px - bx0, py - by0
        bx, by = ax0 - px, ay0 - py
        dot = ax * bx + ay * by
        squares = CORNER_COS2_NUM * (ax * ax + ay * ay) * (bx * bx + by * by)
        at_most = dot >= 0 and CORNER_COS2_DEN * dot * dot >= squares
        if not at_most:
            sharp[i] = True
            turn[i] = -dot
    corners = []
    for i in range(count):
        if not sharp[i]:
            continue
        strongest = True
        for d in range(1, arm + 1):
            for j in ((i + d) % count, (i - d) % count):
                if sharp[j] and turn[j] > turn[i]:
                    strongest = False
        if strongest:
            corners.append(vertices[i])
    return corners


def traced_corners(image):
    """Sharp corners of the outlines of the image, traced as the vector run traces its solid shapes.

    Returns the corners of the outer rings in shape order, then the corners of the holes that lie in a shape, in tracer
    order, each along its loop, as micrometer positions. A loop with fewer than 3 ring corners is no shape.
    """
    outers = []
    holes = []
    for loop in pixel_loops(gray_dark_pixels(image)):
        ring = loop_ring(loop)
        if len(ring) < 3:
            continue
        area = twice_area(ring)
        if area > 0:
            outers.append((ring, loop, area))
        elif area < 0:
            holes.append((ring, loop))
    outer_corners = []
    for _, loop, _ in outers:
        outer_corners.extend(pixel_um(v) for v in sharp_corners([v for v, _ in loop]))
    hole_corners = []
    for ring, loop in holes:
        # A point of a side of the hole lies on no other ring, so the test of the containing outer ring is exact.
        middle = (Fraction(ring[0][0] + ring[1][0], 2), Fraction(ring[0][1] + ring[1][1], 2))
        holder = None
        for index, (outer_ring, _, area) in enumerate(outers):
            if inside_cycle(middle, outer_ring) and (holder is None or area < outers[holder][2]):
                holder = index
        if holder is not None:
            hole_corners.extend(pixel_um(v) for v in sharp_corners([v for v, _ in loop]))
    return outer_corners, hole_corners


def too_near(a, b):
    """True when the points a and b are strictly nearer than the minimum distance (exact, squared)."""
    return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 < MIN_DISTANCE_UM ** 2


def dist2_to_support(p):
    """Squared distance in micrometers from p to the support outline, exact (clear_of_outer_contour)."""
    return min(dist2_point_segment(p, a, b) for a, b in cycle_sides(SUPPORT_UM))


def clear_of_support(points):
    """The points not strictly nearer than MIN_DISTANCE_UM to the support outline, in order (nails_clear_of_edge)."""
    return [p for p in points if dist2_to_support(p) >= MIN_DISTANCE_UM ** 2]


def corner_nails(image, ends):
    """Corner nails of the image in micrometers: its sharp corners that keep the minimum distance (run_motif).

    `ends` are the kept motif nails. A corner is dropped when it is strictly nearer than MIN_DISTANCE_UM to the support
    outline, to an end or to an earlier kept corner (keep_corners). The outer corners come first, then the hole corners.
    """
    outer, holes = traced_corners(image)
    kept = []
    for corner in clear_of_support(outer + holes):
        if not any(too_near(corner, other) for other in list(ends) + kept):
            kept.append(corner)
    return kept


def hatching_case(image):
    """Nails and strings of the hatching pattern (R-03, R-04, R-05): the admissible hatching strings and the outline.

    The corner nails are layout nails: they block the hatching strings and join the outline, but no hatching part
    takes them. A hatching end off the support edge drops its part, as run_motif does.
    """
    theta = math.radians(HATCH_ANGLE_DEG)
    direction = (math.cos(theta), math.sin(theta))
    normal = (-math.sin(theta), math.cos(theta))
    center = bounding_center(image)
    min_x, min_y, max_x, max_y = bounding_box([p for cycle in image["outer"] for p in cycle])
    corners = [(min_x, min_y), (max_x, min_y), (max_x, max_y), (min_x, max_y)]
    projections = [(x - center[0]) * normal[0] + (y - center[1]) * normal[1] for x, y in corners]
    width = max(projections) - min(projections)
    count = int(math.floor(width / HATCH_STEP_UM))
    pairs = []
    for k in range(count):
        offset = (k - (count - 1) / 2) * HATCH_STEP_UM
        pairs.extend(hatching_intervals(image, center, direction, normal, offset))
    placed = clear_of_support(sorted({p for pair in pairs for p in pair}))
    clear = set(placed)
    pairs = [pair for pair in pairs if pair[0] in clear and pair[1] in clear]
    nails = sorted(placed + corner_nails(image, placed))
    strings = admissible_strings(pairs, image, nails) + outline_sides(image, nails)
    return nails, strings


def lattice_nodes(shape, center):
    """Nodes of a polygonal lattice centered on the given point, in whole micrometers (honeycomb: hexagon corners)."""
    cx, cy = center
    nodes = set()
    if shape == "honeycomb":
        s = LATTICE_CELL_UM
        step_u = (1.5 * s, math.sqrt(3) / 2 * s)
        step_v = (0.0, math.sqrt(3) * s)
        corners = [(s * math.cos(math.radians(60 * k)), s * math.sin(math.radians(60 * k))) for k in range(6)]
        for i in range(-LATTICE_RANGE, LATTICE_RANGE + 1):
            for j in range(-LATTICE_RANGE, LATTICE_RANGE + 1):
                hx = i * step_u[0] + j * step_v[0]
                hy = i * step_u[1] + j * step_v[1]
                nodes.update((round_um(cx + hx + dx), round_um(cy + hy + dy)) for dx, dy in corners)
        return nodes
    s = float(LATTICE_CELL_UM)
    if shape == "squares":
        a, b = (s, 0.0), (0.0, s)
    elif shape == "diamonds":
        r = s / math.sqrt(2)
        a, b = (r, r), (-r, r)
    else:
        raise VectorError("unknown polygonal shape %s" % shape)
    for i in range(-LATTICE_RANGE, LATTICE_RANGE + 1):
        for j in range(-LATTICE_RANGE, LATTICE_RANGE + 1):
            nodes.add((round_um(cx + i * a[0] + j * b[0]), round_um(cy + i * a[1] + j * b[1])))
    return nodes


def lattice_pairs(nails):
    """Pairs of nails one lattice cell apart, to within LATTICE_TOLERANCE_UM (plan_polygonal of the run).

    The run takes its lattice from every layout nail, so a corner nail one cell from a motif nail makes an edge too.
    The test is exact on the squared distances.
    """
    low = (LATTICE_CELL_UM - LATTICE_TOLERANCE_UM) ** 2
    high = (LATTICE_CELL_UM + LATTICE_TOLERANCE_UM) ** 2
    pairs = []
    for a, b in itertools.combinations(sorted(nails), 2):
        if low <= (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 <= high:
            pairs.append((a, b))
    return pairs


def lattice_case(image, shape):
    """Nails and admissible strings of a polygonal pattern (R-07, FR-006), with the corner nails of the layout.

    The motif nails are the ends of the admissible edges that lie clear of the support edge. The corner nails are
    added to them, then the edges are tested again with the layout nails as the blocking nails.
    """
    nodes = lattice_nodes(shape, bounding_center(image))
    inside = sorted(p for p in nodes if in_shape(p, image))
    blocking = clear_of_support(inside)
    ends = sorted({p for pair in admissible_strings(lattice_pairs(inside), image, blocking) for p in pair})
    placed = clear_of_support(ends)
    nails = sorted(placed + corner_nails(image, placed))
    return nails, admissible_strings(lattice_pairs(nails), image, nails)


def eulerian_case(image):
    """Nails and strings of the Eulerian path: the sides of the outline cycles (R-08, R-10, FR-007, FR-019 b).

    All the outline nails are the layout and are listed. A nail strictly nearer than MIN_DISTANCE_UM to the support
    outline is refused, and its cycle is cut there (plan_eulerian). A side with a refused end is no string. A cycle
    of fewer than 3 nails has no side (outline_chains_route).
    """
    cycles = outline_nails(image, CONTOUR_SPACING_UM)
    placed = [p for cycle in cycles for p in cycle]
    if len(set(placed)) != len(placed):
        raise VectorError("two outline nails share one position")
    clear = set(clear_of_support(placed))
    candidates = [pair for cycle in cycles if len(cycle) >= 3 for pair in cycle_sides(cycle)]
    strings = [(a, b) for a, b in candidates if a in clear and b in clear]
    if len(admissible_strings(strings, image, placed)) != len(strings):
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
     lambda image: lattice_case(image, "squares")),
    ("polygonal_diamonds", "polygonal_patterns", "motif",
     {"shape": "diamonds", "cell_size_mm": LATTICE_CELL_UM // 1000},
     lambda image: lattice_case(image, "diamonds")),
    ("polygonal_honeycomb", "polygonal_patterns", "motif",
     {"shape": "honeycomb", "cell_size_mm": LATTICE_CELL_UM // 1000},
     lambda image: lattice_case(image, "honeycomb")),
    ("eulerian_path", "eulerian_path", "contour", {},
     eulerian_case),
]


def image_document(image):
    """The outline of an image in micrometers, with its bounding box."""
    min_x, min_y, max_x, max_y = bounding_box([p for cycle in image["outer"] for p in cycle])
    return {
        "outer": [[list(p) for p in cycle] for cycle in image["outer"]],
        "holes": [[list(p) for p in cycle] for cycle in image["holes"]],
        "bounding_box_um": [min_x, min_y, max_x, max_y],
    }


def build_document():
    """The whole vector file as a dictionary."""
    cases = []
    for image_name, image in IMAGES.items():
        for slug, token, layout, parameters, builder in PATTERNS:
            nails, strings = builder(image)
            ordered, index_pairs = index_case(nails, strings)
            case = {
                "id": "%s-%s" % (slug, image_name),
                "image": image_name,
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
            "units": "integer micrometers. The parameters are millimeters, as the project stores them",
            "frame": "the image coordinates are the layout frame in micrometers",
            "nails": "index is the position in the list, which is sorted by (x_um, y_um)",
            "strings": "unordered pairs of nail indices, each pair sorted, the list sorted",
            "admissibility": "spec 010 FR-002 and FR-003 with spec 006 FR-002: distinct nails, center distance at "
                             "least min_distance_um, segment inside the shape or on its outline (tolerance_um), "
                             "no other nail within nail radius + string radius + blocking_margin_um of at least one "
                             "tangent segment of the end nails, one per pair of winding directions. "
                             "A motif nail strictly nearer than min_distance_um to the support outline (the unclipped "
                             "100 mm frame) is dropped first, with the strings that end on it",
            "hatching": "lines at angle_deg from the horizontal axis, offsets from the center of the outer "
                        "bounding box, N = floor(W / step), one string per inside interval of the even-odd rule. "
                        "The strings also hold the outline sides: one string per consecutive pair of the hatching "
                        "and corner nails along each outline cycle (outer first, then holes), the last with the "
                        "first, not tested for admissibility. A string that is both is listed once",
            "corner_nails": "the sharp corners of the outlines of the image, traced from its 100 px gray raster "
                            "(threshold 128, arm 4 px, 30 degrees), outer corners first, then hole corners, each "
                            "along its loop. A corner is a nail unless it is strictly nearer than min_distance_um to "
                            "the support outline, to a motif nail or to an earlier kept corner. Corner nails block "
                            "the strings, are outline nodes and take no hatching part",
            "triangulation": "outline nails along each cycle with every corner, each side cut into floor(L / "
                             "spacing_mm) equal parts (at least one), plus interior nails on a grid of the same "
                             "spacing, jittered by a fixed integer sequence, plus the corner nails. Strings are the "
                             "Delaunay edges that pass the admissibility rule",
            "polygonal_patterns": "lattice centered on the center of the outer bounding box. Strings are the "
                                  "admissible pairs of nails one cell apart, to within 3 um. Nails are the ends of "
                                  "the kept edges and the corner nails, and the corner nails block the edges",
            "eulerian_path": "contour layout with outline nails, every corner included, each side cut into equal "
                             "parts of at least 5 mm. The file lists every layout nail. A nail strictly nearer than "
                             "min_distance_um to the support outline is refused: it cuts its cycle, and the sides "
                             "that end on it are not strings. "
                             "Strings are the sides of the cycles of 3 nails or more with both ends kept, one per "
                             "pair of consecutive nails",
        },
        "parameters": {
            "min_distance_um": MIN_DISTANCE_UM,
            "string_diameter_um": STRING_DIAMETER_UM,
            "nail_diameter_um": NAIL_DIAMETER_UM,
            "tolerance_um": TOLERANCE_UM,
            "blocking_margin_um": MARGIN_UM,
        },
        "images": {name: image_document(image) for name, image in IMAGES.items()},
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
