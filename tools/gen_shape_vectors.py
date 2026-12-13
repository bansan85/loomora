#!/usr/bin/env python
"""Independent generator of the shape (outline) reference vectors (spec 004, T048).

For each parameter set of the 11 outline shapes of core/include/loomora_shape.h it computes the expected
area, centroid and bounding box of the resolved outline, WITHOUT any code of the C++ backend and without its
sampling: areas come from closed forms (circle, ellipse, rounded rectangle, regular polygon, star, clover petals
(circle arcs), heart, lens of two circles, circular segments) and, where no closed form is used, from a polygon of 200,000
points of the ideal curve (the backend samples 96 to 800 points). Every value that has both is cross-checked
and the generator fails when they disagree, so the reference does not depend on one derivation.

The geometry follows the contract of the module (the shapes of section 3.2 of the requirements):

  - the outline is drawn in its own units, then stretched (not scaled uniformly) to the bounding box of the
    support, centred at the origin; y points down (screen coordinates);
  - a regular shape (circle, square, regular polygon, star, crescent) fills a square whose side is the shorter
    of width and height; the others fill width x height;
  - rectangle and square are already in mm: only the corner radius (a percentage of the shorter side) matters;
  - the star has `points` points, inner radius `inner_percent` of the outer.
    The clover has `petals` petals (n). The petal at angle x from its axis has radius cos x - cot(alpha) |sin x|
    with alpha = pi / (2 n). The form `through_centre` (default) takes the largest petal radius, and
    `central_disk` takes at least 1/3 of the radius.
    The drop is x = cos t, y = -sin t sin^m(t/2). The crescent is the unit disc minus a disc of
    radius `crescent_percent` % centred `offset_percent` % to the right. The heart is x = 16 sin^3 t,
    y = -(13 cos t - 5 cos 2t - 2 cos 3t - cos 4t).

The output is core/tests/shape/shape_reference.json: the cases (the JSON parameters of loomora_shape_resolve
and the expected values) and the tolerances the C++ test uses. A tolerance is stated per case with the reason:
an outline made of exact vertices must match to 1e-5 relative, a sampled curve to 0.5 % (a regular polygon
inscribed in a circle of N points has an area 1 - (2 pi / N)^2 / 6 times the circle, 0.07 % for N = 96).

Usage:
  python tools/gen_shape_vectors.py --write    generate and write core/tests/shape/shape_reference.json
  python tools/gen_shape_vectors.py --check    fail when the committed file is out of date, or when two
                                               derivations of a value disagree
  python tools/gen_shape_vectors.py --stdout   print the file

Options: --output FILE (default: core/tests/shape/shape_reference.json).
Standard library only. Exit status: 0 ok, 1 a check failed (derivations disagree, stale file), 2 usage error.
"""
from __future__ import print_function

import argparse
import json
import math
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_OUTPUT = os.path.join(ROOT, "core", "tests", "shape", "shape_reference.json")

DENSE = 200000  # points of a numerically integrated ideal curve
TOL_EXACT = 1e-5  # relative: an outline made of exact vertices (the backend rounds to 1e-6 mm)
TOL_SAMPLED = 5e-3  # relative: a sampled curve (96 to 800 samples)
TOL_CENTROID = 5e-3  # of the larger side of the box
TOL_BBOX_MM = 1e-5

REGULAR = ("circle", "square", "regular_polygon", "star", "crescent")

# The defaults of the parameters a shape does not give (the backend uses the same ones).
DEFAULTS = {"sides": 5, "points": 5, "inner_percent": 50, "petals": 3, "form": "through_centre",
            "crescent_percent": 80, "offset_percent": 50, "corner_percent": 0, "exponent": 1}


def case(name, shape, w, h, **extra):
    params = {"shape": shape, "width_mm": w, "height_mm": h}
    params.update(extra)
    return {"name": name, "params": params}


