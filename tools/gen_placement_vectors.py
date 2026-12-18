#!/usr/bin/env python
"""Independent generator of the placement reference vectors (spec 005, T009).

It models the reference values of the placement module core/src/placement/ in plain Python, from the
written rules of docs/implementation/specs/005-nail-generation/research.md (R4 to R7), without any code of the C++ backend.
Every reference value is an integer or an exact rational (fractions.Fraction): no floating-point
operation enters a value, and no transcendental function is used (research R4, rule 1). The sections:

  prng                SplitMix64 seeding of xoshiro256**, the outputs, and the uniform doubles of the
                      top 53 bits: uniform = (x >> 11) * 2**-53 (R4, rule 3)
  gaussian            integer separable Gaussian [1 4 6 4 1]: exact horizontal sums, then one shift of 8
                      with rounding, (sum + 128) >> 8, after the vertical pass (R6)
  sobel               integer Sobel gradients on the blurred picture (the Gaussian output), edge strength
                      m = min(255, (|gx| + |gy|) >> 2) (R6)
  canny               the Canny pipeline on a 16 x 16 case: blur, Sobel, non-maximum suppression,
                      hysteresis (R6)
  outline_arc         equal arc-length positions, nail k at arc length (k + 1/2) L / n (R5)
  outline_quantile    equal-mass quantile positions along the outline; the mass of each sample interval
                      comes from the picture (outline weight, sampling step; R6)
  nailing_area_allocation     largest-remainder allocation of the count between the contours, then the caps (R5)
  density_allocation  the same allocation, shares = expected count of each nailing area (mean density x length / d_min,
                      or x area / d_min^2) (R7)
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
SOBEL_EDGE_FLOOR = 16  # the Sobel strengths below this value are dropped (R6, owner decision 5)
ALPHA = Fraction(1, 10)  # edge mass rho = alpha + w / 255 (R6)
# rho = alpha + w / 255 = (51 + 2 w) / 510 exactly: 510 = lcm(10, 255), so 1020 is not needed (checked in
# self_checks). The integers of the outline weight are therefore 51 + 2 w over the fixed denominator 510.
RHO_NUMERATOR_BASE = 51
RHO_DENOMINATOR = 510
EDGE_RADIUS_SQ = 4  # the outline weight looks at the pixels within Euclidean distance 2 px (decision 4)
SAMPLE_DIVISOR = 10  # outline sampling step = min(d_min, nail diameter) / 10 (decision 6)
MAX_SAMPLES = 1000000  # the outline is sampled at most this many times (decision 6)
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


def round_shift(value, shift):
    """value / 2^shift rounded half up, for a value >= 0: (value + 2^(shift-1)) >> shift (owner decision 1)."""
    assert value >= 0, "the Gaussian sums are never negative"
    return (value + (1 << (shift - 1))) >> shift


def gaussian_stages(img, w, h):
    """Return (horizontal sums, blurred picture). Integers only; the borders are clamped to the edge pixel.

    The horizontal pass keeps its exact sums (no shift: the sums are at most 16 * 255). The vertical pass
    divides by 2^8 once, with rounding half up: (sum + 128) >> 8. A shift of 8 after each pass would divide
    the picture by 2^16 and is not the 2D kernel of [1 4 6 4 1] (its sum is 256).
    """
    horiz = []
    for y in range(h):
        horiz.append([sum(GAUSS[k] * pixel(img, w, h, x + k - 2, y) for k in range(5)) for x in range(w)])
    blurred = []
    for y in range(h):
        row = []
        for x in range(w):
            acc = sum(GAUSS[k] * horiz[clamp(y + k - 2, 0, h - 1)][x] for k in range(5))
            row.append(round_shift(acc, GAUSS_SHIFT))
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
    """The Sobel detector: the strength itself, the values below the floor of 16 dropped.

    The same floor applies to the strength used for the outline weight (owner decision 5)."""
    return [[v if v >= SOBEL_EDGE_FLOOR else 0 for v in row] for row in m]


def canny_stages(img, w, h, low, high):
    """Canny on a picture: blur, Sobel, non-maximum suppression, hysteresis. Outputs 0 or 255.

    Rules of the reference (owner decision 3; the comparisons are integers, no tolerance):
      - non-maximum suppression: a pixel is a candidate only if m > 0; it is kept when m >= the neighbour at
        -d (ties keep the pixel) and m > the neighbour at +d (ties drop it);
      - a neighbour outside the picture reads as 0 (decision 2);
      - hysteresis: a pixel that survived the suppression is strong when m >= high (an edge at once); a
        surviving pixel with m >= low becomes an edge when it is 8-connected to an edge, the growth being
        breadth-first from the strong pixels.
    The borders of the blur and of the Sobel are clamped to the edge pixel (decision 2).
    """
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
    """The Sobel gradients are taken on the blurred picture, the Gaussian output (R6, correction A)."""
    cases = []
    for name, w, h, fn in SMALL_PICTURES:
        img = rows_of(w, h, fn)
        _, blurred = gaussian_stages(img, w, h)
        gx, gy, m = sobel_stages(blurred, w, h)
        cases.append({"name": name, "width": w, "height": h, "input": img, "blur": blurred,
                      "gx": gx, "gy": gy, "m": m, "detector_edges": sobel_detector_edges(m)})
    return {"input": "the Gaussian output (blur) of the picture; the gradients are never taken on the raw picture",
            "weights": "gx = (1 2 1) right column - (1 2 1) left column; gy = (1 2 1) bottom row - (1 2 1) top row",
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


def sample_step_um(length_um, d_min_um, diameter_um):
    """Outline sampling step in micrometres (owner decision 6).

    step = min(d_min, nail diameter) / 10, rounded down to whole micrometres (a finer step, never a coarser
    one). When length / step exceeds MAX_SAMPLES, the step is raised to ceil(length / MAX_SAMPLES).
    """
    step = min(d_min_um, diameter_um) // SAMPLE_DIVISOR
    assert step >= 1, "min(d_min, diameter) must be at least 10 um"
    if length_um > MAX_SAMPLES * step:  # length / step > MAX_SAMPLES
        step = -(-length_um // MAX_SAMPLES)  # ceil(length / MAX_SAMPLES)
    return step


def outline_box(poly):
    """Frame of the outline: its bounding box (x0, y0, x1, y1) in micrometres (R3: the raster covers it)."""
    xs = [p[0] for p in poly]
    ys = [p[1] for p in poly]
    return min(xs), min(ys), max(xs), max(ys)


def pixel_of_point(x, y, box, w, h):
    """Pixel (i, j) of a point of the frame (R3, decision 4): the cell that contains the point, column i from
    the left edge of the box, row j from the top edge (the top row is at the top edge y1). A point on the
    right or bottom edge of the box belongs to the last cell (clamped). Integer result: floor of an exact
    rational."""
    x0, y0, x1, y1 = box
    i = math.floor((x - x0) * w / (x1 - x0))
    j = math.floor((y1 - y) * h / (y1 - y0))
    return clamp(i, 0, w - 1), clamp(j, 0, h - 1)


def outline_weight(floored, w, h, i, j):
    """w = the maximum of the floored Sobel strength over the pixels within Euclidean distance 2 px of (i, j),
    the pixel itself included. The pixels outside the raster are not counted (decision 4 says nothing else)."""
    best = 0
    for dy in range(-2, 3):
        for dx in range(-2, 3):
            if dx * dx + dy * dy <= EDGE_RADIUS_SQ and 0 <= i + dx < w and 0 <= j + dy < h:
                best = max(best, floored[j + dy][i + dx])
    return best


def quantile_positions(poly, n, sample_weights, step_um):
    """Nails at the equal-mass quantiles of the outline (R6).

    Sample j sits at arc length j * step (its left end) and its weight w_j gives the mass density
    rho_j = (51 + 2 w_j) / 510 on [j * step, (j + 1) * step) (the last interval ends at the perimeter).
    Nail k sits at the mass F = (k + 1/2) / n of the total mass.
    """
    segs = segment_lengths(poly)
    length = sum(segs)
    starts = list(range(0, length, step_um))
    lengths = [min(step_um, length - s0) for s0 in starts]
    assert len(sample_weights) == len(starts), "one weight per sample"
    rho = [Fraction(RHO_NUMERATOR_BASE + 2 * w, RHO_DENOMINATOR) for w in sample_weights]
    cum = [Fraction(0)]
    for ln, r in zip(lengths, rho):
        cum.append(cum[-1] + ln * r)
    total = cum[-1]
    out = []
    for k in range(n):
        tau = Fraction(2 * k + 1, 2) * total / n
        j = 0
        while j + 1 < len(rho) and cum[j + 1] <= tau:
            j += 1
        s = starts[j] + (tau - cum[j]) / rho[j]
        x, y = point_at(poly, segs, Fraction(s))
        out.append([round_half_away(x), round_half_away(y)])
    return total, out


def edge_weights(poly, picture, step_um):
    """Sample weights of an outline from a picture: the floored Sobel strength of the blurred picture (the Gaussian
    output, correction A; floor 16) around the pixel of each sample (decision 4). The picture covers the bounding
    box of the outline."""
    w, h, img = picture
    _, blurred = gaussian_stages(img, w, h)
    floored = sobel_detector_edges(sobel_stages(blurred, w, h)[2])
    box = outline_box(poly)
    segs = segment_lengths(poly)
    weights = []
    for s0 in range(0, sum(segs), step_um):
        x, y = point_at(poly, segs, Fraction(s0))
        i, j = pixel_of_point(x, y, box, w, h)
        weights.append(outline_weight(floored, w, h, i, j))
    return weights

ARC_CASES = (
    ("square_centred_n5", "square_centred", 5),
    ("square_centred_n8", "square_centred", 8),
    ("triangle_3_4_5_n7", "triangle_3_4_5", 7),
    ("stepped_pythagorean_n12", "stepped_pythagorean", 12),
    ("square_centred_n2_vertex_hit", "square_centred", 2),  # n = 2 only for the vertex case
)

def picture_of(w, h, fn):
    return (w, h, rows_of(w, h, fn))


# The pictures of the outline cases; their raster covers the bounding box of the outline.
OUTLINE_PICTURES = {
    "flat4x4": picture_of(4, 4, lambda x, y: 77),  # no edge: every weight is 0, the arc positions
    "step8x8": picture_of(8, 8, lambda x, y: 0 if x < 4 else 255),  # a vertical step between columns 3 and 4
    "disc16x16": picture_of(16, 16, disc_and_bar),
}

# (name, polygon, count, picture, d_min um, nail diameter um): the sampling step is min(d_min, diameter) / 10
QUANTILE_CASES = (
    ("square_flat_n5", "square_centred", 5, "flat4x4", 2000, 1500),  # step 150 um, 107 samples
    ("square_step_n5", "square_centred", 5, "step8x8", 2000, 1500),
    ("triangle_disc_n7", "triangle_3_4_5", 7, "disc16x16", 1500, 1000),  # step 100 um, 120 samples
    ("stepped_disc_n12", "stepped_pythagorean", 12, "disc16x16", 2000, 1600),  # step 160 um, 188 samples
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
    for name, poly_name, n, picture_name, d_min, diameter in QUANTILE_CASES:
        poly = POLYGONS[poly_name]
        length = sum(segment_lengths(poly))
        step = sample_step_um(length, d_min, diameter)
        weights = edge_weights(poly, OUTLINE_PICTURES[picture_name], step)
        total, positions = quantile_positions(poly, n, weights, step)
        pw, ph, img = OUTLINE_PICTURES[picture_name]
        cases.append({"name": name, "polygon_um": [list(p) for p in poly], "count": n,
                      "d_min_um": d_min, "nail_diameter_um": diameter, "perimeter_um": length,
                      "step_um": step, "samples": len(weights),
                      "picture": {"name": picture_name, "width": pw, "height": ph, "input": img},
                      "weights": weights, "total_mass": frac_str(total), "positions_um": positions})
    return {"alpha": frac_str(ALPHA), "rho": "(51 + 2 w) / 510 = alpha + w / 255",
            "step": "min(d_min, nail diameter) // 10 um, raised to ceil(length / 1000000) when length / step "
                    "exceeds 1000000 (see sample_step_um)",
            "weight": "w = max of the floored Sobel strength of the blurred picture (0 below 16) within "
                      "Euclidean distance 2 px of the pixel of the sample point s_j = j * step",
            "rule": "sample j covers [j step, (j + 1) step) (the last one ends at the perimeter); nail k at "
                    "F = (k + 1/2) / n of the total mass",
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


def place_nailing_areas(count, shares, caps):
    """Owner decision 7: the largest-remainder allocation comes first; a nailing area above its cap keeps the cap and
    the excess is DROPPED (not redistributed), so the count placed may be lower than the count requested."""
    before = allocate(count, shares)
    capped = [b if c is None else min(b, c) for b, c in zip(before, caps)]
    placed = sum(capped)
    return {
        "allocation_before_cap": before,
        "allocation": capped,
        "excess_dropped": sum(before) - placed,
        "placed": placed,
        "placed_lower_than_requested": placed < count,
    }


def nailing_area_case(name, count, nailing_areas, d_min=None):
    """nailing_areas: list of (share, contour length in um or None for the interior)."""
    shares = [z[0] for z in nailing_areas]
    caps = [z[1] // d_min if (d_min is not None and z[1] is not None) else None for z in nailing_areas]
    case = {
        "name": name,
        "count": count,
        "d_min_um": d_min,
        "nailing_areas": [{"share": share_json(z[0]), "length_um": z[1], "cap": c}
                  for z, c in zip(nailing_areas, caps)],
    }
    case.update(place_nailing_areas(count, shares, caps))
    if sum(shares, Fraction(0)) == 0:
        case["no_nailing_area"] = True
    return case


def nailing_area_allocation_section():
    cases = [
        nailing_area_case("outer_and_two_exclusions", 10, [(16000, 16000), (8000, 8000), (4000, 4000)]),
        nailing_area_case("outer_and_two_exclusions_capped", 10, [(16000, 16000), (8000, 8000), (4000, 4000)], 3000),
        nailing_area_case("equal_lengths_ties_by_index", 5, [(1000, 1000), (1000, 1000), (1000, 1000)]),
        nailing_area_case("cap_binds_excess_dropped", 10, [(3000, 3000), (9000, 9000)], 2000),
        nailing_area_case("zero_length_nailing_area", 6, [(0, 0), (5000, 5000), (5000, 5000)], 2000),
        nailing_area_case("no_nailing_area_selected", 5, [(0, 0), (0, 0)]),
    ]
    return {"rule": "allocation = largest remainder of count * share / sum(share), ties by nailing area index; "
                    "then each contour is capped at floor(length / d_min); the excess is dropped, not "
                    "redistributed, so the count placed may be lower than the count requested",
            "cases": cases}


def density_case(name, count, d_min, nailing_areas):
    """Density shares as R7 gives them (owner correction B of decision 8).

    nailing_areas: ("contour", length in um, mean_rho) or ("interior", area in um2, mean_rho), mean_rho being the mean of
    the density field rho over the nailing area (an input of the case, an exact rational; rho = 1 at density 0 %).
    Expected count of a contour: E = mean_rho x M / d_min, M the length in mm, d_min in mm (dimensionless: the number
    of spacings d_min the nailing area holds at that density). Expected count of the interior: E = mean_rho x A / d_min^2,
    A the area in mm2. The shares are the E_z, then the largest remainder; a contour keeps its cap
    floor(length / d_min) and the excess is dropped (decision 7). The interior has no cap.
    """
    d_mm = Fraction(d_min, 1000)
    shares = []
    caps = []
    out = []
    for kind, size_um, mean_rho in nailing_areas:
        mean_rho = Fraction(mean_rho)
        if kind == "contour":
            measure = Fraction(size_um, 1000)  # mm
            expected = mean_rho * measure / d_mm
            cap = size_um // d_min  # floor(L / d_min), as in R5 (both in um)
            unit = "mm"
        else:
            measure = Fraction(size_um, 10 ** 6)  # mm2
            expected = mean_rho * measure / (d_mm * d_mm)
            cap = None
            unit = "mm2"
        shares.append(expected)
        caps.append(cap)
        out.append({"kind": kind, "input_um_or_um2": size_um, "unit": unit, "measure": frac_str(measure),
                    "mean_rho": frac_str(mean_rho), "expected": frac_str(expected), "cap": cap})
    case = {"name": name, "count": count, "d_min_um": d_min, "nailing_areas": out}
    case.update(place_nailing_areas(count, shares, caps))
    return case


def density_allocation_section():
    cases = [
        # E = 1 x 16 / 2 = 8 for the contour (cap 8); E = 1/2 x 12 / 4 = 3/2 for the interior. Before the cap: 10, 2.
        density_case("contour_and_interior_mm", 12, 2000,
                     [("contour", 16000, Fraction(1)), ("interior", 12000000, Fraction(1, 2))]),
        # E = 8 (cap 8), 1/2 x 12 / 2 = 3 (cap 6), 1 x 12 / 4 = 3: shares 8, 3, 3 give 7, 3, 2.
        density_case("two_contours_and_interior_mm", 12, 2000,
                     [("contour", 16000, Fraction(1)), ("contour", 12000, Fraction(1, 2)),
                      ("interior", 12000000, Fraction(1))]),
    ]
    return {"rule": "mean_rho is an input of each nailing area (the mean of the density field over the nailing area). Expected count "
                    "of a contour = mean_rho x length in mm / d_min (mm); of the interior = mean_rho x area in mm2 / "
                    "d_min^2 (R7, owner correction B); the shares are the expected counts, then the largest "
                    "remainder; a contour is capped at floor(length / d_min); the excess is dropped",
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
    "gaussian": "raw horizontal sums, then the vertical sum with rounding half up: (sum + 128) >> 8 (one shift "
                "of 8 for the 2D kernel, whose sum is 256); borders clamped to the edge pixel",
    "sobel": "on the blurred picture (the Gaussian output); gx = right - left and gy = bottom - top (y down); "
             "m = min(255, (|gx| + |gy|) >> 2); borders clamped; "
             "detector edges = m where m >= 16, else 0",
    "canny": "non-maximum suppression on m > 0; sector horizontal if 2|gy| < |gx|, vertical if 2|gx| < |gy|, "
             "else diagonal by the sign of gx*gy; a pixel is kept when m >= the neighbour at -d and m > the "
             "neighbour at +d; a neighbour outside the picture is 0; hysteresis: candidates m >= low, strong "
             "m >= high, 8-connected growth from the strong pixels; output 255 for an edge, 0 otherwise",
    "outline_arc": "nail k at arc length (k + 1/2) L / n; a vertex belongs to the edge it starts",
    "outline_quantile": "sampling step min(d_min, nail diameter) // 10 um, raised when the sample count would "
                        "exceed 1000000; sample j at arc length j step, mass rho_j = (51 + 2 w_j) / 510 on "
                        "[j step, (j + 1) step); w_j = max of the floored Sobel strength of the blurred picture, "
                        "0 below 16) within Euclidean distance 2 px of the pixel of the sample point; the raster "
                        "covers the bounding box of the outline; a point maps to the cell that contains it, row 0 "
                        "at the top edge, clamped to the raster; pixels outside the raster are not counted",
    "nailing_areas": "largest remainder, then the caps floor(length / d_min); the excess is dropped, not redistributed, "
             "so the count placed may be lower than requested (owner decision 7; R5 does not state the cap rule)",
    "density": "expected count = mean_rho x length in mm / d_min for a contour, mean_rho x area in mm2 / d_min^2 for "
               "the interior (R7, owner correction B; mean_rho is an input of each case); the shares are the expected "
               "counts; then the same largest remainder, caps and drop",
}


def self_checks():
    state, out = splitmix64(0)
    assert out == SPLITMIX_SEED0[0], "SplitMix64 of seed 0 is not the reference first output"
    _, _, m = sobel_stages(rows_of(6, 4, lambda x, y: 0 if x < 3 else 255), 6, 4)
    assert m[1][2] == 255 and m[1][3] == 255, "a 0-to-255 step must give an edge strength of 255"
    _, flat = gaussian_stages(rows_of(4, 4, lambda x, y: 77), 4, 4)
    assert all(v == 77 for row in flat for v in row), "a constant picture must stay constant"
    _, impulse = gaussian_stages(rows_of(5, 5, lambda x, y: 255 if (x, y) == (2, 2) else 0), 5, 5)
    # decision 1: the shift rounds half up; the centre of the impulse is 6 * 6 * 255 = 9180, 9180 / 256 = 35.9
    assert round_shift(128, 8) == 1 and round_shift(127, 8) == 0, "a half rounds up, below a half rounds down"
    assert round_shift(384, 8) == 2 and round_shift(383, 8) == 1
    assert impulse[2][2] == 36 == round_shift(6 * 6 * 255, 8), "impulse response at the centre, rounded"
    assert round_half_away(Fraction(5, 2)) == 3 and round_half_away(Fraction(-5, 2)) == -3
    # decision 4: rho = alpha + w / 255 = (51 + 2 w) / 510 for every weight; 510 = lcm(10, 255), not 1020
    assert all(Fraction(RHO_NUMERATOR_BASE + 2 * w, RHO_DENOMINATOR) == ALPHA + Fraction(w, 255)
               for w in range(256)), "rho = (51 + 2 w) / 510"
    assert RHO_DENOMINATOR == 10 * 255 // math.gcd(10, 255), "510 must be lcm(10, 255)"
    # decision 4: the weight reads the pixels within Euclidean distance 2 (distance 2 yes, 2.83 no)
    probe = rows_of(9, 9, lambda x, y: 255 if (x, y) == (4, 4) else 0)
    assert outline_weight(probe, 9, 9, 4, 2) == 255 and outline_weight(probe, 9, 9, 4, 1) == 0
    assert outline_weight(probe, 9, 9, 2, 2) == 0 and outline_weight(probe, 9, 9, 3, 3) == 255
    # decision 4 (R3): the cell of a point, row 0 at the top edge, the right and bottom edges clamped
    box = (0, 0, 4000, 4000)
    assert pixel_of_point(0, 4000, box, 8, 8) == (0, 0) and pixel_of_point(4000, 0, box, 8, 8) == (7, 7)
    assert pixel_of_point(499, 3600, box, 8, 8) == (0, 0)
    # decision 6: step = min(d_min, diameter) / 10 in whole micrometres; raised above MAX_SAMPLES samples
    assert sample_step_um(16000, 2000, 1500) == 150 and sample_step_um(16000, 1500, 2000) == 150
    assert sample_step_um(12000, 1500, 1000) == 100 and sample_step_um(16000, 2005, 2005) == 200
    assert sample_step_um(10 ** 9, 1500, 1500) == 1000, "1e9 / 150 is above the limit: step = ceil(1e9 / 1e6)"
    assert sample_step_um(MAX_SAMPLES * 150, 1500, 1500) == 150, "exactly MAX_SAMPLES samples: not raised"
    assert sample_step_um(MAX_SAMPLES * 150 + 1, 1500, 1500) == 151
    for length in (10 ** 9, MAX_SAMPLES * 150 + 1):
        assert -(-length // sample_step_um(length, 1500, 1500)) <= MAX_SAMPLES, "the sample count is bounded"
    # decision 7: a nailing area above its cap keeps the cap; the excess is dropped, the count placed is lower
    dropped = place_nailing_areas(10, [1, 1], [3, None])
    assert dropped["allocation"] == [3, 5] and dropped["excess_dropped"] == 2 and dropped["placed_lower_than_requested"]
    # the outline mass of a flat picture is uniform: the quantile positions are the arc-length positions
    square = POLYGONS["square_centred"]
    flat_weights_square = edge_weights(square, OUTLINE_PICTURES["flat4x4"], 150)
    assert all(w == 0 for w in flat_weights_square), "a flat picture has no edge"
    assert quantile_positions(square, 5, flat_weights_square, 150)[1] == arc_positions(square, 5)[1], \
        "flat mass must give the equal arc-length positions"


def build():
    self_checks()
    return {
        "generator": "tools/gen_placement_vectors.py (do not edit by hand: run the generator)",
        "description": "Reference vectors of the placement module (spec 005, research R4 to R7): PRNG, integer "
                       "Gaussian and Sobel, Canny on 16 x 16, outline positions, nailing area allocation. Integer and exact "
                       "rational arithmetic only.",
        "conventions": CONVENTIONS,
        "prng": prng_section(),
        "gaussian": gaussian_section(),
        "sobel": sobel_section(),
        "canny": canny_section(),
        "outline_arc": outline_arc_section(),
        "outline_quantile": outline_quantile_section(),
        "nailing_area_allocation": nailing_area_allocation_section(),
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
