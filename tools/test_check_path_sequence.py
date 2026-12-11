#!/usr/bin/env python
"""Tests of tools/check_path_sequence.py: FR-002 on crafted saved projects (spec 006, T046).

Usage:
  python tools/test_check_path_sequence.py

Each test writes a small .loomora zip in a temporary directory: a 2D frame (500 mm square), a
four-nail layout, one spool (0.3 mm), compute.json with the minimum step, and a crafted
results/1/sequence.bin (spec 002 contracts/project-format.md section 5.1). The fixtures of T045 are
not needed. The tests need the docs submodule (the checker reads the contract): they are skipped
with a message when it is not checked out.

Standard library only (Python 3.8+).
"""
import importlib.util
import json
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
import zlib
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
CHECKER = TOOLS / "check_path_sequence.py"
CONTRACT = (TOOLS.parent / "docs" / "implementation" / "specs" / "002-loomora-file-format" / "contracts"
            / "project-format.md")

CW, CCW = 0, 1
SEGMENT, START, END = 0, 1, 2

# Nails (id, x mm, y mm), 2 mm diameter. Nail 1 sits 0.5 mm above the axis between nails 0 and 2:
# a clockwise string from nail 0 to nail 2 passes 0.65 mm from its centre (the string radius is
# 0.15 mm, so the nail radius plus half the string is 1.15 mm): a broken step. Nail 3 is far above.
NAILS = [(0, -100.0, 0.0), (1, 0.0, 0.5), (2, 100.0, 0.0), (3, 0.0, 150.0)]

# start at nail 0 (CW), then 0 -> 3 (CW -> CW) and 3 -> 2 (CW -> CW): both admissible.
VALID = [(0, START, CW, 0), (3, SEGMENT, CW, 0), (2, SEGMENT, CW, 0)]
# start at nail 0 (CW), then 0 -> 2 (CW -> CW), which passes nail 1: record 1 breaks FR-002;
# then 2 -> 3 (CW -> CW) is admissible again.
BROKEN = [(0, START, CW, 0), (2, SEGMENT, CW, 0), (3, SEGMENT, CW, 0)]

SQUARE = [[-250, -250], [250, -250], [250, 250], [-250, 250]]
SMALL_SQUARE = [[-5, -5], [5, -5], [5, 5], [-5, 5]]


def load_checker():
    spec = importlib.util.spec_from_file_location("check_path_sequence", str(CHECKER))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def varint(value):
    out = bytearray()
    while True:
        low = value & 0x7F
        value >>= 7
        if value:
            out.append(low | 0x80)
        else:
            out.append(low)
            return bytes(out)


def sequence_bin(records, levels=False, kinds=None, flags=None):
    """Entry bytes for records (nail, type, rotation, spool index < 31), with the CRC-32 at the end.

    kinds is a list with one kind byte per record (header bit 2), or None for no kind byte. flags
    replaces the header flags byte (to craft reserved bits)."""
    if flags is None:
        flags = (1 if levels else 0) | (4 if kinds is not None else 0)
    body = bytearray(b"LMSQ")
    body += bytes([1, flags])
    body += varint(len(records))
    for index, (nail, typ, rotation, spool) in enumerate(records):
        body += varint(nail)
        body.append((rotation & 1) | (typ << 1) | (spool << 3))
        if levels:
            body.append(0)
        if kinds is not None:
            body.append(kinds[index])
    body += struct.pack("<I", zlib.crc32(bytes(body)) & 0xFFFFFFFF)
    return bytes(body)


def write_project(directory, records, min_mm=10.0, exclusions=(), sequence=None):
    path = Path(directory) / "test.loomora"
    nails = {"nails": [{"id": nid, "x": x, "y": y, "diameter": 2, "kind": "interior" if nid == 1 else "boundary"}
                       for nid, x, y in NAILS]}
    frame = {"id": 1, "name": "Square", "kind": "2d", "dimensions": {"width_mm": 500, "height_mm": 500},
             "background": "#ffffff",
             "outline": {"type": "polygon", "polyline": SQUARE},
             "exclusions": [{"type": "polygon", "polyline": ring} for ring in exclusions],
             "surface": "plane"}
    compute = {"version": 1, "layouts": {"1": {"min_distance_mm": min_mm, "nail_diameter_mm": 2}}}
    spools = {"spools": [{"id": 1, "name": "Black", "color": "#000000", "opacity": 1, "diameter_mm": 0.3,
                          "available_length_mm": 200000}]}
    result = {"id": 1, "name": "Test", "created_at": "2026-11-25T10:00:00Z", "frame": 1, "layout": 1,
              "images": [{"image": 1}], "spools": [{"spool": 1, "length_mm": 100000}],
              "steps": len(records), "levels": False, "thumbnail": {"entry": "results/1/thumb.png"}}
    if sequence is None:
        sequence = sequence_bin(records)
    with zipfile.ZipFile(str(path), "w") as archive:
        archive.writestr("mimetype", b"application/vnd.loomora+zip", compress_type=zipfile.ZIP_STORED)
        for name, document in (("compute.json", compute), ("spools.json", spools),
                               ("frames/1/frame.json", frame),
                               ("frames/1/layouts/1/layout.json",
                                {"id": 1, "name": "Four", "frame": 1, "nail_count": len(NAILS)}),
                               ("frames/1/layouts/1/nails.json", nails),
                               ("results/1/result.json", result)):
            archive.writestr(name, json.dumps(document), compress_type=zipfile.ZIP_DEFLATED)
        archive.writestr("results/1/sequence.bin", sequence, compress_type=zipfile.ZIP_STORED)
    return path


