#!/usr/bin/env python
"""Independent generator of the placement reference vectors (spec 005, T009).

It models the reference values of the placement module core/src/placement/ in plain Python, from the
written rules of specs/005-nail-generation/research.md (R4 to R7), without any code of the C++ backend.
Every reference value is an integer or an exact rational (fractions.Fraction): no floating-point
operation enters a value, and no transcendental function is used (research R4, rule 1). The sections:

  prng                SplitMix64 seeding of xoshiro256**, the outputs, and the uniform doubles of the
                      top 53 bits: uniform = (x >> 11) * 2**-53 (R4, rule 3)
  gaussian            integer separable Gaussian [1 4 6 4 1], shift 8 after both passes (R6)
  sobel               integer Sobel gradients and edge strength m = min(255, (|gx| + |gy|) >> 2) (R6)
  canny               the Canny pipeline on a 16 x 16 case: blur, Sobel, non-maximum suppression,
                      hysteresis (R6)
  outline_arc         equal arc-length positions, nail k at arc length (k + 1/2) L / n (R5)
  outline_quantile    equal-mass quantile positions along the outline, F(s_k) = (k + 1/2) / n (R6)
  zone_allocation     largest-remainder allocation of the count between the contours, then the caps (R5)
  density_allocation  the same allocation with the masses of R7
  rounding            round half away from zero, the rule of the positions (R4, rule 4)

Positions are in micrometres (0.001 mm, frame convention of spec 002), integers, round half away from
zero. The file lists in "conventions" every rule the research leaves open, with the choice made here.

Usage:
  python tools/gen_placement_vectors.py            write core/tests/vectors-005.json
  python tools/gen_placement_vectors.py --check    do not write; exit 1 when the committed file differs
                                                   from what the generator makes, or when a self-check fails
  python tools/gen_placement_vectors.py -o FILE    write FILE instead of the default

Standard library only (Python 3.8+). Exit status: 0 ok, 1 check failed, 2 usage error.
"""
import argparse
import json
import math
import os
import sys
from collections import deque
from fractions import Fraction

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_OUTPUT = os.path.normpath(os.path.join(HERE, "..", "core", "tests", "vectors-005.json"))

MASK64 = (1 << 64) - 1
GOLDEN_GAMMA = 0x9E3779B97F4A7C15
GAUSS = (1, 4, 6, 4, 1)
GAUSS_SHIFT = 8
SOBEL_EDGE_FLOOR = 16  # the Sobel detector drops the strengths below this value (R6)
ALPHA = Fraction(1, 10)  # edge mass rho = alpha + w / 255 (R6)
SAMPLE_UM = 250  # outline samples every 0.25 mm of arc length (R6)
SPLITMIX_SEED0 = (0xE220A8397B1DCDAF, 0x6E789E6AA1B965F4, 0x06C45D188009454F, 0xF88BB8A8724C81EC)


# ---- PRNG (R4, rule 3) ---------------------------------------------------------------------------

def hex64(value):
    return "%016x" % value


def splitmix64(state):
    """One step of SplitMix64: return (next state, output)."""
    state = (state + GOLDEN_GAMMA) & MASK64
    z = state
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & MASK64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & MASK64
    return state, z ^ (z >> 31)


def rotl64(x, k):
    return ((x << k) | (x >> (64 - k))) & MASK64


class Xoshiro256StarStar:
    """xoshiro256**, seeded by four SplitMix64 outputs of the 64-bit seed."""

    def __init__(self, seed):
        state = seed & MASK64
        words = []
        for _ in range(4):
            state, out = splitmix64(state)
            words.append(out)
        self.s = words

    def next(self):
        s = self.s
        result = (rotl64((s[1] * 5) & MASK64, 7) * 9) & MASK64
        t = (s[1] << 17) & MASK64
        s[2] ^= s[0]
        s[3] ^= s[1]
        s[1] ^= s[2]
        s[0] ^= s[3]
        s[2] ^= t
        s[3] = rotl64(s[3], 45)
        return result


PRNG_SEEDS = (0, 1, 42, 0x0123456789ABCDEF, MASK64)