def cases():
    out = []
    # circle: the shorter side wins
    out.append(case("circle 200", "circle", 200, 200))
    out.append(case("circle 10 (minimum)", "circle", 10, 10))
    out.append(case("circle 2000 (maximum)", "circle", 2000, 2000))
    out.append(case("circle 300x200 is round", "circle", 300, 200))
    # ellipse
    out.append(case("ellipse 300x200", "ellipse", 300, 200))
    out.append(case("ellipse 10x2000", "ellipse", 10, 2000))
    out.append(case("ellipse 2000x10", "ellipse", 2000, 10))
    # rectangle: corner radius 0 to 50 %
    out.append(case("rectangle 200x100", "rectangle", 200, 100))
    out.append(case("rectangle 200x100 corner 25", "rectangle", 200, 100, corner_percent=25))
    out.append(case("rectangle 200x100 corner 50 (stadium)", "rectangle", 200, 100, corner_percent=50))
    out.append(case("rectangle 10x10 (minimum)", "rectangle", 10, 10))
    out.append(case("rectangle 2000x2000 corner 50 (maximum)", "rectangle", 2000, 2000, corner_percent=50))
    # square: the shorter side wins
    out.append(case("square 150 (from 200x150)", "square", 200, 150))
    out.append(case("square 10 corner 50 (from 2000x10)", "square", 2000, 10, corner_percent=50))
    out.append(case("square 300 corner 10", "square", 300, 300, corner_percent=10))
    # regular polygon: 3 to 12 sides
    out.append(case("polygon 3 sides", "regular_polygon", 200, 200, sides=3))
    out.append(case("polygon 5 sides", "regular_polygon", 200, 200, sides=5))
    out.append(case("polygon 12 sides (maximum)", "regular_polygon", 2000, 2000, sides=12))
    out.append(case("polygon 4 sides from 10x400", "regular_polygon", 10, 400, sides=4))
    # heart
    out.append(case("heart 200x200", "heart", 200, 200))
    out.append(case("heart 300x250", "heart", 300, 250))
    out.append(case("heart 10x10 (minimum)", "heart", 10, 10))
    out.append(case("heart 2000x2000 (maximum)", "heart", 2000, 2000))
    # drop: exponent 0.5 to 4
    out.append(case("drop m 1", "drop", 200, 300, exponent=1))
    out.append(case("drop m 0.5 (minimum)", "drop", 200, 300, exponent=0.5))
    out.append(case("drop m 2", "drop", 250, 250, exponent=2))
    out.append(case("drop m 4 (maximum)", "drop", 2000, 2000, exponent=4))
    # star: 4 to 12 points, inner radius 1 to 99 %
    out.append(case("star 5 points inner 50", "star", 200, 200, points=5, inner_percent=50))
    out.append(case("star 4 points inner 1 (minimum)", "star", 200, 200, points=4, inner_percent=1))
    out.append(case("star 12 points inner 99 (maximum)", "star", 2000, 2000, points=12, inner_percent=99))
    out.append(case("star 7 points inner 38 from 300x200", "star", 300, 200, points=7, inner_percent=38))
    # clover: 2 to 20 petals, two forms. Without a form the petals meet at the centre.
    out.append(case("clover 2 through_centre (minimum)", "clover", 200, 200, petals=2, form="through_centre"))
    out.append(case("clover 2 central_disk", "clover", 200, 200, petals=2, form="central_disk"))
    for n in (3, 4, 5):
        out.append(case("clover %d through_centre" % n, "clover", 200, 200, petals=n, form="through_centre"))
        out.append(case("clover %d central_disk" % n, "clover", 250, 150, petals=n, form="central_disk"))
    out.append(case("clover 20 through_centre (maximum)", "clover", 200, 200, petals=20, form="through_centre"))
    out.append(case("clover 20 central_disk (maximum)", "clover", 200, 200, petals=20, form="central_disk"))
    out.append({"name": "clover 5 without form (through_centre)",
                "params": {"shape": "clover", "width_mm": 200, "height_mm": 200, "petals": 5}})
    # crescent: inner radius 10 to 100 %, offset 0 to 100 %, the inner circle must cross the outer one
    out.append(case("crescent 80 50", "crescent", 200, 200, crescent_percent=80, offset_percent=50))
    out.append(case("crescent 10 100 (small inner disc)", "crescent", 200, 200,
                    crescent_percent=10, offset_percent=100))
    out.append(case("crescent 100 100 (maximum)", "crescent", 2000, 2000, crescent_percent=100,
                    offset_percent=100))
    out.append(case("crescent 100 1 (thin)", "crescent", 200, 200, crescent_percent=100, offset_percent=1))
    out.append(case("crescent 99 2 (thin) from 300x200", "crescent", 300, 200, crescent_percent=99,
                    offset_percent=2))
    out.append(case("crescent 50 60 (minimum size)", "crescent", 10, 10, crescent_percent=50,
                    offset_percent=60))
    # free silhouette: a polyline in mm, centred, scaled only when a size is given
    l_shape = [[0, 0], [60, 0], [60, 20], [20, 20], [20, 80], [0, 80]]
    out.append({"name": "free L as given", "params": {"shape": "free", "polyline": l_shape}})
    out.append({"name": "free L scaled to 120x160",
                "params": {"shape": "free", "width_mm": 120, "height_mm": 160, "polyline": l_shape}})
    out.append({"name": "free triangle closed by a repeated point",
                "params": {"shape": "free", "polyline": [[10, 10], [110, 10], [60, 90], [10, 10]]}})
    return out


