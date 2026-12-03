#!/usr/bin/env python3
"""Independent reference generator of the path computation vectors (spec 006, FR-014).

Usage:
  python tools/gen_path_vectors.py           write core/tests/vectors-006.json
  python tools/gen_path_vectors.py --check   exit 1 when the committed file differs from what would be written

Python 3.8+, standard library only. No clock, no random source: every input is a literal of this file.
Exit status: 0 on success, 1 for --check when the file differs, 2 when a case breaks a rule or is undecidable.

This is a second implementation of research D1 to D7 (docs/implementation/specs/006-path-computation/research.md) and of the
stop conditions of data-model.md, written apart from the C++ backend. The Catch2 tests compare the backend with
the vectors exactly. Rules implemented:

  D1  Iterative greedy line search on the integer layer model of ADR 0039 (core/src/path/fixed_math.cpp, canvas.cpp,
      greedy.cpp). The target of a pixel is its Q8 string-layer count r (luma_layers_q8, see the helpers below). A
      segment lays one layer (kLayer = 256 in Q8) on each covered mask pixel: the gain is dE = sum over the covered
      mask pixels of kLayer (2 r - kLayer), the decrease of the sum of squared residuals. The best candidate is
      accepted when dE > 0; then r <- r - kLayer on each covered pixel.
      Error: T = exp(-c k / 256) in Q32, with k the layers placed (target minus residual, clamped to [0, max]) and
      c = -ln(1 - a) in Q32, a the transparency clamped to [0.001, 0.999]. The error is the Q32 percent of the mean
      over the mask of |T_target - T_reached| (100 times the mean, rounded to the nearest unit), updated by adding the
      new gap and removing the old one for each covered pixel. The threshold is converted once to Q32 percent.
  D2  Canvas: pixel pitch = string diameter e (resolution standard, k = 1); N = W / pitch per axis, the grid starts
      at the minimum corner of the bounding box (the frame origin is the box centre, Y up, spec 002 FR-015).
      Target: RGBA8 raster, row 0 at the top of the box. Luma L = (2126 R + 7152 G + 722 B + 5000) // 10000, the
      grayscale weights of the image operations (the same rule as canvas.cpp luma_of). Box filter:
      integer block mean (rounded half up) of an integer multiple of the canvas. Layer count of a pixel: the table of
      luma_layers_q8 at the box mean, with the solid rule off (as test_greedy_vectors.cpp reads it). The page contrast
      is not applied to the target (ADR 0039, job.cpp). Mask: pixel centre inside the outline and outside every
      exclusion; a centre on a polygon edge is refused (the vectors avoid it).
  D3  Positions in integer micrometres (rounded half away from zero). Segment endpoints are the tangent points
      rounded to micrometres. Tangent normals and lengths are computed in double; they are rounded before any
      comparison. Coverage, nail blocking and the minimum step use integer arithmetic on doubled coordinates.
  D4  The segment joins the tangent points. A pixel is covered when its centre lies within e/2 of the segment
      (exact integer test). Each covered mask pixel takes one layer (kLayer = 256 in Q8).
  D5  Greedy state (nail, rotation), rotation CW or CCW; CW is the clockwise direction seen with Y up (decreasing
      angle). For a pair of nails and a pair of rotations there is one tangent: same rotation external, different
      rotations internal (spec 006 D5, requirements 6.2). The effective radius is (nail diameter + e) / 2. The string
      used by a candidate is the tangent length plus the arc around the current nail from the arrival point to the
      departure point in the current rotation. The start is the first nail (or request.start_nail) with rotation
      CW; the arc at the start nail is zero (no arrival point).
  D6  Static admissibility of a directed candidate: centre distance at least the minimum step (integer test);
      the tangent exists (external: distance > |r_i - r_j|; internal: distance > r_i + r_j); the tangent segment
      widened by e/2 + 1 um (butt ends) lies inside the outline and meets no exclusion; no other nail, of any kind,
      lies within its widening (distance from its centre to the segment < nail radius + e/2 + 1 um). The region
      test is evaluated at the widening +/- 0.75 um and must not change (the backend rounds the corners of the
      rectangle); the nail and coverage tests are exact integer tests on the rounded endpoints.
  D7  Exact argmax by full scan over the admissible candidates from the current state with dE > 0 that fit the
      remaining string budget. Ties: larger dE, then smaller nail index in layout order, then CW before CCW.
  Stop conditions (data-model.md, checked in this order before the first line and after each accepted line):
      1. lines >= line_count                       -> line_limit
      2. length >= cap (max_length_m, and the spool's available length when given) -> length_limit
      3. error percent < error_threshold_pct        -> error_threshold
      4. no admissible candidate with dE > 0        -> no_improvement
      5. no candidate with dE > 0 fits the budget   -> length_limit
  Lines are the segment records; the sequence is left open at the last nail (no closing arc).

Conventions chosen here where the research leaves the value open (also written in the JSON "conventions"):
  - the support is dark when the background luma is below 128 (informative only: the layer model does not invert
    the target any more);
  - the arc at the start nail is zero;
  - the raster must be an integer multiple (1 or 2) of the canvas, and the bounding box an integer number of
    pixels (the vectors only; the rule itself allows the ceiling).

Field renames of this generator (ADR 0039: the Q16 darkness model became the integer layer model; the owner
regenerates the vector file). Each renamed or changed field is listed here:
  alpha_q16              -> transparency_q32     the transparency a in Q32, clamped to [0.001, 0.999] (was Q16)
  target_sum_q16         -> target_layers_sum_q8 the sum over the mask of the target layer counts, Q8
  initial_error_q32      kept name; now the Q32 percent of the error with no layer placed (was the Q32 sum of
                         squared residuals)
  final_error_q32        kept name; now the Q32 percent of the final error (was the Q32 sum of squared residuals)
  error_q32_after_line   kept name; now the Q32 percent after each line (was the Q32 sums of squared residuals)
  final_error_percent    removed: the float percent of the former model; final_error_q32 holds the Q32 percent
The other fields keep their names and their meaning. The request contrast is kept as data, not applied.
"""

import argparse
import json
import math
import sys
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "core" / "tests" / "vectors-006.json"

