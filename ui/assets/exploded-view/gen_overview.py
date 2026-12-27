"""Generate the exploded 3D view of the Supports tab, one SVG per layer.

Run: python gen_overview.py [--numbers]
The SVGs are written next to this script. Only the standard library is used.

overview-plain.svg is the base picture: every layer is muted, and it is always shown.
overview-<layer>.svg is an overlay: only that layer, in blue, on a transparent
background. It has the coordinates and viewBox of the plain picture, so it lays
over the plain picture, and only the layer changes when it blinks.

The view has five layers, from bottom to top: the square support, the
heart-shaped plate that holds the nail layout, the nails, the string path and
the spool. The string path ends in an S-shaped string that runs onto the
spool. The camera turns 30 degrees around the vertical axis and sits at a
grazing 20 degree elevation.

In the full picture, the highlighted layer is bold and coloured, and the other
layers are thin and very light grey. The string from the spool to the heart is
never highlighted. The spool is light grey unless it is the highlighted layer.
With --numbers, each layer also gets overview-<layer>-numbered.svg: the full
picture with a numbered circle beside the drawing that gives the number of the
highlighted layer. The number is drawn with strokes: WinUI 3 ignores SVG text.
"""

from __future__ import annotations

import argparse
import math
from collections.abc import Callable
from dataclasses import dataclass
from enum import Enum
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
BOARD_GAP_SCALE: Final = 0.5 * 1.15 * 0.85  # kept share of the board gap: half, +15%, -15%
LAYER_GAP_SCALE: Final = 0.5 * 1.15 * 1.15  # kept share of the upper gaps: half, +15%, +15%
AZIMUTH: Final = math.radians(30)     # camera turned around the vertical axis
ELEVATION: Final = math.radians(20)   # grazing elevation
ACCENT: Final = "#0078D4"             # colour of the highlighted layer
BLACK: Final = "#000000"              # colour of the caption: circle and number
MUTED_GREY: Final = "#B3B3B3"         # colour of the layers that are not highlighted
MUTED_WIDTH: Final = 0.5              # line width of the layers that are not highlighted
SUPPORT_TOP_FILL: Final = "#FFFFFF"   # fill of the support top in the full picture, none in an overlay
PIN_HEAD_RADIUS: Final = 2.5          # pin head radius when the nails are not highlighted
HIGHLIGHT_PIN_HEAD_RADIUS: Final = 3.5  # pin head radius when the nails are highlighted
CAPTION_GAP: Final = 24.0             # space between the drawing and the caption
CAPTION_ROOM: Final = 130.0           # width kept on the right for the caption
BADGE_LINE_WIDTH: Final = 2.0         # outline width of the numbered circle
BADGE_RADIUS: Final = 34.0            # radius of the numbered circle
BADGE_DIGIT_HEIGHT: Final = 39.0      # height of the digits in the circle
BADGE_DIGIT_STROKE: Final = 5.0       # stroke width of the digits
SPOOL_X: Final = 449.0               # board x of the spool centre: 1.3 times the former 230 from the board centre
SPOOL_Y: Final = BOARD_SIDE / 2      # board y of the spool centre
SPOOL_SCALE: Final = 3.2             # SVG units per unit of the 16 unit spool icon
SPOOL_STROKE: Final = 1.6            # stroke width of the spool outline and wound lines

OUT_DIR: Final = Path(__file__).resolve().parent

SIN_AZ, COS_AZ = math.sin(AZIMUTH), math.cos(AZIMUTH)
SIN_EL, COS_EL = math.sin(ELEVATION), math.cos(ELEVATION)

Point = tuple[float, float]
PointFormatter = Callable[[float, float, float], str]
BOARD_CORNERS: Final[list[Point]] = [(0.0, 0.0), (BOARD_SIDE, 0.0), (BOARD_SIDE, BOARD_SIDE), (0.0, BOARD_SIDE)]


class Layer(Enum):
    """A layer of the view. Its value names the file of the layer, when the layer has one."""

    SUPPORT = "support"
    HEART = "image"
    NAILS = "nails"
    STRINGS = "strings"
    SPOOL = "spool"


