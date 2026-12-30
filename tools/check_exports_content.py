#!/usr/bin/env python
"""Independent checkers of the export files of a result (spec 004, UI scenario exports-content).

Each export of the Path export page and of the Nail positioning page is read back with Python only and compared
with what the project holds, so that a regression of the application cannot go unseen. The checkers share no
code with the library: they decode the stored result (sequence.bin, project-format.md section 5.1) and the
layout themselves, rebuild the expected content of each file from the documented format of that file and compare.
The files are those of the scenario tests/ui/scenarios/exports-content.json, one name per check kind
`content:<format>` of its expect_file steps:

  text-list           step=1 nail=12 label=L12 spool=2 dir=CW type=start level=0, one line per step (LF)
  csv-list            step,nail,label,spool,dir,type,level, RFC 4180, CRLF
  illustrated-sheet   the illustrated data sheet (PDF): title, project, result, counts, spool table (length, length
                      with the safety margin, steps), the layout to scale, the passes per nail, the footers
  weaving-gcode       G21, G90, then one G1 X<x> Y<y> F<feed> per step with the step fields in a comment
  structured-svg      width, height and viewBox of the layout, the steps as comments, one layer_spool_<id> path per spool
  machine-json        an array of {step, from_nail, from_side, to_nail, to_side, spool_id, type, level, label}
  machine-csv         the same members as columns, RFC 4180, CRLF
  pdf-template        the tiled nail template (PDF): tile count, page size, captions, registration marks,
                      overlap bands, the outline and every nail circle of every tile at its place

The project is the one the export was made from (--project FILE); without it the field matrix project of
tools/gen_field_matrix.py is built in memory. The result is the one named by --result (default "Result typical"),
read with the feed rate and the safety margin that the export object of its manifest stores (feed rate 1000 and safety
margin 10 % when it stores none).

Usage:
  python tools/check_exports_content.py <format> <file> [--project FILE] [--result NAME]
  python tools/check_exports_content.py --selftest

Prints "PASS <format> <file>: ..." or "FAIL <format> <file>: <problem>" followed by the first problems, one per
line. Exit status: 0 the file passes, 1 it does not, 2 usage error or unreadable project. Standard library only
(the PDF structure is read with tools/pdf_check.py, the project is validated with tools/check_loomora.py).
"""
from __future__ import print_function

import argparse
import io
import json
import math
import os
import re
import struct
import sys
import xml.etree.ElementTree as ET
import zipfile
import zlib
from collections import OrderedDict

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import pdf_check  # noqa: E402  (the independent PDF reader of tools/)
from gen_ui_scenarios import varint_at  # noqa: E402  (the independent LEB128 reader)

DEFAULT_RESULT = "Result typical"
DEFAULT_FEED = 1000.0
DEFAULT_MARGIN_PERCENT = 10.0
MAX_PROBLEMS = 200      # kept by a checker
SHOWN_PROBLEMS = 5      # printed by the command line
NUM_TOL = 0.0006        # a number is written with at most three decimals
TOL_MM = 0.01           # a position on a PDF page (points are written with three decimals)
PT_PER_MM = 72.0 / 25.4
SVG_NS = "http://www.w3.org/2000/svg"
SHEET_TITLE = "Loomora data sheet"


class UsageError(Exception):
    pass


# ---- the project -----------------------------------------------------------------------------------
class Step(object):
    def __init__(self, number, nail, ccw, kind, spool_index, level, spool):
        self.number, self.nail, self.ccw, self.kind = number, nail, ccw, kind
        self.spool_index, self.level, self.spool = spool_index, level, spool

    @property
    def direction(self):
        return "CCW" if self.ccw else "CW"


class Nail(object):
    def __init__(self, ident, x, y, diameter, label):
        self.id, self.x, self.y, self.diameter, self.label = ident, x, y, diameter, label


class Project(object):
    """What the exports of one result are made from: the result, its steps in weaving order, the nails of its
    layout, the spools it selects, the size of its frame and the export settings of the project."""

    def __init__(self, title, result, steps, nails, spool_names, frame_size, export=None):
        self.title, self.result, self.steps, self.nails = title, result, steps, nails
        self.spool_names, self.frame_size = spool_names, frame_size
        export = export or {}
        self.feed = export.get("feed_rate", DEFAULT_FEED)
        self.margin = export.get("safety_margin_percent", DEFAULT_MARGIN_PERCENT)

    @property
    def result_id(self):
        return self.result["id"]

    @property
    def spool_ids(self):
        return [s["spool"] for s in self.result["spools"]]

    def nail(self, ident):
        return self.nails[ident]


def decode_sequence(data, levels, spools):
    """The steps of a sequence.bin (project-format.md section 5.1): header, count, records, CRC-32."""
    if data[:4] != b"LMSQ" or data[4:5] != b"\x01":
        raise UsageError("sequence.bin does not start with LMSQ and version 1")
    if data[5] & ~5:
        raise UsageError("sequence.bin: a reserved header flag is set")
    if bool(data[5] & 1) != bool(levels):
        raise UsageError("sequence.bin: its levels bit differs from the result")
    kinds = bool(data[5] & 4)
    if struct.unpack("<I", data[-4:])[0] != zlib.crc32(data[:-4]) & 0xFFFFFFFF:
        raise UsageError("sequence.bin: the CRC-32 does not match")
    count, pos = varint_at(data, 6)
    steps = []
    for number in range(1, count + 1):
        nail, pos = varint_at(data, pos)
        flags = data[pos]
        pos += 1
        level = 0
        if levels:
            level = data[pos]
            pos += 1
        if kinds:
            if data[pos] > 2:
                raise UsageError("sequence.bin: step %d has the unknown string kind %d" % (number, data[pos]))
            pos += 1
        index = flags >> 3
        if index == 31:
            raise UsageError("sequence.bin: a spool index of 31 or more is not read by this checker")
        kind = (flags >> 1) & 3
        if kind == 3:
            raise UsageError("sequence.bin: a record of the reserved type 3")
        if index >= len(spools):
            raise UsageError("sequence.bin: step %d refers to spool index %d of %d" % (number, index, len(spools)))
        steps.append(Step(number, nail, bool(flags & 1), ("segment", "start", "end")[kind], index, level,
                          spools[index]["spool"]))
    if pos != len(data) - 4:
        raise UsageError("sequence.bin: the records end at byte %d, the CRC-32 is at byte %d" % (pos, len(data) - 4))
    return steps


