"""Guards the numbered captions of the exploded view written by gen_overview.py.

Run from this folder: python -m unittest test_gen_overview
"""

import re
import unittest

import gen_overview as go


def caption_of(svg: str) -> str:
    """Return the caption group, from its opening tag to the end of the document."""
    return svg[svg.index('<g id="caption"'):]


class GenOverviewCaptionTest(unittest.TestCase):
    """The caption of each highlighted layer is a dot and a numbered circle."""

    def test_layers_are_numbered_from_support_to_threads(self) -> None:
        self.assertEqual(
            go.LAYER_NUMBERS,
            {go.Layer.SUPPORT: 1, go.Layer.HEART: 2, go.Layer.NAILS: 3, go.Layer.THREADS: 4},
        )

    def test_each_highlight_shows_its_number(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                caption = caption_of(go.build_svg(layer))
                self.assertIn(f">{go.LAYER_NUMBERS[layer]}</text>", caption)

    def test_caption_has_no_leader_line(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                self.assertNotIn("<line", caption_of(go.build_svg(layer)))

    def test_caption_has_a_dot_and_a_numbered_circle(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                self.assertEqual(caption_of(go.build_svg(layer)).count("<circle"), 2)

    def test_number_is_three_times_the_former_size(self) -> None:
        self.assertEqual(go.BADGE_FONT_SIZE, 3 * 18.0)

    def test_numbered_circle_fits_the_canvas(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                svg = go.build_svg(layer)
                width = float(re.search(r'\swidth="([0-9.]+)"', svg).group(1))
                badge = next(
                    tag
                    for tag in re.findall(r"<circle [^>]*/>", caption_of(svg))
                    if 'fill="none"' in tag
                )
                cx = float(re.search(r'\scx="([0-9.\-]+)"', badge).group(1))
                radius = float(re.search(r'\sr="([0-9.]+)"', badge).group(1))
                self.assertLessEqual(cx + radius, width)

    def test_written_svgs_are_current(self) -> None:
        for layer in go.Layer:
            with self.subTest(layer=layer):
                path = go.OUT_DIR / f"overview-{layer.value}.svg"
                self.assertEqual(path.read_text(encoding="utf-8"), go.build_svg(layer))
