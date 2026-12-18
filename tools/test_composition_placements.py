#!/usr/bin/env python
"""Regression tests of the nails computed on the composition of tests/placement/composition/heart.loomora.

The expected results are written by tools/gen_composition_placements.py: one CSV per case (the nails, as the
product exports them) and the report of each run, both in tests/placement/composition/ (cases.json indexes them).
Each case is computed again through the core (loomora.dll, C API) and compared with them. Checks that do not
depend on the core's own output are made on top: the minimum distance between nails, the layout nailing area, the count,
and spec 008 FR-011 (on solid shapes the edge detector and its thresholds do not change the result).

Run:  python tools/test_composition_placements.py
Needs the loomora.dll of the host build (build/host-msvc/core/Release/loomora.dll), or the path in LOOMORA_DLL.
Standard library and the dependencies of tools/gen_composition_placements.py (Pillow) only.
"""
import json
import math
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import gen_composition_placements as gen  # noqa: E402

FIXTURE_DIR = os.path.join(gen.ROOT, "tests", "placement", "composition")
PROJECT = os.path.join(FIXTURE_DIR, "heart.loomora")
MANIFEST = os.path.join(FIXTURE_DIR, "cases.json")
# The coordinates of the CSV are quantised to 0.001 mm: two rounded points may be 0.0015 mm closer than the rule.
DISTANCE_TOLERANCE_MM = 0.003
NAILING_AREA_TOLERANCE_MM = 0.002
# The picture is placed on a canvas of 953 px for 200 mm: one pixel is 0.21 mm.
PICTURE_TOLERANCE_MM = 0.25


def sq_distance(a, b):
    return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2


class CompositionPlacementTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(MANIFEST, encoding="utf-8") as handle:
            cls.manifest = json.load(handle)
        cls.session = gen.Session(gen.Core(gen.dll_path()), PROJECT)
        cls.results = {}

    @classmethod
    def tearDownClass(cls):
        cls.session.close()

    def result_of(self, case):
        """The case computed now, once per test run (the core is called once for each case)."""
        name = case["name"]
        if name not in self.results:
            self.results[name] = self.session.compute(name, case["params"])
        return self.results[name]

    def test_manifest_lists_the_matrix(self):
        names = [case["name"] for case in self.manifest["cases"]]
        self.assertEqual(len(names), len(set(names)), "case names must be unique")
        placements = {case["params"]["placement"] for case in self.manifest["cases"]}
        # Density is greyed for solid shapes (the fill check of the Nails page): the three others are the cases.
        self.assertEqual(placements, {"outline", "edge", "mesh"})

    def test_picture_covers_the_zoom_of_the_composition(self):
        # The crop frame of the composition is larger than the picture: the picture covers the zoom share of the
        # support, centred, and the rest of the frame is transparent (spec 007, data-model geometry.crop). The
        # picture of the runs must be that one, not the picture stretched over the whole support.
        expected = self.session.frame_w * self.session.zoom_percent / 100
        width, height = self.session.picture_extent_mm
        centre_x, centre_y = self.session.picture_centre_mm
        self.assertAlmostEqual(width, expected, delta=PICTURE_TOLERANCE_MM)
        self.assertAlmostEqual(height, expected, delta=PICTURE_TOLERANCE_MM)
        self.assertAlmostEqual(centre_x, 0.0, delta=PICTURE_TOLERANCE_MM)
        self.assertAlmostEqual(centre_y, 0.0, delta=PICTURE_TOLERANCE_MM)

    def test_each_case_matches_its_csv_and_report(self):
        for case in self.manifest["cases"]:
            with self.subTest(case=case["name"]):
                result = self.result_of(case)
                with open(os.path.join(FIXTURE_DIR, case["csv"]), "rb") as handle:
                    self.assertEqual(result.csv, handle.read())
                self.assertEqual(result.report, case["report"])

    def test_nails_keep_the_minimum_distance(self):
        minimum = self.session.min_distance_mm
        for case in self.manifest["cases"]:
            with self.subTest(case=case["name"]):
                points = [(n.x, n.y) for n in self.result_of(case).nails]
                for i, a in enumerate(points):
                    for b in points[i + 1:]:
                        self.assertGreaterEqual(math.sqrt(sq_distance(a, b)), minimum - DISTANCE_TOLERANCE_MM)

    def test_nails_stay_in_the_layout_nailing_area(self):
        radius = self.session.nailing_area_radius_mm
        for case in self.manifest["cases"]:
            with self.subTest(case=case["name"]):
                for n in self.result_of(case).nails:
                    self.assertLessEqual(math.hypot(n.x, n.y), radius + NAILING_AREA_TOLERANCE_MM)

    def test_nails_stay_inside_the_support(self):
        # No nail outside the support (the frame) nor outside the initial shape of the nail layout.
        half_w, half_h = self.session.frame_w / 2, self.session.frame_h / 2
        for case in self.manifest["cases"]:
            with self.subTest(case=case["name"]):
                for n in self.result_of(case).nails:
                    self.assertLessEqual(abs(n.x), half_w + NAILING_AREA_TOLERANCE_MM)
                    self.assertLessEqual(abs(n.y), half_h + NAILING_AREA_TOLERANCE_MM)

    def test_report_counts_match_the_nails(self):
        for case in self.manifest["cases"]:
            with self.subTest(case=case["name"]):
                result = self.result_of(case)
                self.assertEqual(result.report["placed"], len(result.nails))
                self.assertLessEqual(len(result.nails), case["params"]["count"])
                self.assertEqual([n.id for n in result.nails], list(range(1, len(result.nails) + 1)))

    def test_detector_and_thresholds_do_not_change_solid_shape_results(self):
        # Spec 008 FR-011: on solid shapes the outlines are exact, so the edge detector, its thresholds and the
        # black and white threshold are not used. The three edge variants of one count must give the same CSV.
        groups = {}
        for case in self.manifest["cases"]:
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