def load_project_bytes(data, result_name=DEFAULT_RESULT, label="the project"):
    """The Project of the result `result_name` of the .loomora `data`. Raises UsageError."""
    import check_loomora
    if os.path.isdir(check_loomora.SCHEMA_DIR):     # the docs submodule; without it the project is read as it is
        report = check_loomora.check_bytes(data, label)
        if not report.valid:
            raise UsageError("%s is not a valid project: %s" % (label, report.errors[0].line()))
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
        manifest = json.loads(z.read("manifest.json").decode("utf-8"))
        found = None
        for rid in manifest["order"]["results"]:
            doc = json.loads(z.read("results/%d/result.json" % rid).decode("utf-8"))
            if doc["name"] == result_name:
                found = doc
                break
        if found is None:
            raise UsageError("%s has no result named %r" % (label, result_name))
        steps = decode_sequence(z.read("results/%d/sequence.bin" % found["id"]), found["levels"], found["spools"])
        if len(steps) != found["steps"]:
            raise UsageError("%s: the result says %d steps, its sequence holds %d" % (label, found["steps"], len(steps)))
        frame = json.loads(z.read("frames/%d/frame.json" % found["frame"]).decode("utf-8"))
        nails_doc = json.loads(z.read("frames/%d/layouts/%d/nails.json" % (found["frame"], found["layout"])).decode("utf-8"))
        spools_doc = json.loads(z.read("spools.json").decode("utf-8"))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError) as e:
        raise UsageError("%s is not a readable project: %s" % (label, e))
    nails = OrderedDict()
    for n in nails_doc["nails"]:
        nails[n["id"]] = Nail(n["id"], n["x"], n["y"], n["diameter"], n.get("label"))
    names = dict((s["id"], s["name"]) for s in spools_doc["spools"])
    for step in steps:
        if step.nail not in nails:
            raise UsageError("%s: step %d refers to nail %d, which the layout does not have" % (label, step.number, step.nail))
    dims = frame.get("dimensions", {})
    return Project(manifest["title"], found, steps, nails, names, (dims.get("width_mm"), dims.get("height_mm")),
                   manifest.get("export"))


def load_project(path=None, result_name=DEFAULT_RESULT):
    """The project of the file `path`; the field matrix project built in memory when there is none."""
    if path is None:
        import gen_field_matrix as gfm
        model = gfm.build_model()
        buf = io.BytesIO()
        gfm.write_loomora(buf, gfm.assemble(model, "typical"))
        return load_project_bytes(buf.getvalue(), result_name, "the field matrix project")
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError as e:
        raise UsageError("cannot read the project %s: %s" % (path, e))
    return load_project_bytes(data, result_name, path)


# ---- the text the formats write ----------------------------------------------------------------------
def one_line(text):
    """A text kept on one line: control characters become spaces."""
    return "".join(" " if ord(c) < 0x20 or ord(c) == 0x7F else c for c in text)


def label_text(nail):
    return "-" if nail.label is None else one_line(nail.label)


def step_fields(step, label):
    return "step=%d nail=%d label=%s spool=%d dir=%s type=%s level=%d" % (
        step.number, step.nail, label, step.spool, step.direction, step.kind, step.level)


def csv_field(text):
    """RFC 4180: quoted when the text holds a comma, a quote or a line break, the quotes doubled."""
    if not any(c in text for c in ',"\r\n'):
        return text
    return '"' + text.replace('"', '""') + '"'


def comment_label(text):
    """A label in an XML comment, which cannot hold "--": percent-encoded when it holds "--" or "%"."""
    if "--" not in text and "%" not in text:
        return text
    return text.replace("%", "%25").replace("-", "%2D")


def number_ok(token):
    """A number as the formats write it: at most three decimals, no trailing zero, no minus zero."""
    return re.match(r"^-?(0|[1-9]\d*)(\.\d{0,2}[1-9])?$", token) is not None and token != "-0"


def number_matches(token, value):
    return number_ok(token) and abs(float(token) - value) <= NUM_TOL


def decode_utf8(data, problems):
    try:
        return data.decode("utf-8")
    except UnicodeDecodeError as e:
        problems.append("the file is not UTF-8 text: %s" % e)
        return None


def add(problems, text):
    if len(problems) < MAX_PROBLEMS:
        problems.append(text)


def compare_lines(expected, actual, problems, what="line"):
    """Compare two lists of lines; the first differing line and a difference of count are reported."""
    shown = 0
    for i in range(min(len(expected), len(actual))):
        if expected[i] != actual[i]:
            add(problems, "%s %d is %r, expected %r" % (what, i + 1, actual[i], expected[i]))
            shown += 1
            if shown >= 3:
                break
    if len(actual) != len(expected):
        add(problems, "the file has %d %ss, expected %d" % (len(actual), what, len(expected)))


# ---- the text and CSV lists --------------------------------------------------------------------------
def check_text_list(data, project):
    problems = []
    text = decode_utf8(data, problems)
    if text is None:
        return problems
    if "\r" in text:
        add(problems, "a carriage return: the lines end with LF only")
    if text and not text.endswith("\n"):
        add(problems, "the last line has no line feed")
    expected = [step_fields(s, label_text(project.nail(s.nail))) for s in project.steps]
    compare_lines(expected, text.split("\n")[:-1] if text.endswith("\n") else text.split("\n"), problems)
    return problems


def csv_rows(project):
    rows = [["step", "nail", "label", "spool", "dir", "type", "level"]]
    for s in project.steps:
        label = project.nail(s.nail).label
        rows.append([str(s.number), str(s.nail), "" if label is None else label, str(s.spool), s.direction, s.kind,
                     str(s.level)])
    return rows


def check_csv_text(data, rows, problems):
    """The CSV text of `rows` (RFC 4180, CRLF after every row, quotes only where needed), compared row by row."""
    text = decode_utf8(data, problems)
    if text is None:
        return
    if not text.endswith("\r\n"):
        add(problems, "the last row does not end with CRLF")
    expected_rows = [",".join(csv_field(c) for c in row) for row in rows]
    if text == "\r\n".join(expected_rows) + "\r\n":
        return
    # a quoted field may hold a line break, so the rows are compared as whole text first, then one by one
    actual_rows = text.split("\r\n")
    if actual_rows and actual_rows[-1] == "":
        actual_rows.pop()
    compare_lines(expected_rows, actual_rows, problems, "row")
    if not problems:
        add(problems, "the rows are the expected ones but the line endings are not (every row ends with CRLF)")


def check_csv_list(data, project):
    problems = []
    check_csv_text(data, csv_rows(project), problems)
    return problems


# ---- the machine files -----------------------------------------------------------------------------
def machine_steps(project):
    """The step list of the machine JSON and CSV: the from fields are those of the previous step of the same spool,
    none before the first (project-format.md section 5.1 and requirements section 8.3)."""
    last = {}
    out = []
    for s in project.steps:
        prev = last.get(s.spool_index)
        label = project.nail(s.nail).label
        out.append(OrderedDict([
            ("step", s.number),
            ("from_nail", None if prev is None else prev.nail),
            ("from_side", None if prev is None else prev.direction),
            ("to_nail", s.nail), ("to_side", s.direction), ("spool_id", s.spool), ("type", s.kind),
            ("level", s.level), ("label", label)]))
        last[s.spool_index] = s
    return out


def refuse_constant(name):
    raise ValueError("the constant %s is not JSON" % name)