def prng_section():
    state = 0
    seed0 = []
    for _ in range(4):
        state, out = splitmix64(state)
        seed0.append(out)
    cases = []
    for seed in PRNG_SEEDS:
        rng = Xoshiro256StarStar(seed)
        words = [hex64(w) for w in rng.s]
        outs = [rng.next() for _ in range(8)]
        u53 = [x >> 11 for x in outs]
        cases.append({
            "seed": hex64(seed),
            "state": words,
            "outputs": [hex64(x) for x in outs],
            "u53": u53,
            "uniform": [math.ldexp(u, -53) for u in u53],
        })
    return {
        "splitmix64_seed0_outputs": [hex64(x) for x in seed0],
        "rule": "state = the four SplitMix64 outputs of the seed; uniform = u53 * 2^-53 (exact), u53 = output >> 11",
        "cases": cases,
    }


# ---- pictures: Gaussian, Sobel, Canny (R6) ---------------------------------------------------------

def clamp(v, lo, hi):
    return lo if v < lo else (hi if v > hi else v)


def pixel(img, w, h, x, y):
    """Picture value with the borders clamped to the edge pixel."""
    return img[clamp(y, 0, h - 1)][clamp(x, 0, w - 1)]


def gaussian_stages(img, w, h):
    """Return (horizontal sums, blurred picture). The horizontal pass keeps its sums, no shift."""
    horiz = []
    for y in range(h):
        horiz.append([sum(GAUSS[k] * pixel(img, w, h, x + k - 2, y) for k in range(5)) for x in range(w)])
    blurred = []
    for y in range(h):
        row = []
        for x in range(w):
            acc = sum(GAUSS[k] * horiz[clamp(y + k - 2, 0, h - 1)][x] for k in range(5))
            row.append(acc >> GAUSS_SHIFT)
        blurred.append(row)
    return horiz, blurred


def sobel_at(img, w, h, x, y):
    """gx = right - left, gy = bottom - top (y grows downwards); returns (gx, gy, m)."""
    def p(dx, dy):
        return pixel(img, w, h, x + dx, y + dy)
    gx = (p(1, -1) + 2 * p(1, 0) + p(1, 1)) - (p(-1, -1) + 2 * p(-1, 0) + p(-1, 1))
    gy = (p(-1, 1) + 2 * p(0, 1) + p(1, 1)) - (p(-1, -1) + 2 * p(0, -1) + p(1, -1))
    return gx, gy, min(255, (abs(gx) + abs(gy)) >> 2)


def sobel_stages(img, w, h):
    gx = [[0] * w for _ in range(h)]
    gy = [[0] * w for _ in range(h)]
    m = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            gx[y][x], gy[y][x], m[y][x] = sobel_at(img, w, h, x, y)
    return gx, gy, m


def sobel_detector_edges(m):
    """The Sobel detector: the strength itself, the values below the floor of 16 dropped."""
    return [[v if v >= SOBEL_EDGE_FLOOR else 0 for v in row] for row in m]


def canny_stages(img, w, h, low, high):
    """Canny on a picture: blur, Sobel, non-maximum suppression, hysteresis. Outputs 0 or 255."""
    assert 0 <= low <= high <= 255, "thresholds must satisfy 0 <= low <= high <= 255"
    _, blurred = gaussian_stages(img, w, h)
    gx, gy, m = sobel_stages(blurred, w, h)

    def strength(x, y):
        return m[y][x] if 0 <= x < w and 0 <= y < h else 0  # outside the picture: 0

    nms = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            mv = m[y][x]
            if mv == 0:
                continue
            ax, ay = abs(gx[y][x]), abs(gy[y][x])
            if 2 * ay < ax:
                dx, dy = 1, 0  # gradient mostly horizontal: neighbours left and right
            elif 2 * ax < ay:
                dx, dy = 0, 1  # gradient mostly vertical: neighbours up and down
            elif gx[y][x] * gy[y][x] > 0:
                dx, dy = 1, 1  # diagonal, gradient down-right or up-left
            else:
                dx, dy = 1, -1  # diagonal, gradient up-right or down-left
            if mv >= strength(x - dx, y - dy) and mv > strength(x + dx, y + dy):
                nms[y][x] = 255
    edges = [[0] * w for _ in range(h)]
    queue = deque()
    for y in range(h):
        for x in range(w):
            if nms[y][x] and m[y][x] >= high:
                edges[y][x] = 255
                queue.append((x, y))
    while queue:
        x, y = queue.popleft()
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                nx, ny = x + dx, y + dy
                if ((dx or dy) and 0 <= nx < w and 0 <= ny < h and nms[ny][nx]
                        and m[ny][nx] >= low and not edges[ny][nx]):
                    edges[ny][nx] = 255
                    queue.append((nx, ny))
    return {"blur": blurred, "gx": gx, "gy": gy, "m": m, "nms": nms, "edges": edges}