CW, CCW = -1, 1             # rotation as the sign of the angle change (Y up: CW decreases the angle)
ROTATIONS = (CW, CCW)
ROTATION_NAME = {CW: "CW", CCW: "CCW"}
MARGIN_UM = 1               # widening margin of D3 and D6, micrometres
CANVAS_RANGE = (32, 128)    # pixels per side, for the vectors
SUPPORT_LUMA_SPLIT = 128    # background luma below this value: dark support
TWO_PI = 2.0 * math.pi


class VectorError(Exception):
    """A case that breaks a rule, or that the rules cannot decide reliably."""


# ---------------------------------------------------------------------------------------------------------------
# Integer and rounding helpers
# ---------------------------------------------------------------------------------------------------------------

def div_round(num, den):
    """num / den rounded half away from zero (integers, den > 0)."""
    if num >= 0:
        return (2 * num + den) // (2 * den)
    return -((-2 * num + den) // (2 * den))


def round_um(value):
    """A double, in micrometres, rounded half away from zero to an integer."""
    magnitude = int(math.floor(abs(value) + 0.5))
    return magnitude if value >= 0 else -magnitude


def to_um(mm):
    """A millimetre value of the case data (an exact decimal) as integer micrometres."""
    scaled = Fraction(repr(mm)) * 1000
    return div_round(scaled.numerator, scaled.denominator)


def luma(rgb):
    # The editor grayscale of image_ops (core/src/image_ops/image_ops.cpp, luma), the same rule as
    # core/src/path/canvas.cpp luma_of: integer weights summing to 10000, rounded half up.
    red, green, blue = rgb
    return (2126 * red + 7152 * green + 722 * blue + 5000) // 10000


def hex_rgb(text):
    return tuple(int(text[k:k + 2], 16) for k in (1, 3, 5))


# ---------------------------------------------------------------------------------------------------------------
# Fixed-point layer model (ADR 0039): a port in Python integers of core/src/path/fixed_math.cpp, canvas.cpp and
# greedy.cpp. The term counts, the constants, the rounding and the clamps are those of the C++ code. Q32: 1.0 is
# 2^32; Q8: one string layer is 256 units.
# ---------------------------------------------------------------------------------------------------------------

ONE_Q32 = 1 << 32
LN2_Q32 = 2977044472                    # 2^32 ln 2 rounded (fixed_math.cpp kLn2Q32)
LN_SERIES_TERMS = 10                    # the odd powers z^1 to z^19 of the atanh series (kLnSeriesTerms)
EXP_TAYLOR_TERMS = 12                   # the Horner steps of exp(-r), the terms r^0 to r^12 (kExpTaylorTerms)
LAYER_Q8 = 256                          # one string layer in Q8 (greedy.cpp kLayer)
SOLID_WHITE = 250                       # from this luma a clean white of a solid shape takes no layer (kSolidWhite)
MIN_TRANSPARENCY = Fraction(0.001)      # the double constants of canvas.cpp, read exactly
MAX_TRANSPARENCY = Fraction(0.999)
MIN_LAYER_Q32 = 4294967                 # round(0.001 2^32), canvas.cpp kMinLayerQ32
MAX_LAYER_Q32 = 4290672329              # round(0.999 2^32), canvas.cpp kMaxLayerQ32
PERCENT_SATURATION = 10 ** 9            # greedy.cpp percent_to_q32 saturates from 1e9 percent


def round_div_up(num, den):
    """num / den for den > 0 and num >= 0, halves up: the div_round of fixed_math.cpp."""
    return (num + den // 2) // den


def mul_q32(a, b):
    """Product of two Q32 values, rounded to the nearest unit (fixed_math.cpp mul_q32). Both are below 2^33."""
    ah, al = a >> 32, a & (ONE_Q32 - 1)
    bh, bl = b >> 32, b & (ONE_Q32 - 1)
    cross = ah * bl + al * bh
    low = al * bl + ONE_Q32 // 2
    return ((ah * bh) << 32) + cross + (low >> 32)


def ln_q32(x):
    """Natural logarithm of x (Q32), in Q32 (fixed_math.cpp ln_q32). A zero is read as 2^-32."""
    if x == 0:
        x = 1
    m, e = x, 0
    while m < ONE_Q32:
        m <<= 1
        e += 1
    num = m - ONE_Q32
    den = m + ONE_Q32
    shifted = num << 32
    z = shifted // den
    if (shifted % den) * 2 >= den:
        z += 1
    z2 = mul_q32(z, z)
    power = z
    series = z
    for k in range(1, LN_SERIES_TERMS):
        power = mul_q32(power, z2)
        series += round_div_up(power, 2 * k + 1)
    return 2 * series - e * LN2_Q32


def exp_neg_q32(y):
    """exp(-y) in Q32, for y in Q32 and y >= 0 (fixed_math.cpp exp_neg_q32). Zero from n = 64 in y = n ln 2 + r."""
    n = y // LN2_Q32
    if n >= 64:
        return 0
    r = y - n * LN2_Q32
    q = ONE_Q32
    for k in range(EXP_TAYLOR_TERMS, 0, -1):
        q = ONE_Q32 - round_div_up(mul_q32(r, q), k)
    return q >> n


def transparency_q32(alpha):
    """The transparency of one layer in Q32 (canvas.cpp layer_transparency_q32): alpha, read as a double, clamped to
    [0.001, 0.999] and multiplied by 2^32, rounded half up. Fraction(alpha) is the exact value of the double."""
    value = min(max(Fraction(alpha), MIN_TRANSPARENCY), MAX_TRANSPARENCY)
    return round_div_up(2 * value.numerator * ONE_Q32, 2 * value.denominator)


def layer_coefficient_q32(a_q32):
    """c = -ln(1 - a) in Q32 (canvas.cpp layer_coefficient_q32), a kept in [0.001, 0.999] in Q32."""
    a = min(max(a_q32, MIN_LAYER_Q32), MAX_LAYER_Q32)
    return -ln_q32(ONE_Q32 - a)


def layers_of_luma(adjusted, c):
    """The Q8 layer count of the adjusted luma (clamped to [1, 255]) for the coefficient c (canvas.cpp layers_of_luma):
    k = round(256 N / c), N = -ln(L / 255) in Q32, with L / 255 rounded to Q32 first."""
    value = min(255, max(1, adjusted))
    x = round_div_up(2 * value * ONE_Q32, 510)
    n = max(0, -ln_q32(x))
    return round_div_up(LAYER_Q8 * n, c)


def luma_layers_table(alpha, solid):
    """The Q8 layer counts of the 256 lumas for the transparency alpha (canvas.cpp luma_layers_q8). A clean white
    (L >= 250) of a solid shape takes no layer; the photograph rule gives the others."""
    c = layer_coefficient_q32(transparency_q32(alpha))
    return [0 if solid and value >= SOLID_WHITE else layers_of_luma(value, c) for value in range(256)]


def percent_q32(total, count):
    """100 times total / count in Q32 percent, rounded to the nearest unit (greedy.cpp percent_q32), count >= 1."""
    q, r = divmod(total, count)
    return 100 * q + (100 * r + count // 2) // count


def percent_to_q32(percent):
    """A threshold in percent as Q32 percent, rounded half up; zero when not positive (greedy.cpp percent_to_q32).
    Fraction(percent) is the exact value of the double of the case, so the conversion is exact."""
    value = Fraction(percent)
    if value <= 0:
        return 0
    if value >= PERCENT_SATURATION:
        return PERCENT_SATURATION * ONE_Q32
    return round_div_up(2 * value.numerator * ONE_Q32, 2 * value.denominator)


# ---------------------------------------------------------------------------------------------------------------
# Polygons and segments (integer, doubled coordinates where the midpoint or the pixel centre is needed)
# ---------------------------------------------------------------------------------------------------------------

def doubled(points):
    return [(2 * x, 2 * y) for x, y in points]


def inside(point2, polygon2):
    """Even-odd test of a doubled integer point against a doubled polygon. Raises on an edge."""
    px, py = point2
    result = False
    for k in range(len(polygon2)):
        x1, y1 = polygon2[k - 1]
        x2, y2 = polygon2[k]
        cross = (x2 - x1) * (py - y1) - (y2 - y1) * (px - x1)
        if cross == 0 and min(x1, x2) <= px <= max(x1, x2) and min(y1, y2) <= py <= max(y1, y2):
            raise VectorError("a point lies on a polygon edge: move the vector case")
        if (y1 > py) != (y2 > py):
            lhs = (px - x1) * (y2 - y1)
            rhs = (py - y1) * (x2 - x1)
            if (rhs > lhs) == (y2 > y1):
                result = not result
    return result


def seg_dist2(point, a, b):
    """Squared distance from integer point to the segment ab (integers), exact, as num / den with den > 0."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    px, py = point[0] - a[0], point[1] - a[1]
    dot = px * dx + py * dy
    length2 = dx * dx + dy * dy
    if dot <= 0:
        return px * px + py * py, 1
    if dot >= length2:
        qx, qy = point[0] - b[0], point[1] - b[1]
        return qx * qx + qy * qy, 1
    cross = px * dy - py * dx
    return cross * cross, length2


def _orient(a, b, c):
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def _on_segment(a, b, c):
    return min(a[0], b[0]) <= c[0] <= max(a[0], b[0]) and min(a[1], b[1]) <= c[1] <= max(a[1], b[1])


def _segments_meet(p1, p2, q1, q2):
    """Closed segments p1p2 and q1q2 share a point (touching counts)."""
    d1, d2 = _orient(q1, q2, p1), _orient(q1, q2, p2)
    d3, d4 = _orient(p1, p2, q1), _orient(p1, p2, q2)
    if ((d1 > 0 > d2) or (d1 < 0 < d2)) and ((d3 > 0 > d4) or (d3 < 0 < d4)):
        return True
    return ((d1 == 0 and _on_segment(q1, q2, p1)) or (d2 == 0 and _on_segment(q1, q2, p2))
            or (d3 == 0 and _on_segment(p1, p2, q1)) or (d4 == 0 and _on_segment(p1, p2, q2)))


def _rectangle(a, b, half):
    """Corners of the butt-ended rectangle of half-width half around the segment ab, in order."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    length = math.hypot(dx, dy)
    nx, ny = -dy / length * half, dx / length * half
    return [(a[0] + nx, a[1] + ny), (b[0] + nx, b[1] + ny), (b[0] - nx, b[1] - ny), (a[0] - nx, a[1] - ny)]


def _in_rectangle(point, corners):
    signs = [_orient(corners[k], corners[(k + 1) % 4], point) for k in range(4)]
    return all(s >= 0 for s in signs) or all(s <= 0 for s in signs)


def _meets_rectangle(p1, p2, corners):
    if _in_rectangle(p1, corners) or _in_rectangle(p2, corners):
        return True
    return any(_segments_meet(p1, p2, corners[k], corners[(k + 1) % 4]) for k in range(4))


class Frame:
    """The support: outline and exclusions in integer micrometres, and their doubled copies."""

    def __init__(self, outline, exclusions):
        self.outline = outline
        self.exclusions = exclusions
        self.outline2 = doubled(outline)
        self.exclusions2 = [doubled(poly) for poly in exclusions]


def widened_free(a, b, half, frame):
    """D6 decision for the rectangle of half-width half around ab: True when it lies inside the outline and
    meets no exclusion. Once no boundary meets the rectangle, its midpoint decides the side."""
    corners = _rectangle(a, b, half)
    for poly in [frame.outline] + frame.exclusions:
        for k in range(len(poly)):
            if _meets_rectangle(poly[k - 1], poly[k], corners):
                return False
    mid2 = (a[0] + b[0], a[1] + b[1])     # doubled midpoint, an integer
    if not inside(mid2, frame.outline2):
        return False
    return not any(inside(mid2, poly2) for poly2 in frame.exclusions2)


def robust(decision_at, where):
    """Evaluates a decision at the threshold and at +/- 0.75 um; the rounding of the backend (Clipper2 corners,
    integer micrometres) must not change it."""
    values = {decision_at(delta) for delta in (-0.75, 0.0, 0.75)}
    if len(values) > 1:
        raise VectorError("a region decision changes within 0.75 um of its threshold (%s): move the vector case"
                          % where)
    return values.pop()


# ---------------------------------------------------------------------------------------------------------------
# Tangents (double, D3 and D5)
# ---------------------------------------------------------------------------------------------------------------

def tangent(ci, ri, cj, rj, rho_i, rho_j):
    """Tangent of the directed pair (i with rotation rho_i, then j with rho_j). Returns the unit normals of the
    tangent points at i and at j, and the tangent length. The tangent line has normal m, with the string moving
    along rho * perp(m) at each nail (perp(m) = (-m_y, m_x))."""
    dx, dy = cj[0] - ci[0], cj[1] - ci[1]
    dist = math.hypot(dx, dy)
    ux, uy = dx / dist, dy / dist
    vx, vy = -uy, ux                       # unit normal of the centre line
    external = rho_i == rho_j
    span = (ri - rj) if external else (ri + rj)
    a = span / dist
    b = -rho_i * math.sqrt(max(0.0, 1.0 - a * a))
    mx, my = a * ux + b * vx, a * uy + b * vy
    sign = 1.0 if external else -1.0
    length = math.sqrt(max(0.0, dist * dist - span * span))
    return (mx, my), (sign * mx, sign * my), length


def check_tangent(ci, ri, cj, rj, rho_i, rho_j, mi, mj, length):
    """Self-check of the tangent: the points lie on the circles, the segment has the tangent length, and the
    string moves in the rotation direction at both nails."""
    ti = (ci[0] + ri * mi[0], ci[1] + ri * mi[1])
    tj = (cj[0] + rj * mj[0], cj[1] + rj * mj[1])
    dx, dy = tj[0] - ti[0], tj[1] - ti[1]
    size = math.hypot(dx, dy)
    if abs(size - length) > 1e-6 * max(1.0, size):
        raise VectorError("tangent length does not match the geometry")
    tx, ty = dx / size, dy / size
    for rho, m in ((rho_i, mi), (rho_j, mj)):
        vx, vy = rho * -m[1], rho * m[0]
        if abs(vx - tx) > 1e-9 or abs(vy - ty) > 1e-9:
            raise VectorError("the string does not move in the rotation direction at a tangent point")
    if abs(math.hypot(mi[0], mi[1]) - 1.0) > 1e-12 or abs(math.hypot(mj[0], mj[1]) - 1.0) > 1e-12:
        raise VectorError("tangent normals are not unit vectors")


def arc_um(rot, theta_in, theta_out, radius):
    """Arc around a nail from the arrival angle to the departure angle, in the rotation direction (D5)."""
    if theta_in is None:
        return 0.0
    sweep = (rot * (theta_out - theta_in)) % TWO_PI
    if sweep > TWO_PI - 1e-9:
        sweep = 0.0
    return sweep * radius


# ---------------------------------------------------------------------------------------------------------------
# Target raster (case data: an RGB pattern, generated here, the same on every platform)
# ---------------------------------------------------------------------------------------------------------------

def raster_rgb(pattern, width, height):
    """Rows of RGB tuples, row 0 at the top."""
    kind = pattern["kind"]
    rows = []
    for y in range(height):
        row = []
        for x in range(width):
            if kind == "disc":
                dx2 = 2 * x + 1 - 2 * pattern["cx"]
                dy2 = 2 * y + 1 - 2 * pattern["cy"]
                hit = dx2 * dx2 + dy2 * dy2 <= 4 * pattern["r"] * pattern["r"]
                rgb = pattern["inside"] if hit else pattern["outside"]
            elif kind == "ramp":
                if pattern["axis"] == "x":
                    value = x * 255 // (width - 1)
                else:
                    value = y * 255 // (height - 1)
                rgb = (value, value, value)
            elif kind == "bars":
                block = pattern["block"]
                rgb = pattern["first"] if (x // block + y // block) % 2 == 0 else pattern["second"]
            else:
                raise VectorError("unknown pattern %r" % kind)
            row.append(tuple(rgb))
        rows.append(row)
    return rows


# ---------------------------------------------------------------------------------------------------------------
# One case: canvas, mask, residual, static admissibility, greedy selection
# ---------------------------------------------------------------------------------------------------------------

def compute_case(case):
    cid = case["id"]
    e = to_um(case["string_mm"])
    pitch = e                                            # standard resolution: one pixel per string (D2, k = 1)
    outline = [(to_um(x), to_um(y)) for x, y in case["outline_mm"]]
    exclusions = [[(to_um(x), to_um(y)) for x, y in poly] for poly in case.get("exclusions_mm", [])]
    frame = Frame(outline, exclusions)
    xs = [q[0] for q in outline]
    ys = [q[1] for q in outline]
    xmin, xmax, ymin, ymax = min(xs), max(xs), min(ys), max(ys)
    if xmin + xmax != 0 or ymin + ymax != 0:
        raise VectorError("%s: the bounding box must be centred on the frame origin" % cid)
    width, height = xmax - xmin, ymax - ymin
    if width % pitch or height % pitch:
        raise VectorError("%s: the bounding box must be an integer number of pixels" % cid)
    nx, ny = width // pitch, height // pitch
    for n in (nx, ny):
        if not CANVAS_RANGE[0] <= n <= CANVAS_RANGE[1]:
            raise VectorError("%s: canvas %d px outside 32 to 128" % (cid, n))
    background = hex_rgb(case["background"])
    dark = luma(background) < SUPPORT_LUMA_SPLIT

    # Nails: (x, y, diameter, kind), id = position in the layout.
    nails = []
    for k, (x, y, diameter, kind) in enumerate(case["nails"]):
        centre = (to_um(x), to_um(y))
        if not inside((2 * centre[0], 2 * centre[1]), frame.outline2) or \
                any(inside((2 * centre[0], 2 * centre[1]), q) for q in frame.exclusions2):
            raise VectorError("%s: nail %d is not on the support" % (cid, k))
        nails.append({"x": centre[0], "y": centre[1], "d": to_um(diameter), "kind": kind})
    if len({(n["x"], n["y"]) for n in nails}) != len(nails) or len(nails) < 2:
        raise VectorError("%s: nails must be distinct and at least two" % cid)
    min_um = to_um(case["min_distance_mm"])
    count = len(nails)

    # Mask (D2): pixel centres, doubled integers.
    mask = [False] * (nx * ny)
    for iy in range(ny):
        cy2 = 2 * ymin + (2 * iy + 1) * pitch
        for ix in range(nx):
            c2 = (2 * xmin + (2 * ix + 1) * pitch, cy2)
            if inside(c2, frame.outline2) and not any(inside(c2, q) for q in frame.exclusions2):
                mask[iy * nx + ix] = True
    mask_pixels = sum(mask)

    # Target (D2, ADR 0039): raster, luma, integer box filter, then the Q8 layer count of the box mean (the table of
    # luma_layers_q8 for the transparency; the solid rule is off, as test_greedy_vectors.cpp reads it).
    factor = case["raster"]
    if factor not in (1, 2):
        raise VectorError("%s: raster factor must be 1 or 2" % cid)
    lum = [[luma(rgb) for rgb in row] for row in raster_rgb(case["pattern"], factor * nx, factor * ny)]
    table = luma_layers_table(case["transparency"], solid=False)
    residual = [0] * (nx * ny)
    block = factor * factor
    for iy in range(ny):
        top = factor * (ny - 1 - iy)                      # canvas row iy (Y up) is a raster block from the top
        for ix in range(nx):
            total = 0
            for dy in range(factor):
                row = lum[top + dy]
                for dx in range(factor):
                    total += row[factor * ix + dx]
            value = (total + block // 2) // block          # box filter, rounded half up
            residual[iy * nx + ix] = table[value]
    target = list(residual)                                # the target layers of each pixel (greedy.cpp target_)
    target_sum = sum(residual[k] for k in range(nx * ny) if mask[k])

    # Request (D1, D5, stop conditions) and the layer model of the transparency (ADR 0039).
    alpha = Fraction(repr(case["transparency"]))
    if not 0 < alpha <= 1:
        raise VectorError("%s: transparency out of range" % cid)
    a_q32 = transparency_q32(case["transparency"])
    coefficient = layer_coefficient_q32(a_q32)
    max_layers = layers_of_luma(1, coefficient)
    threshold_q32 = percent_to_q32(case["error_threshold_pct"])
    max_length = Fraction(repr(case["max_length_m"]))
    cap_um = div_round(max_length.numerator * 10 ** 6, max_length.denominator)
    if case.get("available_mm") is not None:                  # the spool's available_length_mm (data-model)
        cap_um = min(cap_um, to_um(case["available_mm"]))
    line_count = case["line_count"]
    start = case.get("start_nail")
    start = 0 if start is None else start
    if not 0 <= start < count:
        raise VectorError("%s: start nail not in the layout" % cid)

    # Static admissibility (D6), directed candidates from (i, rotation i) to (j, rotation j).
    radius2 = [n["d"] + e for n in nails]                  # doubled effective radius: d + e
    static = {}
    for i in range(count):
        for j in range(count):
            if i == j:
                continue
            ni, nj = nails[i], nails[j]
            dx, dy = nj["x"] - ni["x"], nj["y"] - ni["y"]
            dist2 = dx * dx + dy * dy
            if dist2 < min_um * min_um:
                continue
            for rho_i in ROTATIONS:
                for rho_j in ROTATIONS:
                    external = rho_i == rho_j
                    gap = radius2[i] - radius2[j] if external else radius2[i] + radius2[j]
                    if 4 * dist2 <= gap * gap:              # the tangent does not exist
                        continue
                    ri, rj = radius2[i] / 2.0, radius2[j] / 2.0
                    ci, cj = (ni["x"], ni["y"]), (nj["x"], nj["y"])
                    mi, mj, tlen = tangent(ci, ri, cj, rj, rho_i, rho_j)
                    check_tangent(ci, ri, cj, rj, rho_i, rho_j, mi, mj, tlen)
                    a = (round_um(ci[0] + ri * mi[0]), round_um(ci[1] + ri * mi[1]))
                    b = (round_um(cj[0] + rj * mj[0]), round_um(cj[1] + rj * mj[1]))
                    if a == b:
                        raise VectorError("%s: degenerate tangent" % cid)
                    half = e / 2.0 + MARGIN_UM
                    if not robust(lambda delta: widened_free(a, b, half + delta, frame), "%s %s-%s" % (cid, a, b)):
                        continue
                    if any(blocked_by_nail(a, b, nails[k], e) for k in range(count) if k not in (i, j)):
                        continue
                    static.setdefault((i, rho_i), []).append({
                        "j": j, "rot_j": rho_j, "a": a, "b": b, "tlen": tlen, "radius": ri,
                        "theta_out": math.atan2(mi[1], mi[0]), "theta_in": math.atan2(mj[1], mj[0]),
                    })

    coverage_cache = {}

    def coverage(a, b):
        key = (a, b) if a <= b else (b, a)
        if key in coverage_cache:
            return coverage_cache[key]
        a2, b2 = (2 * a[0], 2 * a[1]), (2 * b[0], 2 * b[1])
        ix0 = max(0, (2 * min(a[0], b[0]) - e - 2 * xmin) // (2 * pitch) - 1)
        ix1 = min(nx - 1, (2 * max(a[0], b[0]) + e - 2 * xmin) // (2 * pitch) + 1)
        iy0 = max(0, (2 * min(a[1], b[1]) - e - 2 * ymin) // (2 * pitch) - 1)
        iy1 = min(ny - 1, (2 * max(a[1], b[1]) + e - 2 * ymin) // (2 * pitch) + 1)
        covered = []
        for iy in range(iy0, iy1 + 1):
            cy2 = 2 * ymin + (2 * iy + 1) * pitch
            for ix in range(ix0, ix1 + 1):
                c2 = (2 * xmin + (2 * ix + 1) * pitch, cy2)
                num, den = seg_dist2(c2, a2, b2)
                if num <= e * e * den and mask[iy * nx + ix]:   # within e/2 (doubled: e)
                    covered.append(iy * nx + ix)
        coverage_cache[key] = covered
        return covered

    # Transmittance and error (greedy.cpp transmittance, gap, error_q32), in Q32. The layers placed on a pixel are its
    # target minus its residual, clamped to [0, max_layers]; T = exp(-c k / 256).
    t_cache = {}

    def transmittance(units):
        if units not in t_cache:
            t_cache[units] = exp_neg_q32(round_div_up(coefficient * units, LAYER_Q8))
        return t_cache[units]

    def clamp_units(units):
        return min(max_layers, max(0, units))

    def gap(p, residual_value):
        """|T_target - T_placed| of the pixel p (Q32), for the residual residual_value."""
        target_units = clamp_units(target[p])
        placed = clamp_units(target_units - residual_value)
        return abs(transmittance(target_units) - transmittance(placed))

    masked_pixels = [k for k in range(nx * ny) if mask[k]]
    masked = len(masked_pixels)
    if masked == 0 or target_sum <= 0:
        raise VectorError("%s: the mask holds no target layer" % cid)
    # The start: no layer placed, so the residual is the target.
    diff = sum(gap(k, residual[k]) for k in masked_pixels)      # the Q32 sum of the gaps (greedy.cpp diff_sum_)
    initial_error = percent_q32(diff, masked)
    if initial_error <= 0:
        raise VectorError("%s: the initial error is zero" % cid)

    # Greedy line search (D1, D5, D7) with the stop conditions.
    E = diff
    state = (start, CW)
    theta_in = None
    length = 0
    lines = 0
    steps = [[start, CW]]
    errors = []
    stop = None
    while True:
        error = percent_q32(E, masked)
        if lines >= line_count:
            stop = "line_limit"
            break
        if error < threshold_q32:
            stop = "error_threshold"
            break
        if length >= cap_um:
            stop = "length_limit"
            break
        positive = []
        for cand in static.get(state, []):
            cov = coverage(cand["a"], cand["b"])
            # The gain of the segment: kLayer (2 sum r - count kLayer) over the covered mask pixels (greedy.cpp).
            gain = LAYER_Q8 * (2 * sum(residual[k] for k in cov) - len(cov) * LAYER_Q8)
            if gain <= 0:
                continue
            arc = arc_um(state[1], theta_in, cand["theta_out"], cand["radius"])
            step_len = round_um(arc + cand["tlen"])
            positive.append((gain, cand, cov, step_len))
        if not positive:
            stop = "no_improvement"
            break
        fitting = [item for item in positive if length + item[3] <= cap_um]
        if not fitting:
            stop = "length_limit"
            break
        _, cand, cov, step_len = min(fitting, key=lambda it: (-it[0], it[1]["j"], it[1]["rot_j"]))
        for k in cov:
            before = residual[k]
            residual[k] = before - LAYER_Q8
            # The new gap is added before the old one is removed (greedy.cpp visit).
            E += gap(k, residual[k]) - gap(k, before)
        length += step_len
        lines += 1
        state = (cand["j"], cand["rot_j"])
        theta_in = cand["theta_in"]
        steps.append([state[0], state[1]])
        errors.append(percent_q32(E, masked))
        if E != sum(gap(k, residual[k]) for k in masked_pixels):
            raise VectorError("%s: the error identity E + dE failed" % cid)

    final_error = percent_q32(E, masked)
    return {
        "id": cid,
        "purpose": case["purpose"],
        "support": "dark" if dark else "light",
        "background_luma": luma(background),
        "canvas": {"nx": nx, "ny": ny, "pixel_um": pitch, "mask_pixels": mask_pixels},
        "transparency_q32": a_q32,
        "initial_error_q32": initial_error,
        "target_layers_sum_q8": target_sum,
        "stop_reason": stop,
        "lines": lines,
        "length_um": length,
        "result_length_mm": -(-length // 1000),
        "final_error_q32": final_error,
        "error_q32_after_line": errors,
        "steps": [[s, ROTATION_NAME[r]] for s, r in steps],
    }


def blocked_by_nail(a, b, nail, e):
    """D6, nail blocking: the nail centre lies within its radius plus e/2 plus the margin of the segment ab.
    Exact doubled integer test on the rounded endpoints (D3)."""
    point = (2 * nail["x"], 2 * nail["y"])
    a2, b2 = (2 * a[0], 2 * a[1]), (2 * b[0], 2 * b[1])
    threshold = nail["d"] + e + 2 * MARGIN_UM          # doubled: 2 (r + e/2 + margin)
    num, den = seg_dist2(point, a2, b2)
    return num < threshold * threshold * den


# ---------------------------------------------------------------------------------------------------------------
# The vector cases (all lengths in millimetres, frames centred on the origin, Y up)
# ---------------------------------------------------------------------------------------------------------------

DISC_32 = [(32.0, 0.0), (29.56, 12.25), (22.63, 22.63), (12.25, 29.56), (0, 32.0), (-12.25, 29.56),
           (-22.63, 22.63), (-29.56, 12.25), (-32.0, 0.0), (-29.56, -12.25), (-22.63, -22.63),
           (-12.25, -29.56), (0, -32.0), (12.25, -29.56), (22.63, -22.63), (29.56, -12.25)]
SQUARE_64 = [(-32, -32), (32, -32), (32, 32), (-32, 32)]
RECT_96X64 = [(-48, -32), (48, -32), (48, 32), (-48, 32)]
SQUARE_40 = [(-20, -20), (20, -20), (20, 20), (-20, 20)]
L_SHAPE = [(-32, -32), (32, -32), (32, 0), (0, 0), (0, 32), (-32, 32)]
HOLE_16 = [[(-8, -8), (8, -8), (8, 8), (-8, 8)]]
WHITE, BLACK = [255, 255, 255], [0, 0, 0]


def ring(count, radius):
    """Points on a circle, as in the data (rounded to 0.01 mm, computed once and written here)."""
    table = {
        6: [(26.0, 0.0), (13.0, 22.52), (-13.0, 22.52), (-26.0, 0.0), (-13.0, -22.52), (13.0, -22.52)],
        8: [(27.0, 0.0), (19.09, 19.09), (0, 27.0), (-19.09, 19.09), (-27.0, 0.0), (-19.09, -19.09),
            (0, -27.0), (19.09, -19.09)],
        10: [(24.0, 0.0), (19.42, 14.11), (7.42, 22.83), (-7.42, 22.83), (-19.42, 14.11), (-24.0, 0.0),
             (-19.42, -14.11), (-7.42, -22.83), (7.42, -22.83), (19.42, -14.11)],
        12: [(14.0, 0.0), (12.12, 7.0), (7.0, 12.12), (0, 14.0), (-7.0, 12.12), (-12.12, 7.0), (-14.0, 0.0),
             (-12.12, -7.0), (-7.0, -12.12), (0, -14.0), (7.0, -12.12), (12.12, -7.0)],
        16: [(26.0, 0.0), (24.02, 9.95), (18.38, 18.38), (9.95, 24.02), (0, 26.0), (-9.95, 24.02),
             (-18.38, 18.38), (-24.02, 9.95), (-26.0, 0.0), (-24.02, -9.95), (-18.38, -18.38),
             (-9.95, -24.02), (0, -26.0), (9.95, -24.02), (18.38, -18.38), (24.02, -9.95)],
        24: [(27.0, 0.0), (26.08, 6.99), (23.38, 13.5), (19.09, 19.09), (13.5, 23.38), (6.99, 26.08),
             (0, 27.0), (-6.99, 26.08), (-13.5, 23.38), (-19.09, 19.09), (-23.38, 13.5), (-26.08, 6.99),
             (-27.0, 0.0), (-26.08, -6.99), (-23.38, -13.5), (-19.09, -19.09), (-13.5, -23.38),
             (-6.99, -26.08), (0, -27.0), (6.99, -26.08), (13.5, -23.38), (19.09, -19.09), (23.38, -13.5),
             (26.08, -6.99)],
    }
    for x, y in table[count]:
        if abs(math.hypot(x, y) - radius) > 0.02:
            raise VectorError("ring table does not match the radius")
    return table[count]


LAYOUT_OFFSET_MM = 0.25   # keeps tangent endpoints off the pixel-centre ties (e/2 exactly) of the grid


def layout_nails(points, diameter=2, kind="boundary"):
    """Nail tuples (x_mm, y_mm, diameter_mm, kind) for a list of centres, shifted by LAYOUT_OFFSET_MM."""
    return [(round(x + LAYOUT_OFFSET_MM, 2), round(y + LAYOUT_OFFSET_MM, 2), diameter, kind) for x, y in points]


def disc_pattern(cx, cy, r, inside=BLACK, outside=WHITE):
    return {"kind": "disc", "cx": cx, "cy": cy, "r": r, "inside": inside, "outside": outside}


CASES = [
    {"id": "disc-6-light-disc", "purpose": "circular support, six nails, light support, disc target",
     "outline_mm": DISC_32, "background": "#ffffff", "string_mm": 1, "min_distance_mm": 5,
     "nails": layout_nails(ring(6, 26)), "raster": 1, "pattern": disc_pattern(32, 32, 20),
     "transparency": 0.6, "contrast": 0, "error_threshold_pct": 1, "max_length_m": 300, "line_count": 60},
    {"id": "square-8-light-ramp", "purpose": "square support, eight nails on the axes and corners, ramp target",
     "outline_mm": SQUARE_64, "background": "#ffffff", "string_mm": 1, "min_distance_mm": 5,
     "nails": layout_nails([(26, 26), (26, -26), (-26, 26), (-26, -26), (26, 0), (-26, 0), (0, 26), (0, -26)]),
     "raster": 1, "pattern": {"kind": "ramp", "axis": "x"},
     "transparency": 0.5, "contrast": 0, "error_threshold_pct": 1, "max_length_m": 300, "line_count": 80,
     "start_nail": 0},
    {"id": "rect-12-dark-bars-colour", "purpose": "dark support, two-tone target with a coloured tone, box factor 2",
     "outline_mm": RECT_96X64, "background": "#101010", "string_mm": 1, "min_distance_mm": 5,
     "nails": layout_nails([(42, 26), (42, -26), (-42, 26), (-42, -26), (0, 26), (0, -26), (42, 0), (-42, 0),
                     (21, 26), (21, -26), (-21, 26), (-21, -26)]),
     "raster": 2, "pattern": {"kind": "bars", "block": 16, "first": [240, 240, 240], "second": [200, 40, 40]},
     "transparency": 0.4, "contrast": 25, "error_threshold_pct": 1, "max_length_m": 300, "line_count": 100},
    {"id": "square-16-exclusion-hole", "purpose": "exclusion: a square hole in the support, strings must avoid it",
     "outline_mm": SQUARE_64, "exclusions_mm": HOLE_16, "background": "#ffffff", "string_mm": 1,
     "min_distance_mm": 5, "nails": layout_nails(ring(16, 26)), "raster": 1, "pattern": disc_pattern(32, 30, 18),
     "transparency": 0.5, "contrast": 0, "error_threshold_pct": 1, "max_length_m": 300, "line_count": 150},
    {"id": "disc-24-length-limit", "purpose": "length limit: the string budget stops the computation",
     "outline_mm": DISC_32, "background": "#ffffff", "string_mm": 1, "min_distance_mm": 5,
     "nails": layout_nails(ring(24, 27)), "raster": 1, "pattern": disc_pattern(32, 32, 24),
     "transparency": 0.5, "contrast": -10, "error_threshold_pct": 1, "max_length_m": 0.25, "line_count": 500},
    {"id": "square-10-error-threshold", "purpose": "error threshold: stop at 30 percent of the initial error",
     "outline_mm": SQUARE_64, "background": "#ffffff", "string_mm": 1, "min_distance_mm": 5,
     "nails": layout_nails(ring(10, 24)), "raster": 1, "pattern": disc_pattern(32, 32, 20),
     "transparency": 0.5, "contrast": 0, "error_threshold_pct": 80, "max_length_m": 300, "line_count": 500},
    {"id": "disc-6-no-improvement", "purpose": "no improvement: a small target is covered, no line has a positive gain",
     "outline_mm": DISC_32, "background": "#ffffff", "string_mm": 1, "min_distance_mm": 5,
     "nails": layout_nails(ring(6, 26)), "raster": 1, "pattern": disc_pattern(32, 32, 4),
     "transparency": 1.0, "contrast": 0, "error_threshold_pct": 0, "max_length_m": 300, "line_count": 200},
    {"id": "disc-8-dark-start-nail", "purpose": "dark support, start at nail 5 instead of the first nail",
     "outline_mm": DISC_32, "background": "#1a1a2e", "string_mm": 1, "min_distance_mm": 5,
     "nails": layout_nails(ring(8, 27)), "raster": 1, "pattern": disc_pattern(40, 24, 12, WHITE, BLACK),
     "transparency": 0.5, "contrast": 0, "error_threshold_pct": 1, "max_length_m": 300, "line_count": 80,
     "start_nail": 5},
    {"id": "lshape-18-interior-nails", "purpose": "non-convex outline, nails of two kinds, a 3 mm nail, vertical ramp",
     "outline_mm": L_SHAPE, "background": "#ffffff", "string_mm": 1, "min_distance_mm": 5,
     "nails": layout_nails([(-24, -24), (-12, -24), (0, -24), (12, -24), (24, -24), (24, -10), (-22, 22),
                     (-12, 22), (-22, 10), (-22, 2)]) + [(-6, 22, 3, "boundary")]
              + layout_nails([(-6, 12), (-6, 2), (-4, -10), (8, -10), (16, -10), (-12, 12), (-28, -10), (-16, -10)],
                      kind="interior"),
     "raster": 1, "pattern": {"kind": "ramp", "axis": "y"},
     "transparency": 0.3, "contrast": 0, "error_threshold_pct": 1, "max_length_m": 300, "line_count": 30},
    {"id": "square-16-min-step-30", "purpose": "minimum step 30 mm: short chords are forbidden",
     "outline_mm": SQUARE_64, "background": "#ffffff", "string_mm": 1, "min_distance_mm": 30,
     "nails": layout_nails(ring(16, 26)), "raster": 1, "pattern": disc_pattern(32, 32, 16),
     "transparency": 0.5, "contrast": 0, "error_threshold_pct": 1, "max_length_m": 300, "line_count": 100},
    {"id": "disc-8-thin-string-contrast", "purpose": "string 0.8 mm (80 px canvas), grey bars, low transparency",
     "outline_mm": DISC_32, "background": "#ffffff", "string_mm": 0.8, "min_distance_mm": 5,
     "nails": layout_nails(ring(8, 27)), "raster": 1,
     "pattern": {"kind": "bars", "block": 10, "first": [60, 60, 60], "second": [200, 200, 200]},
     "transparency": 0.25, "contrast": -40, "error_threshold_pct": 1, "max_length_m": 300, "line_count": 150},
    {"id": "square-12-small-canvas", "purpose": "small square support (40 px canvas), available length cap",
     "outline_mm": SQUARE_40, "background": "#ffffff", "string_mm": 1, "min_distance_mm": 5,
     "nails": layout_nails(ring(12, 14)), "raster": 1, "pattern": disc_pattern(20, 20, 12),
     "transparency": 0.5, "contrast": 50, "error_threshold_pct": 1, "max_length_m": 300, "line_count": 60,
     "available_mm": 600},
]


def case_inputs(case):
    """The inputs of a case as the backend receives them (millimetres, the request members, the target)."""
    return {
        "frame": {"background": case["background"], "outline_mm": case["outline_mm"],
                  "exclusions_mm": case.get("exclusions_mm", [])},
        "layout": {"min_distance_mm": case["min_distance_mm"],
                   "nails": [{"id": k, "x_mm": x, "y_mm": y, "diameter_mm": d, "kind": kind}
                             for k, (x, y, d, kind) in enumerate(case["nails"])]},
        "request": {"string_diameter_mm": case["string_mm"], "transparency": case["transparency"],
                    "contrast": case["contrast"], "error_threshold_pct": case["error_threshold_pct"],
                    "max_length_m": case["max_length_m"], "line_count": case["line_count"],
                    "start_nail": case.get("start_nail"), "resolution": "standard", "engine": "cpu"},
        "spool": {"diameter_mm": case["string_mm"], "opacity": case["transparency"],
                  "available_length_mm": case.get("available_mm")},
        "target": {"raster_factor": case["raster"], "pattern": case["pattern"]},
    }


def build_document():
    cases = []
    for case in CASES:
        cases.append({"id": case["id"], "purpose": case["purpose"], "input": case_inputs(case),
                      "expected": compute_case(case)})
    return {
        "format": "loomora-path-vectors",
        "version": 1,
        "spec": "006-path-computation",
        "generator": "tools/gen_path_vectors.py",
        "conventions": {
            "units": "micrometres inside the computation; the case data are millimetres",
            "frame": "origin at the centre of the bounding box, Y up (spec 002 FR-015); row 0 of a raster is the top",
            "rotation": "CW is clockwise seen with Y up (the angle decreases); CCW the opposite",
            "fixed_point": "integer layer model (ADR 0039): Q8 string layers (256 = one layer); Q32 transparency "
                           "a = round(a 2^32) clamped to [0.001, 0.999], coefficient c = -ln(1 - a) in Q32, "
                           "transmittance T = exp(-c k / 256) in Q32, ln and exp as fixed_math.cpp",
            "luma": "(2126 R + 7152 G + 722 B + 5000) // 10000 (image_ops grayscale); "
                    "box filter: integer block mean rounded half up",
            "layers": "target layers of a pixel: luma_layers_q8 table of the box mean, k = round(256 ln(255 / L) / c); "
                      "solid rule off",
            "support": "dark when the background luma is below 128; informative only, the target is not inverted",
            "contrast": "not applied to the target (ADR 0039); the request member is kept as data",
            "widening": "e/2 + 1 um, butt ends; nail blocking: centre distance < nail radius + e/2 + 1 um",
            "start_arc": "zero for the first candidate (no arrival point)",
            "steps": "first step is the start nail; each following step is a nail visit with its rotation",
            "error_percent": "Q32 percent: 100 times the mean over the mask of |T_target - T_placed| (Q32), "
                             "rounded to the nearest unit; 0 when the mask is empty",
        },
        "cases": cases,
    }


def render(document):
    return json.dumps(document, indent=1, ensure_ascii=True) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_path_vectors.py",
        description="Independent generator of the path computation vectors (core/tests/vectors-006.json).")
    parser.add_argument("--check", action="store_true",
                        help="exit 1 when the committed vector file differs from what would be written; "
                             "writes nothing")
    parser.add_argument("--output", default=str(OUTPUT), help="the vector file (default: %(default)s)")
    args = parser.parse_args(argv)
    try:
        text = render(build_document())
    except VectorError as err:
        print("FAIL gen_path_vectors.py: %s" % err, file=sys.stderr)
        return 2
    if args.check:
        try:
            with open(args.output, "r", encoding="utf-8", newline="") as f:
                current = f.read()
        except OSError:
            current = None
        if current is None or current.replace("\r\n", "\n") != text:
            print("FAIL %s differs from the generated vectors: run python tools/gen_path_vectors.py"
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