def check_machine_json(data, project):
    problems = []
    text = decode_utf8(data, problems)
    if text is None:
        return problems
    try:
        actual = json.loads(text, object_pairs_hook=OrderedDict, parse_constant=refuse_constant)
    except ValueError as e:
        add(problems, "the file is not JSON text: %s" % e)
        return problems
    if not isinstance(actual, list):
        add(problems, "the JSON text is not an array")
        return problems
    expected = machine_steps(project)
    shown = 0
    for i in range(min(len(expected), len(actual))):
        a, e = actual[i], expected[i]
        if not isinstance(a, dict):
            add(problems, "item %d is not an object" % (i + 1))
        elif list(a.keys()) != list(e.keys()):
            add(problems, "item %d has the members %s, expected %s" % (i + 1, list(a.keys()), list(e.keys())))
        else:
            for key in e:
                if a[key] != e[key] or type(a[key]) != type(e[key]):
                    add(problems, "step %d: %s is %r, expected %r" % (e["step"], key, a[key], e[key]))
                    shown += 1
        if shown >= 5:
            break
    if len(actual) != len(expected):
        add(problems, "the array holds %d steps, expected %d" % (len(actual), len(expected)))
    return problems


def check_machine_csv(data, project):
    problems = []
    rows = [["step", "from_nail", "from_side", "to_nail", "to_side", "spool_id", "type", "level", "label"]]
    for m in machine_steps(project):
        rows.append([str(m["step"]), "" if m["from_nail"] is None else str(m["from_nail"]), m["from_side"] or "",
                     str(m["to_nail"]), m["to_side"], str(m["spool_id"]), m["type"], str(m["level"]),
                     m["label"] or ""])
    check_csv_text(data, rows, problems)
    return problems


def check_weaving_gcode(data, project):
    problems = []
    text = decode_utf8(data, problems)
    if text is None:
        return problems
    if "\r" in text:
        add(problems, "a carriage return: the lines end with LF only")
    if text and not text.endswith("\n"):
        add(problems, "the last line has no line feed")
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    head = ["; Loomora weaving G-code: result %d, %d steps" % (project.result_id, len(project.steps)),
            "G21 ; millimeters", "G90 ; absolute positions"]
    compare_lines(head, lines[:3], problems)
    body = lines[3:]
    if len(body) != len(project.steps):
        add(problems, "the file has %d G1 lines, expected %d (one per step)" % (len(body), len(project.steps)))
    for line, step in zip(body, project.steps):
        m = re.match(r"^G1 X(\S+) Y(\S+) F(\S+) ; (.*)$", line)
        if not m:
            add(problems, "step %d: %r is not a G1 line with X, Y, F and the step comment" % (step.number, line))
            continue
        nail = project.nail(step.nail)
        for axis, token, value in (("X", m.group(1), nail.x), ("Y", m.group(2), nail.y), ("F", m.group(3), project.feed)):
            if not number_matches(token, value):
                add(problems, "step %d: %s is %s, expected %s (nail %d)" % (step.number, axis, token, "%g" % value, step.nail))
        expected = step_fields(step, label_text(nail))
        if m.group(4) != expected:
            add(problems, "step %d: the comment is %r, expected %r" % (step.number, m.group(4), expected))
    return problems


def layout_extent(project):
    """The extent of the centers of the nails (minx, maxx, miny, maxy); zeros for no nail."""
    xs = [n.x for n in project.nails.values()]
    ys = [n.y for n in project.nails.values()]
    if not xs:
        return 0.0, 0.0, 0.0, 0.0
    return min(xs), max(xs), min(ys), max(ys)


def check_structured_svg(data, project):
    problems = []
    text = decode_utf8(data, problems)
    if text is None:
        return problems
    if not text.startswith('<?xml version="1.0" encoding="UTF-8"?>'):
        add(problems, "no XML declaration with UTF-8 at the start")
    try:
        root = ET.fromstring(data, parser=ET.XMLParser(target=ET.TreeBuilder(insert_comments=True)))
    except ET.ParseError as e:
        add(problems, "the file is not XML: %s" % e)
        return problems
    minx, maxx, miny, maxy = layout_extent(project)
    width, height = max(maxx - minx, 1.0), max(maxy - miny, 1.0)
    if root.tag != "{%s}svg" % SVG_NS:
        add(problems, "the root element is %s, expected svg in the SVG namespace" % root.tag)
        return problems
    for name, value in (("width", width), ("height", height)):
        token = root.get(name, "")
        if not token.endswith("mm") or not number_matches(token[:-2], value):
            add(problems, "%s is %r, expected %smm" % (name, token, "%g" % value))
    box = root.get("viewBox", "").split(" ")
    if len(box) != 4 or box[0] != "0" or box[1] != "0" or not number_matches(box[2], width) \
            or not number_matches(box[3], height):
        add(problems, "viewBox is %r, expected 0 0 %g %g" % (root.get("viewBox"), width, height))
    children = list(root)
    desc = [c for c in children if c.tag == "{%s}desc" % SVG_NS]
    expected_desc = "Loomora weaving path, result %d, %d steps; one unit is one millimeter; one layer per spool" % (
        project.result_id, len(project.steps))
    if len(desc) != 1 or (desc[0].text or "") != expected_desc:
        add(problems, "the desc is %r, expected %r" % (desc[0].text if desc else None, expected_desc))
    groups = [c for c in children if c.tag == "{%s}g" % SVG_NS]
    ids = [g.get("id") for g in groups]
    spools = project.spool_ids
    expected_ids = ["steps"] + ["layer_spool_%d" % s for s in spools]
    if ids != expected_ids:
        add(problems, "the groups are %s, expected %s (one layer per spool, in the order of the result)" % (ids, expected_ids))
        return problems
    comments = [c.text for c in groups[0] if c.tag is ET.Comment]
    expected_comments = [" " + step_fields(s, comment_label(label_text(project.nail(s.nail)))) + " " for s in project.steps]
    compare_lines(expected_comments, comments, problems, "step comment")
    if len([c for c in groups[0]]) != len(comments):
        add(problems, "the group steps holds an element that is not a step comment")
    for k, group in enumerate(groups[1:]):
        points = [(project.nail(s.nail).x - minx, maxy - project.nail(s.nail).y)
                  for s in project.steps if s.spool_index == k]
        paths = list(group)
        if not points:
            if paths:
                add(problems, "layer_spool_%d holds a path, its spool has no step" % spools[k])
            continue
        if len(paths) != 1 or paths[0].tag != "{%s}path" % SVG_NS:
            add(problems, "layer_spool_%d holds %d elements, expected one path" % (spools[k], len(paths)))
            continue
        path = paths[0]
        if path.get("fill") != "none" or not path.get("stroke"):
            add(problems, "layer_spool_%d: the path is not an unfilled stroke" % spools[k])
        tokens = (path.get("d") or "").split(" ")
        if len(tokens) != 3 * len(points) or tokens[0] != "M" or any(tokens[3 * i] != "L" for i in range(1, len(points))):
            add(problems, "layer_spool_%d: the path is %r, expected one M then %d L moves" % (spools[k], path.get("d"), len(points) - 1))
            continue
        for i, (x, y) in enumerate(points):
            tx, ty = tokens[3 * i + 1], tokens[3 * i + 2]
            if not number_matches(tx, x) or not number_matches(ty, y):
                add(problems, "layer_spool_%d point %d is (%s, %s), expected (%g, %g)" % (spools[k], i + 1, tx, ty, x, y))
                break
    return problems


