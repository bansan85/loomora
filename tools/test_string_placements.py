#!/usr/bin/env python
"""Regression tests of the nails computed for the first String of tests/placement/composition/heart.loomora.

The first String of the project is anchored: its nails come from the anchored set it names, a set of its image
(spec 014, ADR 0048), placed by the path job of the String (research R1). The expected results are written by
tools/gen_string_placements.py: one CSV per case (the nails, as the product exports them) and the report of each run,
both in tests/placement/composition/ (cases.json indexes them). Each case is computed again through the path job
(loomora.dll, C API) and compared with them. Every row of the matrix must be written and checked: a row that the core
refuses, or that cases.json does not hold, fails the test. Checks that do
not depend on the core's own output are made on top: the minimum distance between nails, the nails inside the support
outline, the count against max_nails, and spec 008 FR-011 (on solid shapes the edge detector and its thresholds do not
change the result).

Run:  python tools/test_string_placements.py
Needs the loomora.dll of the host build (build/host-msvc/core/Release/loomora.dll), or the path in LOOMORA_DLL.
Standard library and the dependencies of tools/gen_string_placements.py (Pillow) only.
"""
import json
import math
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import gen_string_placements as gen  # noqa: E402

FIXTURE_DIR = os.path.join(gen.ROOT, "tests", "placement", "composition")
PROJECT = os.path.join(FIXTURE_DIR, "heart.loomora")
MANIFEST = os.path.join(FIXTURE_DIR, "cases.json")
# The coordinates of the CSV are quantized to 0.001 mm: two rounded points may be 0.0015 mm closer than the rule.
DISTANCE_TOLERANCE_MM = 0.003
OUTLINE_TOLERANCE_MM = 0.002
# The image is placed on a canvas of 953 px for 200 mm: one pixel is 0.21 mm.
IMAGE_TOLERANCE_MM = 0.25
# The placements of an anchored image, by image type (data-model.md, Anchored rules).
ALLOWED_BY_IMAGE = {
    "photograph": {"edge", "density"},
    "solid_shapes": {"edge", "mesh", "motif"},
}
# The rows of the matrix of the solid-shapes fixture (gen.build_variants): three edge and four mesh variants, each at
# 50 and at max_nails.
EXPECTED_ROWS = 14


def sq_distance(a, b):
    return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2