# ---- moments of a polygon -----------------------------------------------------------------------------

def polygon_moments(points):
    """Area, centroid x and y of a closed polygon (shoelace); the orientation is made positive."""
    a = sx = sy = 0.0
    n = len(points)
    for i in range(n):
        x0, y0 = points[i]
        x1, y1 = points[(i + 1) % n]
        cross = x0 * y1 - x1 * y0
        a += cross
        sx += (x0 + x1) * cross
        sy += (y0 + y1) * cross
    a *= 0.5
    cx, cy = sx / (6.0 * a), sy / (6.0 * a)
    return abs(a), cx, cy


def bbox_of(points):
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    return min(xs), min(ys), max(xs), max(ys)


class Natural(object):
    """A shape in its own units: its area, its centroid and its bounding box."""

    def __init__(self, area, cx, cy, box):
        self.area, self.cx, self.cy, self.box = area, cx, cy, box


def dense_curve(fn, period):
    n = DENSE
    return [fn(period * i / n) for i in range(n)]


def agree(what, a, b, tol):
    if abs(a - b) > tol * max(1.0, abs(a), abs(b)):
        raise AssertionError("two derivations of %s disagree: %.12g and %.12g" % (what, a, b))


def numeric_natural(curve):
    area, cx, cy = polygon_moments(curve)
    return Natural(area, cx, cy, bbox_of(curve))


# ---- the natural shapes ---------------------------------------------------------------------------------

def natural_circle():
    # the ideal disc of radius 1
    return Natural(math.pi, 0.0, 0.0, (-1.0, -1.0, 1.0, 1.0))


def natural_regular_polygon(n):
    verts = [(math.cos(-math.pi / 2 + 2 * math.pi * i / n), math.sin(-math.pi / 2 + 2 * math.pi * i / n))
             for i in range(n)]
    area = 0.5 * n * math.sin(2 * math.pi / n)  # n triangles of the circumradius 1
    agree("polygon area", area, polygon_moments(verts)[0], 1e-12)
    return Natural(area, 0.0, 0.0, bbox_of(verts))