# ---- the PDF files ---------------------------------------------------------------------------------
def pdf_structure(data, expect):
    """The pages of the PDF (their decoded content) and the structure problems found by tools/pdf_check.py."""
    problems = []
    lines, failures = pdf_check.check_file(data, expect)
    for line in lines:
        if line.startswith("FAIL"):
            add(problems, line[5:])
    if failures:
        return [], problems
    doc = pdf_check.Document(data)
    pages = pdf_check.collect_pages(doc)
    return [pdf_check.page_content(doc, p).decode("latin-1") for p in pages], problems


def page_texts(content):
    """The text strings of the BT ... ET blocks of a content stream, unescaped, in order."""
    out = []
    pos = 0
    while True:
        bt = content.find("BT\n", pos)
        if bt < 0:
            return out
        start = content.find("(", bt)
        i = start + 1
        text = []
        while i < len(content) and content[i] != ")":
            if content[i] == "\\":
                i += 1
            text.append(content[i])
            i += 1
        out.append("".join(text))
        pos = i


def ascii_text(text, limit=None):
    """A text as the PDF writer sets it: cut to `limit` bytes of UTF-8, each byte outside printable ASCII a '?'."""
    raw = text.encode("utf-8")
    if limit is not None:
        raw = raw[:limit]
    return "".join(chr(b) if 0x20 <= b <= 0x7E else "?" for b in bytearray(raw))


class Pattern(object):
    """An expected text with numbers: each {} is a decimal number written with at most three decimals."""

    def __init__(self, template, *values):
        self.template, self.values = template, values

    def __repr__(self):
        return self.template.format(*["%g" % v for v in self.values])

    def matches(self, text):
        parts = [re.escape(p) for p in self.template.split("{}")]
        m = re.match("^" + r"(-?\d+(?:\.\d+)?)".join(parts) + "$", text)
        return m is not None and all(number_matches(t, v) for t, v in zip(m.groups(), self.values))


def same(expected, actual):
    return expected.matches(actual) if isinstance(expected, Pattern) else expected == actual


def sheet_texts(project):
    """The text strings of the data sheet in the order of the page (a table header once)."""
    margin = project.margin
    spool_header = ["Spool", "Name", "Length (mm)", Pattern("With {} % margin (mm)", margin), "Steps"]
    nail_header = ["Nail", "Label", "Passes"] * 3
    steps_of = {}
    passes = {}
    for s in project.steps:
        steps_of[s.spool_index] = steps_of.get(s.spool_index, 0) + 1
        passes[s.nail] = passes.get(s.nail, 0) + 1
    result = project.result
    title = project.title or "(untitled)"
    out = [SHEET_TITLE, "Project: " + ascii_text(title, 90),
           "Result: " + ascii_text(result["name"], 80) + ", created " + ascii_text(result["created_at"]),
           "Steps (lines): %d, nails in the result: %d, nails with a pass: %d" % (
               len(project.steps), len(project.nails), len(passes))]
    out += spool_header
    for k, spool in enumerate(result["spools"]):
        out += [str(spool["spool"]), ascii_text(project.spool_names.get(spool["spool"], ""), 40),
                Pattern("{}", spool["length_mm"]), Pattern("{}", spool["length_mm"] * (1 + margin / 100.0)),
                str(steps_of.get(k, 0))]
    if not project.nails:
        out.append("The result has no nail.")
    else:
        ex = [n for n in project.nails.values()]
        minx = min(n.x - n.diameter / 2 for n in ex)
        maxx = max(n.x + n.diameter / 2 for n in ex)
        miny = min(n.y - n.diameter / 2 for n in ex)
        maxy = max(n.y + n.diameter / 2 for n in ex)
        width, height = max(maxx - minx, 1.0), max(maxy - miny, 1.0)
        scale = min(1.0, min(180.0 / width, 120.0 / height))
        out.append(Pattern("Nails to scale: {} % of the actual size; the result measures {} x {} mm with the nail diameters.",
                           scale * 100, width, height))
    out.append("Passes per nail (nails with at least one pass)")
    out += nail_header
    used = sorted(passes.items())
    for i in range(0, len(used), 3):
        for nid, count in used[i:i + 3]:
            label = project.nail(nid).label
            out += [str(nid), "" if label is None else ascii_text(one_line(label), 16), str(count)]
    return out, spool_header, nail_header


def strip_repeats(items, header):
    """The items without the repeats of a table header (a table that goes on the next page repeats its heading)."""
    out = []
    seen = False
    i = 0
    while i < len(items):
        if items[i:i + len(header)] == header:
            if seen:
                i += len(header)
                continue
            seen = True
        out.append(items[i])
        i += 1
    return out


def check_illustrated_sheet(data, project):
    contents, problems = pdf_structure(data, pdf_check.Expect(None, "A4", None, None))
    if problems:
        return problems
    if not contents:
        return ["the PDF has no page"]
    actual = []
    for n, content in enumerate(contents):
        texts = page_texts(content)
        want = "%s, page %d of %d" % (SHEET_TITLE, n + 1, len(contents))
        if not texts or texts[-1] != want:
            add(problems, "page %d: the last text is %r, expected the footer %r" % (n + 1, texts[-1] if texts else None, want))
        actual += texts[:-1]
    expected, spool_header, nail_header = sheet_texts(project)
    # a table that goes on the next page repeats its heading: the repeats are dropped before the comparison
    actual = strip_repeats(actual, actual[4:4 + len(spool_header)])
    actual = strip_repeats(actual, nail_header)
    shown = 0
    for i in range(min(len(expected), len(actual))):
        if not same(expected[i], actual[i]):
            add(problems, "text %d of the sheet is %r, expected %r" % (i + 1, actual[i], expected[i]))
            shown += 1
            if shown >= 4:
                break
    if len(actual) != len(expected):
        add(problems, "the sheet holds %d texts, expected %d" % (len(actual), len(expected)))
    curves = sum(1 for c in contents for line in c.split("\n") if line.endswith(" c"))
    if curves != 4 * len(project.nails):
        add(problems, "the layout is drawn with %d Bezier arcs, expected %d (four per nail)" % (curves, 4 * len(project.nails)))
    return problems


def tiles_along(extent, window, overlap):
    if extent <= window:
        return 1
    return max(2, int(math.ceil((extent - overlap) / (window - overlap) - 1e-9)))


CAPTION = re.compile(r"Loomora template, scale (\S+) %, (A4|A3), overlap (\S+) mm, tile (\d+) of (\d+) "
                     r"\(column (\d+), row (\d+)\)$")
PAGE_MM = {"A4": (210.0, 297.0), "A3": (297.0, 420.0)}
NUMBER = r"(-?\d+(?:\.\d+)?)"