# The nails layer has no picture of its own: the String tab shows the strings layer. It keeps its number.
WRITTEN_LAYERS: Final = tuple(layer for layer in Layer if layer is not Layer.NAILS)

LAYER_NAMES: Final = {
    Layer.SUPPORT: "Support",
    Layer.HEART: "Image",
    Layer.NAILS: "Nails",
    Layer.STRINGS: "Strings",
    Layer.SPOOL: "Spool",
}
LAYER_NUMBERS: Final = {
    Layer.SUPPORT: 1,
    Layer.HEART: 2,
    Layer.NAILS: 3,
    Layer.STRINGS: 4,
    Layer.SPOOL: 5,
}
HIGHLIGHT_WIDTH: Final = {
    Layer.SUPPORT: 4.0,
    Layer.HEART: 2.5,
    Layer.NAILS: 2.5,
    Layer.STRINGS: 2.0,
    Layer.SPOOL: 2.0,
}


@dataclass(frozen=True, slots=True)
class View:
    """Screen placement of the drawing: lowest x and highest screen height."""

    min_x: float
    top_up: float


@dataclass(frozen=True, slots=True)
class Placement:
    """The placed layers: the heart plate, its nails and strings, and the canvas around them."""

    poly: list[Point]
    nails: list[Point]
    strings: list[tuple[int, int]]
    z_heart: float
    z_nails: float
    z_strings: float
    view: View
    width: float
    height: float
    caption_x: float

    def point(self, x: float, y: float, z: float) -> str:
        """SVG point of a 3D point on this canvas, as 'x,y'."""
        return point_attr(self.view, x, y, z)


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
    """Return the Z of the heart plate, the nail layer and the string layer."""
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
    string_points = [p for i, k in strings for p in (nails[i], nails[k])]
    z_strings = (nails_high + LAYER_GAP - base(string_points)) / COS_EL

    # Scale the distance between two layers, measured along Z
    gap_heart = z_heart - BOARD_THICKNESS
    gap_nails = z_nails - (z_heart + HEART_THICKNESS)
    gap_strings = z_strings - (z_nails + PIN_LENGTH)
    z_heart = BOARD_THICKNESS + gap_heart * BOARD_GAP_SCALE
    z_nails = z_heart + HEART_THICKNESS + gap_nails * LAYER_GAP_SCALE
    z_strings = z_nails + PIN_LENGTH + gap_strings * LAYER_GAP_SCALE
    return z_heart, z_nails, z_strings


def project_xy(view: View, x: float, y: float, z: float) -> tuple[float, float]:
    """Screen coordinates of a 3D point, in SVG units."""
    return (
        screen_x(x, y) - view.min_x + CANVAS_MARGIN,
        view.top_up - screen_up(x, y, z) + CANVAS_MARGIN,
    )


def project(view: View, x: float, y: float, z: float) -> tuple[str, str]:
    """Screen coordinates of a 3D point, as SVG strings."""
    sx, sy = project_xy(view, x, y, z)
    return f2(sx), f2(sy)


def point_attr(view: View, x: float, y: float, z: float) -> str:
    """SVG point of a 3D point, as 'x,y'."""
    sx, sy = project(view, x, y, z)
    return f"{sx},{sy}"


def paint(layer: Layer, highlight: Layer | None) -> tuple[str, float]:
    """Colour and line width of a layer: bold and coloured if it is the highlight."""
    if layer is highlight:
        return ACCENT, HIGHLIGHT_WIDTH[layer]
    return MUTED_GREY, MUTED_WIDTH