def rows_of(w, h, fn):
    return [[fn(x, y) for x in range(w)] for y in range(h)]


SMALL_PICTURES = (
    ("constant4x4", 4, 4, lambda x, y: 77),
    ("impulse5x5", 5, 5, lambda x, y: 255 if (x, y) == (2, 2) else 0),
    ("step6x4", 6, 4, lambda x, y: 0 if x < 3 else 255),
    ("ramp7x3", 7, 3, lambda x, y: (x * 37 + y * 91) % 256),
    ("column1x5", 1, 5, lambda x, y: (0, 255, 0, 255, 128)[y]),
)


def gaussian_section():
    cases = []
    for name, w, h, fn in SMALL_PICTURES:
        img = rows_of(w, h, fn)
        horiz, out = gaussian_stages(img, w, h)
        cases.append({"name": name, "width": w, "height": h, "input": img,
                      "horizontal_sums": horiz, "output": out})
    return {"kernel": list(GAUSS), "shift": GAUSS_SHIFT, "border": "clamp to the edge pixel",
            "cases": cases}


def sobel_section():
    cases = []
    for name, w, h, fn in SMALL_PICTURES:
        img = rows_of(w, h, fn)
        gx, gy, m = sobel_stages(img, w, h)
        cases.append({"name": name, "width": w, "height": h, "input": img,
                      "gx": gx, "gy": gy, "m": m, "detector_edges": sobel_detector_edges(m)})
    return {"weights": "gx = (1 2 1) right column - (1 2 1) left column; gy = (1 2 1) bottom row - (1 2 1) top row",
            "strength": "m = min(255, (|gx| + |gy|) >> 2)", "edge_floor": SOBEL_EDGE_FLOOR,
            "border": "clamp to the edge pixel", "cases": cases}


def disc_and_bar(x, y):
    """16 x 16: background 30, a disc of value 220, a bar of value 120 over rows 13 and 14."""
    if 13 <= y <= 14 and 10 <= x <= 15:
        return 120
    if (x - 6) ** 2 + (y - 9) ** 2 <= 20:
        return 220
    return 30


CANNY_THRESHOLDS = ((50, 150), (10, 40), (100, 100))


def canny_section():
    w = h = 16
    img = rows_of(w, h, disc_and_bar)
    base = canny_stages(img, w, h, 0, 255)  # the thresholds only change the edges
    thresholds = []
    for low, high in CANNY_THRESHOLDS:
        edges = canny_stages(img, w, h, low, high)["edges"]
        assert any(v for row in edges for v in row), "no edge for thresholds %d/%d" % (low, high)
        thresholds.append({"low": low, "high": high, "edges": edges})
    return {"name": "disc_and_bar_16x16", "width": w, "height": h, "input": img,
            "blur": base["blur"], "gx": base["gx"], "gy": base["gy"], "m": base["m"], "nms": base["nms"],
            "sobel_detector_edges": sobel_detector_edges(base["m"]), "canny": thresholds}


# ---- outline (R5, R6) ----------------------------------------------------------------------------

# Closed polygons in micrometres; every edge has an integer length (Pythagorean vectors), so every arc
# length is exact and the positions are rational.
POLYGONS = {
    "square_centred": ((-2000, -2000), (2000, -2000), (2000, 2000), (-2000, 2000)),
    "triangle_3_4_5": ((-1000, -1000), (2000, -1000), (2000, 3000)),
    "stepped_pythagorean": ((0, 0), (6000, 0), (9000, 4000), (9000, 8000), (3000, 8000), (0, 4000)),
}


def segment_lengths(poly):
    segs = []
    for i, a in enumerate(poly):
        b = poly[(i + 1) % len(poly)]
        l2 = (b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2
        length = math.isqrt(l2)
        assert length * length == l2 and length > 0, "edge %d is not a Pythagorean length" % i
        segs.append(length)
    return segs


def point_at(poly, segs, s):
    """Point at arc length s (an exact rational, 0 <= s < perimeter); a vertex belongs to the edge it starts."""
    n = len(poly)
    start = 0
    for i in range(n):
        if start <= s < start + segs[i]:
            a = poly[i]
            b = poly[(i + 1) % n]
            t = (s - start) / segs[i]
            return a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])
        start += segs[i]
    raise AssertionError("arc length %s outside the outline" % s)