def outline_points(content):
    """The points (in points) of the closed polygon of the frame: `x y m`, then `x y l` for each further point, then
    `h` and `S` (core/src/exports/pdf_writer.cpp, Content::polygon). Returns the points of the first such polygon, or
    an empty list when the page has none."""
    for block in re.findall(r"^((?:-?\d+(?:\.\d+)? -?\d+(?:\.\d+)? [ml]\n)+)h\nS\n", content, re.M):
        return [tuple(float(v) for v in line.split()[:2]) for line in block.splitlines()]
    return []


def drawn_circles(content):
    """The circles of a content stream: `x y m`, four lines `... c`, `S`; returns (cx, cy, r) in millimeters."""
    lines = content.split("\n")
    out = []
    i = 0
    while i + 5 < len(lines):
        m = re.match(r"^%s %s m$" % (NUMBER, NUMBER), lines[i])
        if m and all(lines[i + k].endswith(" c") for k in range(1, 5)) and lines[i + 5] == "S":
            x0, y0 = float(m.group(1)), float(m.group(2))
            end1 = lines[i + 1].split()
            cx = float(end1[4])
            out.append((cx / PT_PER_MM, y0 / PT_PER_MM, (x0 - cx) / PT_PER_MM))
            i += 6
        else:
            i += 1
    return out


def check_pdf_template(data, project):
    contents, problems = pdf_structure(data, pdf_check.Expect(None, None, None, None))
    if problems:
        return problems
    if not contents:
        return ["the PDF has no page"]
    width, height = project.frame_size
    if not width or not height:
        return ["the frame of the result has no width and height in the project"]
    captions = []
    for n, content in enumerate(contents):
        text = " ".join(page_texts(content))
        m = CAPTION.search(text)
        if not m:
            add(problems, "page %d: no caption 'Loomora template, scale ..., tile i of N (column c, row r)'" % (n + 1))
            return problems
        captions.append(m)
    first = captions[0]
    scale_pct, page, overlap = float(first.group(1)), first.group(2), float(first.group(3))
    scale = scale_pct / 100.0
    page_w, page_h = PAGE_MM[page]
    clip = re.search(r"^%s %s %s %s re W n$" % ((NUMBER,) * 4), contents[0], re.M)
    if not clip:
        add(problems, "page 1: no clip rectangle of the printable area")
        return problems
    margin = float(clip.group(1)) / PT_PER_MM
    win_w, win_h = page_w - 2 * margin, page_h - 2 * margin
    columns = tiles_along(width * scale, win_w, overlap)
    rows = tiles_along(height * scale, win_h, overlap)
    total = columns * rows
    n_pages = len(contents)
    expect = pdf_check.Expect(total, page, overlap if overlap > 0 and total > 1 else None, 4)
    _, more = pdf_structure(data, expect)
    for p in more:
        add(problems, p)
    if n_pages != total:
        add(problems, "the template has %d pages, expected %d tiles (%d columns x %d rows for %g x %g mm at %g %%, "
                      "window %g x %g mm, overlap %g mm)" % (n_pages, total, columns, rows, width, height, scale_pct,
                                                              win_w, win_h, overlap))
        return problems
    step_x, step_y = win_w - overlap, win_h - overlap
    for n, content in enumerate(contents):
        cap = captions[n]
        column, row = n % columns, n // columns
        got = (cap.group(1), cap.group(2), cap.group(3), int(cap.group(4)), int(cap.group(5)), int(cap.group(6)),
               int(cap.group(7)))
        want = (first.group(1), page, first.group(3), n + 1, total, column + 1, row + 1)
        if got != want:
            add(problems, "page %d: the caption says %s, expected %s" % (n + 1, got, want))
            continue
        origin_x, origin_y = column * step_x, row * step_y
        shift_x, shift_y = margin - origin_x, margin - origin_y
        ex, ey = width * scale, height * scale
        pc = re.search(r"^%s %s %s %s re W n$" % ((NUMBER,) * 4), content, re.M)
        if not pc or abs(float(pc.group(1)) / PT_PER_MM - margin) > TOL_MM or abs(float(pc.group(3)) / PT_PER_MM - win_w) > TOL_MM \
                or abs(float(pc.group(4)) / PT_PER_MM - win_h) > TOL_MM:
            add(problems, "page %d: the clip rectangle is not the printable area (margin %g mm, %g x %g mm)" % (n + 1, margin, win_w, win_h))
        outline = outline_points(content)
        corners = [(0, 0), (ex, 0), (ex, ey), (0, ey)]
        if len(outline) != len(corners):
            add(problems, "page %d: the outline of the frame has %d sides, expected 4" % (n + 1, len(outline)))
        else:
            for k, ((x, y), (cx, cy)) in enumerate(zip(outline, corners)):
                want_x, want_y = cx + shift_x, cy + shift_y
                if abs(x / PT_PER_MM - want_x) > TOL_MM or abs(y / PT_PER_MM - want_y) > TOL_MM:
                    add(problems, "page %d: corner %d of the outline is %s mm, expected %s" % (
                        n + 1, k + 1, [round(x / PT_PER_MM, 3), round(y / PT_PER_MM, 3)],
                        [round(want_x, 3), round(want_y, 3)]))
                    break
        actual = drawn_circles(content)
        wanted = []
        for nail in project.nails.values():
            cx, cy, r = (nail.x + width / 2.0) * scale, (nail.y + height / 2.0) * scale, nail.diameter * scale / 2.0
            inside = (cx + r >= origin_x - TOL_MM and cx - r <= origin_x + win_w + TOL_MM and
                      cy + r >= origin_y - TOL_MM and cy - r <= origin_y + win_h + TOL_MM)
            sure = (cx + r >= origin_x + TOL_MM and cx - r <= origin_x + win_w - TOL_MM and
                    cy + r >= origin_y + TOL_MM and cy - r <= origin_y + win_h - TOL_MM)
            if inside:
                wanted.append((nail.id, cx + shift_x, cy + shift_y, r, sure))
        left = list(actual)
        for nid, cx, cy, r, sure in wanted:
            hit = None
            for c in left:
                if abs(c[0] - cx) <= TOL_MM and abs(c[1] - cy) <= TOL_MM and abs(c[2] - r) <= TOL_MM:
                    hit = c
                    break
            if hit is not None:
                left.remove(hit)
            elif sure:
                add(problems, "page %d: nail %d is not drawn at (%.3f, %.3f) mm with radius %.3f" % (n + 1, nid, cx, cy, r))
        for c in left:
            add(problems, "page %d: a circle at (%.3f, %.3f) mm of radius %.3f is no nail of the tile" % (n + 1, c[0], c[1], c[2]))
        if len(problems) > 10:
            break
    return problems


# ---- the command line -----------------------------------------------------------------------------
CHECKERS = OrderedDict([
    ("text-list", check_text_list),
    ("csv-list", check_csv_list),
    ("illustrated-sheet", check_illustrated_sheet),
    ("weaving-gcode", check_weaving_gcode),
    ("structured-svg", check_structured_svg),
    ("machine-json", check_machine_json),
    ("machine-csv", check_machine_csv),
    ("pdf-template", check_pdf_template),
])