def support_svg(pt: PointFormatter, highlight: Layer | None, top_fill: str = SUPPORT_TOP_FILL) -> str:
    """The square support: two visible sides and a top face with an edge.

    The top face takes top_fill: white in the full picture, none in an overlay,
    so the plain picture shows through it.
    """
    colour, width = paint(Layer.SUPPORT, highlight)
    return f'''  <g id="level-0-support">
    <polygon points="{pt(0, 0, 0)} {pt(BOARD_SIDE, 0, 0)} {pt(BOARD_SIDE, 0, BOARD_THICKNESS)} {pt(0, 0, BOARD_THICKNESS)}" fill="{colour}"/>
    <polygon points="{pt(BOARD_SIDE, 0, 0)} {pt(BOARD_SIDE, BOARD_SIDE, 0)} {pt(BOARD_SIDE, BOARD_SIDE, BOARD_THICKNESS)} {pt(BOARD_SIDE, 0, BOARD_THICKNESS)}" fill="{colour}"/>
    <polygon points="{pt(0, 0, BOARD_THICKNESS)} {pt(BOARD_SIDE, 0, BOARD_THICKNESS)} {pt(BOARD_SIDE, BOARD_SIDE, BOARD_THICKNESS)} {pt(0, BOARD_SIDE, BOARD_THICKNESS)}" fill="{top_fill}" stroke="{colour}" stroke-width="{f2(width)}" stroke-linejoin="round"/>
  </g>'''


def heart_svg(pt: PointFormatter, poly: list[Point], z_heart: float, highlight: Layer | None) -> str:
    """The heart plate: only the sides facing the viewer are drawn, then its top."""
    colour, width = paint(Layer.HEART, highlight)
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
    side_svg = "\n".join(side_paths)
    return f'''  <g id="level-1-heart" fill="{colour}">
{side_svg}
    <path d="{heart_top}" stroke="{colour}" stroke-width="{f2(width)}" stroke-linejoin="round"/>
  </g>'''


def nails_svg(view: View, nails: list[Point], z_nails: float, highlight: Layer | None) -> str:
    """The nails: pins with a head, painted far to near."""
    colour, width = paint(Layer.NAILS, highlight)
    head_radius = HIGHLIGHT_PIN_HEAD_RADIUS if highlight is Layer.NAILS else PIN_HEAD_RADIUS
    pins = []
    for x, y in nails:
        bx, by = project(view, x, y, z_nails)
        tx, ty = project(view, x, y, z_nails + PIN_LENGTH)
        pins.append((
            depth(x, y, z_nails + PIN_LENGTH),
            f'    <line x1="{bx}" y1="{by}" x2="{tx}" y2="{ty}"/>\n'
            f'    <circle cx="{tx}" cy="{ty}" r="{f2(head_radius)}"/>',
        ))
    pins.sort(key=lambda item: item[0])
    pin_svg = "\n".join(item[1] for item in pins)
    return f'''  <g id="level-2-nails" stroke="{colour}" stroke-width="{f2(width)}" fill="{colour}">
{pin_svg}
  </g>'''


def spool_centre(view: View, z_strings: float) -> Point:
    """Centre of the spool icon, in SVG units."""
    return project_xy(view, SPOOL_X, SPOOL_Y, z_strings)


def spool_box(z_strings: float) -> tuple[float, float, float, float]:
    """Screen box of the spool icon as (left, right, top, bottom), in screen units.

    The icon is 16 units wide and its flanges are 14 units high.
    """
    cx = screen_x(SPOOL_X, SPOOL_Y)
    cy = screen_up(SPOOL_X, SPOOL_Y, z_strings)
    return cx - 8 * SPOOL_SCALE, cx + 8 * SPOOL_SCALE, cy + 7 * SPOOL_SCALE, cy - 7 * SPOOL_SCALE


def s_string_svg(view: View, nails: list[Point], z_strings: float) -> str:
    """The S-shaped string: from the nail furthest right to the left side of the spool."""
    start = max(nails, key=lambda p: screen_x(p[0], p[1]))
    x0, y0 = project_xy(view, start[0], start[1], z_strings)
    cx, cy = spool_centre(view, z_strings)
    x1, y1 = cx - 5.5 * SPOOL_SCALE, cy
    xm = (x0 + x1) / 2
    # The string to the spool is never highlighted.
    return f'    <path d="M {f2(x0)},{f2(y0)} C {f2(xm)},{f2(y0)} {f2(xm)},{f2(y1)} {f2(x1)},{f2(y1)}" fill="none" stroke="{MUTED_GREY}" stroke-width="{f2(MUTED_WIDTH)}"/>'