def round_half_away(value):
    """Round an exact rational to an integer, halves away from zero (R4, rule 4)."""
    value = Fraction(value)
    magnitude = math.floor(abs(value) + Fraction(1, 2))
    return magnitude if value >= 0 else -magnitude


def arc_positions(poly, n):
    segs = segment_lengths(poly)
    total = sum(segs)
    out = []
    for k in range(n):
        s = Fraction(2 * k + 1, 2) * total / n
        x, y = point_at(poly, segs, s)
        out.append([round_half_away(x), round_half_away(y)])
    return total, out


def quantile_positions(poly, n, weights):
    """Nails at the equal-mass quantiles; the mass density is piecewise constant on each sample interval."""
    segs = segment_lengths(poly)
    assert sum(segs) == SAMPLE_UM * len(weights), "one weight per 0.25 mm of outline"
    rho = [ALPHA + Fraction(w, 255) for w in weights]
    cum = [Fraction(0)]
    for r in rho:
        cum.append(cum[-1] + SAMPLE_UM * r)
    total = cum[-1]
    out = []
    for k in range(n):
        tau = Fraction(2 * k + 1, 2) * total / n
        j = 0
        while j + 1 < len(rho) and cum[j + 1] <= tau:
            j += 1
        s = SAMPLE_UM * j + (tau - cum[j]) / rho[j]
        x, y = point_at(poly, segs, s)
        out.append([round_half_away(x), round_half_away(y)])
    return total, out


def contour_mass(poly, weights):
    """Total mass of a contour, the integral of rho along it (R7): exact rational."""
    return quantile_positions(poly, 1, weights)[0]


def pseudo_weights(count):
    return [(j * j * 7 + 13) % 256 for j in range(count)]


def bump_weights(count):
    return [255 if 20 <= j < 28 else 0 for j in range(count)]


def flat_weights(count):
    return [0] * count


WEIGHTS = {"flat": flat_weights, "bump": bump_weights, "pseudo": pseudo_weights}

ARC_CASES = (
    ("square_centred_n5", "square_centred", 5),
    ("square_centred_n8", "square_centred", 8),
    ("triangle_3_4_5_n7", "triangle_3_4_5", 7),
    ("stepped_pythagorean_n12", "stepped_pythagorean", 12),
    ("square_centred_n2_vertex_hit", "square_centred", 2),  # n = 2 only for the vertex case
)

QUANTILE_CASES = (
    ("square_flat_n5", "square_centred", 5, "flat"),
    ("square_bump_n5", "square_centred", 5, "bump"),
    ("square_pseudo_n5", "square_centred", 5, "pseudo"),
    ("triangle_pseudo_n7", "triangle_3_4_5", 7, "pseudo"),
    ("stepped_pseudo_n12", "stepped_pythagorean", 12, "pseudo"),
)


def outline_arc_section():
    cases = []
    for name, poly_name, n in ARC_CASES:
        poly = POLYGONS[poly_name]
        total, positions = arc_positions(poly, n)
        cases.append({"name": name, "polygon_um": [list(p) for p in poly], "count": n,
                      "perimeter_um": total, "positions_um": positions})
    return {"rule": "nail k at arc length (k + 1/2) L / n from the first vertex, positions rounded to 1 um",
            "cases": cases}