def check_file(fmt, path, project):
    """The problems of the file `path` as an export of the format `fmt` of `project` (empty: it passes)."""
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError as e:
        return ["cannot read the file: %s" % e]
    if not data:
        return ["the file is empty"]
    try:
        return CHECKERS[fmt](data, project)
    except pdf_check.PdfError as e:
        return ["the PDF is unreadable: %s" % e]


# ---- the self-test --------------------------------------------------------------------------------
def selftest_project():
    """A small project, by hand: two spools, five nails (a missing label, an empty one, a comma and a quote, a
    double hyphen with a percent sign, a non-ASCII text) and four steps; the exports below are written for it."""
    nails = OrderedDict()
    for ident, x, y, d, label in ((1, -50, -40, 2, "A"), (2, 50, -40, 2, None), (3, 50, 40, 4, 'B,"q"'),
                                  (4, -50, 40, 2, "x--y%"), (7, 0, 0, 2, u"café")):
        nails[ident] = Nail(ident, x, y, d, label)
    spools = [{"spool": 1, "length_mm": 1000.5}, {"spool": 2, "length_mm": 250}]
    result = {"id": 1, "name": "Result t", "created_at": "2026-11-17T09:30:00Z", "spools": spools, "steps": 5,
              "levels": False, "frame": 1, "layout": 1}
    steps = [Step(1, 1, False, "start", 0, 0, 1), Step(2, 3, False, "segment", 0, 0, 1),
             Step(3, 7, True, "start", 1, 0, 2), Step(4, 4, True, "end", 1, 0, 2), Step(5, 2, False, "end", 0, 0, 1)]
    return Project("Small", result, steps, nails, {1: "Cotton", 2: ""}, (100.0, 100.0))


def selftest_files():
    """name -> bytes of the valid file of each format for selftest_project(), written by hand."""
    files = OrderedDict()
    files["text-list"] = (
        "step=1 nail=1 label=A spool=1 dir=CW type=start level=0\n"
        "step=2 nail=3 label=B,\"q\" spool=1 dir=CW type=segment level=0\n"
        u"step=3 nail=7 label=café spool=2 dir=CCW type=start level=0\n"
        "step=4 nail=4 label=x--y% spool=2 dir=CCW type=end level=0\n"
        "step=5 nail=2 label=- spool=1 dir=CW type=end level=0\n").encode("utf-8")
    files["csv-list"] = (
        "step,nail,label,spool,dir,type,level\r\n"
        "1,1,A,1,CW,start,0\r\n"
        "2,3,\"B,\"\"q\"\"\",1,CW,segment,0\r\n"
        u"3,7,café,2,CCW,start,0\r\n"
        "4,4,x--y%,2,CCW,end,0\r\n"
        "5,2,,1,CW,end,0\r\n").encode("utf-8")
    files["weaving-gcode"] = (
        "; Loomora weaving G-code: result 1, 5 steps\nG21 ; millimeters\nG90 ; absolute positions\n"
        "G1 X-50 Y-40 F1000 ; step=1 nail=1 label=A spool=1 dir=CW type=start level=0\n"
        "G1 X50 Y40 F1000 ; step=2 nail=3 label=B,\"q\" spool=1 dir=CW type=segment level=0\n"
        u"G1 X0 Y0 F1000 ; step=3 nail=7 label=café spool=2 dir=CCW type=start level=0\n"
        "G1 X-50 Y40 F1000 ; step=4 nail=4 label=x--y% spool=2 dir=CCW type=end level=0\n"
        "G1 X50 Y-40 F1000 ; step=5 nail=2 label=- spool=1 dir=CW type=end level=0\n").encode("utf-8")
    files["structured-svg"] = (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<svg xmlns="http://www.w3.org/2000/svg" width="100mm" height="80mm" viewBox="0 0 100 80">\n'
        "<desc>Loomora weaving path, result 1, 5 steps; one unit is one millimeter; one layer per spool</desc>\n"
        '<g id="steps">\n'
        "<!-- step=1 nail=1 label=A spool=1 dir=CW type=start level=0 -->\n"
        "<!-- step=2 nail=3 label=B,\"q\" spool=1 dir=CW type=segment level=0 -->\n"
        u"<!-- step=3 nail=7 label=café spool=2 dir=CCW type=start level=0 -->\n"
        "<!-- step=4 nail=4 label=x%2D%2Dy%25 spool=2 dir=CCW type=end level=0 -->\n"
        "<!-- step=5 nail=2 label=- spool=1 dir=CW type=end level=0 -->\n"
        "</g>\n"
        '<g id="layer_spool_1"><path fill="none" stroke="#000000" stroke-width="0.1" d="M 0 80 L 100 0 L 100 80"/></g>\n'
        '<g id="layer_spool_2"><path fill="none" stroke="#000000" stroke-width="0.1" d="M 50 40 L 0 0"/></g>\n'
        "</svg>\n").encode("utf-8")
    files["machine-json"] = (
        "[\n"
        '{"step":1,"from_nail":null,"from_side":null,"to_nail":1,"to_side":"CW","spool_id":1,"type":"start","level":0,"label":"A"},\n'
        '{"step":2,"from_nail":1,"from_side":"CW","to_nail":3,"to_side":"CW","spool_id":1,"type":"segment","level":0,"label":"B,\\"q\\""},\n'
        u'{"step":3,"from_nail":null,"from_side":null,"to_nail":7,"to_side":"CCW","spool_id":2,"type":"start","level":0,"label":"café"},\n'
        '{"step":4,"from_nail":7,"from_side":"CCW","to_nail":4,"to_side":"CCW","spool_id":2,"type":"end","level":0,"label":"x--y%"},\n'
        '{"step":5,"from_nail":3,"from_side":"CW","to_nail":2,"to_side":"CW","spool_id":1,"type":"end","level":0,"label":null}\n'
        "]\n").encode("utf-8")
    files["machine-csv"] = (
        "step,from_nail,from_side,to_nail,to_side,spool_id,type,level,label\r\n"
        "1,,,1,CW,1,start,0,A\r\n"
        "2,1,CW,3,CW,1,segment,0,\"B,\"\"q\"\"\"\r\n"
        u"3,,,7,CCW,2,start,0,café\r\n"
        "4,7,CCW,4,CCW,2,end,0,x--y%\r\n"
        "5,3,CW,2,CW,1,end,0,\r\n").encode("utf-8")
    files["illustrated-sheet"] = selftest_sheet()
    files["pdf-template"] = selftest_template()
    return files