def string_lines_svg(view: View, nails: list[Point], strings: list[tuple[int, int]], z_strings: float) -> str:
    """One straight line per string, between its two nails on the string layer."""
    return "\n".join(
        f'    <line x1="{project(view, *nails[i], z_strings)[0]}" y1="{project(view, *nails[i], z_strings)[1]}" '
        f'x2="{project(view, *nails[k], z_strings)[0]}" y2="{project(view, *nails[k], z_strings)[1]}"/>'
        for i, k in strings
    )


def strings_svg(
    view: View,
    nails: list[Point],
    strings: list[tuple[int, int]],
    z_strings: float,
    highlight: Layer | None,
) -> str:
    """The string path: one straight line per string, then the S-shaped string onto the spool."""
    colour, width = paint(Layer.STRINGS, highlight)
    return f'''  <g id="level-3-strings" stroke="{colour}" stroke-width="{f2(width)}">
{string_lines_svg(view, nails, strings, z_strings)}
{s_string_svg(view, nails, z_strings)}
  </g>'''


def strings_overlay_svg(view: View, nails: list[Point], strings: list[tuple[int, int]], z_strings: float) -> str:
    """The strings overlay: the straight strings in blue. The string to the spool is never highlighted, so it is left out."""
    return f'''  <g id="level-3-strings" stroke="{ACCENT}" stroke-width="{f2(HIGHLIGHT_WIDTH[Layer.STRINGS])}">
{string_lines_svg(view, nails, strings, z_strings)}
  </g>'''


def spool_svg(view: View, z_strings: float, highlight: Layer | None) -> str:
    """The spool, drawn as the Spools tab icon: two flanges, a body and three wound lines."""
    colour, _ = paint(Layer.SPOOL, highlight)
    cx, cy = spool_centre(view, z_strings)
    s = SPOOL_SCALE
    wound = "\n".join(
        f'    <line x1="{f2(x)}" y1="{f2(cy - 3.5 * s)}" x2="{f2(x)}" y2="{f2(cy + 3.5 * s)}" stroke-width="{f2(SPOOL_STROKE)}"/>'
        for x in (cx - 2.5 * s, cx + 0.5 * s, cx + 3.5 * s)
    )
    return f'''  <g id="spool" stroke="{colour}" fill="{colour}">
    <rect x="{f2(cx - 8 * s)}" y="{f2(cy - 7 * s)}" width="{f2(2 * s)}" height="{f2(14 * s)}" stroke="none"/>
    <rect x="{f2(cx + 6 * s)}" y="{f2(cy - 7 * s)}" width="{f2(2 * s)}" height="{f2(14 * s)}" stroke="none"/>
    <rect x="{f2(cx - 5.5 * s)}" y="{f2(cy - 3.5 * s)}" width="{f2(11 * s)}" height="{f2(7 * s)}" fill="none" stroke-width="{f2(SPOOL_STROKE)}"/>
{wound}
  </g>'''


def arc_points(cx: float, cy: float, r: float, a0: float, a1: float, n: int) -> list[Point]:
    """Return the n + 1 points of a circle arc, from angle a0 to angle a1 in degrees."""
    points: list[Point] = []
    for k in range(n + 1):
        angle = math.radians(a0 + (a1 - a0) * k / n)
        points.append((cx + r * math.cos(angle), cy + r * math.sin(angle)))
    return points


