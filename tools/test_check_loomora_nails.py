#!/usr/bin/env python
"""Tests of the nail sources of Strings in tools/check_loomora.py (spec 014, data-model.md, Nail source).

Usage:
  python tools/test_check_loomora_nails.py

Each test writes a project of tools/loomora_pyfmt.py with a compute.json holding one String (strings.1) and its image
(images.1). The basic project has one 2D frame with one layout of eight nails, so its String takes fixed nails. The
bare project has no layout on its frame, so an anchored String takes its nails from the anchored rules of its image.
A result with nails is the basic result with a `nails` entry in place of its `layout`. The tests check the codes that
the checker reports (contracts/compute-json.md, sections 1.2 and 2). They need the docs submodule (the JSON schemas):
they are skipped with a message when it is not checked out.

Standard library only (Python 3.8+).
"""
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import check_loomora as cl  # noqa: E402
import loomora_pyfmt as pf  # noqa: E402

SCHEMAS_PRESENT = Path(cl.SCHEMA_DIR).is_dir()
SKIP_REASON = "the docs submodule (the JSON schemas) is not checked out"

SEED = "a3f19c07e5b2d468"
EDGE = {"detector": "canny", "low_threshold": 40, "high_threshold": 120, "black_white_threshold": 100}
DENSITY = {"method": "blue_noise", "percent": 20}
MESH = {"method": "adaptive_grid", "grid_spacing_mm": 5}
MOTIF = {"pattern": "hatching", "hatching": {"angle_deg": 45, "step_mm": 5}}
PLACEMENT = {"zoom": 100, "pan": {"x": 0, "y": 0}, "crop": {"left": 0, "top": 0, "width": 1, "height": 1}}
GEOMETRY = {"rotation": 0, "flip_horizontal": False, "flip_vertical": False}
COMPUTE = {"mode": "photo", "fill_pattern": "none", "line_count": 3000, "resolution": "standard",
           "engine": "auto", "strategy": "sequential", "algorithm": "greedy", "max_length_m": 300,
           "error_threshold_pct": 5, "start_nail": None, "seed": 42, "compare_strategies": False,
           "result_name": "Portrait"}

CONFLICT = "string.nail_source_conflict"
NOT_ALLOWED = "jobs.fill_not_allowed"
INCOMPLETE = "jobs.string_incomplete"
MISSING = "jobs.missing"
VALUE = "jobs.value"
UNKNOWN = "jobs.unknown"
INVALID = "schema.invalid"
REF_MISSING = "ref.missing"
RETIRED = "jobs.retired"


def image_adjustments(kind):
    """The adjustments of images.1: tones, filters, and the image kind and mode."""
    return {"brightness": 0, "contrast": 0, "gamma": 1, "blur": 0, "threshold": 128, "grayscale": True,
            "invert": False, "invert_mode": "auto", "type": kind, "mode": "gray"}


def anchored(placement, **members):
    """The anchored rules of an image (images.<id>.anchored): the placement, its object and the required members."""
    rules = {"placement": placement, "max_nails": 300, "seed": SEED, "min_distance_mm": 2, "nail_diameter_mm": 1}
    rules.update(members)
    return rules


def image_entry(kind, rules):
    """images.1 of compute.json, with its anchored rules when `rules` is not None."""
    entry = {"adjustments": image_adjustments(kind), "geometry": GEOMETRY}
    if rules is not None:
        entry["anchored"] = rules
    return entry


def compute_json(rules=None, layout=1, kind="photograph", **members):
    """compute.json with String 1 (frame 1, image 1) and images.1 of the image kind `kind`. The String has `layout`
    when it is not None. `members` replace the members of the String."""
    string = {"name": "Portrait", "frame": 1, "image": 1, "placement": PLACEMENT, "spools": [1], "compute": COMPUTE}
    if layout is not None:
        string["layout"] = layout
    string.update(members)
    return {"version": 1, "strings": {"1": string}, "next_string_id": 2, "images": {"1": image_entry(kind, rules)}}


def without(doc, member):
    return {key: value for key, value in doc.items() if key != member}


def bare_project():
    """The basic project without the layout of its frame and without its result: frame 1 has no fixed nails."""
    project = pf.basic_project()
    for name in list(project.entries):
        if name.startswith(("frames/1/layouts/", "results/")):
            project.remove(name)
    return project