def distance_to_segment(p, a, b):
    """The distance from point p to the segment ab."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    length_sq = dx * dx + dy * dy
    t = 0.0 if length_sq == 0 else max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / length_sq))
    return math.hypot(p[0] - (a[0] + t * dx), p[1] - (a[1] + t * dy))


def inside_or_on(polygon, p, tolerance):
    """True when p lies inside the polygon (even-odd rule) or within `tolerance` of one of its edges."""
    edges = list(zip(polygon, polygon[1:] + polygon[:1]))
    if any(distance_to_segment(p, a, b) <= tolerance for a, b in edges):
        return True
    inside = False
    for (ax, ay), (bx, by) in edges:
        if (ay > p[1]) != (by > p[1]) and p[0] < ax + (bx - ax) * (p[1] - ay) / (by - ay):
            inside = not inside
    return inside


class StringPlacementTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(MANIFEST, encoding="utf-8") as handle:
            cls.manifest = json.load(handle)
        cls.session = gen.Session(gen.Core(gen.dll_path()), PROJECT)
        cls.results = {}

    @classmethod
    def tearDownClass(cls):
        cls.session.close()

    def rows(self):
        """Every row of the matrix, with the report of its entry in cases.json (None when the row is not written)."""
        written = {case["name"]: case for case in self.manifest["cases"]}
        return [{"name": name, "params": variant, "csv": name + ".csv",
                 "report": written[name]["report"] if name in written else None}
                for name, variant in gen.build_variants(self.session.image_type, self.session.max_nails)]

    def result_of(self, case):
        """The case computed now, once per test run (the core is called once for each case). A refused row fails."""
        name = case["name"]
        if name not in self.results:
            try:
                self.results[name] = self.session.compute(name, case["params"])
            except RuntimeError as error:
                self.fail("row %s is refused by the core: %s" % (name, error))
        return self.results[name]

    def test_first_string_names_an_anchored_set_of_its_image(self):
        # The fixture exercises the anchored path: its first String has no layout, and names a set of its own image.
        self.assertIsNone(self.session.layout_id)
        self.assertIsNotNone(self.session.anchored_id)
        self.assertIsNotNone(self.session.anchored)
        self.assertEqual(self.session.anchored["image"], self.session.image_id)

    def test_matrix_holds_only_the_placements_the_image_type_allows(self):
        for image_type, expected in (("photograph", {"edge", "density"}), ("solid_shapes", {"edge", "mesh"})):
            with self.subTest(image_type=image_type):
                placements = {v["placement"] for _, v in gen.build_variants(image_type, self.session.max_nails)}
                self.assertEqual(placements, expected)
                self.assertTrue(placements <= ALLOWED_BY_IMAGE[image_type])

    def test_every_row_of_the_matrix_is_written_and_none_is_refused(self):
        self.assertEqual(len(self.rows()), EXPECTED_ROWS, "the matrix of the fixture has %d rows" % EXPECTED_ROWS)
        refused = sorted(self.manifest["refused"])
        self.assertEqual(refused, [], "rows refused by the core: %s" % refused)
        missing = [case["name"] for case in self.rows() if case["report"] is None]
        self.assertEqual(missing, [], "rows not written in cases.json")

    def test_manifest_lists_the_anchored_matrix(self):
        names = [case["name"] for case in self.manifest["cases"]]
        self.assertEqual(len(names), len(set(names)), "case names must be unique")
        placements = {case["params"]["placement"] for case in self.manifest["cases"]}
        self.assertIn("edge", placements)
        self.assertTrue(placements <= ALLOWED_BY_IMAGE[self.session.image_type],
                        "%s is not allowed on %s" % (sorted(placements), self.session.image_type))

    def test_image_covers_the_zoom_of_the_string(self):
        # The crop frame of the String is larger than the image: the image covers the zoom share of the
        # support, centered, and the rest of the frame is transparent (spec 007, data-model geometry.crop). The
        # image of the runs must be that one, not the image stretched over the whole support.
        expected = self.session.frame_w * self.session.zoom_percent / 100
        width, height = self.session.image_extent_mm
        center_x, center_y = self.session.image_center_mm
        self.assertAlmostEqual(width, expected, delta=IMAGE_TOLERANCE_MM)
        self.assertAlmostEqual(height, expected, delta=IMAGE_TOLERANCE_MM)
        self.assertAlmostEqual(center_x, 0.0, delta=IMAGE_TOLERANCE_MM)
        self.assertAlmostEqual(center_y, 0.0, delta=IMAGE_TOLERANCE_MM)

    def test_each_case_matches_its_csv_and_report(self):
        for case in self.rows():
            with self.subTest(case=case["name"]):
                self.assertIsNotNone(case["report"], "the row is not written in cases.json")
                result = self.result_of(case)
                with open(os.path.join(FIXTURE_DIR, case["csv"]), "rb") as handle:
                    self.assertEqual(result.csv, handle.read())
                self.assertEqual(result.report, case["report"])

    def test_nails_keep_the_minimum_distance(self):
        minimum = self.session.anchored["min_distance_mm"]
        for case in self.rows():
            with self.subTest(case=case["name"]):
                points = [(n.x, n.y) for n in self.result_of(case).nails]
                for i, a in enumerate(points):
                    for b in points[i + 1:]:
                        self.assertGreaterEqual(math.sqrt(sq_distance(a, b)), minimum - DISTANCE_TOLERANCE_MM)

    def test_nails_stay_inside_the_support_outline(self):
        # Anchored nails lie on the support, not on a layout nailing area (spec 014, data-model.md).
        for case in self.rows():
            with self.subTest(case=case["name"]):
                for n in self.result_of(case).nails:
                    self.assertTrue(inside_or_on(self.session.outline, (n.x, n.y), OUTLINE_TOLERANCE_MM),
                                    "nail %d lies outside the support" % n.id)

    def test_nails_stay_inside_the_support_bounds(self):
        # No nail outside the bounding box of the support.
        half_w, half_h = self.session.frame_w / 2, self.session.frame_h / 2
        for case in self.rows():
            with self.subTest(case=case["name"]):
                for n in self.result_of(case).nails:
                    self.assertLessEqual(abs(n.x), half_w + OUTLINE_TOLERANCE_MM)
                    self.assertLessEqual(abs(n.y), half_h + OUTLINE_TOLERANCE_MM)

    def test_report_counts_match_the_nails_and_max_nails(self):
        max_nails = self.session.anchored["max_nails"]
        for case in self.rows():
            with self.subTest(case=case["name"]):
                result = self.result_of(case)
                self.assertEqual(result.report["placed"], len(result.nails))
                self.assertLessEqual(len(result.nails), max_nails)
                self.assertEqual([n.id for n in result.nails], list(range(1, len(result.nails) + 1)))

    def test_detector_and_thresholds_do_not_change_solid_shape_results(self):
        # Spec 008 FR-011: on solid shapes the outlines are exact, so the edge detector, its thresholds and the
        # black and white threshold are not used. The three edge variants of one count must give the same CSV.
        if self.session.image_type != "solid_shapes":
            self.skipTest("spec 008 FR-011 is about solid shapes, and the image of the fixture is not")
        groups = {}
        for case in self.rows():
            if case["params"]["placement"] == "edge":
                key = case["params"]["count"]
                groups.setdefault(key, []).append(case)
        self.assertTrue(groups, "no edge case in the manifest")
        for count, cases in groups.items():
            with self.subTest(count=count):
                csvs = {self.result_of(case).csv for case in cases}
                self.assertEqual(len(csvs), 1, "the edge variants of count %s differ" % count)


if __name__ == "__main__":
    unittest.main()