def natural_star(n, inner_percent):
    r = inner_percent / 100.0
    verts = []
    for i in range(2 * n):
        rad = 1.0 if i % 2 == 0 else r
        t = -math.pi / 2 + i * math.pi / n
        verts.append((rad * math.cos(t), rad * math.sin(t)))
    area = n * 1.0 * r * math.sin(math.pi / n)  # 2n triangles of area R r sin(pi / n) / 2
    agree("star area", area, polygon_moments(verts)[0], 1e-12)
    return Natural(area, 0.0, 0.0, bbox_of(verts))


def natural_heart():
    def pt(t):
        return (16 * math.sin(t) ** 3,
                -(13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)))
    nat = numeric_natural(dense_curve(pt, 2 * math.pi))
    agree("heart area", nat.area, 180 * math.pi, 1e-9)  # the closed form of this curve
    return Natural(180 * math.pi, nat.cx, nat.cy, nat.box)


def natural_drop(m):
    def pt(t):
        return (math.cos(t), -math.sin(t) * math.sin(t / 2) ** m)
    return numeric_natural(dense_curve(pt, 2 * math.pi))


def clover_integral(alpha, x_end):
    """Integral of (cos x - cot(alpha) sin x)^2 for x from 0 to x_end."""
    c = math.cos(alpha) / math.sin(alpha)
    s2 = math.sin(2 * x_end)
    return (x_end / 2 + s2 / 4 - c * math.sin(x_end) ** 2 + c * c * (x_end / 2 - s2 / 4))


def natural_clover(n, form):
    """The clover of n petals: the petal at angle x from its axis has radius cos x - cot(alpha) |sin x|,
    alpha = pi / (2 n), zero beyond |x| = alpha (each petal is two circle arcs through the centre). The
    form `central_disk` takes at least 1/3 of the radius, so its petals stop on a central disc."""
    alpha = math.pi / (2 * n)
    cot = math.cos(alpha) / math.sin(alpha)
    floor = 1.0 / 3 if form == "central_disk" else 0.0

    def pt(t):
        rho = 0.0
        for k in range(n):
            x = t - 2 * math.pi * k / n
            rho = max(rho, math.cos(x) - cot * abs(math.sin(x)))
        r = max(rho, floor)
        return (r * math.cos(t), r * math.sin(t))
    # Each petal: 1/2 integral of r^2 over its angles, twice the integral over [0, alpha].
    petal_area = clover_integral(alpha, alpha)
    if form == "central_disk":
        # The petal reaches 1/3 at x1 (cos x1 - cot(alpha) sin x1 = 1/3). Inside |x| < x1 the outline is the petal.
        # Outside it is the disc of radius 1/3, over the remaining 2 pi - 2 n x1 radians.
        x1 = math.acos(math.sin(alpha) / 3) - (math.pi / 2 - alpha)
        closed = n * clover_integral(alpha, x1) + (math.pi - n * x1) / 9
    else:
        closed = n * petal_area
    nat = numeric_natural(dense_curve(pt, 2 * math.pi))
    agree("clover area (%s, %d petals)" % (form, n), nat.area, closed, 1e-6)
    return Natural(closed, nat.cx, nat.cy, nat.box)


def segment(radius, half_angle):
    """Area of a circular segment of half-angle `half_angle` and the distance of its centroid from the
    centre of the circle, along the axis of the segment."""
    area = radius * radius * (half_angle - math.sin(half_angle) * math.cos(half_angle))
    dist = 4 * radius * math.sin(half_angle) ** 3 / (3 * (2 * half_angle - math.sin(2 * half_angle)))
    return area, dist


def rotate_to_arc_start(points):
    """The kept points of a ring come in ring order but may wrap around the index 0: start after the
    biggest gap, so that the list is one contiguous arc."""
    n = len(points)
    best, start = -1.0, 0
    for i in range(n):
        g = math.hypot(points[i][0] - points[i - 1][0], points[i][1] - points[i - 1][1])
        if g > best:
            best, start = g, i
    return points[start:] + points[:start]


