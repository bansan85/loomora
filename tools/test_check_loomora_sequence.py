#!/usr/bin/env python
"""Tests of the kind byte of sequence.bin in the checkers (spec 010, research R-17).

Usage:
  python tools/test_check_loomora_sequence.py

A sequence of a vector run has header bit 2 set and one kind byte (0 pattern, 1 duplicated, 2 joining) after
each record (core/src/format/codec/sequence_codec.hpp). A record type of 3 stays reserved. The tests check
that tools/check_loomora.py and tools/check_exports_content.py read such a sequence like the library does.
The tests that validate a project need the docs submodule (the JSON schemas): they are skipped with a message
when it is not checked out.

Standard library only (Python 3.8+).
"""
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import check_exports_content as cec  # noqa: E402
import check_loomora as cl  # noqa: E402
import loomora_pyfmt as pf  # noqa: E402

SCHEMAS_PRESENT = Path(cl.SCHEMA_DIR).is_dir()
SKIP_REASON = "the docs submodule (the JSON schemas) is not checked out"

# (nail, rotation, type, spool, level, kind): start, three segments, end, the kinds cycling.
RECORDS = [(0, 0, 1, 0, 0, 0), (4, 0, 0, 0, 0, 1), (2, 1, 0, 0, 0, 2), (6, 0, 0, 0, 0, 0), (1, 1, 2, 0, 0, 1)]


def check(sequence):
    """The report of tools/check_loomora.py on the reference project holding `sequence` as sequence.bin."""
    project = pf.basic_project()
    project.set("results/1/sequence.bin", sequence)
    result = project.doc("results/1/result.json")
    result["steps"] = len(RECORDS)
    project.set("results/1/result.json", result)
    return cl.check_bytes(project.build(), "sequence")


@unittest.skipUnless(SCHEMAS_PRESENT, SKIP_REASON)
class CheckerKindByteTest(unittest.TestCase):
    """tools/check_loomora.py reads the kind byte."""

    def test_sequence_with_kind_bytes_is_accepted(self):
        report = check(pf.sequence_bin(RECORDS, kinds=True))
        self.assertEqual(report.codes("error"), [])

    def test_kind_above_joining_is_refused(self):
        records = RECORDS[:-1] + [RECORDS[-1][:5] + (3,)]
        self.assertIn("seq.header", check(pf.sequence_bin(records, kinds=True)).codes("error"))

    def test_reserved_header_bit_one_is_refused(self):
        self.assertIn("seq.header", check(pf.sequence_bin(RECORDS, header_flags=2)).codes("error"))

    def test_reserved_type_three_is_refused_with_kind_bytes(self):
        records = [RECORDS[0][:2] + (3,) + RECORDS[0][3:]] + RECORDS[1:]
        self.assertIn("seq.record", check(pf.sequence_bin(records, kinds=True)).codes("error"))


class ExportsKindByteTest(unittest.TestCase):
    """tools/check_exports_content.py reads the kind byte."""

    SPOOLS = [{"spool": 1}]

    def test_sequence_with_kind_bytes_is_decoded(self):
        steps = cec.decode_sequence(pf.sequence_bin(RECORDS, kinds=True), False, self.SPOOLS)
        self.assertEqual([s.nail for s in steps], [r[0] for r in RECORDS])
        self.assertEqual([s.kind for s in steps], ["start", "segment", "segment", "segment", "end"])

    def test_sequence_with_levels_and_kind_bytes_is_decoded(self):
        data = pf.sequence_bin([r[:4] + (7,) + r[5:] for r in RECORDS], levels=True, kinds=True)
        steps = cec.decode_sequence(data, True, self.SPOOLS)
        self.assertEqual([s.level for s in steps], [7] * len(RECORDS))


if __name__ == "__main__":
    unittest.main()