def build_pdf(page_contents, page_mm):
    """A PDF 1.4 whose pages hold the given content streams (text), laid out as tools/pdf_check.py reads it."""
    width, height = page_mm[0] * PT_PER_MM, page_mm[1] * PT_PER_MM
    out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = {}

    def put(num, body):
        offsets[num] = len(out)
        out.extend(b"%d 0 obj\n" % num + body + b"\nendobj\n")

    count = len(page_contents)
    put(1, b"<< /Type /Catalog /Pages 2 0 R >>")
    put(2, b"<< /Type /Pages /Kids [" + b" ".join(b"%d 0 R" % (3 + 2 * i) for i in range(count)) + b"] /Count %d >>" % count)
    for i, content in enumerate(page_contents):
        put(3 + 2 * i, b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.3f %.3f] /Contents %d 0 R >>" % (width, height, 4 + 2 * i))
        packed = zlib.compress(content.encode("latin-1"))
        put(4 + 2 * i, b"<< /Length %d /Filter /FlateDecode >>\nstream\n" % len(packed) + packed + b"\nendstream")
    size = 3 + 2 * count
    xref = len(out)
    out.extend(b"xref\n0 %d\n0000000000 65535 f \n" % size)
    for num in range(1, size):
        out.extend(b"%010d 00000 n \n" % offsets[num])
    out.extend(b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (size, xref))
    return bytes(out)


def pdf_text(x, y, size, text):
    text = text.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")
    return "BT\n/F1 %g Tf\n%g %g Td\n(%s) Tj\nET\n" % (size, x, y, text)


def pdf_circle(cx, cy, r):
    k = 0.5522847498 * r
    return ("%.3f %.3f m\n" % (cx + r, cy) +
            "%.3f %.3f %.3f %.3f %.3f %.3f c\n" % (cx + r, cy + k, cx + k, cy + r, cx, cy + r) +
            "%.3f %.3f %.3f %.3f %.3f %.3f c\n" % (cx - k, cy + r, cx - r, cy + k, cx - r, cy) +
            "%.3f %.3f %.3f %.3f %.3f %.3f c\n" % (cx - r, cy - k, cx - k, cy - r, cx, cy - r) +
            "%.3f %.3f %.3f %.3f %.3f %.3f c\nS\n" % (cx + k, cy - r, cx + r, cy - k, cx + r, cy))


def selftest_sheet():
    """The sheet of selftest_project(): written line by line from the list of texts of its page."""
    pt = PT_PER_MM
    texts = ["Loomora data sheet", "Project: Small", "Result: Result t, created 2026-11-17T09:30:00Z",
             "Steps (lines): 5, nails in the result: 5, nails with a pass: 5",
             "Spool", "Name", "Length (mm)", "With 10 % margin (mm)", "Steps",
             "1", "Cotton", "1000.5", "1100.55", "3",
             "2", "", "250", "275", "2",
             "Nails to scale: 100 % of the actual size; the result measures 103 x 83 mm with the nail diameters.",
             "Passes per nail (nails with at least one pass)",
             "Nail", "Label", "Passes", "Nail", "Label", "Passes", "Nail", "Label", "Passes",
             "1", "A", "1", "2", "", "1", "3", 'B,"q"', "1",
             "4", "x--y%", "1", "7", "caf??", "1"]
    body = "".join(pdf_text(15 * pt, 700 - 5 * i, 8, t) for i, t in enumerate(texts))
    for cx, cy, r in ((-50, -40, 1), (50, -40, 1), (50, 40, 2), (-50, 40, 1), (0, 0, 1)):
        body += pdf_circle((100 + cx) * pt, (150 + cy) * pt, r * pt)
    body += pdf_text(15 * pt, 10 * pt, 7, "Loomora data sheet, page 1 of 1")
    return build_pdf([body], (210.0, 297.0))


def selftest_template():
    """The template of selftest_project() at 100 % on A4, margin 5 mm, overlap 0: one tile."""
    pt = PT_PER_MM
    margin, win_w, win_h = 5.0, 200.0, 287.0
    body = "q\n%.3f %.3f %.3f %.3f re W n\n0.5 w\n" % (margin * pt, margin * pt, win_w * pt, win_h * pt)
    corners = [(0, 0), (100, 0), (100, 100), (0, 100)]
    for k, (a, b) in enumerate(corners):
        body += "%.3f %.3f %s\n" % ((a + margin) * pt, (b + margin) * pt, "m" if k == 0 else "l")
    body += "h\nS\n"
    for x, y, dia in ((-50, -40, 2), (50, -40, 2), (50, 40, 4), (-50, 40, 2), (0, 0, 2)):
        body += pdf_circle((x + 50 + margin) * pt, (y + 50 + margin) * pt, dia / 2.0 * pt)
    body += "Q\n"
    for cx, cy in ((margin, margin), (205, margin), (margin, 292), (205, 292)):
        body += "% registration mark\n"
        a = 3.0
        body += "%.3f %.3f m %.3f %.3f l %.3f %.3f m %.3f %.3f l S\n" % (
            (cx - a) * pt, cy * pt, (cx + a) * pt, cy * pt, cx * pt, (cy - a) * pt, cx * pt, (cy + a) * pt)
    body += pdf_text(15 * pt, 15 * pt, 7, "Loomora template, scale 100 %, A4, overlap 0 mm, tile 1 of 1 \\(column 1, row 1\\)"
                     .replace("\\(", "(").replace("\\)", ")"))
    return build_pdf([body], (210.0, 297.0))