def natural_crescent(rp, dp):
    r, d = rp / 100.0, dp / 100.0
    if r + d <= 1.0:
        raise AssertionError("a crescent needs crescent_percent + offset_percent > 100")
    # The circles meet at x = xi. The lens (the part of the disc taken away) is the cap of the unit disc
    # beyond the chord plus the cap of the inner disc before it.
    xi = (1 + d * d - r * r) / (2 * d)
    yi = math.sqrt(1 - xi * xi)
    a1, c1 = segment(1.0, math.acos(xi))  # right cap of the unit disc, axis +x
    beta = math.pi - math.acos((xi - d) / r)
    a2, c2 = segment(r, beta)  # left cap of the inner disc, axis -x
    area = math.pi - a1 - a2
    cx = (0.0 - a1 * c1 - a2 * (d - c2)) / area
    # the bounding box: left end of the outer circle, the chord on the right, the top of the outer arc when
    # it is kept (xi >= 0), the top of the inner arc when it is kept (xi > d), or else the tips
    top = max(yi, 1.0 if xi >= 0 else 0.0, r if xi > d else 0.0)
    box = (-1.0, -top, xi, top)
    # numeric cross-check: the discrete construction at high resolution (the outer points kept are those
    # outside the inner disc, the inner points kept are those inside the unit disc)
    n = DENSE
    outer = [(math.cos(2 * math.pi * i / n), math.sin(2 * math.pi * i / n)) for i in range(n)]
    outer = [p for p in outer if math.hypot(p[0] - d, p[1]) >= r]
    inner = [(d + r * math.cos(2 * math.pi * i / n), r * math.sin(2 * math.pi * i / n)) for i in range(n)]
    inner = [p for p in inner if math.hypot(p[0], p[1]) <= 1.0]
    outer = rotate_to_arc_start(outer)
    inner = rotate_to_arc_start(inner)
    if math.hypot(inner[0][0] - outer[-1][0], inner[0][1] - outer[-1][1]) > \
            math.hypot(inner[-1][0] - outer[-1][0], inner[-1][1] - outer[-1][1]):
        inner.reverse()
    numeric = numeric_natural(outer + inner)
    agree("crescent area", area, numeric.area, 1e-4)
    agree("crescent centroid x", cx, numeric.cx, 1e-4)
    agree("crescent centroid y", 0.0, numeric.cy, 1e-4)
    for a, b in zip(box, numeric.box):
        agree("crescent box", a, b, 1e-4)
    return Natural(area, cx, 0.0, box)


# ---- the expected values of a case ------------------------------------------------------------------------

def stretch(nat, width, height):
    """The natural shape stretched to width x height, centred at the origin."""
    x0, y0, x1, y1 = nat.box
    dx, dy = x1 - x0, y1 - y0
    sx, sy = width / dx, height / dy
    return (nat.area * sx * sy,
            ((nat.cx - x0) / dx - 0.5) * width,
            ((nat.cy - y0) / dy - 0.5) * height)


