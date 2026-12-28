"""Guards the exploded view written by gen_overview.py: the layer overlays, optional numbers, the spool and the string.

Run from this folder: python -m unittest test_gen_overview
"""

import math
import re
import unittest

import gen_overview as go

# The group of each layer in the SVG documents.
GROUP_IDS = {
    go.Layer.SUPPORT: "level-0-support",
    go.Layer.HEART: "level-1-heart",
    go.Layer.NAILS: "level-2-nails",
    go.Layer.STRINGS: "level-3-strings",
    go.Layer.SPOOL: "spool",
}
# The attributes that place a drawing on the canvas. The pin head radius and the stroke width are left out: both
# grow when a layer is highlighted. The lookbehind keeps `stroke-width` from matching as `width`.
GEOMETRY = r'(?<![\w-])(?:d|points|x|y|width|height|x1|y1|x2|y2|cx|cy)="[^"]*"'


def group_of(svg: str, group_id: str) -> str:
    """Return a group of the document, from its opening tag to its closing tag."""
    return re.search(rf'<g id="{group_id}".*?</g>', svg, re.DOTALL).group(0)


def attr_of(tag: str, name: str) -> str:
    """Return the value of an attribute of an SVG tag."""
    return re.search(rf'\s{name}="([^"]*)"', tag).group(1)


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


