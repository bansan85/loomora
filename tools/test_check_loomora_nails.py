#!/usr/bin/env python
"""Tests of the nail fill rules of ADR 0044 in tools/check_loomora.py (spec 011, T004, T017c).

Usage:
  python tools/test_check_loomora_nails.py

Each test writes the basic reference project of tools/loomora_pyfmt.py (one frame, one layout with its
nails, one image) and adds a compute.json with one composition whose `fill` member holds the fill
(docs/implementation/specs/011-nails-wizard/tasks.md, section H). The picture kind of a fill is read from
`images.<id>.adjustments.type` of compute.json, and the fill is not checked when that entry is absent
(Q16). The tests check the error codes that the checker reports
(docs/implementation/specs/011-nails-wizard/contracts/nails-format.md, sections 1, 2 and 4). The tests need the docs
submodule (the JSON schemas): they are skipped with a message when it is not checked out.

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
GEOMETRY = {"rotation": 0, "flip_horizontal": False, "flip_vertical": False, "zoom": 100,
            "pan": {"x": 0, "y": 0}, "crop": {"left": 0, "top": 0, "width": 1, "height": 1},
            "fit": "rectangular", "centring": "subject"}
EDGE = {"detector": "canny", "low_threshold": 40, "high_threshold": 120, "black_white_threshold": 100}
DENSITY = {"method": "blue_noise", "percent": 20}
MESH = {"method": "adaptive_grid", "grid_spacing_mm": 5}
MOTIF = {"pattern": "hatching", "hatching": {"angle_deg": 45, "step_mm": 5}}

RETIRED = "jobs.retired"
NAILS_NOT_ALLOWED = "jobs.nails_not_allowed"
UNKNOWN = "jobs.unknown"
FILL_NOT_ALLOWED = "jobs.fill_not_allowed"
SOLID_REASON = "the picture is not solid shapes"
FILL_PATH = "compositions.1.fill"


def adjustments():
    """The adjustments of composition 1: closed object without a picture kind (the kind comes from the image, Q16)."""
    return {"brightness": 0, "contrast": 0, "gamma": 1, "blur": 0, "grayscale": True, "invert": False,
            "invert_mode": "auto"}


def image_adjustments(picture):
    """The adjustments of images.1 in compute.json: the picture kind of the fills that read the image."""
    return {"brightness": 0, "contrast": 0, "gamma": 1, "blur": 0, "threshold": 128, "grayscale": True,
            "invert": False, "invert_mode": "auto", "type": picture, "mode": "gray"}


def fill_entry(placement, **members):
    """A fill of a composition (section H): its placement, its count and seed, and the members of the placement."""
    fill = {"placement": placement, "count": 200, "seed": SEED}
    fill.update(members)
    return fill


def compute_json(fill, picture="photograph"):
    """compute.json with composition 1 (frame 1, layout 1, image 1) holding `fill`, and images.1 of the
    given picture kind."""
    composition = {"name": "Portrait", "frame": 1, "layout": 1, "image": 1, "geometry": GEOMETRY,
                   "adjustments": adjustments(), "fill": fill}
    return {"version": 1, "compositions": {"1": composition}, "next_composition_id": 2,
            "images": {"1": {"adjustments": image_adjustments(picture)}}}


def check_project(compute=None):
    """The report of the checker on the reference project, with compute.json when `compute` is given."""
    project = pf.basic_project()
    if compute is not None:
        project.set("compute.json", compute)
    return cl.check_bytes(project.build(), "nails")


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class FillsStoredInZoneTest(unittest.TestCase):
    """Fills that store their nails in the zone and do not read the picture (contracts/nails-format.md, section 1)."""

    def test_outline_fill_on_photograph_is_accepted(self):
        rep = check_project(compute_json(fill_entry("outline"), "photograph"))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_grid_fill_on_photograph_is_accepted(self):
        rep = check_project(compute_json(fill_entry("mesh", mesh=dict(MESH, contours=False)), "photograph"))
        self.assertEqual(rep.codes("error"), [])

    def test_mesh_without_contours_on_photograph_is_accepted(self):
        rep = check_project(compute_json(fill_entry("mesh", mesh=dict(MESH)), "photograph"))
        self.assertEqual(rep.codes("error"), [])

    def test_grid_fill_on_solid_shapes_is_accepted(self):
        rep = check_project(compute_json(fill_entry("mesh", mesh=dict(MESH, contours=False)), "solid_shapes"))
        self.assertEqual(rep.codes("error"), [])

    def test_project_without_compute_json_is_accepted(self):
        rep = check_project(None)
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class DependentFillsTest(unittest.TestCase):
    """Fills that read the picture (edge, density, mesh with contours, motif) and the fills that each
    picture kind allows (contracts/nails-format.md, sections 1 and 2)."""

    def test_edge_fill_on_photograph_is_accepted(self):
        rep = check_project(compute_json(fill_entry("edge", edge=EDGE), "photograph"))
        self.assertEqual(rep.codes("error"), [])

    def test_edge_fill_on_solid_shapes_is_accepted(self):
        rep = check_project(compute_json(fill_entry("edge", edge=EDGE), "solid_shapes"))
        self.assertEqual(rep.codes("error"), [])

    def test_density_fill_on_photograph_is_accepted(self):
        rep = check_project(compute_json(fill_entry("density", density=DENSITY), "photograph"))
        self.assertEqual(rep.codes("error"), [])

    def test_mesh_contours_on_solid_shapes_is_accepted(self):
        rep = check_project(compute_json(fill_entry("mesh", mesh=dict(MESH, contours=True)), "solid_shapes"))
        self.assertEqual(rep.codes("error"), [])

    def test_motif_on_solid_shapes_is_accepted(self):
        rep = check_project(compute_json(fill_entry("motif", motif=MOTIF), "solid_shapes"))
        self.assertEqual(rep.codes("error"), [])

    def test_mesh_contours_on_photograph_is_refused_with_fill_path(self):
        rep = check_project(compute_json(fill_entry("mesh", mesh=dict(MESH, contours=True)), "photograph"))
        self.assertEqual(rep.codes("error"), [FILL_NOT_ALLOWED])
        self.assertIn(SOLID_REASON, rep.errors[0].message)
        self.assertIn(FILL_PATH, rep.errors[0].message)

    def test_motif_on_photograph_is_refused(self):
        rep = check_project(compute_json(fill_entry("motif", motif=MOTIF), "photograph"))
        self.assertEqual(rep.codes("error"), [FILL_NOT_ALLOWED])
        self.assertIn(SOLID_REASON, rep.errors[0].message)


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class PictureKindTest(unittest.TestCase):
    """The picture kind of a fill is images.<id>.adjustments.type of compute.json (Q16)."""

    def test_a_type_in_the_composition_adjustments_is_an_unknown_member(self):
        doc = compute_json(fill_entry("motif", motif=MOTIF), "solid_shapes")
        doc["compositions"]["1"]["adjustments"]["type"] = "photograph"
        rep = check_project(doc)
        self.assertEqual(rep.codes("error"), [UNKNOWN])

    def test_fill_is_not_checked_when_the_image_has_no_entry(self):
        doc = compute_json(fill_entry("motif", motif=MOTIF), "photograph")
        del doc["images"]["1"]
        rep = check_project(doc)
        self.assertEqual(rep.codes("error"), [])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class NailsMemberTest(unittest.TestCase):
    """A fill never stores nails in compute.json, whatever its placement (Q14)."""

    def test_nails_member_on_outline_fill_is_refused(self):
        rep = check_project(compute_json(fill_entry("outline", nails=[]), "photograph"))
        self.assertEqual(rep.codes("error"), [NAILS_NOT_ALLOWED])

    def test_nails_member_on_edge_fill_is_refused(self):
        rep = check_project(compute_json(fill_entry("edge", edge=EDGE, nails=[]), "photograph"))
        self.assertEqual(rep.codes("error"), [NAILS_NOT_ALLOWED])

    def test_nails_member_on_mesh_contours_is_refused(self):
        entry = fill_entry("mesh", mesh=dict(MESH, contours=True), nails=[])
        rep = check_project(compute_json(entry, "solid_shapes"))
        self.assertEqual(rep.codes("error"), [NAILS_NOT_ALLOWED])


class ReaderCodesTest(unittest.TestCase):
    """The codes the reader gives to the fill members of compute.json (section H)."""

    def test_nails_member_of_a_fill_maps_to_nails_not_allowed(self):
        self.assertEqual(cl.reader_code("compute", "not", ["compositions", "1", "fill", "nails"]),
                         NAILS_NOT_ALLOWED)


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class OnePictureTest(unittest.TestCase):
    """A composition refers to one zone and at most one picture (FR-015)."""

    def test_a_composition_with_a_list_of_pictures_is_refused(self):
        doc = compute_json(fill_entry("outline"))
        doc["compositions"]["1"]["image"] = [1, 2]
        rep = check_project(doc)
        self.assertIn("jobs.type", rep.codes("error"))


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class SavedBeforeSpec011Test(unittest.TestCase):
    """A file saved before spec 011 keeps its top-level compute_nails, which is reported and not read (FR-020)."""

    def test_top_level_compute_nails_is_reported_as_retired(self):
        doc = compute_json(fill_entry("outline"))
        doc["compute_nails"] = {"placement": "edge", "count": 200, "seed": SEED, "computed_name": "Old nails"}
        rep = check_project(doc)
        self.assertEqual(rep.codes("error"), [])
        self.assertIn(RETIRED, rep.codes("warning"))

    def test_compute_json_without_compute_nails_has_no_retired_warning(self):
        rep = check_project(compute_json(fill_entry("outline")))
        self.assertNotIn(RETIRED, rep.codes("warning"))


if __name__ == "__main__":
    unittest.main()
