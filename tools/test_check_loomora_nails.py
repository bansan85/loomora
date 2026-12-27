#!/usr/bin/env python
"""Tests of the nail sources of Strings in tools/check_loomora.py (spec 014, data-model.md, Nail source; ADR 0048).

Usage:
  python tools/test_check_loomora_nails.py

Each test writes a project of tools/loomora_pyfmt.py with a compute.json holding one String (strings.1), its image
(images.1) and, for an anchored String, the anchored set 1 of image 1 (anchored.1 in compute.json, and the item
images/1/anchored/1/anchored.json in the archive). The basic project has one 2D frame with one layout of eight nails,
so its String takes fixed nails. The bare project has no layout on its frame, so an anchored String takes its nails
from its anchored set. A result with nails is the basic result with a `nails` entry in place of its `layout`. The tests
check the codes that the checker reports (contracts/compute-json.md, sections 1.2 and 2). They need the docs submodule
(the JSON schemas): they are skipped with a message when it is not checked out.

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
SOLID_NEEDS_ANCHORED = "string.solid_needs_anchored"
IMAGE_NEEDS_SET = "image.solid_needs_anchored"
NOT_ALLOWED = "jobs.fill_not_allowed"
INCOMPLETE = "jobs.string_incomplete"
MISSING = "jobs.missing"
VALUE = "jobs.value"
UNKNOWN = "jobs.unknown"
INVALID = "schema.invalid"
REF_MISSING = "ref.missing"
RETIRED = "jobs.retired"
ID_MISMATCH = "id.mismatch"
DUPLICATE_NAME = "anchored.duplicate_name"


def image_adjustments(kind):
    """The adjustments of images.1: tones, filters, and the image kind and mode."""
    return {"brightness": 0, "contrast": 0, "gamma": 1, "blur": 0, "threshold": 128, "grayscale": True,
            "invert": False, "invert_mode": "auto", "type": kind, "mode": "gray"}


def anchored(placement, **members):
    """The rules of an anchored set (anchored.<set> of compute.json): the image that owns it, the placement, its
    object and the required members."""
    rules = {"image": 1, "placement": placement, "max_nails": 300, "seed": SEED, "min_distance_mm": 2,
             "nail_diameter_mm": 1}
    rules.update(members)
    return rules


def image_entry(kind):
    """images.1 of compute.json: its adjustments and geometry, with no anchored member."""
    return {"adjustments": image_adjustments(kind), "geometry": GEOMETRY}


def solid_image_doc(rules=None):
    """compute.json with the record of image 1 as a solid shape, and anchored set 1 holding `rules` when they are not
    None. It has no String."""
    doc = {"version": 1, "images": {"1": image_entry("solid_shapes")}}
    if rules is not None:
        doc["anchored"] = {"1": rules}
        doc["next_anchored_id"] = 2
    return doc


def compute_json(rules=None, layout=1, kind="photograph", **members):
    """compute.json with String 1 (frame 1, image 1) and images.1 of the image kind `kind`. The String has `layout`
    when it is not None. When `rules` is not None, anchored set 1 holds them and the String names that set.
    `members` replace the members of the String."""
    string = {"name": "Portrait", "frame": 1, "image": 1, "placement": PLACEMENT, "spools": [1], "compute": COMPUTE}
    if layout is not None:
        string["layout"] = layout
    if rules is not None:
        string["anchored"] = 1
    string.update(members)
    doc = {"version": 1, "strings": {"1": string}, "next_string_id": 2, "images": {"1": image_entry(kind)}}
    if rules is not None:
        doc["anchored"] = {"1": rules}
        doc["next_anchored_id"] = 2
    return doc


def without(doc, member):
    return {key: value for key, value in doc.items() if key != member}


def bare_project():
    """The basic project without the layout of its frame and without its result: frame 1 has no fixed nails."""
    project = pf.basic_project()
    for name in list(project.entries):
        if name.startswith(("frames/1/layouts/", "results/")):
            project.remove(name)
    return project


def with_set(project, sid=1, image=1, name="Edge"):
    """`project` with the item of anchored set `sid` of `image`: images/<image>/anchored/<sid>/anchored.json."""
    project.set("images/%d/anchored/%d/anchored.json" % (image, sid), {"id": sid, "name": name, "image": image})
    return project


def set_project():
    """The bare project with the item of anchored set 1 of image 1."""
    return with_set(bare_project())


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
    """A String whose frame has a layout and that names no anchored set takes fixed nails (data-model.md)."""

    def test_fixed_string_on_photograph_is_accepted(self):
        rep = check_project(compute_json())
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
    """A String on a frame without layouts that names an anchored set of its image takes anchored nails."""

    def test_edge_on_photograph_is_accepted(self):
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None), set_project())
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_density_on_photograph_is_accepted(self):
        rep = check_project(compute_json(anchored("density", density=DENSITY), layout=None), set_project())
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
                rep = check_project(compute_json(rule, layout=None, kind="solid_shapes"), set_project())
                self.assertEqual(rep.codes("error"), [])
                self.assertEqual(rep.warnings, [])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class SolidShapesStringTest(unittest.TestCase):
    """A String on a solid shape image needs an anchored set of its image, whatever its frame has, missing or not
    (string.solid_needs_anchored). A String whose image is missing is kept with a warning instead."""

    def test_solid_shapes_with_fixed_nails_and_no_set_is_refused(self):
        rep = check_project(compute_json(kind="solid_shapes"))
        self.assertEqual(rep.codes("error"), [SOLID_NEEDS_ANCHORED])
        self.assertEqual(rep.warnings, [])

    def test_solid_shapes_with_no_nail_source_is_refused(self):
        rep = check_project(compute_json(kind="solid_shapes", layout=None), bare_project())
        self.assertEqual(rep.codes("error"), [SOLID_NEEDS_ANCHORED])
        self.assertEqual(rep.warnings, [])

    def test_solid_shapes_on_a_missing_frame_is_refused(self):
        rep = check_project(compute_json(kind="solid_shapes", frame=9))
        self.assertEqual(rep.codes("error"), [SOLID_NEEDS_ANCHORED])
        self.assertEqual(rep.warnings, [])

    def test_solid_shapes_on_a_missing_image_is_kept_with_a_warning(self):
        # The String's image is missing, so the solid rule of the String does not reach it. Image 1 of the record is a
        # solid shape with no set, which the image rule refuses.
        rep = check_project(compute_json(kind="solid_shapes", image=2))
        self.assertEqual(rep.codes("error"), [IMAGE_NEEDS_SET])
        self.assertEqual(rep.codes("warning"), [INCOMPLETE])

    def test_solid_shapes_image_with_no_set_is_refused(self):
        rep = check_project(solid_image_doc())
        self.assertEqual(rep.codes("error"), [IMAGE_NEEDS_SET])
        self.assertEqual(rep.warnings, [])

    def test_solid_shapes_image_with_a_set_is_accepted(self):
        rep = check_project(solid_image_doc(anchored("edge", edge=EDGE)), set_project())
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class NailSourceTest(unittest.TestCase):
    """The nail source table of data-model.md: a String names fixed nails (a layout) or an anchored set, never both."""

    def test_layout_and_anchored_set_conflict(self):
        rep = check_project(compute_json(anchored("edge", edge=EDGE)))
        self.assertEqual(rep.codes("error"), [CONFLICT])

    def test_anchored_set_on_a_frame_with_fixed_nails_is_accepted(self):
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None), with_set(pf.basic_project()))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_anchored_set_with_a_start_nail_on_a_frame_with_fixed_nails_is_refused(self):
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None, compute=dict(COMPUTE, start_nail=3)),
                            with_set(pf.basic_project()))
        self.assertEqual(rep.codes("error"), [VALUE])

    def test_string_without_its_layout_on_a_frame_with_layouts_is_kept_with_a_warning(self):
        rep = check_project(compute_json(layout=None))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.codes("warning"), [INCOMPLETE])

    def test_string_naming_a_layout_that_does_not_exist_is_kept_with_a_warning(self):
        rep = check_project(compute_json(layout=9))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.codes("warning"), [INCOMPLETE])

    def test_string_on_a_frame_without_layouts_or_sets_is_kept_with_a_warning(self):
        rep = check_project(compute_json(layout=None), bare_project())
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.codes("warning"), [INCOMPLETE])

    def test_string_with_a_list_of_images_is_refused(self):
        rep = check_project(compute_json(image=[1, 2]))
        self.assertIn("jobs.type", rep.codes("error"))


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class StringAnchoredSetTest(unittest.TestCase):
    """A String names an anchored set of its own image (ADR 0048 point 6): the set must exist and belong to it."""

    def test_string_naming_a_missing_set_is_kept_with_a_warning(self):
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None), bare_project())
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.codes("warning"), [INCOMPLETE])

    def test_string_naming_a_set_of_another_image_is_refused(self):
        project = bare_project()
        pf.add_image(project, 2)
        with_set(project, sid=1, image=2, name="Other")
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None), project)
        self.assertEqual(rep.codes("error"), [VALUE])

    def test_start_nail_of_a_string_with_an_anchored_set_is_refused(self):
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None,
                                         compute=dict(COMPUTE, start_nail=3)), set_project())
        self.assertEqual(rep.codes("error"), [VALUE])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class AnchoredSetItemTest(unittest.TestCase):
    """The item file of an anchored set (images/<image>/anchored/<set>/anchored.json, ADR 0048 point 2)."""

    def test_set_item_of_its_image_is_accepted(self):
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None), set_project())
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_set_item_stored_under_another_image_is_refused(self):
        project = bare_project()
        project.set("images/2/anchored/1/anchored.json", {"id": 1, "name": "Edge", "image": 1})
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None), project)
        self.assertEqual(rep.codes("error"), [ID_MISMATCH])

    def test_set_item_with_the_id_of_another_path_is_refused(self):
        project = bare_project()
        project.set("images/1/anchored/1/anchored.json", {"id": 2, "name": "Edge", "image": 1})
        rep = check_project(compute_json(anchored("edge", edge=EDGE), layout=None), project)
        self.assertIn(ID_MISMATCH, rep.codes("error"))

    def test_two_sets_of_one_image_with_one_name_are_refused(self):
        project = with_set(with_set(bare_project(), sid=2, image=1), sid=1, image=1)
        doc = compute_json(anchored("edge", edge=EDGE), layout=None)
        doc["anchored"]["2"] = anchored("edge", edge=EDGE)
        doc["next_anchored_id"] = 3
        rep = check_project(doc, project)
        self.assertEqual(rep.codes("error"), [DUPLICATE_NAME])

    def test_two_sets_of_two_images_with_one_name_are_accepted(self):
        project = bare_project()
        pf.add_image(project, 2)
        with_set(project, sid=1, image=1)
        with_set(project, sid=2, image=2)
        doc = compute_json(anchored("edge", edge=EDGE), layout=None)
        doc["anchored"]["2"] = dict(anchored("edge", edge=EDGE), image=2)
        doc["next_anchored_id"] = 3
        rep = check_project(doc, project)
        self.assertEqual(rep.codes("error"), [])

    def test_anchored_without_next_anchored_id_is_refused(self):
        doc = compute_json(anchored("edge", edge=EDGE), layout=None)
        del doc["next_anchored_id"]
        rep = check_project(doc, set_project())
        self.assertEqual(rep.codes("error"), [MISSING])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class AnchoredRulesTest(unittest.TestCase):
    """The rules of an anchored set (data-model.md, Anchored rules): placements by image type, and ranges."""

    def check(self, rules, kind="photograph", **members):
        return check_project(compute_json(rules, layout=None, kind=kind, **members), set_project())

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

    def test_image_missing_is_refused(self):
        rep = self.check(without(anchored("edge", edge=EDGE), "image"))
        self.assertEqual(rep.codes("error"), [MISSING])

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

    def test_start_nail_with_an_anchored_set_is_refused(self):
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