# Strokes of the digits 1 to 5 in a unit box, y up, digit centred at x 0.3
DIGIT_STROKES: Final[dict[int, list[list[Point]]]] = {
    1: [[(0.12, 0.80), (0.36, 1.00), (0.36, 0.00)]],
    2: [arc_points(0.30, 0.72, 0.28, 160, -30, 12) + [(0.02, 0.00), (0.58, 0.00)]],
    3: [arc_points(0.28, 0.75, 0.25, 150, -90, 12) + arc_points(0.28, 0.25, 0.25, 90, -150, 14)],
    4: [[(0.42, 0.00), (0.42, 1.00), (0.02, 0.30), (0.58, 0.30)]],
    5: [[(0.56, 1.00), (0.10, 1.00), (0.06, 0.58)] + arc_points(0.30, 0.34, 0.34, 135, -140, 16)],
}


def digit_svg(number: int, cx: float, cy: float) -> str:
    """Group of strokes that draws the digit, centred on the point cx, cy."""
    paths: list[str] = []
    for stroke in DIGIT_STROKES[number]:
        points = " L ".join(
            f"{f2(cx + (u - 0.3) * BADGE_DIGIT_HEIGHT)},{f2(cy - (v - 0.5) * BADGE_DIGIT_HEIGHT)}"
            for u, v in stroke
        )
        paths.append(f'      <path d="M {points}"/>')
    body = "\n".join(paths)
    return f'''    <g id="number-{number}" fill="none" stroke="{BLACK}" stroke-width="{f2(BADGE_DIGIT_STROKE)}" stroke-linecap="round" stroke-linejoin="round">
{body}
    </g>'''


def caption_svg(view: View, anchor: tuple[float, float, float], number: int, badge_x: float) -> str:
    """Numbered circle at the height of the anchor point.

    Only the screen height of the anchor is used.
    """
    _, anchor_y = project_xy(view, *anchor)
    centre_x = badge_x + BADGE_RADIUS
    return f'''  <g id="caption" stroke="{BLACK}" fill="none">
    <circle cx="{f2(centre_x)}" cy="{f2(anchor_y)}" r="{f2(BADGE_RADIUS)}" stroke-width="{f2(BADGE_LINE_WIDTH)}"/>
{digit_svg(number, centre_x, anchor_y)}
  </g>'''


def place_layers() -> Placement:
    """Place the heart, the nails, the strings and the spool, then fit the screen view and the canvas around them."""
    poly = heart_outline()
    nails = nail_positions(poly, NAIL_COUNT)
    strings = [
        (i, k) for i, k in string_links(NAIL_COUNT)
        if segment_inside(nails[i], nails[k], poly)
    ]
    z_heart, z_nails, z_strings = layer_heights(poly, nails, strings)

    string_points = [p for i, k in strings for p in (nails[i], nails[k])]
    spool_left, spool_right, spool_top, spool_bottom = spool_box(z_strings)
    board_x = [screen_x(x, y) for x, y in BOARD_CORNERS]
    top_up = max(
        [screen_up(x, y, 0.0) for x, y in BOARD_CORNERS]
        + [screen_up(x, y, z_strings) for x, y in string_points]
        + [spool_top]
    )
    bottom_up = min([screen_up(x, y, 0.0) for x, y in BOARD_CORNERS] + [spool_bottom])
    min_x = min(board_x + [spool_left])
    drawing_width = max(board_x + [spool_right]) - min_x + 2 * CANVAS_MARGIN
    return Placement(
        poly=poly,
        nails=nails,
        strings=strings,
        z_heart=z_heart,
        z_nails=z_nails,
        z_strings=z_strings,
        view=View(min_x=min_x, top_up=top_up),
        width=drawing_width + CAPTION_ROOM,
        height=top_up - bottom_up + 2 * CANVAS_MARGIN,
        caption_x=drawing_width - CANVAS_MARGIN + CAPTION_GAP,
    )


def anchor_of(placement: Placement, layer: Layer) -> tuple[float, float, float]:
    """The point of a layer that the numbered circle is level with: its point furthest right on screen."""
    string_points = [p for i, k in placement.strings for p in (placement.nails[i], placement.nails[k])]
    tops = {
        Layer.SUPPORT: [(x, y, BOARD_THICKNESS) for x, y in BOARD_CORNERS],
        Layer.HEART: [(x, y, placement.z_heart + HEART_THICKNESS) for x, y in placement.poly],
        Layer.NAILS: [(x, y, placement.z_nails + PIN_LENGTH) for x, y in placement.nails],
        Layer.STRINGS: [(x, y, placement.z_strings) for x, y in string_points],
        Layer.SPOOL: [(SPOOL_X, SPOOL_Y, placement.z_strings)],
    }
    return max(tops[layer], key=lambda p: screen_x(p[0], p[1]))