def result_project(layout, nails, entry=True):
    """The basic project whose result 1 holds `layout`, a `nails` member, or both. The entry of the nails is stored
    when `entry` is true."""
    project = pf.basic_project()
    doc = project.doc("results/1/result.json")
    if not layout:
        del doc["layout"]
    if nails:
        doc["nails"] = {"entry": "results/1/nails.json"}
    project.set("results/1/result.json", doc)
    if nails and entry:
        project.set("results/1/nails.json", pf.nails2d(pf.NAILS_2D))
    return project


def check_project(compute=None, project=None):
    """The report of the checker on `project` (the basic project by default), with compute.json when given."""
    project = pf.basic_project() if project is None else project
    if compute is not None:
        project.set("compute.json", compute)
    return cl.check_bytes(project.build(), "nails")


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class FixedNailsStringTest(unittest.TestCase):
    """A String whose frame has a layout and whose image has no anchored rules takes fixed nails (data-model.md)."""

    def test_fixed_string_on_photograph_is_accepted(self):
        rep = check_project(compute_json())
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_fixed_string_on_solid_shapes_is_accepted(self):
        rep = check_project(compute_json(kind="solid_shapes"))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_fixed_string_with_a_start_nail_is_accepted(self):
        rep = check_project(compute_json(compute=dict(COMPUTE, start_nail=3)))
        self.assertEqual(rep.codes("error"), [])

    def test_fixed_string_naming_a_layout_of_another_frame_is_refused(self):
        rep = check_project(compute_json(layout=2), pf.two_frames_project())
        self.assertEqual(rep.codes("error"), [VALUE])

    def test_project_without_compute_json_is_accepted(self):
        rep = check_project()
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class AnchoredStringTest(unittest.TestCase):
    """A String on a frame without layouts, whose image holds anchored rules, takes anchored nails."""

    def test_edge_on_photograph_is_accepted(self):
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None), bare_project())
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_density_on_photograph_is_accepted(self):
        rep = check_project(compute_json(anchored("density", density=DENSITY), layout=None), bare_project())
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_every_placement_on_solid_shapes_is_accepted(self):
        rules = {
            "edge": anchored("edge", edge=EDGE),
            "density": anchored("density", density=DENSITY),
            "mesh": anchored("mesh", mesh=MESH),
            "motif": anchored("motif", motif=MOTIF),
        }
        for placement, rule in rules.items():
            with self.subTest(placement=placement):
                rep = check_project(compute_json(rule, layout=None, kind="solid_shapes"), bare_project())
                self.assertEqual(rep.codes("error"), [])
                self.assertEqual(rep.warnings, [])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class NailSourceTest(unittest.TestCase):
    """The nail source table of data-model.md: fixed nails and anchored rules exclude each other."""

    def test_layout_and_anchored_rules_conflict(self):
        rep = check_project(compute_json(anchored("edge", edge=EDGE)))
        self.assertEqual(rep.codes("error"), [CONFLICT])

    def test_string_without_its_layout_on_a_frame_with_layouts_is_kept_with_a_warning(self):
        rep = check_project(compute_json(layout=None))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.codes("warning"), [INCOMPLETE])

    def test_string_naming_a_layout_that_does_not_exist_is_kept_with_a_warning(self):
        rep = check_project(compute_json(layout=9))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.codes("warning"), [INCOMPLETE])

    def test_string_on_a_frame_without_layouts_or_rules_is_kept_with_a_warning(self):
        rep = check_project(compute_json(layout=None), bare_project())
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.codes("warning"), [INCOMPLETE])

    def test_string_with_a_list_of_images_is_refused(self):
        rep = check_project(compute_json(image=[1, 2]))
        self.assertIn("jobs.type", rep.codes("error"))


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class AnchoredRulesTest(unittest.TestCase):
    """The anchored rules of an image (data-model.md, Anchored rules): placements by image type, and ranges."""

    def check(self, rules, kind="photograph", **members):
        return check_project(compute_json(rules, layout=None, kind=kind, **members), bare_project())

    def test_mesh_on_photograph_is_refused(self):
        rep = self.check(anchored("mesh", mesh=MESH))
        self.assertEqual(rep.codes("error"), [NOT_ALLOWED])
        self.assertIn("mesh", rep.errors[0].message)

    def test_motif_on_photograph_is_refused(self):
        rep = self.check(anchored("motif", motif=MOTIF))
        self.assertEqual(rep.codes("error"), [NOT_ALLOWED])

    def test_mesh_with_contours_is_refused(self):
        # An anchored mesh always follows the contours, so its object has no contours member (data-model.md).
        rep = self.check(anchored("mesh", mesh=dict(MESH, contours=True)), kind="solid_shapes")
        self.assertEqual(rep.codes("error"), [UNKNOWN])

    def test_nails_member_is_refused(self):
        # Anchored rules never store a nail list: the object is closed.
        rep = self.check(anchored("edge", edge=EDGE, nails=[]))
        self.assertEqual(rep.codes("error"), [UNKNOWN])

    def test_max_nails_missing_is_refused(self):
        rep = self.check(without(anchored("edge", edge=EDGE), "max_nails"))
        self.assertEqual(rep.codes("error"), [MISSING])

    def test_max_nails_below_its_range_is_refused(self):
        rep = self.check(anchored("edge", edge=EDGE, max_nails=4))
        self.assertEqual(rep.codes("error"), [VALUE])

    def test_max_nails_above_its_range_is_refused(self):
        rep = self.check(anchored("edge", edge=EDGE, max_nails=100001))
        self.assertEqual(rep.codes("error"), [VALUE])

    def test_max_nails_at_the_range_limits_is_accepted(self):
        for limit in (5, 100000):
            with self.subTest(max_nails=limit):
                rep = self.check(anchored("edge", edge=EDGE, max_nails=limit))
                self.assertEqual(rep.codes("error"), [])

    def test_min_distance_missing_is_refused(self):
        rep = self.check(without(anchored("edge", edge=EDGE), "min_distance_mm"))
        self.assertEqual(rep.codes("error"), [MISSING])

    def test_seed_missing_is_refused(self):
        rep = self.check(without(anchored("edge", edge=EDGE), "seed"))
        self.assertEqual(rep.codes("error"), [MISSING])

    def test_seed_with_capitals_is_refused(self):
        rep = self.check(anchored("edge", edge=EDGE, seed=SEED.upper()))
        self.assertEqual(rep.codes("error"), [VALUE])

    def test_seed_of_fifteen_characters_is_refused(self):
        rep = self.check(anchored("edge", edge=EDGE, seed=SEED[:-1]))
        self.assertEqual(rep.codes("error"), [VALUE])

    def test_start_nail_with_anchored_rules_is_refused(self):
        rep = self.check(anchored("edge", edge=EDGE), compute=dict(COMPUTE, start_nail=3))
        self.assertEqual(rep.codes("error"), [VALUE])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class ResultNailsTest(unittest.TestCase):
    """A result holds either its layout or the nails of an anchored run (contracts/compute-json.md, section 2)."""

    def test_result_with_nails_and_no_layout_is_accepted(self):
        rep = check_project(None, result_project(layout=False, nails=True))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_result_with_both_layout_and_nails_is_refused(self):
        rep = check_project(None, result_project(layout=True, nails=True))
        self.assertEqual(rep.codes("error"), [INVALID])

    def test_result_with_neither_layout_nor_nails_is_refused(self):
        rep = check_project(None, result_project(layout=False, nails=False))
        self.assertEqual(rep.codes("error"), [INVALID])

    def test_result_nails_entry_that_is_missing_is_refused(self):
        rep = check_project(None, result_project(layout=False, nails=True, entry=False))
        self.assertEqual(rep.codes("error"), [REF_MISSING])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class SavedBeforeSpec011Test(unittest.TestCase):
    """A file saved before spec 011 keeps its top-level compute_nails, which is reported and not read (FR-020)."""

    def test_top_level_compute_nails_is_reported_as_retired(self):
        doc = compute_json()
        doc["compute_nails"] = {"placement": "edge", "count": 200, "seed": SEED, "computed_name": "Old nails"}
        rep = check_project(doc)
        self.assertEqual(rep.codes("error"), [])
        self.assertIn(RETIRED, rep.codes("warning"))

    def test_compute_json_without_compute_nails_has_no_retired_warning(self):
        rep = check_project(compute_json())
        self.assertNotIn(RETIRED, rep.codes("warning"))


if __name__ == "__main__":
    unittest.main()
