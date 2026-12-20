"""Guards the numbered caption of the exploded view written by gen_overview.py.

Run from this folder: python -m unittest test_gen_overview
"""

import math
import re
import unittest

import gen_overview as go


def caption_of(svg: str) -> str:
    """Return the caption group, from its opening tag to the end of the document."""
    return svg[svg.index('<g id="caption"'):]


def caption_circle(svg: str) -> tuple[float, float, float]:
    """Return the centre x, the centre y and the radius of the circle of the caption."""
    tag = re.search(r"<circle [^>]*/>", caption_of(svg)).group(0)
    cx = float(re.search(r'\scx="([0-9.\-]+)"', tag).group(1))
    cy = float(re.search(r'\scy="([0-9.\-]+)"', tag).group(1))
    radius = float(re.search(r'\sr="([0-9.]+)"', tag).group(1))
    return cx, cy, radius


def number_points(svg: str, number: int) -> list[tuple[float, float]]:
    """Return the points of the strokes that draw the number, read from the path data."""
    group = re.search(rf'<g id="number-{number}".*?</g>', svg, re.DOTALL).group(0)
    points: list[tuple[float, float]] = []
    for data in re.findall(r' d="([^"]*)"', group):
        for x, y in re.findall(r"(-?\d+(?:\.\d+)?),(-?\d+(?:\.\d+)?)", data):
            points.append((float(x), float(y)))
    return points


class GenOverviewCaptionTest(unittest.TestCase):
    """The caption of each highlighted layer is a numbered circle, drawn without text."""

    def test_layers_are_numbered_from_support_to_threads(self) -> None:
        self.assertEqual(
            go.LAYER_NUMBERS,
            {go.Layer.SUPPORT: 1, go.Layer.HEART: 2, go.Layer.NAILS: 3, go.Layer.THREADS: 4},
        )

    def test_each_highlight_shows_its_number(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                caption = caption_of(go.build_svg(layer))
                self.assertIn(f'id="number-{go.LAYER_NUMBERS[layer]}"', caption)

    def test_no_svg_uses_text_elements(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                self.assertNotIn("<text", go.build_svg(layer))

    def test_caption_has_no_leader_line(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                self.assertNotIn("<line", caption_of(go.build_svg(layer)))

    def test_caption_has_no_dot_only_the_numbered_circle(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                self.assertEqual(caption_of(go.build_svg(layer)).count("<circle"), 1)

    def test_number_is_three_times_the_former_height(self) -> None:
        self.assertLessEqual(abs(go.BADGE_DIGIT_HEIGHT - 3 * 0.716 * 18.0), 0.5)

    def test_numbered_circle_fits_the_canvas(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                svg = go.build_svg(layer)
                width = float(re.search(r'\swidth="([0-9.]+)"', svg).group(1))
                cx, _, radius = caption_circle(svg)
                self.assertLessEqual(cx + radius, width)

    def test_digit_points_lie_inside_the_circle(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                svg = go.build_svg(layer)
                cx, cy, _ = caption_circle(svg)
                points = number_points(svg, go.LAYER_NUMBERS[layer])
                self.assertTrue(points)
                for x, y in points:
                    self.assertLessEqual(math.hypot(x - cx, y - cy), go.BADGE_RADIUS)

    def test_written_svgs_are_current(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                path = go.OUT_DIR / f"overview-{layer.value}.svg"
                self.assertEqual(path.read_text(encoding="utf-8"), go.build_svg(layer))
