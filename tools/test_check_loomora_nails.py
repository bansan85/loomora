#!/usr/bin/env python
"""Tests of the nail fill rules of ADR 0044 in tools/check_loomora.py (spec 011, T004).

Usage:
  python tools/test_check_loomora_nails.py

Each test writes the basic reference project of tools/loomora_pyfmt.py (one frame, one layout with its
nails, one image) and adds a compute.json with one composition and one compute_nails entry. The tests
check the error codes that the checker reports (specs/011-nails-wizard/contracts/nails-format.md,
sections 1, 2 and 4). The tests need the docs submodule (the JSON schemas): they are skipped with a
message when it is not checked out.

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

COMPOSITION_REQUIRED = "jobs.composition_required"
NAILS_NOT_ALLOWED = "jobs.nails_not_allowed"
FILL_NOT_ALLOWED = "jobs.fill_not_allowed"
SOLID_REASON = "the picture is not solid shapes"


def adjustments(picture):
    return {"brightness": 0, "contrast": 0, "gamma": 1, "blur": 0, "grayscale": True, "invert": False,
            "invert_mode": "auto", "type": picture}


def nails_entry(placement, **members):
    """A compute_nails entry on the reference project: frame 1, layout 1, image 1."""
    entry = {"frame": 1, "layout": 1, "image": 1, "placement": placement, "computed_name": "Nails",
             "count": 200, "seed": SEED}
    entry.update(members)
    return entry


def compute_json(entry, picture="photograph"):
    """compute.json with composition 1 (frame 1, layout 1, image 1) of the given picture type."""
    composition = {"name": "Portrait", "frame": 1, "layout": 1, "image": 1, "geometry": GEOMETRY,
                   "adjustments": adjustments(picture)}
    return {"version": 1, "compositions": {"1": composition}, "next_composition_id": 2,
            "compute_nails": entry}


def check_project(compute=None):
    """The report of the checker on the reference project, with compute.json when `compute` is given."""
    project = pf.basic_project()
    if compute is not None:
        project.set("compute.json", compute)
    return cl.check_bytes(project.build(), "nails")


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class ZoneOnlyFillsTest(unittest.TestCase):
    """Rows of contracts/nails-format.md section 1 that store the nails in the zone."""

    def test_outline_without_composition_is_accepted(self):
        rep = check_project(compute_json(nails_entry("outline")))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_outline_with_composition_is_accepted(self):
        rep = check_project(compute_json(nails_entry("outline", composition=1)))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_grid_without_composition_is_accepted(self):
        rep = check_project(compute_json(nails_entry("mesh", mesh=dict(MESH, contours=False))))
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])

    def test_grid_on_photograph_with_composition_is_accepted(self):
        rep = check_project(compute_json(nails_entry("mesh", composition=1, mesh=dict(MESH, contours=False))))
        self.assertEqual(rep.codes("error"), [])

    def test_mesh_without_contours_on_photograph_is_accepted(self):
        rep = check_project(compute_json(nails_entry("mesh", composition=1, mesh=dict(MESH)), "photograph"))
        self.assertEqual(rep.codes("error"), [])

    def test_layout_nails_without_compute_entry_are_accepted(self):
        rep = check_project(None)
        self.assertEqual(rep.codes("error"), [])
        self.assertEqual(rep.warnings, [])


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class DependentFillsTest(unittest.TestCase):
    """Rows of contracts/nails-format.md section 1 that read the picture (edge, density, mesh with
    contours, motif) and section 2 (fills allowed for each picture type)."""

    def test_edge_without_composition_is_refused(self):
        rep = check_project(compute_json(nails_entry("edge", edge=EDGE)))
        self.assertEqual(rep.codes("error"), [COMPOSITION_REQUIRED])

    def test_edge_with_composition_is_accepted(self):
        rep = check_project(compute_json(nails_entry("edge", composition=1, edge=EDGE), "photograph"))
        self.assertEqual(rep.codes("error"), [])

    def test_edge_with_nails_member_is_refused(self):
        entry = nails_entry("edge", composition=1, edge=EDGE, nails=[])
        rep = check_project(compute_json(entry, "photograph"))
        self.assertEqual(rep.codes("error"), [NAILS_NOT_ALLOWED])

    def test_density_without_composition_is_refused(self):
        rep = check_project(compute_json(nails_entry("density", density=DENSITY)))
        self.assertEqual(rep.codes("error"), [COMPOSITION_REQUIRED])

    def test_density_with_composition_is_accepted(self):
        rep = check_project(compute_json(nails_entry("density", composition=1, density=DENSITY), "photograph"))
        self.assertEqual(rep.codes("error"), [])

    def test_mesh_contours_without_composition_is_refused(self):
        rep = check_project(compute_json(nails_entry("mesh", mesh=dict(MESH, contours=True))))
        self.assertEqual(rep.codes("error"), [COMPOSITION_REQUIRED])

    def test_mesh_contours_on_solid_shapes_is_accepted(self):
        rep = check_project(compute_json(nails_entry("mesh", composition=1, mesh=dict(MESH, contours=True)),
                                         "solid_shapes"))
        self.assertEqual(rep.codes("error"), [])

    def test_mesh_without_contours_on_solid_shapes_is_accepted(self):
        rep = check_project(compute_json(nails_entry("mesh", composition=1, mesh=dict(MESH)), "solid_shapes"))
        self.assertEqual(rep.codes("error"), [])

    def test_mesh_contours_on_photograph_is_refused(self):
        rep = check_project(compute_json(nails_entry("mesh", composition=1, mesh=dict(MESH, contours=True)),
                                         "photograph"))
        self.assertEqual(rep.codes("error"), [FILL_NOT_ALLOWED])
        self.assertIn(SOLID_REASON, rep.errors[0].message)

    def test_mesh_contours_with_nails_member_is_refused(self):
        entry = nails_entry("mesh", composition=1, mesh=dict(MESH, contours=True), nails=[])
        rep = check_project(compute_json(entry, "solid_shapes"))
        self.assertEqual(rep.codes("error"), [NAILS_NOT_ALLOWED])

    def test_motif_without_composition_is_refused(self):
        rep = check_project(compute_json(nails_entry("motif")))
        self.assertEqual(rep.codes("error"), [COMPOSITION_REQUIRED])

    def test_motif_on_solid_shapes_is_accepted(self):
        rep = check_project(compute_json(nails_entry("motif", composition=1), "solid_shapes"))
        self.assertEqual(rep.codes("error"), [])

    def test_motif_on_photograph_is_refused(self):
        rep = check_project(compute_json(nails_entry("motif", composition=1), "photograph"))
        self.assertEqual(rep.codes("error"), [FILL_NOT_ALLOWED])
        self.assertIn(SOLID_REASON, rep.errors[0].message)


if __name__ == "__main__":
    unittest.main()