def selftest_breaks(good):
    """name -> (format, bytes): a broken variant of a valid file that its checker must refuse."""
    def swap(fmt, old, new, count=1):
        data = good[fmt]
        text = data.decode("latin-1") if fmt not in ("illustrated-sheet", "pdf-template") else None
        if text is None:
            raise ValueError("swap is for text files")
        if old not in text:
            raise ValueError("selftest: %r is not in the %s file" % (old, fmt))
        return text.replace(old, new, count).encode("latin-1")

    def swap_pdf(fmt, old, new):
        out = []
        for content in pdf_pages(good[fmt]):
            if old not in content:
                raise ValueError("selftest: %r is not in the %s page" % (old, fmt))
            out.append(content.replace(old, new, 1))
        return build_pdf(out, (210.0, 297.0))

    breaks = OrderedDict()
    breaks["text-list: another nail"] = ("text-list", swap("text-list", "step=2 nail=3", "step=2 nail=4"))
    breaks["text-list: a line missing"] = ("text-list", good["text-list"].rsplit(b"\n", 2)[0] + b"\n")
    breaks["text-list: CRLF"] = ("text-list", good["text-list"].replace(b"\n", b"\r\n"))
    breaks["csv-list: LF rows"] = ("csv-list", good["csv-list"].replace(b"\r\n", b"\n"))
    breaks["csv-list: label not quoted"] = ("csv-list", swap("csv-list", '"B,""q"""', 'B,"q"'))
    breaks["weaving-gcode: another X"] = ("weaving-gcode", swap("weaving-gcode", "X-50 Y-40", "X-50 Y-41"))
    breaks["weaving-gcode: another feed"] = ("weaving-gcode", swap("weaving-gcode", "F1000", "F900", 5))
    breaks["weaving-gcode: no G90"] = ("weaving-gcode", swap("weaving-gcode", "G90 ; absolute positions\n", ""))
    breaks["structured-svg: layer path"] = ("structured-svg", swap("structured-svg", "M 0 80 L 100 0", "M 0 80 L 100 1"))
    breaks["structured-svg: no layer 2"] = ("structured-svg", swap("structured-svg", 'layer_spool_2', 'layer_spool_3'))
    breaks["structured-svg: comment label"] = ("structured-svg", swap("structured-svg", "x%2D%2Dy%25", "x--y%"))
    breaks["machine-json: from_nail"] = ("machine-json", swap("machine-json", '"from_nail":3', '"from_nail":2'))
    breaks["machine-json: label null"] = ("machine-json", swap("machine-json", '"label":null', '"label":""'))
    breaks["machine-csv: header"] = ("machine-csv", swap("machine-csv", "spool_id", "spool"))
    breaks["machine-csv: from cell"] = ("machine-csv", swap("machine-csv", "5,3,CW", "5,1,CW"))
    breaks["illustrated-sheet: spool length"] = ("illustrated-sheet", swap_pdf("illustrated-sheet", "(1100.55)", "(1100.5)"))
    breaks["illustrated-sheet: no footer"] = ("illustrated-sheet", swap_pdf("illustrated-sheet", "page 1 of 1", "page 1 of 2"))
    breaks["illustrated-sheet: a nail row"] = ("illustrated-sheet", swap_pdf("illustrated-sheet", "(x--y%)", "(x--y)"))
    breaks["pdf-template: caption"] = ("pdf-template", swap_pdf("pdf-template", "tile 1 of 1", "tile 1 of 2"))
    breaks["pdf-template: nail moved"] = ("pdf-template", swap_pdf("pdf-template", pdf_circle(
        (-50 + 50 + 5) * PT_PER_MM, (-40 + 50 + 5) * PT_PER_MM, PT_PER_MM), pdf_circle(
        (-50 + 50 + 5) * PT_PER_MM, (-40 + 50 + 6) * PT_PER_MM, PT_PER_MM)))
    breaks["pdf-template: a nail missing"] = ("pdf-template", swap_pdf("pdf-template", pdf_circle(
        (0 + 50 + 5) * PT_PER_MM, (0 + 50 + 5) * PT_PER_MM, PT_PER_MM), ""))
    breaks["pdf-template: no mark"] = ("pdf-template", swap_pdf("pdf-template", "% registration mark\n", "% nothing\n"))
    breaks["pdf-template: outline"] = ("pdf-template", swap_pdf("pdf-template", "%.3f %.3f l\n" % (
        (100 + 5) * PT_PER_MM, (100 + 5) * PT_PER_MM), "%.3f %.3f l\n" % ((100 + 5) * PT_PER_MM, (90 + 5) * PT_PER_MM)))
    breaks["pdf-template: not a PDF"] = ("pdf-template", b"%PDF-1.4\nnothing\n")
    return breaks


def pdf_pages(data):
    doc = pdf_check.Document(data)
    return [pdf_check.page_content(doc, p).decode("latin-1") for p in pdf_check.collect_pages(doc)]


def selftest():
    project = selftest_project()
    good = selftest_files()
    cases = 0
    for fmt in CHECKERS:
        if fmt not in good:
            print("selftest FAILED: no valid file of the format %s" % fmt)
            return 1
        try:
            problems = CHECKERS[fmt](good[fmt], project)
        except pdf_check.PdfError as e:
            problems = ["the PDF is unreadable: %s" % e]
        cases += 1
        if problems:
            print("selftest FAILED: the valid %s file is refused: %s" % (fmt, "; ".join(problems[:3])))
            return 1
    for name, (fmt, data) in selftest_breaks(good).items():
        try:
            problems = CHECKERS[fmt](data, project)
        except pdf_check.PdfError as e:
            problems = ["the PDF is unreadable: %s" % e]
        cases += 1
        if not problems:
            print("selftest FAILED: the broken file is accepted: %s" % name)
            return 1
    # the export settings of the project are the ones the files are read with
    other = Project(project.title, project.result, project.steps, project.nails, project.spool_names, project.frame_size,
                    {"feed_rate": 1500, "safety_margin_percent": 5})
    for fmt in ("weaving-gcode", "illustrated-sheet"):
        cases += 1
        if not CHECKERS[fmt](good[fmt], other):
            print("selftest FAILED: the %s file of other export settings is accepted" % fmt)
            return 1
    # the sequence decoder and the project reader, on a project written by hand
    steps = decode_sequence(selftest_sequence(), False, [{"spool": 1}, {"spool": 2}])
    cases += 1
    if [(s.nail, s.kind, s.direction, s.spool) for s in steps] != [(1, "start", "CW", 1), (3, "end", "CCW", 2)]:
        print("selftest FAILED: the sequence decoder reads %r" % [(s.nail, s.kind, s.direction, s.spool) for s in steps])
        return 1
    print("selftest ok: %d cases (%d formats valid, %d broken files refused)" % (
        cases, len(CHECKERS), cases - len(CHECKERS) - 1))
    return 0


def selftest_sequence():
    body = b"LMSQ\x01\x00\x02" + b"\x01" + bytes(bytearray([0 | (1 << 1) | (0 << 3)])) + b"\x03" + \
        bytes(bytearray([1 | (2 << 1) | (1 << 3)]))
    return body + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF)


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="check_exports_content.py",
        description="Independent checkers of the export files of a result (see the module docstring). "
                    "Formats: " + ", ".join(CHECKERS))
    parser.add_argument("format", nargs="?", choices=list(CHECKERS), help="the format of the file")
    parser.add_argument("file", nargs="?", help="the exported file")
    parser.add_argument("--project", metavar="FILE", help="the project the export was made from "
                        "(default: the field matrix project, built in memory)")
    parser.add_argument("--result", metavar="NAME", default=DEFAULT_RESULT, help="the result exported (default: %(default)s)")
    parser.add_argument("--selftest", action="store_true", help="check files built by hand with known answers, then exit")
    args = parser.parse_args(argv)
    for stream in (sys.stdout, sys.stderr):     # the messages quote labels: any character, whatever the console
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    if args.selftest:
        return selftest()
    if args.format is None or args.file is None:
        parser.error("a format and a file are required (or --selftest)")
    try:
        project = load_project(args.project, args.result)
    except UsageError as e:
        print("check_exports_content.py: %s" % e, file=sys.stderr)
        return 2
    problems = check_file(args.format, args.file, project)
    if not problems:
        print("PASS %s %s: %d steps, result %s" % (args.format, args.file, len(project.steps), project.result["name"]))
        return 0
    print("FAIL %s %s: %s" % (args.format, args.file, problems[0]))
    for p in problems[1:SHOWN_PROBLEMS]:
        print("  and: %s" % p)
    if len(problems) > SHOWN_PROBLEMS:
        print("  (%d more problems)" % (len(problems) - SHOWN_PROBLEMS))
    return 1


if __name__ == "__main__":
    sys.exit(main())
