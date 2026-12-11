#!/usr/bin/env python
"""Tests of the schema loading of tools/check_loomora.py: a layout that refers to a motif definition.

Usage:
  python tools/test_check_loomora_schemas.py

The layout and nails schemas are subschemas of layout.schema.json. They refer to `#/definitions/motif`,
so the loaded subschemas must keep their definitions (spec 010, ADR 0042). Each test runs on both validation
engines: the built-in Draft-07 subset and jsonschema (skipped when it is not installed). The tests need the
docs submodule (the JSON schemas): they are skipped with a message when it is not checked out.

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

try:
    import jsonschema  # noqa: F401
    JSONSCHEMA_PRESENT = True
except ImportError:
    JSONSCHEMA_PRESENT = False

HATCHING = {"pattern": "hatching", "hatching": {"angle_deg": 45, "step_mm": 5}}


def motif_layout(motif):
    """The reference layout document (id 1, frame 1, 8 nails) with the given `motif` member."""
    doc = pf.layout(1, 1, 8)
    doc["motif"] = motif
    return doc


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class MotifReferenceTest(unittest.TestCase):
    """The layout schema resolves its reference to the motif definition."""

    def engines(self):
        yield "mini"
        if JSONSCHEMA_PRESENT:
            yield "jsonschema"

    def test_layout_with_a_motif_is_valid_on_every_engine(self):
        schema = cl._load_schemas(cl.SCHEMA_DIR)["layout"]
        for engine in self.engines():
            with self.subTest(engine=engine):
                self.assertEqual(cl.schema_errors(schema, motif_layout(HATCHING), engine), [])

    def test_layout_with_an_unknown_motif_pattern_is_refused_on_every_engine(self):
        schema = cl._load_schemas(cl.SCHEMA_DIR)["layout"]
        bad = {"pattern": "spirals"}
        for engine in self.engines():
            with self.subTest(engine=engine):
                errors = cl.schema_errors(schema, motif_layout(bad), engine)
                self.assertTrue(errors)
                self.assertIn(["motif", "pattern"], [e[1] for e in errors])

    def test_project_with_a_motif_layout_is_valid(self):
        project = pf.basic_project()
        project.set("frames/1/layouts/1/layout.json", motif_layout(HATCHING))
        report = cl.check_bytes(project.build(), "motif")
        self.assertEqual(report.codes("error"), [])


if __name__ == "__main__":
    unittest.main()