class GenOverviewTest(unittest.TestCase):
    """The SVG files of the exploded view: overlays over the plain view, numbers only on request, five layers, the spool."""

    def test_layers_are_numbered_from_support_to_spool(self) -> None:
        self.assertEqual(
            go.LAYER_NUMBERS,
            {
                go.Layer.SUPPORT: 1,
                go.Layer.HEART: 2,
                go.Layer.NAILS: 3,
                go.Layer.STRINGS: 4,
                go.Layer.SPOOL: 5,
            },
        )
        self.assertEqual(go.Layer.SPOOL.value, "spool")

    def test_plain_svg_has_no_numbers(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                svg = go.build_svg(layer)
                self.assertNotIn('id="number-', svg)
                self.assertNotIn('id="caption"', svg)

    def test_numbered_svg_shows_each_number(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                svg = go.build_svg(layer, numbers=True)
                self.assertIn(f'id="number-{go.LAYER_NUMBERS[layer]}"', svg)

    def test_no_svg_uses_text_elements(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                self.assertNotIn("<text", go.build_svg(layer))
                self.assertNotIn("<text", go.build_svg(layer, numbers=True))

    def test_spool_is_light_grey_unless_highlighted(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                expected = go.ACCENT if layer is go.Layer.SPOOL else go.MUTED_GREY
                svg = go.build_svg(layer)
                tag = re.match(r"<g\s[^>]*>", group_of(svg, "spool")).group(0)
                self.assertEqual(attr_of(tag, "stroke"), expected)

    def test_string_to_spool_is_never_highlighted(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                strings = group_of(go.build_svg(layer), "level-3-strings")
                curve_tag = next(tag for tag in re.findall(r"<path [^>]*/>", strings) if " C " in tag)
                self.assertEqual(attr_of(curve_tag, "stroke"), go.MUTED_GREY)

    def test_string_lines_are_highlighted_in_the_strings_overlay(self) -> None:
        strings = group_of(go.build_overlay_svg(go.Layer.STRINGS), "level-3-strings")
        self.assertEqual(attr_of(re.match(r"<g\s[^>]*>", strings).group(0), "stroke"), go.ACCENT)
        self.assertGreater(len(re.findall(r"<line ", strings)), 0)

    def test_overlay_draws_only_its_layer(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                groups = re.findall(r'<g id="([^"]+)"', go.build_overlay_svg(layer))
                self.assertEqual(groups, [GROUP_IDS[layer]])

    def test_overlay_uses_only_the_highlight_colour(self) -> None:
        # The overlay lies over the plain picture: no muted grey and no white fill may hide it.
        for layer in go.Layer:
            with self.subTest(layer=layer):
                colours = set(re.findall(r"#[0-9A-Fa-f]{6}", go.build_overlay_svg(layer)))
                self.assertEqual(colours, {go.ACCENT})

    def test_overlay_leaves_out_the_string_to_spool(self) -> None:
        # The string to the spool is never highlighted, so the strings overlay holds straight lines only.
        self.assertNotIn("<path", go.build_overlay_svg(go.Layer.STRINGS))

    def test_overlay_has_the_geometry_of_the_plain_view(self) -> None:
        plain = go.build_svg(None)
        root = re.search(r"<svg [^>]*>", plain).group(0)
        for layer in go.Layer:
            with self.subTest(layer=layer):
                overlay = go.build_overlay_svg(layer)
                self.assertEqual(re.search(r"<svg [^>]*>", overlay).group(0), root)
                overlay_geometry = re.findall(GEOMETRY, group_of(overlay, GROUP_IDS[layer]))
                plain_geometry = re.findall(GEOMETRY, group_of(plain, GROUP_IDS[layer]))
                # The string to the spool is the last element of the strings group, and the overlay leaves it out.
                expected = plain_geometry[:-1] if layer is go.Layer.STRINGS else plain_geometry
                self.assertEqual(overlay_geometry, expected)

    def test_spool_is_20_percent_smaller(self) -> None:
        self.assertAlmostEqual(go.SPOOL_SCALE, 0.8 * 4.0)

    def test_spool_is_30_percent_further_from_the_heart(self) -> None:
        self.assertAlmostEqual(go.SPOOL_X - go.BOARD_SIDE / 2, 1.3 * 230.0, places=6)

    def test_string_is_an_s_curve_ending_on_the_spool(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                svg = go.build_svg(layer)
                strings = group_of(svg, "level-3-strings")
                curves = [tag for tag in re.findall(r"<path [^>]*/>", strings) if " C " in tag]
                self.assertEqual(len(curves), 1)
                pairs = re.findall(r"(-?[0-9.]+),(-?[0-9.]+)", attr_of(curves[0], "d"))
                end_x, end_y = (float(value) for value in pairs[-1])
                body = max(
                    re.findall(r"<rect [^>]*/>", group_of(svg, "spool")),
                    key=lambda tag: float(attr_of(tag, "width")),
                )
                left_x = float(attr_of(body, "x"))
                middle_y = float(attr_of(body, "y")) + float(attr_of(body, "height")) / 2
                self.assertAlmostEqual(end_x, left_x, delta=0.05)
                self.assertAlmostEqual(end_y, middle_y, delta=0.05)

    def test_drawing_fits_canvas(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                svg = go.build_svg(layer)
                root = re.search(r"<svg [^>]*>", svg).group(0)
                width = float(attr_of(root, "width"))
                height = float(attr_of(root, "height"))
                for tag in re.findall(r"<rect [^>]*/>", group_of(svg, "spool")):
                    x = float(attr_of(tag, "x"))
                    y = float(attr_of(tag, "y"))
                    self.assertGreaterEqual(x, 0)
                    self.assertGreaterEqual(y, 0)
                    self.assertLessEqual(x + float(attr_of(tag, "width")), width)
                    self.assertLessEqual(y + float(attr_of(tag, "height")), height)

    def test_caption_has_no_leader_line(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                self.assertNotIn("<line", caption_of(go.build_svg(layer, numbers=True)))

    def test_caption_has_no_dot_only_the_numbered_circle(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                self.assertEqual(caption_of(go.build_svg(layer, numbers=True)).count("<circle"), 1)

    def test_number_is_three_times_the_former_height(self) -> None:
        self.assertLessEqual(abs(go.BADGE_DIGIT_HEIGHT - 3 * 0.716 * 18.0), 0.5)

    def test_numbered_circle_fits_the_canvas(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                svg = go.build_svg(layer, numbers=True)
                width = float(re.search(r'\swidth="([0-9.]+)"', svg).group(1))
                cx, _, radius = caption_circle(svg)
                self.assertLessEqual(cx + radius, width)

    def test_digit_points_lie_inside_the_circle(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                svg = go.build_svg(layer, numbers=True)
                cx, cy, _ = caption_circle(svg)
                points = number_points(svg, go.LAYER_NUMBERS[layer])
                self.assertTrue(points)
                for x, y in points:
                    self.assertLessEqual(math.hypot(x - cx, y - cy), go.BADGE_RADIUS)

    def test_written_svgs_are_current(self) -> None:
        for layer in go.WRITTEN_LAYERS:
            with self.subTest(layer=layer):
                path = go.OUT_DIR / f"overview-{layer.value}.svg"
                self.assertEqual(path.read_text(encoding="utf-8"), go.build_overlay_svg(layer))

    def test_plain_view_has_no_highlight_colour(self) -> None:
        self.assertNotIn(go.ACCENT, go.build_svg(None))

    def test_plain_view_has_the_geometry_of_each_highlight(self) -> None:
        plain = re.findall(GEOMETRY, go.build_svg(None))
        for layer in list(go.Layer):
            with self.subTest(layer=layer):
                self.assertEqual(re.findall(GEOMETRY, go.build_svg(layer)), plain)

    def test_plain_view_says_no_layer_is_highlighted(self) -> None:
        self.assertIn("No layer is highlighted.", go.build_svg(None))

    def test_numbers_need_a_highlighted_layer(self) -> None:
        with self.assertRaisesRegex(ValueError, "numbers need a highlighted layer"):
            go.build_svg(None, numbers=True)

    def test_written_plain_svg_is_current(self) -> None:
        path = go.OUT_DIR / "overview-plain.svg"
        self.assertEqual(path.read_text(encoding="utf-8"), go.build_svg(None))