def run_checker(*args, checker=CHECKER):
    return subprocess.run([sys.executable, str(checker)] + [str(a) for a in args],
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)


class CheckPathSequenceTest(unittest.TestCase):

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="check-path-sequence-")

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def require_docs(self):
        if not CONTRACT.is_file():
            self.skipTest("docs submodule not checked out (spec 002 contract missing): "
                          "git -c protocol.file.allow=always submodule update --init docs/implementation")

    def test_round_half_away_from_zero(self):
        checker = load_checker()
        cases = {0.0: 0, 0.49: 0, 0.5: 1, 2.4999: 2, 2.5: 3, -0.5: -1, -2.5: -3, -0.49: 0, 123.0: 123}
        for value, expected in cases.items():
            self.assertEqual(checker.round_half_away(value), expected, value)

    def test_valid_sequence_exits_0(self):
        self.require_docs()
        project = write_project(self.tmp, VALID)
        proc = run_checker(project)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        self.assertIn("OK", proc.stdout)

    def test_broken_step_is_reported(self):
        self.require_docs()
        project = write_project(self.tmp, BROKEN)
        proc = run_checker(project)
        self.assertEqual(proc.returncode, 1, proc.stdout + proc.stderr)
        self.assertIn("record 1", proc.stdout)
        self.assertIn("nail 1", proc.stdout)
        self.assertNotIn("record 2", proc.stdout)

    def test_minimum_step_is_reported(self):
        self.require_docs()
        # 0 -> 3 and 3 -> 2 are 180.3 mm apart: both break a 190 mm minimum step.
        project = write_project(self.tmp, VALID, min_mm=190.0)
        proc = run_checker(project)
        self.assertEqual(proc.returncode, 1, proc.stdout + proc.stderr)
        self.assertIn("minimum step", proc.stdout)
        self.assertIn("record 1", proc.stdout)
        self.assertIn("record 2", proc.stdout)

    def test_exclusion_is_reported(self):
        self.require_docs()
        # 0 -> 2 runs along y = 1.15 mm through the small square around the origin.
        project = write_project(self.tmp, BROKEN[:2], exclusions=[SMALL_SQUARE])
        proc = run_checker(project)
        self.assertEqual(proc.returncode, 1, proc.stdout + proc.stderr)
        self.assertIn("exclusion 1", proc.stdout)

    def test_crc_mismatch_is_reported(self):
        self.require_docs()
        data = bytearray(sequence_bin(VALID))
        data[6] ^= 0x01                      # the count byte: the CRC no longer matches
        project = write_project(self.tmp, VALID, sequence=bytes(data))
        proc = run_checker(project)
        self.assertEqual(proc.returncode, 1, proc.stdout + proc.stderr)
        self.assertIn("CRC-32", proc.stdout + proc.stderr)

    def test_kind_byte_after_each_record_is_skipped(self):
        self.require_docs()
        sequence = sequence_bin(VALID, kinds=[0, 1, 2])
        project = write_project(self.tmp, VALID, sequence=sequence)
        proc = run_checker(project)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)

    def test_kind_byte_with_levels_is_skipped(self):
        self.require_docs()
        sequence = sequence_bin(VALID, levels=True, kinds=[0, 0, 0])
        project = write_project(self.tmp, VALID, sequence=sequence)
        proc = run_checker(project)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)

    def test_unknown_kind_is_reported(self):
        self.require_docs()
        project = write_project(self.tmp, VALID, sequence=sequence_bin(VALID, kinds=[0, 3, 0]))
        proc = run_checker(project)
        self.assertEqual(proc.returncode, 1, proc.stdout + proc.stderr)
        self.assertIn("kind 3", proc.stdout + proc.stderr)

    def test_reserved_header_bits_are_refused(self):
        self.require_docs()
        for flags in (2, 8, 0x80, 4 | 2):
            sequence = sequence_bin(VALID, flags=flags)
            project = write_project(self.tmp, VALID, sequence=sequence)
            proc = run_checker(project)
            self.assertEqual(proc.returncode, 1, "%02x: %s" % (flags, proc.stdout + proc.stderr))
            self.assertIn("reserved header flags", proc.stdout + proc.stderr)

    def test_missing_docs_submodule_exits_2(self):
        # A copy of the checker in a tree without docs/: the contract cannot be found.
        tree = Path(self.tmp) / "tree"
        (tree / "tools").mkdir(parents=True)
        shutil.copy(str(CHECKER), str(tree / "tools" / "check_path_sequence.py"))
        project = write_project(self.tmp, VALID)
        proc = run_checker(project, checker=tree / "tools" / "check_path_sequence.py")
        self.assertEqual(proc.returncode, 2, proc.stdout + proc.stderr)
        self.assertIn("docs/implementation", proc.stderr)

    def test_help_exits_0(self):
        proc = run_checker("--help")
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        self.assertIn("usage", proc.stdout.lower())


if __name__ == "__main__":
    unittest.main()