def document(placement: Placement, layers: list[str], highlighted: str) -> str:
    """Wrap the layer groups in the SVG document of the canvas."""
    width, height = f2(placement.width), f2(placement.height)
    layer_svg = "\n".join(layers)
    return f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}" role="img" aria-labelledby="title desc">
  <title id="title">Support in exploded 3D view</title>
  <desc id="desc">Exploded 3D view from bottom to top: the square support, the image, the nails, the string path and the spool. {highlighted}</desc>
{layer_svg}
</svg>
'''


def build_svg(highlight: Layer | None, *, numbers: bool = False) -> str:
    """Build the whole SVG document, with the highlight layer drawn bold.

    A highlight of None mutes every layer. The numbered circle is added only
    when numbers is True.

    Raises:
        ValueError: if numbers is True and no layer is highlighted.
    """
    if numbers and highlight is None:
        raise ValueError("numbers need a highlighted layer")
    placement = place_layers()
    layers = [
        support_svg(placement.point, highlight),
        heart_svg(placement.point, placement.poly, placement.z_heart, highlight),
        nails_svg(placement.view, placement.nails, placement.z_nails, highlight),
        strings_svg(placement.view, placement.nails, placement.strings, placement.z_strings, highlight),
        spool_svg(placement.view, placement.z_strings, highlight),
    ]
    if highlight is None:
        highlighted = "No layer is highlighted."
    else:
        name = LAYER_NAMES[highlight].lower()
        number = LAYER_NUMBERS[highlight]
        if numbers:
            anchor = anchor_of(placement, highlight)
            layers.append(caption_svg(placement.view, anchor, number, placement.caption_x))
            highlighted = f"The {name} layer, number {number}, is highlighted."
        else:
            highlighted = f"The {name} layer is highlighted."
    return document(placement, layers, highlighted)


def build_overlay_svg(layer: Layer) -> str:
    """Build the overlay of one layer: only that layer, in blue, on a transparent background.

    The overlay has the canvas and the geometry of the plain picture, so it lays
    over it. The string to the spool is never highlighted, so the strings overlay
    leaves it out.
    """
    placement = place_layers()
    groups = {
        Layer.SUPPORT: support_svg(placement.point, layer, top_fill="none"),
        Layer.HEART: heart_svg(placement.point, placement.poly, placement.z_heart, layer),
        Layer.NAILS: nails_svg(placement.view, placement.nails, placement.z_nails, layer),
        Layer.STRINGS: strings_overlay_svg(placement.view, placement.nails, placement.strings, placement.z_strings),
        Layer.SPOOL: spool_svg(placement.view, placement.z_strings, layer),
    }
    return document(placement, [groups[layer]], f"The {LAYER_NAMES[layer].lower()} layer is highlighted.")


def write_svg(file_name: str, svg: str) -> None:
    """Write one SVG next to this script and print its path."""
    path = OUT_DIR / file_name
    path.write_text(svg, encoding="utf-8")
    print(f"written {path}")


def main() -> int:
    """Write the overlay of each layer and the plain SVG. Numbered copies only with --numbers."""
    parser = argparse.ArgumentParser(description="Write the exploded 3D view of the Supports tab: one overlay per layer.")
    parser.add_argument("--numbers", action="store_true", help="also write numbered copies of the layers")
    args = parser.parse_args()
    for layer in WRITTEN_LAYERS:
        write_svg(f"overview-{layer.value}.svg", build_overlay_svg(layer))
        if args.numbers:
            write_svg(f"overview-{layer.value}-numbered.svg", build_svg(layer, numbers=True))
    write_svg("overview-plain.svg", build_svg(None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
