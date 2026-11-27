#!/usr/bin/env python
"""Tests of tools/check_clipper2_port.py: the four comparison rules of
docs/implementation/specs/006-path-computation/contracts/clipper2-port-acceptance.md, on crafted dumps.

Usage:
  python tools/test_check_clipper2_port.py

Each test writes a reference directory and a port directory of dumps in a temporary
directory, runs the checker as a command, and checks its exit status and its output lines.
Standard library only (Python 3.8+).
"""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

CHECKER = Path(__file__).resolve().parent / "check_clipper2_port.py"

SQUARE = [(0, 0), (1000, 0), (1000, 1000), (0, 1000)]


def dump(case, op, paths):
    """Text of one dump: paths is a list of (closed, [(x, y), ...]) in the order given."""
    lines = ["case " + case, "op " + op, "out %d" % len(paths)]
    for closed, points in paths:
        lines.append("path %d %d" % (len(points), 1 if closed else 0))
        lines.extend("%d %d" % (x, y) for x, y in points)
    return "\n".join(lines) + "\n"


class CheckerRun(object):
    def __init__(self, code, lines, stderr):
        self.code = code
        self.lines = lines
        self.stderr = stderr


class CheckClipper2PortTest(unittest.TestCase):

    def run_checker(self, reference, port):
        """reference and port map a case name to the text of its dump (file <name>.dump)."""
        with tempfile.TemporaryDirectory() as tmp:
            ref_dir = Path(tmp) / "reference"
            port_dir = Path(tmp) / "port"
            for directory, dumps in ((ref_dir, reference), (port_dir, port)):
                directory.mkdir()
                for name, text in dumps.items():
                    with open(str(directory / (name + ".dump")), "w", encoding="utf-8",
                              newline="\n") as handle:
                        handle.write(text)
            proc = subprocess.run(
                [sys.executable, str(CHECKER), "--reference", str(ref_dir), "--port", str(port_dir)],
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding="utf-8")
        lines = [line for line in proc.stdout.splitlines() if line.strip()]
        return CheckerRun(proc.returncode, lines, proc.stderr)

    def assertPass(self, run, case):
        self.assertEqual(run.code, 0, run.stderr)
        self.assertEqual(run.lines, ["PASS " + case])

    def assertFail(self, run, case, rule):
        self.assertEqual(run.code, 1, run.stderr)
        self.assertEqual(len(run.lines), 1, run.lines)
        prefix = "FAIL %s %d " % (case, rule)
        self.assertTrue(run.lines[0].startswith(prefix), run.lines[0])
        self.assertGreater(len(run.lines[0]), len(prefix), "the detail is empty")

    def test_identical_dumps_pass(self):
        text = dump("square", "union", [(True, SQUARE)])
        run = self.run_checker({"square": text}, {"square": text})
        self.assertPass(run, "square")

    def test_different_vertex_count_fails_rule_2(self):
        reference = dump("square", "union", [(True, SQUARE)])
        port = dump("square", "union", [(True, SQUARE[:3])])
        self.assertFail(self.run_checker({"square": reference}, {"square": port}), "square", 2)

    def test_different_closed_flag_fails_rule_2(self):
        reference = dump("square", "union", [(True, SQUARE)])
        port = dump("square", "union", [(False, SQUARE)])
        self.assertFail(self.run_checker({"square": reference}, {"square": port}), "square", 2)

    def test_different_path_count_fails_rule_2(self):
        reference = dump("square", "union", [(True, SQUARE)])
        port = dump("square", "union", [(True, SQUARE), (True, SQUARE)])
        self.assertFail(self.run_checker({"square": reference}, {"square": port}), "square", 2)

    def test_vertex_order_swap_fails_rule_3(self):
        reference = dump("square", "union", [(True, SQUARE)])
        swapped = [SQUARE[1], SQUARE[0], SQUARE[2], SQUARE[3]]
        port = dump("square", "union", [(True, swapped)])
        self.assertFail(self.run_checker({"square": reference}, {"square": port}), "square", 3)

    def test_coordinate_2_um_away_fails_rule_3(self):
        reference = dump("square", "union", [(True, SQUARE)])
        moved = [(0, 0), (1002, 0), (1000, 1000), (0, 1000)]
        port = dump("square", "union", [(True, moved)])
        self.assertFail(self.run_checker({"square": reference}, {"square": port}), "square", 3)

    def test_coordinates_1_um_away_pass(self):
        reference = dump("square", "union", [(True, SQUARE)])
        moved = [(-1, 0), (1000, 0), (1000, 1001), (0, 999)]
        port = dump("square", "union", [(True, moved)])
        self.assertPass(self.run_checker({"square": reference}, {"square": port}), "square")

    def test_different_operation_fails_rule_1(self):
        reference = dump("square", "union", [(True, SQUARE)])
        port = dump("square", "difference", [(True, SQUARE)])
        self.assertFail(self.run_checker({"square": reference}, {"square": port}), "square", 1)

    def test_case_missing_in_port_fails_rule_1(self):
        text = dump("square", "union", [(True, SQUARE)])
        other = dump("triangle", "union", [(True, SQUARE[:3])])
        run = self.run_checker({"square": text, "triangle": other}, {"square": text})
        self.assertEqual(run.code, 1, run.stderr)
        self.assertEqual(len(run.lines), 2, run.lines)
        self.assertIn("PASS square", run.lines)
        self.assertRegex("\n".join(run.lines), r"(?m)^FAIL triangle 1 ")

    def test_malformed_port_dump_fails_rule_4(self):
        reference = dump("square", "union", [(True, SQUARE)])
        port = "case square\nop union\nout 1\npath 4 1\n0 0\n1000 0\n"
        self.assertFail(self.run_checker({"square": reference}, {"square": port}), "square", 4)

    def test_one_line_per_case(self):
        text = dump("square", "union", [(True, SQUARE)])
        reference_other = dump("other", "union", [(True, SQUARE)])
        port_other = dump("other", "union", [(True, SQUARE[:3])])
        run = self.run_checker({"square": text, "other": reference_other},
                               {"square": text, "other": port_other})
        self.assertEqual(run.code, 1, run.stderr)
        self.assertEqual(len(run.lines), 2, run.lines)
        self.assertIn("PASS square", run.lines)
        self.assertRegex("\n".join(run.lines), r"(?m)^FAIL other 2 ")


if __name__ == "__main__":
    unittest.main()