def expected(params):
    shape = params["shape"]
    p = dict(DEFAULTS)
    p.update(params)
    if shape == "free":
        pts = [tuple(float(c) for c in q) for q in p["polyline"]]
        if pts[0] == pts[-1]:
            pts = pts[:-1]
        x0, y0, x1, y1 = bbox_of(pts)
        area, cx, cy = polygon_moments(pts)
        w = float(p["width_mm"]) if "width_mm" in p else x1 - x0
        h = float(p["height_mm"]) if "height_mm" in p else y1 - y0
        a, ccx, ccy = stretch(Natural(area, cx, cy, (x0, y0, x1, y1)), w, h)
        return w, h, a, ccx, ccy, TOL_EXACT
    w, h = float(p["width_mm"]), float(p["height_mm"])
    if shape in REGULAR:
        w = h = min(w, h)
    if shape in ("rectangle", "square"):
        radius = p["corner_percent"] / 100.0 * min(w, h)
        return (w, h, w * h - (4 - math.pi) * radius * radius, 0.0, 0.0,
                TOL_SAMPLED if radius > 0 else TOL_EXACT)
    if shape in ("circle", "ellipse"):
        nat, tol = natural_circle(), TOL_SAMPLED
    elif shape == "regular_polygon":
        nat, tol = natural_regular_polygon(p["sides"]), TOL_EXACT
    elif shape == "star":
        nat, tol = natural_star(p["points"], p["inner_percent"]), TOL_EXACT
    elif shape == "heart":
        nat, tol = natural_heart(), TOL_SAMPLED
    elif shape == "drop":
        nat, tol = natural_drop(p["exponent"]), TOL_SAMPLED
    elif shape == "clover":
        nat, tol = natural_clover(p["petals"], p["form"]), TOL_SAMPLED
    elif shape == "crescent":
        nat, tol = natural_crescent(p["crescent_percent"], p["offset_percent"]), TOL_SAMPLED
    else:
        raise AssertionError("unknown shape " + shape)
    a, cx, cy = stretch(nat, w, h)
    return w, h, a, cx, cy, tol


def build():
    out = []
    for c in cases():
        w, h, area, cx, cy, tol = expected(c["params"])
        out.append({
            "name": c["name"],
            "params": c["params"],
            "width_mm": round(w, 9),
            "height_mm": round(h, 9),
            "area_mm2": round(area, 6),
            "centroid_mm": [round(cx, 6) + 0.0, round(cy, 6) + 0.0],
            "bbox_mm": [round(-w / 2, 9), round(-h / 2, 9), round(w / 2, 9), round(h / 2, 9)],
            "area_tolerance_rel": tol,
        })
    return {
        "generator": "tools/gen_shape_vectors.py --write (do not edit by hand)",
        "description": "Expected area, centroid and bounding box of the resolved outline of each shape, "
                       "computed from closed forms and dense numeric integration of the ideal curve, "
                       "independently of the C++ code. y points down; the origin is the centre of the box; "
                       "width_mm and height_mm are the extents of the resolved outline (a regular shape "
                       "is square).",
        "tolerances": {
            "centroid_fraction_of_larger_side": TOL_CENTROID,
            "bbox_mm": TOL_BBOX_MM,
            "area_tolerance_rel_why": "1e-5: the outline is made of exact vertices (rounded by the backend to "
                                      "1e-6 mm); 5e-3: a sampled curve (96 to 800 samples; a circle of 96 "
                                      "samples is 7e-4 short)",
        },
        "cases": out,
    }


def render(doc):
    return json.dumps(doc, indent=1) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_shape_vectors.py",
        description="Independent generator of the shape (outline) reference vectors "
                    "(core/tests/shape/shape_reference.json).")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--write", action="store_true", help="generate and write the reference file")
    group.add_argument("--check", action="store_true",
                       help="fail when the committed file is out of date or two derivations disagree")
    group.add_argument("--stdout", action="store_true", help="print the reference file")
    parser.add_argument("--output", default=DEFAULT_OUTPUT, help="the reference file (default: %(default)s)")
    args = parser.parse_args(argv)
    try:
        text = render(build())
    except AssertionError as err:
        print("FAIL gen_shape_vectors.py: %s" % err, file=sys.stderr)
        return 1
    if args.stdout:
        sys.stdout.write(text)
        return 0
    if args.write:
        with open(args.output, "w", newline="\n") as f:
            f.write(text)
        print("wrote %s" % args.output)
        return 0
    try:
        with open(args.output, "r", newline="") as f:
            current = f.read()
    except IOError:
        current = None
    if current is None or current.replace("\r\n", "\n") != text:  # a checkout may convert line ends
        print("FAIL %s is out of date: run python tools/gen_shape_vectors.py --write" % args.output,
              file=sys.stderr)
        return 1
    print("ok: %s is current" % args.output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
