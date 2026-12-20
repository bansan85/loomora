"""Generate supports-exploded.svg, the exploded 3D view of the Supports tab.

Run: python gen_supports_exploded.py
The SVG is written next to this script. Only the standard library is used.

The view shows, from bottom to top: the square support, the heart-shaped
plate that holds the nail layout, the nails and the thread path. The
camera turns 30 degrees around the vertical axis and sits at a grazing
20 degree elevation. The distance between two layers is halved on Z, so
the projections may overlap on screen.
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from pathlib import Path
from typing import Final

BOARD_SIDE: Final = 300.0             # side of the square board
BOARD_THICKNESS: Final = 12.0         # board thickness
HEART_THICKNESS: Final = 3.0          # heart plate thickness
PIN_LENGTH: Final = 28.0              # nail length above the nail layer
NAIL_COUNT: Final = 48                # nails on the heart outline
HEART_SCALE: Final = 7.5              # board units per heart unit
CANVAS_MARGIN: Final = 32.0           # empty space around the drawing
LAYER_GAP: Final = 36.0               # screen gap used to place the layers
AZIMUTH: Final = math.radians(30)     # camera turned around the vertical axis
ELEVATION: Final = math.radians(20)   # grazing elevation
ACCENT: Final = "#0078D4"
NAIL_GREY: Final = "#808080"
BLACK: Final = "#000000"
BOARD_SIDE_GREY: Final = "#D9D9D9"

OUT: Final = Path(__file__).resolve().with_name("supports-exploded.svg")

SIN_AZ, COS_AZ = math.sin(AZIMUTH), math.cos(AZIMUTH)
SIN_EL, COS_EL = math.sin(ELEVATION), math.cos(ELEVATION)

Point = tuple[float, float]


@dataclass(frozen=True, slots=True)
class View:
    """Screen placement of the drawing: lowest x and highest screen height."""

    min_x: float
    top_up: float


def f2(value: float) -> str:
    """Format a number with at most two decimals, without trailing zeros."""
    return f"{value:.2f}".rstrip("0").rstrip(".")


def screen_x(x: float, y: float) -> float:
    """Horizontal screen coordinate of a board point (camera right vector)."""
    return x * COS_AZ + y * SIN_AZ


def screen_up(x: float, y: float, z: float) -> float:
    """Height on screen of a 3D point, positive is up (camera up vector)."""
    return -x * SIN_EL * SIN_AZ + y * SIN_EL * COS_AZ + z * COS_EL


def depth(x: float, y: float, z: float) -> float:
    """Distance toward the viewer, larger is nearer."""
    return x * COS_EL * SIN_AZ - y * COS_EL * COS_AZ + z * SIN_EL


def heart_point(t: float) -> Point:
    """Point of the heart curve for the parameter t, in heart units."""
    x = 16 * math.sin(t) ** 3
    y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
    return x, y


def heart_outline() -> list[Point]:
    """Return the heart outline on the board, in board units.

    Raises:
        ValueError: if the heart does not fit inside the board with a margin.
    """
    raw = [heart_point(2 * math.pi * k / 4000) for k in range(4000)]
    y_mid = (max(y for _, y in raw) + min(y for _, y in raw)) / 2
    outline = [
        (BOARD_SIDE / 2 + HEART_SCALE * x, BOARD_SIDE / 2 + HEART_SCALE * (y - y_mid))
        for x, y in raw
    ]
    margin = 12.0
    if not all(
        margin <= x <= BOARD_SIDE - margin and margin <= y <= BOARD_SIDE - margin
        for x, y in outline
    ):
        raise ValueError("the heart layout does not fit the board")
    return outline


def point_in_polygon(px: float, py: float, poly: list[Point]) -> bool:
    """Ray casting test of a point against a closed polygon."""
    inside = False
    n = len(poly)
    for i in range(n):
        (x1, y1), (x2, y2) = poly[i], poly[(i + 1) % n]
        if (y1 > py) != (y2 > py) and px < (x2 - x1) * (py - y1) / (y2 - y1) + x1:
            inside = not inside
    return inside


def segment_inside(p: Point, q: Point, poly: list[Point]) -> bool:
    """Tell whether the segment pq stays inside the polygon (sampled)."""
    return all(
        point_in_polygon(p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1]), poly)
        for t in (k / 150 for k in range(1, 150))
    )


def nail_positions(poly: list[Point], count: int) -> list[Point]:
    """Place count nails at equal arc length along the closed polygon."""
    cum = [0.0]
    for (x0, y0), (x1, y1) in zip(poly, poly[1:] + poly[:1]):
        cum.append(cum[-1] + math.hypot(x1 - x0, y1 - y0))
    nails: list[Point] = []
    j = 0
    for k in range(count):
        target = cum[-1] * k / count
        while cum[j + 1] < target:
            j += 1
        seg = cum[j + 1] - cum[j]
        f = 0.0 if seg == 0 else (target - cum[j]) / seg
        p, q = poly[j], poly[(j + 1) % len(poly)]
        nails.append((p[0] + f * (q[0] - p[0]), p[1] + f * (q[1] - p[1])))
    return nails


def string_links(count: int) -> list[tuple[int, int]]:
    """Candidate strings between nails, from two link rules, without duplicates."""
    links: list[tuple[int, int]] = []
    seen: set[frozenset[int]] = set()
    for mul, add in [(17, 5), (7, 13)]:
        for i in range(count):
            k2 = (i * mul + add) % count
            key = frozenset((i, k2))
            if k2 != i and key not in seen:
                seen.add(key)
                links.append((i, k2))
    return links


def polygon_area(poly: list[Point]) -> float:
    """Signed area of a closed polygon, positive when counter-clockwise."""
    return sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(poly, poly[1:] + poly[:1])) / 2


def layer_heights(poly: list[Point], nails: list[Point], strings: list[tuple[int, int]]) -> tuple[float, float, float]:
    """Return the Z of the heart plate, the nail layer and the thread layer."""
    board = [(0.0, 0.0), (BOARD_SIDE, 0.0), (BOARD_SIDE, BOARD_SIDE), (0.0, BOARD_SIDE)]

    def high(points: list[Point], z0: float, dz: float) -> float:
        return max(screen_up(x, y, z0 + dz) for x, y in points)

    def base(points: list[Point]) -> float:
        return min(screen_up(x, y, 0.0) for x, y in points)

    board_high = high(board, 0.0, BOARD_THICKNESS)
    z_heart = (board_high + LAYER_GAP - base(poly)) / COS_EL
    heart_high = high(poly, z_heart, HEART_THICKNESS)
    z_nails = (heart_high + LAYER_GAP - base(nails)) / COS_EL
    nails_high = high(nails, z_nails, PIN_LENGTH)
    thread_points = [p for i, k in strings for p in (nails[i], nails[k])]
    z_threads = (nails_high + LAYER_GAP - base(thread_points)) / COS_EL

    # Halve the distance between two layers, measured along Z
    gap_heart = z_heart - BOARD_THICKNESS
    gap_nails = z_nails - (z_heart + HEART_THICKNESS)
    gap_threads = z_threads - (z_nails + PIN_LENGTH)
    z_heart = BOARD_THICKNESS + gap_heart / 2
    z_nails = z_heart + HEART_THICKNESS + gap_nails / 2
    z_threads = z_nails + PIN_LENGTH + gap_threads / 2
    return z_heart, z_nails, z_threads


def project(view: View, x: float, y: float, z: float) -> tuple[str, str]:
    """Screen coordinates of a 3D point, as SVG strings."""
    return (
        f2(screen_x(x, y) - view.min_x + CANVAS_MARGIN),
        f2(view.top_up - screen_up(x, y, z) + CANVAS_MARGIN),
    )


def point_attr(view: View, x: float, y: float, z: float) -> str:
    """SVG point of a 3D point, as 'x,y'."""
    sx, sy = project(view, x, y, z)
    return f"{sx},{sy}"


def build_svg() -> str:
    """Build the whole SVG document."""
    poly = heart_outline()
    nails = nail_positions(poly, NAIL_COUNT)
    strings = [
        (i, k) for i, k in string_links(NAIL_COUNT)
        if segment_inside(nails[i], nails[k], poly)
    ]
    z_heart, z_nails, z_threads = layer_heights(poly, nails, strings)

    board = [(0.0, 0.0), (BOARD_SIDE, 0.0), (BOARD_SIDE, BOARD_SIDE), (0.0, BOARD_SIDE)]
    thread_points = [p for i, k in strings for p in (nails[i], nails[k])]
    top_up = max(
        [screen_up(x, y, 0.0) for x, y in board]
        + [screen_up(x, y, z_threads) for x, y in thread_points]
    )
    bottom_up = min(screen_up(x, y, 0.0) for x, y in board)
    min_x = min(screen_x(x, y) for x, y in board)
    view = View(min_x=min_x, top_up=top_up)
    width = max(screen_x(x, y) for x, y in board) - min_x + 2 * CANVAS_MARGIN
    height = top_up - bottom_up + 2 * CANVAS_MARGIN

    def pt(x: float, y: float, z: float) -> str:
        return point_attr(view, x, y, z)

    # Heart plate: only the sides facing the viewer are drawn
    area = polygon_area(poly)
    sub = poly[::4]
    side_paths = []
    for (x0, y0), (x1, y1) in zip(sub, sub[1:] + sub[:1]):
        dx, dy = x1 - x0, y1 - y0
        nx, ny = (dy, -dx) if area > 0 else (-dy, dx)
        if nx * SIN_AZ - ny * COS_AZ > 0:
            side_paths.append(
                f'    <path d="M {pt(x0, y0, z_heart)} L {pt(x1, y1, z_heart)} '
                f'L {pt(x1, y1, z_heart + HEART_THICKNESS)} L {pt(x0, y0, z_heart + HEART_THICKNESS)} Z"/>'
            )
    heart_top = "M " + " L ".join(pt(x, y, z_heart + HEART_THICKNESS) for x, y in sub) + " Z"

    # Nails: pins with a head, painted far to near
    pins = []
    for x, y in nails:
        bx, by = project(view, x, y, z_nails)
        tx, ty = project(view, x, y, z_nails + PIN_LENGTH)
        pins.append((
            depth(x, y, z_nails + PIN_LENGTH),
            f'    <line x1="{bx}" y1="{by}" x2="{tx}" y2="{ty}"/>\n'
            f'    <circle cx="{tx}" cy="{ty}" r="2.5"/>',
        ))
    pins.sort(key=lambda item: item[0])
    pin_svg = "\n".join(item[1] for item in pins)

    string_svg = "\n".join(
        f'    <line x1="{project(view, *nails[i], z_threads)[0]}" y1="{project(view, *nails[i], z_threads)[1]}" '
        f'x2="{project(view, *nails[k], z_threads)[0]}" y2="{project(view, *nails[k], z_threads)[1]}"/>'
        for i, k in strings
    )
    side_svg = "\n".join(side_paths)

    return f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="{f2(width)}" height="{f2(height)}" viewBox="0 0 {f2(width)} {f2(height)}" role="img" aria-labelledby="title desc">
  <title id="title">Support in exploded 3D view</title>
  <desc id="desc">Exploded 3D view from bottom to top: the square support, the black heart plate, the grey nails and the black thread path.</desc>
  <g id="level-0-support">
    <polygon points="{pt(0, 0, 0)} {pt(BOARD_SIDE, 0, 0)} {pt(BOARD_SIDE, 0, BOARD_THICKNESS)} {pt(0, 0, BOARD_THICKNESS)}" fill="{BOARD_SIDE_GREY}"/>
    <polygon points="{pt(BOARD_SIDE, 0, 0)} {pt(BOARD_SIDE, BOARD_SIDE, 0)} {pt(BOARD_SIDE, BOARD_SIDE, BOARD_THICKNESS)} {pt(BOARD_SIDE, 0, BOARD_THICKNESS)}" fill="{BOARD_SIDE_GREY}"/>
    <polygon points="{pt(0, 0, BOARD_THICKNESS)} {pt(BOARD_SIDE, 0, BOARD_THICKNESS)} {pt(BOARD_SIDE, BOARD_SIDE, BOARD_THICKNESS)} {pt(0, BOARD_SIDE, BOARD_THICKNESS)}" fill="#FFFFFF" stroke="{ACCENT}" stroke-width="4" stroke-linejoin="round"/>
  </g>
  <g id="level-1-heart" fill="{BLACK}">
{side_svg}
    <path d="{heart_top}"/>
  </g>
  <g id="level-2-nails" stroke="{NAIL_GREY}" stroke-width="2" fill="{NAIL_GREY}">
{pin_svg}
  </g>
  <g id="level-3-threads" stroke="{BLACK}" stroke-width="1">
{string_svg}
  </g>
</svg>
'''


def main() -> int:
    """Write the SVG next to this script."""
    OUT.write_text(build_svg(), encoding="utf-8")
    print(f"written {OUT}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