def outline_quantile_section():
    cases = []
    for name, poly_name, n, kind in QUANTILE_CASES:
        poly = POLYGONS[poly_name]
        weights = WEIGHTS[kind](sum(segment_lengths(poly)) // SAMPLE_UM)
        total, positions = quantile_positions(poly, n, weights)
        cases.append({"name": name, "polygon_um": [list(p) for p in poly], "count": n,
                      "weights": weights, "total_mass": frac_str(total), "positions_um": positions})
    return {"sample_um": SAMPLE_UM, "alpha": frac_str(ALPHA),
            "rule": "rho_j = alpha + w_j / 255 on [250 j, 250 (j + 1)) um; nail k at F = (k + 1/2) / n of the total mass",
            "cases": cases}


# ---- allocation (R5, R7) -------------------------------------------------------------------------

def frac_str(value):
    value = Fraction(value)
    return "%d/%d" % (value.numerator, value.denominator)


def share_json(value):
    return frac_str(value) if isinstance(value, Fraction) else value


def allocate(count, shares):
    """Largest remainder of count * share / sum(shares), ties by index. Zero total: all zero."""
    total = sum(shares, Fraction(0))
    if total == 0:
        return [0] * len(shares)
    quotas = [Fraction(count) * s / total for s in shares]
    base = [math.floor(q) for q in quotas]
    rest = count - sum(base)
    order = sorted(range(len(shares)), key=lambda i: (-(quotas[i] - base[i]), i))
    for i in order[:rest]:
        base[i] += 1
    return base


def zone_case(name, count, zones, d_min=None):
    """zones: list of (share, contour length in um or None for the interior)."""
    shares = [z[0] for z in zones]
    caps = [z[1] // d_min if (d_min is not None and z[1] is not None) else None for z in zones]
    before = allocate(count, shares)
    capped = [b if c is None else min(b, c) for b, c in zip(before, caps)]
    case = {
        "name": name,
        "count": count,
        "d_min_um": d_min,
        "zones": [{"share": share_json(z[0]), "length_um": z[1], "cap": c}
                  for z, c in zip(zones, caps)],
        "allocation_before_cap": before,
        "allocation": capped,
        "excess_not_moved": sum(before) - sum(capped),
    }
    if sum(shares, Fraction(0)) == 0:
        case["no_zone"] = True
    return case


def zone_allocation_section():
    cases = [
        zone_case("outer_and_two_exclusions", 10, [(16000, 16000), (8000, 8000), (4000, 4000)]),
        zone_case("outer_and_two_exclusions_capped", 10, [(16000, 16000), (8000, 8000), (4000, 4000)], 3000),
        zone_case("equal_lengths_ties_by_index", 5, [(1000, 1000), (1000, 1000), (1000, 1000)]),
        zone_case("cap_binds_excess_not_moved", 10, [(3000, 3000), (9000, 9000)], 2000),
        zone_case("zero_length_zone", 6, [(0, 0), (5000, 5000), (5000, 5000)], 2000),
        zone_case("no_zone_selected", 5, [(0, 0), (0, 0)]),
    ]
    return {"rule": "allocation = largest remainder of count * share / sum(share), ties by zone index; "
                    "then each contour is capped at floor(length / d_min); the excess is not moved",
            "cases": cases}


def density_allocation_section():
    square = POLYGONS["square_centred"]
    triangle = POLYGONS["triangle_3_4_5"]
    m_square = contour_mass(square, pseudo_weights(64))
    m_triangle = contour_mass(triangle, pseudo_weights(48))
    cases = [
        zone_case("outer_and_interior", 20, [(m_square, 16000), (Fraction(6000), None)], 2000),
        zone_case("outer_and_exclusion_no_interior", 12,
                  [(m_square, 16000), (m_triangle, 12000), (Fraction(0), None)], 2000),
    ]
    return {"rule": "as zone_allocation; the shares are masses: integral of rho along a contour, and the interior "
                    "mass given as an exact rational (the interior is not capped)",
            "cases": cases}


# ---- rounding (R4, rule 4) -----------------------------------------------------------------------

ROUNDING_CASES = ((5, 2), (-5, 2), (7, 2), (-7, 2), (1, 3), (-1, 3), (1, 2), (-1, 2),
                  (0, 1), (999, 1000), (-999, 1000), (1001, 1000))


def rounding_section():
    return {"rule": "round half away from zero of the exact value; [numerator, denominator, result]",
            "cases": [[n, d, round_half_away(Fraction(n, d))] for n, d in ROUNDING_CASES]}


# ---- assembly ------------------------------------------------------------------------------------

CONVENTIONS = {
    "units": "positions in micrometres (0.001 mm), integers; frame of spec 002: origin at the centre of the "
             "bounding box, X right, Y up",
    "prng": "SplitMix64 (gamma 0x9E3779B97F4A7C15) gives the four words of the xoshiro256** state",
    "gaussian": "raw horizontal sums, then the vertical sum >> 8; no rounding term; borders clamped",
    "sobel": "gx = right - left and gy = bottom - top (y down); m = min(255, (|gx| + |gy|) >> 2); borders clamped; "
             "detector edges = m where m >= 16, else 0",
    "canny": "non-maximum suppression on m > 0; sector horizontal if 2|gy| < |gx|, vertical if 2|gx| < |gy|, "
             "else diagonal by the sign of gx*gy; a pixel is kept when m >= the neighbour at -d and m > the "
             "neighbour at +d; a neighbour outside the picture is 0; hysteresis: candidates m >= low, strong "
             "m >= high, 8-connected growth from the strong pixels; output 255 for an edge, 0 otherwise",
    "outline_arc": "nail k at arc length (k + 1/2) L / n; a vertex belongs to the edge it starts",
    "outline_quantile": "the mass of each 0.25 mm sample interval is constant (rho_j); the sample weight w_j "
                        "is given, not derived from the picture (the edge weighting of R6 is not in these vectors)",
    "zones": "largest remainder, then the caps floor(length / d_min); the excess is not moved (R5 and R7; "
             "R5 does not state it)",
}


def self_checks():
    state, out = splitmix64(0)
    assert out == SPLITMIX_SEED0[0], "SplitMix64 of seed 0 is not the reference first output"
    _, _, m = sobel_stages(rows_of(6, 4, lambda x, y: 0 if x < 3 else 255), 6, 4)
    assert m[1][2] == 255 and m[1][3] == 255, "a 0-to-255 step must give an edge strength of 255"
    _, flat = gaussian_stages(rows_of(4, 4, lambda x, y: 77), 4, 4)
    assert all(v == 77 for row in flat for v in row), "a constant picture must stay constant"
    _, impulse = gaussian_stages(rows_of(5, 5, lambda x, y: 255 if (x, y) == (2, 2) else 0), 5, 5)
    assert impulse[2][2] == (6 * 6 * 255) >> 8, "impulse response at the centre"
    assert round_half_away(Fraction(5, 2)) == 3 and round_half_away(Fraction(-5, 2)) == -3
    square = POLYGONS["square_centred"]
    assert quantile_positions(square, 5, flat_weights(64))[1] == arc_positions(square, 5)[1], \
        "flat mass must give the equal arc-length positions"


def build():
    self_checks()
    return {
        "generator": "tools/gen_placement_vectors.py (do not edit by hand: run the generator)",
        "description": "Reference vectors of the placement module (spec 005, research R4 to R7): PRNG, integer "
                       "Gaussian and Sobel, Canny on 16 x 16, outline positions, zone allocation. Integer and exact "
                       "rational arithmetic only.",
        "conventions": CONVENTIONS,
        "prng": prng_section(),
        "gaussian": gaussian_section(),
        "sobel": sobel_section(),
        "canny": canny_section(),
        "outline_arc": outline_arc_section(),
        "outline_quantile": outline_quantile_section(),
        "zone_allocation": zone_allocation_section(),
        "density_allocation": density_allocation_section(),
        "rounding": rounding_section(),
    }


def render(value, depth=0):
    """JSON with one row of a picture or of a weight list per line, so the file stays readable."""
    pad = "  " * depth
    if isinstance(value, dict):
        if not value:
            return "{}"
        lines = ["%s  %s: %s" % (pad, json.dumps(k), render(v, depth + 1)) for k, v in value.items()]
        return "{\n" + ",\n".join(lines) + "\n" + pad + "}"
    if isinstance(value, list):
        if not value:
            return "[]"
        if all(not isinstance(v, (list, dict)) for v in value):
            return json.dumps(value)
        if all(isinstance(v, list) and all(not isinstance(e, (list, dict)) for e in v) for v in value):
            rows = [pad + "  " + json.dumps(v) for v in value]
        else:
            rows = [pad + "  " + render(v, depth + 1) for v in value]
        return "[\n" + ",\n".join(rows) + "\n" + pad + "]"
    return json.dumps(value)


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_placement_vectors.py",
        description="Independent generator of the placement reference vectors (core/tests/vectors-005.json).")
    parser.add_argument("--check", action="store_true",
                        help="do not write; exit 1 when the committed file differs from what the generator makes")
    parser.add_argument("-o", "--output", default=DEFAULT_OUTPUT,
                        help="the reference file (default: %(default)s)")
    args = parser.parse_args(argv)
    try:
        text = render(build()) + "\n"
    except AssertionError as err:
        print("FAIL gen_placement_vectors.py: self-check failed: %s" % err, file=sys.stderr)
        return 1
    if args.check:
        try:
            with open(args.output, "r", newline="") as f:
                current = f.read()
        except IOError:
            current = None
        if current is None or current.replace("\r\n", "\n") != text:  # a checkout may convert line ends
            print("FAIL %s is out of date: run python tools/gen_placement_vectors.py" % args.output,
                  file=sys.stderr)
            return 1
        print("ok: %s is current" % args.output)
        return 0
    with open(args.output, "w", newline="\n") as f:
        f.write(text)
    print("wrote %s" % args.output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
