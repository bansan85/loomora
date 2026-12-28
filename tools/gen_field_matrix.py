#!/usr/bin/env python
"""Field matrix of the `.loomora` format for the round-trip tests (spec 004, T009).

Generates, from the JSON schemas of spec 002, the "Field matrix" of docs/implementation/specs/004-winui3-functional-ui/
data-model.md: one project description in which every kind (project, frame, layout, nail, image, spool,
result, jobs, unknown `x-` entry) and every field of the schemas takes a typical value, the smallest and
the largest allowed value, an empty or absent value when it is optional, and, for free text, a value with a
combining character, an emoji outside the Basic Multilingual Plane, leading and trailing spaces and the
longest allowed length. The output is core/tests/format/field_matrix.json: the expected content of every
file entry of the project (JSON entries as parsed JSON, binary entries as bytes or generator parameters with
their SHA-256) and the variants (project-level rows that cannot live in the same file: text cases of the
title, smallest and largest values, empty project, light profile).

Usage:
  python tools/gen_field_matrix.py --write            generate and write core/tests/format/field_matrix.json
  python tools/gen_field_matrix.py --check-schemas    fail when a schema field has no matrix value, or when
                                                      the committed matrix file is out of date
  python tools/gen_field_matrix.py --check FILE_OR_DIR   compare a produced .loomora (or every .loomora of
                                                      a folder) with the expected content, field by field
                                                      A file without an item of identifier 4294967295 (every file
                                                      --build writes but matrix-max-id.loomora) is compared with
                                                      the matrix where that identifier is 4294967294, the one the
                                                      reader accepts (see readable_matrix)
  python tools/gen_field_matrix.py --write-values     generate and write tests/ui/matrix-values.json, the values the
                                                      UI scenario roundtrip-matrix types through the controls
  python tools/gen_field_matrix.py --check-values     fail when tests/ui/matrix-values.json is out of date, or when
                                                      a field of the matrix matches no UI rule (see build_values)
  python tools/gen_field_matrix.py --list-variants    print the variant names
  python tools/gen_field_matrix.py --build DIR        write the matrix as .loomora files into DIR: matrix.loomora
                                                      and one <variant>.loomora per variant, plus
                                                      matrix-max-id.loomora (the reference files of the C++
                                                      tests: written by Python, with identifiers 0 and a largest
                                                      one the editor cannot allocate; see build_files)

Options: --values FILE (default: tests/ui/matrix-values.json, for --write-values and --check-values), --schemas DIR (default: docs/implementation/specs/002-loomora-file-format/contracts/schemas of the
repository, the docs submodule), --matrix FILE (default: core/tests/format/field_matrix.json), --variant NAME
(for --check, default "matrix"), --kind KIND (for --check, see below), --ignore KIND.FIELD (for --check, repeatable: a field the producer sets on
its own, for example manifest.modified_at).

--kind KIND restricts --check to the entries of one kind, the way a scenario that exercises one page of the
editor compares the files it produced: the matrix entries of other kinds are not required and the archive
entries of other kinds are not reported. The kinds are project (mimetype and manifest.json: the project fields;
the manifest members that summarize the other entries, `counts`, `next_id`, `order`, `required_features` and
`entries`, are not compared, and the size and hash of every entry the manifest lists are still checked),
frames (also spelled supports), layouts, nails, images (with the anchored set items of the images), spools, results, jobs and extensions (the `x-` entries
other than jobs). Inside the kind the comparison keeps its strictness: a missing entry, an unexpected entry or
a different field fails and is named `kind.field`. Without --kind the whole project is compared.

--results ID[,ID...] (with --kind results) restricts the results kind to the listed result identifiers, the way a
scenario compares the file of an export of some results only: the entries of those results (result.json,
sequence.bin, thumb.png, settings.json) are compared with the matrix as strictly as without it, and an entry of
any other result in the file is reported as unexpected. The steps of a result are its sequence.bin: there is no
separate kind for them. An identifier that is not a result of the matrix exits with status 2.

--variant ui-images (with --kind images only) is not a variant of the matrix: it compares the image.name, image.width_px
and image.height_px of every images/<id>/image.json with the images.expected member of the values file (--values), the
images the Images part of roundtrip-matrix imports (the EXIF image, then one per name variant, 16 x 32 px upright,
in the order of the identifiers), because the images of the matrix each have their own size and mode. A failure names
the entry and the field (images/2/image.json: image.name: expected ..., got ...).

--check reads the archive with zipfile, json and hashlib only. A failure names the entry and `kind.field`
(array positions as [i]); the sizes of the entries a JSON member points to (`source.size`, `thumbnail.size`)
are compared with the size of the entry in the archive, and the `entries` of the manifest with the content
actually stored. Thumbnails are compared by shape (PNG signature, dimensions, size), every other binary entry
by SHA-256.

Standard library only. Exit status: 0 ok, 1 a check failed (a field without matrix value, a stale matrix
file, a produced file that differs), 2 usage error or schema directory not found.
"""
from __future__ import print_function

import argparse
import base64
import copy
import fnmatch
import hashlib
import io
import json
import math
import os
import re
import struct
import sys
import unicodedata
import zipfile
import zlib
from collections import OrderedDict

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DEFAULT_SCHEMAS = os.path.join(ROOT, "docs", "implementation", "specs", "002-loomora-file-format", "contracts",
                               "schemas")
DEFAULT_MATRIX = os.path.join(ROOT, "core", "tests", "format", "field_matrix.json")
DEFAULT_VALUES = os.path.join(ROOT, "tests", "ui", "matrix-values.json")

MATRIX_VERSION = 1
MIMETYPE = b"application/vnd.loomora+zip"
U32 = 4294967295                 # largest identifier of the schemas
EPS = 0.001                      # smallest value used for a number with an exclusive lower bound
BIG_MM = 100000                  # largest length used for numbers the schemas leave unbounded: 100 m
BIG_LEN = 1000000000             # largest string length used: 1000 km
UNLIMITED_TEXT = 1024            # longest text for a string without maxLength: the largest limit of the format
THUMB_MAX_SIDE = 256
THUMB_MAX_BYTES = 64 * 1024

BASE = ["typical", "min", "max", "absent", "text-combining", "text-emoji", "text-spaces", "text-longest"]
TEXTS = OrderedDict([
    ("text-combining", u"Café résumé Å"),            # letters plus combining marks
    ("text-emoji", u"Loom \U0001F9F5 \U0001F9F6 weave \U0001F9F5"),            # emoji outside the BMP
    ("text-spaces", u"  padded  text  "),                                       # leading and trailing spaces
])
FIXED_IDS = {"typical": 1, "min": 0, "max": U32, "absent": 2, "text-combining": 3, "text-emoji": 4,
             "text-spaces": 5, "text-longest": 6}

# Samples of formats the standard library cannot encode: a 1x1 JPEG and a 1x1 lossless WebP, both decoded
# successfully (Windows GDI+ and WIC) when this file was written.
JPEG_1X1 = base64.b64decode(
    "/9j/4AAQSkZJRgABAQEAYABgAAD/2wBDAAMCAgMCAgMDAwMEAwMEBQgFBQQEBQoHBwYIDAoMDAsKCwsNDhIQDQ4RDgsLEBYQERMUFRUVDA8XGBYU"
    "GBIUFRT/2wBDAQMEBAUEBQkFBQkUDQsNFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBT/wAARCAABAAED"
    "ASIAAhEBAxEB/8QAHwAAAQUBAQEBAQEAAAAAAAAAAAECAwQFBgcICQoL/8QAtRAAAgEDAwIEAwUFBAQAAAF9AQIDAAQRBRIhMUEGE1FhByJxFDKB"
    "kaEII0KxwRVS0fAkM2JyggkKFhcYGRolJicoKSo0NTY3ODk6Q0RFRkdISUpTVFVWV1hZWmNkZWZnaGlqc3R1dnd4eXqDhIWGh4iJipKTlJWWl5iZ"
    "mqKjpKWmp6ipqrKztLW2t7i5usLDxMXGx8jJytLT1NXW19jZ2uHi4+Tl5ufo6erx8vP09fb3+Pn6/8QAHwEAAwEBAQEBAQEBAQAAAAAAAAECAwQF"
    "BgcICQoL/8QAtREAAgECBAQDBAcFBAQAAQJ3AAECAxEEBSExBhJBUQdhcRMiMoEIFEKRobHBCSMzUvAVYnLRChYkNOEl8RcYGRomJygpKjU2Nzg5"
    "OkNERUZHSElKU1RVVldYWVpjZGVmZ2hpanN0dXZ3eHl6goOEhYaHiImKkpOUlZaXmJmaoqOkpaanqKmqsrO0tba3uLm6wsPExcbHyMnK0tPU1dbX"
    "2Nna4uPk5ebn6Onq8vP09fb3+Pn6/9oADAMBAAIRAxEAPwAooooA/9k=")
WEBP_1X1 = base64.b64decode("UklGRhoAAABXRUJQVlA4TA0AAAAvAAAAEAcQERGIiP4HAA==")

# Schema keywords the walker understands: a schema using another one makes the generator fail, so the
# matrix is reviewed when the contract gains a new kind of constraint.
KNOWN_KEYWORDS = set(["$schema", "title", "type", "enum", "const", "pattern", "minimum", "maximum",
                      "exclusiveMinimum", "exclusiveMaximum", "minLength", "maxLength", "maxBytes", "minItems", "maxItems",
                      "uniqueItems", "required", "properties", "items", "additionalProperties", "propertyNames",
                      "allOf", "if", "then", "not", "definitions", "oneOf", "anyOf", "$ref", "description"])
# "description" is an annotation: it documents a rule (for example the byte limits of ADR 0030) and adds
# no value to the matrix.

_DERIVED = "derived from the content"
_FIXED = "fixed by the format version (1.0)"
_SIZE = "size of the entry it describes"
# Fields whose values follow from the content, the format version or an entry: they must appear in the
# matrix but have no smallest or largest value of their own. An optional boolean the writer leaves out when
# false (nail.corner) holds true and the absent member, so its value check needs no false.
EXEMPT_VALUES = {
    "manifest.format.name": "fixed by the format",
    "manifest.format.major": _FIXED, "manifest.format.minor": _FIXED, "manifest.min_reader": _FIXED,
    "manifest.entries.*.size": _DERIVED, "manifest.entries.*.sha256": _DERIVED,
    "frame.exclusions[].polyline": "a shape below three points is not a closed polyline",
    "image.source.size": _SIZE, "image.target.size": _SIZE, "image.thumbnail.size": _SIZE,
    "result.thumbnail.size": _SIZE, "result.settings.size": _SIZE,
    "nail.corner": "written only when true, the absent member is false",
}
for _k in ("frames", "layouts", "images", "spools", "results"):
    EXEMPT_VALUES["manifest.counts." + _k] = _DERIVED
    EXEMPT_VALUES["manifest.order." + _k] = _DERIVED
    EXEMPT_VALUES["manifest.order." + _k + "[]"] = _DERIVED
for _k in ("frame", "layout", "image", "spool", "result"):
    EXEMPT_VALUES["manifest.next_id." + _k] = _DERIVED
# Entry names are references to archive entries, not free text.
TEXT_EXEMPT = set(["image.source.entry", "image.target.entry", "image.thumbnail.entry", "result.thumbnail.entry",
                   "result.settings.entry", "result.nails.entry", "frame.mesh.attached_source"])
# Enumerations restricted by the entry they describe: the target and the thumbnails are always PNG files.
CONTEXT_ENUM = {"image.target.format": ["png"], "image.thumbnail.format": ["png"],
                "result.thumbnail.format": ["png"]}
# Fields that cannot take a value at all.
NEVER_SET = {"result.settings.format": "settings.json is a JSON entry, not an image"}
# Optional fields that the writer always writes: a file never leaves them out, so the matrix holds their values and
# no absent case (spec 002 project-format.md: always written, read as 0 when absent).
# Optional arrays the writer leaves out when they are empty: the absent member is their smallest length.
EMPTY_IS_ABSENT = {"result.bookmarks": "written only when it holds a step"}
ALWAYS_WRITTEN = {"layout.x_mm": "always written, read as 0 when absent",
                  "layout.y_mm": "always written, read as 0 when absent",
                  "result.added_nails": "always written (spec 010), an empty list when the run added none",
                  "result.added_strings": "always written (spec 010), 0 when none",
                  "result.duplicated_strings": "always written (spec 010), 0 when none",
                  "result.left_out_strings": "always written (spec 010), 0 when none"}
# Offset of the layout on its support (x_mm, y_mm): the typical, smallest and largest values; every other layout
# keeps 0 (the value an absent member is read as). The offset is finite and unbounded in the schema.
LAYOUT_OFFSETS = {"typical": (12.5, -7.25), "min": (-BIG_MM, -BIG_MM), "max": (BIG_MM, BIG_MM)}

# Compute parameters of `compute.json` (ADR 0029, which replaces `x-loomora/jobs.json`; spec 004 data-model.md; ADR 0025, ADR 0026 and ADR 0028). The member
# names are those of the data model; the ranges and the closed token lists are those of ADR 0025 and ADR 0026 (practical
# maxima: gamma 3, blur 100, line_count 100000). A token is a closed enumeration: a value outside its list is refused by
# the backend, so the matrix holds the values of the lists only. The members of an adjustments object are all optional
# (ADR 0025: an absent member takes its default). An object named like a token (or like the placement) is required for
# that value and refused for every other one (_present_for). A rule between two members is an allOf of if/then, which
# validate() reads; a refused member is written as {"not": {}}.


def _name():
    """A name of 1 to 256 characters, Unicode code points (ADR 0028, the name limit of spec 002, FR-023 of spec 012)."""
    return {"type": "string", "minLength": 1, "maxLength": 256}


def _present_for(field, value, member):
    """The rules of an object named like a token of `field`: `member` is required when `field` is `value`, and refused
    for any other value (ADR 0025 decision 6, ADR 0026 point 4, ADR 0028 point 2)."""
    yes = {"properties": {field: {"const": value}}, "required": [field]}
    other = {"properties": {field: {"not": {"const": value}}}, "required": [field]}
    return [{"if": yes, "then": {"required": [member]}},
            {"if": other, "then": {"properties": {member: {"not": {}}}}}]


JOBS_SCHEMA = {
    "type": "object", "required": ["version"],
    # next_anchored_id is required once a set exists (ADR 0048, point 4)
    "allOf": [{"if": {"required": ["anchored"]}, "then": {"required": ["next_anchored_id"]}}],
    "properties": {
        "version": {"const": 1},
        "network": {"type": "object", "required": ["mode"], "properties": {"mode": {"enum": ["local"]}}},
        "layouts": {"type": "object", "propertyNames": {"pattern": "^[0-9]+$"},
                    "additionalProperties": {
                        "type": "object", "required": ["min_distance_mm", "nail_diameter_mm"],
                        "properties": {"min_distance_mm": {"type": "number", "exclusiveMinimum": 0, "maximum": 1000},
                                       "nail_diameter_mm": {"type": "number", "exclusiveMinimum": 0,
                                                            "maximum": 100},
                                       # the grid combined with the outline of the nailing area (spec 011): absent is false
                                       "outline": {"type": "boolean"}}}},
        "images": {"type": "object", "propertyNames": {"pattern": "^[0-9]+$"},
                   "additionalProperties": {
                       "type": "object", "required": ["adjustments"],
                       "properties": {"adjustments": {
                           "type": "object",
                           # all ten members: the compute schema of the docs submodule requires them (the reader
                           # and ADR 0025 take them as optional, a difference the checker does not follow)
                           "required": ["brightness", "contrast", "gamma", "blur", "threshold", "grayscale", "invert",
                                        "invert_mode", "type", "mode"],
                           "properties": {
                               "brightness": {"type": "number", "minimum": -100, "maximum": 100},
                               "contrast": {"type": "number", "minimum": -100, "maximum": 100},
                               "gamma": {"type": "number", "minimum": 0.1, "maximum": 3},
                               "blur": {"type": "number", "minimum": 0, "maximum": 100},
                               "threshold": {"type": "integer", "minimum": 0, "maximum": 255},
                               "grayscale": {"type": "boolean"},
                               "invert": {"type": "boolean"},
                               "invert_mode": {"enum": ["auto", "manual"]},
                               "type": {"enum": ["solid_shapes", "photograph"]},
                               "mode": {"enum": ["gray", "color"]}}},
                       # the rotation is stored in [0, 360) (data-model.md, Image); the flips default to false
                       "geometry": {"type": "object", "required": ["rotation", "flip_horizontal", "flip_vertical"],
                                    "properties": {"rotation": {"type": "number", "minimum": 0, "exclusiveMaximum": 360},
                                                   "flip_horizontal": {"type": "boolean"},
                                                   "flip_vertical": {"type": "boolean"}}}}}},
        # the anchored nail sets (ADR 0048): each names its image; the rules are those of spec 014 (data-model.md)
        "anchored": {"type": "object", "propertyNames": {"pattern": "^[1-9][0-9]*$"},
                     "additionalProperties": {
                         "type": "object",
                         "required": ["image", "placement", "max_nails", "seed", "min_distance_mm", "nail_diameter_mm"],
                         "properties": {
                             "image": {"type": "integer", "minimum": 1, "maximum": U32},
                             "placement": {"enum": ["edge", "density", "mesh", "motif"]},
                             "max_nails": {"type": "integer", "minimum": 5, "maximum": 100000},
                             "seed": {"type": "string", "pattern": "^[0-9a-f]{16}$"},
                             "min_distance_mm": {"type": "number", "exclusiveMinimum": 0, "maximum": 1000},
                             "nail_diameter_mm": {"type": "number", "exclusiveMinimum": 0, "maximum": 100},
                             "edge": {"type": "object", "required": ["detector", "low_threshold", "high_threshold"],
                                      "properties": {"detector": {"enum": ["canny", "sobel"]},
                                                     "low_threshold": {"type": "integer", "minimum": 0, "maximum": 255},
                                                     "high_threshold": {"type": "integer", "minimum": 0, "maximum": 255},
                                                     "black_white_threshold": {"type": "integer", "minimum": 0,
                                                                               "maximum": 255}}},
                             "density": {"type": "object", "required": ["method", "percent"],
                                         "properties": {"method": {"enum": ["blue_noise", "voronoi_halftoning",
                                                                            "poisson_disk_sampling"]},
                                                        "percent": {"type": "number", "minimum": 0, "maximum": 100}}},
                             # an anchored mesh always follows the contours, so it has no contours member
                             "mesh": {"type": "object", "required": ["method", "grid_spacing_mm"],
                                      "properties": {"method": {"enum": ["adaptive_grid", "delaunay_triangulation"]},
                                                     "grid_spacing_mm": {"type": "number", "minimum": 1, "maximum": 100}}},
                             # the members of a motif are checked by the placement parser (spec 010)
                             "motif": {"type": "object"}},
                         "allOf": (_present_for("placement", "edge", "edge")
                                   + _present_for("placement", "density", "density")
                                   + _present_for("placement", "mesh", "mesh")
                                   + _present_for("placement", "motif", "motif"))}},
        "next_anchored_id": {"type": "integer", "minimum": 1, "maximum": U32 + 1},
        "next_string_id": {"type": "integer", "minimum": 1, "maximum": U32 + 1},
        # frame, image and spools are required. A String takes a layout or an anchored set of its image, never both,
        # and may take neither (a support with no layouts, and no set). An id that names no item keeps the String with a
        # warning (ADR 0046)
        "strings": {"type": "object", "propertyNames": {"pattern": "^[0-9]+$"},
                    "additionalProperties": {
                        "type": "object", "required": ["name", "frame", "image", "spools", "placement", "compute"],
                        "allOf": [{"not": {"required": ["layout", "anchored"]}}],
                        "properties": {
                            "name": _name(),
                            "frame": {"type": "integer", "minimum": 0, "maximum": U32},
                            "layout": {"type": "integer", "minimum": 0, "maximum": U32},
                            "anchored": {"type": "integer", "minimum": 1, "maximum": U32},
                            "image": {"type": "integer", "minimum": 0, "maximum": U32},
                            "spools": {"type": "array", "minItems": 1, "uniqueItems": True,
                                       "items": {"type": "integer", "minimum": 0, "maximum": U32}},
                            "placement": {"type": "object", "required": ["zoom", "pan", "crop"],
                                          "properties": {
                                              "zoom": {"type": "number", "minimum": 5, "maximum": 2000},
                                              "pan": {"type": "object", "required": ["x", "y"],
                                                      "properties": {"x": {"type": "number"}, "y": {"type": "number"}}},
                                              "crop": {"type": "object", "required": ["left", "top", "width", "height"],
                                                       "properties": {
                                                           "left": {"type": "number", "minimum": -10, "maximum": 10},
                                                           "top": {"type": "number", "minimum": -10, "maximum": 10},
                                                           "width": {"type": "number", "exclusiveMinimum": 0, "maximum": 10},
                                                           "height": {"type": "number", "exclusiveMinimum": 0,
                                                                      "maximum": 10}}}}},
                            "compute": {
                    "type": "object",
                    "required": ["mode", "algorithm", "fill_pattern", "max_length_m", "error_threshold_pct", "start_nail",
                                 "line_count", "resolution", "engine",
                                 "strategy", "seed", "compare_strategies"],
                    "properties": {
                        "mode": {"enum": ["photo", "vector"]},
                        "algorithm": {"enum": ["greedy", "least_squares", "metaheuristic"]},
                        "fill_pattern": {"enum": ["none", "hatching", "triangulation", "polygonal_patterns", "eulerian_path"]},
                        "hatching": {"type": "object", "required": ["angle_deg", "step_mm"],
                                     "properties": {"angle_deg": {"type": "number", "minimum": 0, "maximum": 180},
                                                    "step_mm": {"type": "number", "minimum": 1, "maximum": 100}}},
                        "polygonal_patterns": {"type": "object", "required": ["shape", "cell_size_mm"],
                                               "properties": {"shape": {"enum": ["squares", "diamonds", "honeycomb"]},
                                                              "cell_size_mm": {"type": "number", "minimum": 1,
                                                                               "maximum": 100}}},
                        "least_squares": {"type": "object", "required": ["regularisation_lambda", "non_negative"],
                                          "properties": {"regularisation_lambda": {"type": "number", "minimum": 0,
                                                                                   "maximum": 1000},
                                                         "non_negative": {"type": "boolean"}}},
                        "metaheuristic": {"type": "object", "required": ["variant", "iterations"],
                                          "properties": {"variant": {"enum": ["genetic_algorithm", "simulated_annealing"]},
                                                         "iterations": {"type": "integer", "minimum": 1,
                                                                        "maximum": 1000000}}},
                        "max_length_m": {"type": "number", "exclusiveMinimum": 0, "maximum": 100000},
                        "error_threshold_pct": {"type": "number", "minimum": 0, "maximum": 100},
                        "start_nail": {"type": ["integer", "null"], "minimum": 0, "maximum": U32},
                        "line_count": {"type": "integer", "minimum": 1, "maximum": 100000},
                        "string_diameter_mm": {"type": "number", "exclusiveMinimum": 0, "maximum": 100},
                        "contrast": {"type": "number", "minimum": -100, "maximum": 100},
                        "resolution": {"enum": ["standard", "high_quality", "low_memory"]},
                        "engine": {"enum": ["auto", "cpu", "gpu"]},
                        "strategy": {"enum": ["sequential", "interleaved"]},
                        "seed": {"type": "integer", "minimum": 0, "maximum": 2147483647},
                        "compare_strategies": {"type": "boolean"},
                        "result_name": _name()},
                    "allOf": (_present_for("fill_pattern", "hatching", "hatching")
                              + _present_for("fill_pattern", "polygonal_patterns", "polygonal_patterns")
                              + _present_for("algorithm", "least_squares", "least_squares")
                              + _present_for("algorithm", "metaheuristic", "metaheuristic"))}}}}}}

# kind -> (schema file, path inside it); jobs has no schema file in spec 002.
KIND_SCHEMAS = OrderedDict([
    ("manifest", ("manifest.schema.json", ())),
    ("frame", ("frame.schema.json", ())),
    ("layout", ("layout.schema.json", ("definitions", "layout"))),
    ("nail", ("layout.schema.json", ("definitions", "nails", "properties", "nails", "items"))),
    ("image", ("image.schema.json", ())),
    ("anchored", ("anchored.schema.json", ())),
    ("spool", ("spools.schema.json", ("properties", "spools", "items"))),
    ("result", ("result.schema.json", ())),
    ("jobs", (None, ())),
])
SCHEMA_FILES = ["manifest.schema.json", "frame.schema.json", "layout.schema.json", "image.schema.json",
                "anchored.schema.json", "spools.schema.json", "result.schema.json"]


class SchemaError(Exception):
    pass


class MatrixError(Exception):
    pass


# ---- schemas --------------------------------------------------------------------------------------------

def load_schemas(directory):
    if not os.path.isdir(directory):
        raise SchemaError("schema directory not found: %s (the docs submodule is not checked out? use --schemas)"
                          % directory)
    out = {}
    for name in SCHEMA_FILES:
        path = os.path.join(directory, name)
        if not os.path.isfile(path):
            raise SchemaError("schema not found: %s" % path)
        with open(path, "rb") as fh:
            try:
                out[name] = json.loads(fh.read().decode("utf-8"))
            except ValueError as exc:
                raise SchemaError("schema %s is not valid JSON: %s" % (path, exc))
    return out


def kind_nodes(schemas):
    """kind -> schema node; fails when a schema has a structure the generator does not know."""
    problems = []
    lay = schemas["layout.schema.json"]
    if sorted(lay.get("definitions", {})) != ["layout", "motif", "nails"]:
        problems.append("layout.schema.json: definitions %s, expected layout, motif and nails"
                        % sorted(lay.get("definitions", {})))
    elif sorted(lay["definitions"]["nails"].get("properties", {})) != ["nails"]:
        problems.append("layout.schema.json: the nails container has other members than `nails`")
    if sorted(schemas["spools.schema.json"].get("properties", {})) != ["spools"]:
        problems.append("spools.schema.json: the container has other members than `spools`")
    if problems:
        raise MatrixError("; ".join(problems))
    nodes = OrderedDict()
    for kind, (fname, ptr) in KIND_SCHEMAS.items():
        if fname is None:
            nodes[kind] = JOBS_SCHEMA
            continue
        node = schemas[fname]
        for key in ptr:
            node = node[key]
        nodes[kind] = node
    return nodes


def check_keywords(node, where, problems):
    if not isinstance(node, dict):
        return
    for key in node:
        if key not in KNOWN_KEYWORDS:
            problems.append("%s: schema keyword %r is not supported by the generator" % (where, key))
    for key in ("properties", "definitions"):
        for name, sub in node.get(key, {}).items():
            check_keywords(sub, where + "." + name, problems)
    for key in ("items", "additionalProperties", "if", "then", "not"):
        if isinstance(node.get(key), dict):
            check_keywords(node[key], where + "/" + key, problems)
    for key in ("allOf", "oneOf", "anyOf"):
        for k, sub in enumerate(node.get(key, [])):
            check_keywords(sub, "%s/%s[%d]" % (where, key, k), problems)


def iter_fields(node, path=""):
    """(path, schema node, required) of every field below `node`; `[]` marks array items, `*` the members of
    an object with additionalProperties."""
    props = node.get("properties") or {}
    required = node.get("required", [])
    for key, sub in props.items():
        p = path + "." + key if path else key
        yield p, sub, key in required
        for item in iter_fields(sub, p):
            yield item
    for part in node.get("allOf", []):
        for branch in (part.get("then"), part.get("else")):
            for key, sub in ((branch or {}).get("properties") or {}).items():
                if key not in props:
                    yield (path + "." + key if path else key), sub, False
    ap = node.get("additionalProperties")
    if isinstance(ap, dict):
        p = path + ".*"
        yield p, ap, True
        for item in iter_fields(ap, p):
            yield item
    it = node.get("items")
    if isinstance(it, dict):
        p = path + "[]"
        yield p, it, True
        for item in iter_fields(it, p):
            yield item


# ---- validation and coverage recording --------------------------------------------------------------------

def _type_ok(t, v):
    if isinstance(t, list):
        return any(_type_ok(one, v) for one in t)
    if t == "null":
        return v is None
    if t == "object":
        return isinstance(v, dict)
    if t == "array":
        return isinstance(v, list)
    if t == "string":
        return isinstance(v, type(u""))
    if t == "boolean":
        return isinstance(v, bool)
    if t == "integer":
        return isinstance(v, int) and not isinstance(v, bool)
    if t == "number":
        return isinstance(v, (int, float)) and not isinstance(v, bool)
    return False


class Rec(object):
    """What the instances of one kind set, per schema field path."""

    def __init__(self):
        self.vals = {}
        self.lens = {}
        self.absent = set()

    def add(self, path, value):
        self.vals.setdefault(path, {})[(type(value).__name__, value)] = value

    def values(self, path):
        return list(self.vals.get(path, {}).values())


def validate(node, inst, path, rec, errs, partial=False):
    """Draft-07 subset validation of `inst`; records what each field takes into `rec` (when given)."""
    t = node.get("type")
    if t and not _type_ok(t, inst):
        errs.append("%s: expected %s, got %s" % (path or "<root>", t, _tname(inst)))
        return
    if "const" in node and not (inst == node["const"] and isinstance(inst, bool) == isinstance(node["const"], bool)):
        errs.append("%s: must be %r" % (path, node["const"]))
    if "enum" in node and inst not in node["enum"]:
        errs.append("%s: %r is not one of %r" % (path, inst, node["enum"]))
    if isinstance(inst, type(u"")):
        if "pattern" in node and not re.search(node["pattern"], inst):
            errs.append("%s: %r does not match %s" % (path, inst, node["pattern"]))
        if "maxLength" in node and len(inst) > node["maxLength"]:
            errs.append("%s: longer than %d" % (path, node["maxLength"]))
        if "maxBytes" in node and len(inst.encode("utf-8")) > node["maxBytes"]:
            errs.append("%s: longer than %d bytes" % (path, node["maxBytes"]))
        if "minLength" in node and len(inst) < node["minLength"]:
            errs.append("%s: shorter than %d" % (path, node["minLength"]))
    if isinstance(inst, (int, float)) and not isinstance(inst, bool):
        if isinstance(inst, float) and (math.isnan(inst) or math.isinf(inst)):
            errs.append("%s: not finite" % path)
        if "minimum" in node and inst < node["minimum"]:
            errs.append("%s: %r below %r" % (path, inst, node["minimum"]))
        if "maximum" in node and inst > node["maximum"]:
            errs.append("%s: %r above %r" % (path, inst, node["maximum"]))
        if "exclusiveMinimum" in node and inst <= node["exclusiveMinimum"]:
            errs.append("%s: %r not above %r" % (path, inst, node["exclusiveMinimum"]))
        if "exclusiveMaximum" in node and inst >= node["exclusiveMaximum"]:
            errs.append("%s: %r not below %r" % (path, inst, node["exclusiveMaximum"]))
    if rec is not None and path and not isinstance(inst, (dict, list)):
        rec.add(path, inst)
    if isinstance(inst, dict):
        props = node.get("properties")
        ap = node.get("additionalProperties")
        if rec is not None and path:
            rec.add(path, "<object>")
        for key, value in inst.items():
            p = path + "." + key if path else key
            if props and key in props:
                validate(props[key], value, p, rec, errs)
            elif isinstance(ap, dict):
                validate(ap, value, path + ".*", rec, errs)
            elif props is not None and not partial:
                errs.append("%s: not a field of the schema" % p)
            pn = node.get("propertyNames")
            if pn and "pattern" in pn and not re.search(pn["pattern"], key):
                errs.append("%s: member name %r does not match %s" % (path or "<root>", key, pn["pattern"]))
        for key in node.get("required", []):
            if key not in inst:
                errs.append("%s: required field missing" % (path + "." + key if path else key))
        if props and rec is not None and not partial:
            for key in props:
                if key not in inst and key not in node.get("required", []):
                    rec.absent.add(path + "." + key if path else key)
    if isinstance(inst, list):
        if rec is not None and path:
            rec.lens.setdefault(path, set()).add(len(inst))
        if "minItems" in node and len(inst) < node["minItems"]:
            errs.append("%s: fewer than %d items" % (path, node["minItems"]))
        if "maxItems" in node and len(inst) > node["maxItems"]:
            errs.append("%s: more than %d items" % (path, node["maxItems"]))
        if node.get("uniqueItems") and len(set(json.dumps(x, sort_keys=True) for x in inst)) != len(inst):
            errs.append("%s: items are not unique" % path)
        if isinstance(node.get("items"), dict):
            for value in inst:
                validate(node["items"], value, path + "[]", rec, errs)
    for part in node.get("allOf", []):
        if "if" not in part:
            validate(part, inst, path, None, errs, True)
            continue
        cond = []
        validate(part["if"], inst, path, None, cond, True)
        if not cond and "then" in part:
            validate(part["then"], inst, path, None, errs, True)
    if isinstance(node.get("not"), dict):
        sub = []
        validate(node["not"], inst, path, None, sub, True)
        if not sub:
            errs.append("%s: violates a `not` constraint" % path)
    if isinstance(node.get("anyOf"), list) and not any(not _branch_errors(b, inst, path) for b in node["anyOf"]):
        errs.append("%s: matches none of the anyOf branches" % (path or "<root>"))
    if isinstance(node.get("oneOf"), list):
        hits = sum(1 for b in node["oneOf"] if not _branch_errors(b, inst, path))
        if hits != 1:
            errs.append("%s: matches %d of the oneOf branches, expected one" % (path or "<root>", hits))


def _branch_errors(branch, inst, path):
    """Errors of `inst` against one branch of an anyOf or oneOf: the constraints only, nothing is recorded."""
    errs = []
    validate(branch, inst, path, None, errs, True)
    return errs


def _distinct_numbers(vals):
    return sorted(set(float(v) for v in vals if isinstance(v, (int, float)) and not isinstance(v, bool)))


def _combining(ch):
    return unicodedata.combining(ch) != 0


def value_failures(key, node, vals, lens):
    """The cases a field needs: smallest and largest, both booleans, every enum value, the four text cases."""
    out = []
    t = node.get("type")
    nullable = 0
    if isinstance(t, list) and "null" in t:
        # integer or null (strings.<id>.compute.start_nail): both a null and the numbers must be set
        if None not in vals:
            out.append("%s: null never set" % key)
        vals = [v for v in vals if v is not None]
        nullable = 1  # the null is the typical value: the numbers are the smallest and the largest
        t = [one for one in t if one != "null"][0]
    if "const" in node:
        return out
    if "enum" in node:
        want = CONTEXT_ENUM.get(key, node["enum"])
        missing = [v for v in want if v not in vals]
        if missing:
            out.append("%s: enumeration values never set: %s" % (key, ", ".join(str(m) for m in missing)))
    elif t == "boolean":
        if True not in vals or False not in vals:
            out.append("%s: needs both true and false" % key)
    elif t in ("integer", "number"):
        nums = _distinct_numbers(vals)
        if "minimum" in node and float(node["minimum"]) not in nums:
            out.append("%s: smallest allowed value %r never set" % (key, node["minimum"]))
        if "maximum" in node and float(node["maximum"]) not in nums:
            out.append("%s: largest allowed value %r never set" % (key, node["maximum"]))
        if "exclusiveMinimum" in node and (not nums or nums[0] > node["exclusiveMinimum"] + EPS + 1e-12):
            out.append("%s: no value just above the exclusive minimum %r" % (key, node["exclusiveMinimum"]))
        if "exclusiveMaximum" in node and (not nums or nums[-1] < node["exclusiveMaximum"] - EPS - 1e-12):
            out.append("%s: no value just below the exclusive maximum %r" % (key, node["exclusiveMaximum"]))
        if len(nums) + nullable < 3:
            out.append("%s: needs a typical, a smallest and a largest value (found %d distinct)" % (key, len(nums)))
    elif t == "string":
        if "pattern" in node:
            if len(set(vals)) < 2:
                out.append("%s: needs at least two different values" % key)
        elif key not in TEXT_EXEMPT:
            if u"" not in vals and node.get("minLength", 0) == 0:
                out.append("%s: empty text never set" % key)
            if not any(any(ord(c) > 0xFFFF for c in v) for v in vals):
                out.append("%s: no emoji outside the Basic Multilingual Plane" % key)
            if not any(any(_combining(c) for c in v) for v in vals):
                out.append("%s: no combining character" % key)
            if not any(len(v) > 2 and v[0] == u" " and v[-1] == u" " for v in vals):
                out.append("%s: no text with leading and trailing spaces" % key)
            if "maxBytes" in node:
                want = node["maxBytes"]
                if not any(len(v.encode("utf-8")) >= want for v in vals):
                    out.append("%s: longest allowed length (%d bytes) never set" % (key, want))
            else:
                want = node.get("maxLength", UNLIMITED_TEXT)
                if not any(len(v) >= want for v in vals):
                    out.append("%s: longest allowed length (%d) never set" % (key, want))
    elif t == "array":
        sizes = lens or set()
        lo, hi = node.get("minItems", 0), node.get("maxItems")
        if lo not in sizes:
            out.append("%s: smallest allowed length (%d) never set" % (key, lo))
        if hi is not None and hi not in sizes:
            out.append("%s: largest allowed length (%d) never set" % (key, hi))
        if hi is None and not any(n > lo for n in sizes):
            out.append("%s: no array longer than the minimum" % key)
    return out


def coverage_failures(nodes, recs):
    out = []
    for kind, node in nodes.items():
        rec = recs[kind]
        for path, sub, required in iter_fields(node):
            key = kind + "." + path
            if key in NEVER_SET:
                continue
            if path not in rec.vals and path not in rec.lens:
                out.append("%s: no matrix value (the field is never set)" % key)
                continue
            if (not required and not path.endswith("[]") and not path.endswith(".*") and path not in rec.absent
                    and key not in ALWAYS_WRITTEN):
                out.append("%s: optional field never left out" % key)
            if key in EXEMPT_VALUES:
                continue
            lens = rec.lens.get(path)
            if key in EMPTY_IS_ABSENT and path in rec.absent:
                lens = set(lens or ()) | {0}
            out.extend(value_failures(key, sub, rec.values(path), lens))
    return out


# ---- binary building blocks -----------------------------------------------------------------------------------

def canon(doc):
    return json.dumps(doc, separators=(",", ":"), ensure_ascii=False).encode("utf-8")


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def num(x):
    x = round(x, 6)
    if x == int(x):
        return int(x)
    return x


def _stored_zlib(raw):
    out = bytearray(b"\x78\x01")
    pos, n = 0, len(raw)
    if n == 0:
        out += b"\x01\x00\x00\xff\xff"
    while pos < n:
        block = raw[pos:pos + 65535]
        pos += len(block)
        out += struct.pack("<BHH", 1 if pos >= n else 0, len(block), len(block) ^ 0xFFFF) + bytes(block)
    out += struct.pack(">I", zlib.adler32(bytes(raw)) & 0xFFFFFFFF)
    return bytes(out)


def png_bytes(width, height, channels):
    """A PNG of a fixed gradient written with stored deflate blocks, so the bytes (and their SHA-256) do not
    depend on the zlib build."""
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        for x in range(width):
            if channels == 1:
                raw.append((x * 7 + y * 3) & 255)
            else:
                raw += bytes(bytearray(((x * 5 + y) & 255, (x + y * 5) & 255, (x * 3 + y * 3) & 255)))

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0 if channels == 1 else 2, 0, 0, 0))
            + chunk(b"IDAT", _stored_zlib(raw)) + chunk(b"IEND", b""))


def varint(v):
    out = bytearray()
    while True:
        b = v & 0x7F
        v >>= 7
        if v:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def sequence_bin(records, levels, kinds=False):
    """records: (nail_id, rotation, type, spool_index, level); type 0 segment, 1 start, 2 end. kinds: header bit 2
    and a kind byte after each record (spec 010: 0 pattern, 1 duplicated, 2 joining), cycling through the three."""
    body = bytearray(b"LMSQ" + struct.pack("<BB", 1, (1 if levels else 0) | (4 if kinds else 0)) + varint(len(records)))
    for k, (nail, rot, typ, spool, level) in enumerate(records):
        body += varint(nail)
        body.append(rot | (typ << 1) | (spool << 3))
        if levels:
            body.append(level)
        if kinds:
            body.append(k % 3)
    body += struct.pack("<I", zlib.crc32(bytes(body)) & 0xFFFFFFFF)
    return bytes(body)


def mesh_bin(verts, tris, normals=None, uvs=None):
    flags = (1 if normals else 0) | (2 if uvs else 0)
    data = bytearray(b"LMMS" + struct.pack("<BBHQQ", 1, flags, 0, len(verts), len(tris)))
    for v in verts:
        data += struct.pack("<3f", *v)
    for t in tris:
        data += struct.pack("<3I", *t)
    for n in (normals or []):
        data += struct.pack("<3f", *n)
    for uv in (uvs or []):
        data += struct.pack("<2f", *uv)
    block = 1 << 20
    table = b"".join(struct.pack("<I", zlib.crc32(bytes(data[i:i + block])) & 0xFFFFFFFF)
                     for i in range(0, len(data), block))
    return bytes(data) + table + struct.pack("<I", zlib.crc32(table) & 0xFFFFFFFF)


def _unit(v):
    n = math.sqrt(sum(c * c for c in v))
    return tuple(c / n for c in v)


def tetra():
    verts = [(100.0, 100.0, 100.0), (100.0, -100.0, -100.0), (-100.0, 100.0, -100.0), (-100.0, -100.0, 100.0)]
    tris = [(0, 1, 2), (0, 3, 1), (0, 2, 3), (1, 3, 2)]
    normals = [tuple(round(c, 6) for c in _unit(v)) for v in verts]
    uvs = [(0.0, 0.0), (1.0, 0.0), (0.0, 1.0), (1.0, 1.0)]
    return verts, tris, normals, uvs


def icosphere(radius, subdivisions):
    t = (1 + math.sqrt(5)) / 2
    verts = [_unit(v) for v in [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t),
                                (0, -1, -t), (0, 1, -t), (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]]
    faces = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2),
             (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5),
             (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    for _ in range(subdivisions):
        cache, nf = {}, []

        def mid(a, b):
            key = (min(a, b), max(a, b))
            if key not in cache:
                verts.append(_unit(tuple((verts[a][k] + verts[b][k]) / 2 for k in range(3))))
                cache[key] = len(verts) - 1
            return cache[key]
        for a, b, c in faces:
            ab, bc, ca = mid(a, b), mid(b, c), mid(c, a)
            nf += [(a, ab, ca), (b, bc, ab), (c, ca, bc), (ab, bc, ca)]
        faces = nf
    pos = [tuple(round(c * radius, 4) for c in v) for v in verts]
    normals = [tuple(round(c, 6) for c in _unit(v)) for v in pos]
    return pos, faces, normals


def stl_text(verts, tris):
    lines = ["solid tetra"]
    for a, b, c in tris:
        lines.append("facet normal 0 0 0\n outer loop")
        for i in (a, b, c):
            lines.append("  vertex %s %s %s" % tuple(num(x) for x in verts[i]))
        lines.append(" endloop\nendfacet")
    lines.append("endsolid tetra\n")
    return "\n".join(lines).encode("ascii")


# ---- shapes ---------------------------------------------------------------------------------------------------

def _ring(cx, cy, rx, ry, n):
    return [[num(cx + rx * math.cos(2 * math.pi * k / n)), num(cy + ry * math.sin(2 * math.pi * k / n))]
            for k in range(n)]


def _round6(v):
    """The rounding the backend shape module applies to every point it stores (core/src/shape/shape.cpp, round6)."""
    return math.floor(v * 1e6 + 0.5) / 1e6 + 0.0


def _fit(points, w, h):
    """The points scaled into the bounding box w x h centred at the origin, rounded to 6 decimals, as the backend
    shape module stores them. Written here from the format rules (the polyline is the resolved outline stored in
    frame.json: the points of the curve fitted to the bounding box), not taken from the backend."""
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    minx, miny = min(xs), min(ys)
    dx, dy = max(xs) - minx, max(ys) - miny
    return [[num(_round6((x - minx) / dx * w - w / 2.0)), num(_round6((y - miny) / dy * h - h / 2.0))]
            for x, y in points]


def _fit_y_up(points, w, h):
    """_fit of points given with the y axis down, stored with the y axis up (spec 002 FR-015). The flip follows the
    rounding, as in the backend shape module."""
    return [[x, num(0.0 - y)] for x, y in _fit(points, w, h)]


def stored_heart(w, h):
    """The outline of a heart as the application stores it: 192 points of the curve x = 16 sin^3 t,
    y = 13 cos t - 5 cos 2t - 2 cos 3t - cos 4t (the y axis points up), the parameters shape, width_mm and
    height_mm."""
    pts = []
    for k in range(192):
        t = 2 * math.pi * k / 192
        y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
        pts.append((16 * math.sin(t) ** 3, -y))
    out = OrderedDict([("type", "heart")])
    out["params"] = OrderedDict([("shape", "heart"), ("width_mm", w), ("height_mm", h)])
    out["polyline"] = _fit_y_up(pts, w, h)
    return out


def stored_star(points, inner_percent, w, h):
    """The outline of a star as the application stores it: a regular star (the side of its square box is the
    smaller of w and h) of `points` points whose inner radius is `inner_percent` % of the outer one, 2 x `points`
    vertices starting at the top, fitted to the box; the parameters shape, width_mm, height_mm, points and
    inner_percent (no outer or inner diameter)."""
    side = min(w, h)
    pts = []
    for k in range(2 * points):
        r = 1.0 if k % 2 == 0 else inner_percent / 100.0
        t = -math.pi / 2 + k * math.pi / points
        pts.append((r * math.cos(t), r * math.sin(t)))
    out = OrderedDict([("type", "star")])
    out["params"] = OrderedDict([("shape", "star"), ("width_mm", w), ("height_mm", h), ("points", points),
                                 ("inner_percent", inner_percent)])
    out["polyline"] = _fit_y_up(pts, side, side)
    return out


def shape(kind, w, h, cx=0, cy=0, n=16, with_params=True):
    """{"type", "params", "polyline"} of a shape of bounding box w x h centred at (cx, cy)."""
    if kind == "circle":
        params, poly = {"diameter_mm": w}, _ring(cx, cy, w / 2.0, w / 2.0, n)
    elif kind == "ellipse":
        params, poly = {"width_mm": w, "height_mm": h}, _ring(cx, cy, w / 2.0, h / 2.0, n)
    elif kind == "rectangle":
        params = {"width_mm": w, "height_mm": h}
        poly = [[num(cx - w / 2.0), num(cy - h / 2.0)], [num(cx + w / 2.0), num(cy - h / 2.0)],
                [num(cx + w / 2.0), num(cy + h / 2.0)], [num(cx - w / 2.0), num(cy + h / 2.0)]]
    elif kind == "heart":
        pts = []
        for k in range(24):
            a = 2 * math.pi * k / 24
            pts.append((16 * math.sin(a) ** 3,
                        13 * math.cos(a) - 5 * math.cos(2 * a) - 2 * math.cos(3 * a) - math.cos(4 * a)))
        xs, ys = [p[0] for p in pts], [p[1] for p in pts]
        sx, sy = w / (max(xs) - min(xs)), h / (max(ys) - min(ys))
        mx, my = (max(xs) + min(xs)) / 2.0, (max(ys) + min(ys)) / 2.0
        params = {"width_mm": w, "height_mm": h}
        poly = [[num(cx + (x - mx) * sx), num(cy + (y - my) * sy)] for x, y in pts]
    elif kind == "star":
        params = {"points": 5, "outer_diameter_mm": w, "inner_diameter_mm": num(w * 0.4)}
        poly = []
        for k in range(10):
            r = w / 2.0 if k % 2 == 0 else w * 0.2
            a = -math.pi / 2 + math.pi * k / 5
            poly.append([num(cx + r * math.cos(a)), num(cy + r * math.sin(a))])
    elif kind == "svg":
        params = {"path": "M0 0 L10 0 L10 6 L5 10 L0 6 Z", "width_mm": w, "height_mm": h}
        pts = [(0, 0), (10, 0), (10, 6), (5, 10), (0, 6)]
        poly = [[num(cx + (x - 5) * w / 10.0), num(cy + (y - 5) * h / 10.0)] for x, y in pts]
    elif kind == "polygon":
        poly = [[num(cx), num(cy - h / 2.0)], [num(cx + w / 2.0), num(cy + h / 2.0)],
                [num(cx - w / 2.0), num(cy + h / 2.0)]]
        params = {"points": poly}
    else:
        raise MatrixError("unknown shape %s" % kind)
    out = OrderedDict([("type", kind)])
    if with_params:
        out["params"] = params
    out["polyline"] = poly
    return out


# ---- the project ------------------------------------------------------------------------------------------------

def longest(n):
    return (u"0123456789abcdefghij" * (n // 20 + 1))[:n]


def text_value(case, typical, maxlen=None):
    """Value of a free-text field in a row."""
    if case == "min":
        return u""
    if case == "max" or case == "text-longest":
        return longest(maxlen or UNLIMITED_TEXT)
    if case in TEXTS:
        return TEXTS[case]
    return typical


def ids_for(cases):
    out, nxt = OrderedDict(), 7
    for c in cases:
        if c in FIXED_IDS:
            out[c] = FIXED_IDS[c]
        else:
            out[c] = nxt
            nxt += 1
    return out


class Model(object):
    """Items of the project with their entries, before a variant assembles them."""

    def __init__(self):
        self.frames = []     # dict(case, id, doc, mesh, mesh_light, mesh_src, layouts=[dict(case, id, doc, nails)])
        self.images = []     # dict(case, id, doc, source=(ext, bytes, gen), target, thumb)
        self.results = []    # dict(case, id, doc, seq, thumb, settings, nails: the nails.json of an anchored run or None)
        self.spools = []     # spool docs in row order
        self.spool_cases = []
        self.unknown = OrderedDict()


def _result_string(case, rules):
    """The String snapshot of a result (ADR 0046): id, name, placement, geometry and adjustments of its String, and the
    rules of its anchored set when the run is anchored (`rules`, the kwargs of _anchored, without the image of the set).
    The min and max cases take the min and max images of compute.json, an anchored run takes image "2" (the image of
    its set), and the other cases take image "1". anchored-motif leaves the optional geometry and adjustments members
    out (their defaults)."""
    if case == "min":
        image = _min_image()
    elif case == "max":
        image = _max_image()
    else:
        image = _image_two(rules) if rules is not None else _images()["1"]
    geometry, adjustments = image["geometry"], image["adjustments"]
    if case == "anchored-motif":
        geometry, adjustments = OrderedDict(), OrderedDict()
    string = _od(("id", {"min": 0, "max": U32}.get(case, 1)),
                 ("name", {"min": u"x", "max": longest(256)}.get(case, JOBS_TEXT.get(case, STRING_NAME))),
                 ("placement", {"min": PLACEMENT_MIN, "max": PLACEMENT_MAX}.get(case, STRING_PLACEMENT)),
                 ("geometry", geometry), ("adjustments", adjustments))
    if rules is not None:
        string["anchored"] = _anchored(**rules)
    return string


def build_model():
    m = Model()
    frame_cases = BASE + ["outline-heart", "outline-star", "outline-svg", "outline-polygon", "3d-typical", "3d-min",
                          "3d-max", "3d-extrusion", "3d-revolution", "3d-csg", "3d-text-combining",
                          "3d-text-emoji", "3d-text-spaces", "3d-text-longest"]
    fid = ids_for(frame_cases)
    layout_cases = BASE + ["3d"]
    lid = ids_for(layout_cases)
    iid = ids_for(BASE)
    sid = ids_for(BASE)
    result_cases = BASE + ["levels", "view-typical", "view-min", "view-max"] + list(RESULT_ANCHORED)
    rid = ids_for(result_cases)

    # --- spools
    spool_rows = {
        "typical": dict(color="#336699", opacity=0.5, diameter=0.3, avail=200000, material=u"cotton", domain="exterior"),
        "min": dict(color="#000000", opacity=EPS, diameter=EPS, avail=EPS, material=u"", domain="interior"),
        "max": dict(color="#FFFFFF", opacity=1, diameter=100, avail=BIG_LEN, material=longest(UNLIMITED_TEXT), domain="both"),
        "absent": dict(color="#a1b2c3", opacity=0.75, diameter=0.25, avail=None, material=None, domain=None),
    }
    for case in BASE:
        row = spool_rows.get(case)
        if row is None:
            row = dict(spool_rows["typical"], material=text_value(case, u"cotton"))
        name = u"Bare string" if case == "absent" else text_value(case, u"Cotton string", 256)
        doc = OrderedDict([("id", sid[case]), ("name", name), ("color", row["color"]), ("opacity", row["opacity"]),
                           ("diameter_mm", row["diameter"])])
        if row["avail"] is not None:
            doc["available_length_mm"] = row["avail"]
        if row["material"] is not None:
            doc["material"] = row["material"]
        if row["domain"] is not None:
            doc["domain"] = row["domain"]
        m.spools.append(doc)
        m.spool_cases.append(case)

    # --- frames
    tet_v, tet_t, tet_n, tet_uv = tetra()
    ico_v, ico_t, ico_n = icosphere(100, 2)
    stl = stl_text(tet_v, tet_t)
    exc_kinds = ["circle", "ellipse", "rectangle", "heart", "star", "svg", "polygon"]
    spec2d = {"typical": ("rectangle", 500, 500, "#ffffff"), "min": ("circle", EPS, EPS, "#000000"),
              "max": ("ellipse", BIG_MM, 60000, "#FFFFFF"), "absent": ("rectangle", 500, 500, "#aBcDeF"),
              "outline-heart": ("heart", 300, 200, "#ffffff"), "outline-star": ("star", 300, 300, "#ffffff"),
              "outline-svg": ("svg", 300, 200, "#ffffff"), "outline-polygon": ("polygon", 300, 200, "#ffffff")}
    for case in frame_cases:
        three = case.startswith("3d-")
        tc = case[3:] if three else case
        f = OrderedDict([("id", fid[case]), ("name", text_value(tc, u"Frame " + case, 256))])
        mesh_full = mesh_light = mesh_src = None
        if not three:
            kind, w, h, bg = spec2d.get(case, ("rectangle", 500, 500, "#336699"))
            f["kind"] = "2d"
            f["dimensions"] = OrderedDict([("width_mm", w), ("height_mm", h)])
            f["background"] = bg
            if kind == "heart":
                f["outline"] = stored_heart(w, h)
            elif kind == "star":
                f["outline"] = stored_star(5, 40, w, h)
            else:
                f["outline"] = shape(kind, w, h, n=72 if case == "max" else 16)
            if case == "typical":
                f["exclusions"] = [shape("circle", 80, 80, 100, 100)]
            elif case == "max":
                f["exclusions"] = [shape(ek, 4000, 4000, -24000 + 8000 * k, 0, with_params=ek != "polygon")
                                   for k, ek in enumerate(exc_kinds)]
            else:
                f["exclusions"] = []
            f["surface"] = "plane"
        else:
            f["kind"] = "3d"
            dims = {"typical": (300, 200, 100), "min": (EPS, EPS, EPS), "max": (BIG_MM, BIG_MM, BIG_MM)}.get(tc, (300, 200, 100))
            f["dimensions"] = OrderedDict([("width_mm", dims[0]), ("height_mm", dims[1]), ("depth_mm", dims[2])])
            f["background"] = {"typical": "#ffffff", "min": "#000000", "max": "#FFFFFF"}.get(tc, "#99aa66")
            if tc == "min":
                f["outline"] = OrderedDict([("type", "circle"), ("polyline", [])])
            elif tc == "max":
                f["outline"] = shape("circle", BIG_MM, BIG_MM, n=24)
            elif tc == "extrusion":
                f["outline"] = shape("polygon", 300, 200)
            else:
                f["outline"] = shape("rectangle", 300, 200)
            f["exclusions"] = []
            f["surface"] = {"typical": "mesh", "min": "mesh", "max": "primitive", "extrusion": "extrusion",
                            "revolution": "revolution", "csg": "csg"}.get(tc, "mesh")
            f["body"] = {"typical": "solid", "min": "shell", "extrusion": "guide"}.get(tc, "solid")
            mesh = None
            if tc == "typical":
                mesh_full, mesh_light = mesh_bin(tet_v, tet_t, tet_n, tet_uv), mesh_bin(tet_v, tet_t, tet_n)
                mesh_src = (u"stl", stl)
                mesh = OrderedDict([("vertices", 4), ("triangles", 4), ("watertight", True), ("manifold", True),
                                    ("has_uvs", True), ("has_normals", True),
                                    ("source", OrderedDict([("name", u"model.stl"), ("sha256", sha256(stl))])),
                                    ("attached_source", "frames/%d/mesh-source.stl" % fid[case])])
            elif tc == "min":
                # the smallest mesh the rules allow (ADR 0030): 3 vertices and 1 triangle
                mesh_full = mesh_light = mesh_bin([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)], [(0, 1, 2)])
                mesh = OrderedDict([("vertices", 3), ("triangles", 1), ("watertight", False), ("manifold", False),
                                    ("has_uvs", False), ("has_normals", False),
                                    ("source", OrderedDict([("name", u""), ("sha256", sha256(b""))]))])
            elif tc == "max":
                mesh_full = mesh_light = mesh_bin(ico_v, ico_t, ico_n)
                mesh = OrderedDict([("vertices", len(ico_v)), ("triangles", len(ico_t)), ("watertight", True),
                                    ("manifold", True), ("has_uvs", False), ("has_normals", True),
                                    ("construction", OrderedDict([("primitive", "sphere"), ("radius_mm", 100),
                                                                  ("subdivisions", 2)]))])
            elif tc == "csg":
                mesh_full = mesh_light = mesh_bin(tet_v, tet_t)
                mesh = OrderedDict([("vertices", 4), ("triangles", 4), ("watertight", True), ("manifold", True),
                                    ("has_normals", False),
                                    ("construction", OrderedDict([("op", "union"), ("operands", ["box", "sphere"])]))])
            elif tc.startswith("text-"):
                mesh_full = mesh_light = mesh_bin(tet_v, tet_t, tet_n)
                mesh = OrderedDict([("vertices", 4), ("triangles", 4), ("watertight", True), ("manifold", True),
                                    ("has_uvs", False), ("has_normals", True),
                                    ("source", OrderedDict([("name", text_value(tc, u"model.stl", 256))]))])
            if mesh is not None:
                f["mesh"] = mesh
        m.frames.append(dict(case=case, id=fid[case], doc=f, mesh=mesh_full, mesh_light=mesh_light,
                             mesh_src=mesh_src, layouts=[]))
    frames_by_case = dict((e["case"], e) for e in m.frames)

    # --- layouts and nails
    corner = [OrderedDict([("id", k), ("x", x), ("y", y), ("diameter", 2), ("kind", "boundary")])
              for k, (x, y) in enumerate([(-250, -250), (250, -250), (250, 250), (-250, 250)])]
    rows2d = [(1, 250, 0, 2, "boundary", u"N1"), (0, -250, -250, EPS, "boundary", u""),
              (U32, 250, 250, 100, "boundary", longest(64)), (2, 0, 250, 2, "boundary", None),
              (3, -250, 0, 2, "boundary", TEXTS["text-combining"]), (4, 0, -250, 2, "boundary", TEXTS["text-emoji"]),
              (5, -250, 250, 2, "boundary", TEXTS["text-spaces"]), (6, 250, -250, 2, "boundary", longest(64)),
              (7, 140, 100, 2, "exclusion_boundary", u"E1"), (8, 0, 0, 2, "interior", u"I1")]

    def nail3(nid, x, y, z, d, kind, label, axis, length, side, tri, u, v):
        n = OrderedDict([("id", nid), ("x", x), ("y", y), ("z", z), ("diameter", d), ("kind", kind)])
        if label is not None:
            n["label"] = label
        n["axis"] = axis
        n["length"] = length
        n["side"] = side
        n["face"] = OrderedDict([("triangle", tri), ("u", u), ("v", v)])
        return n
    for case in layout_cases:
        fe = frames_by_case["3d-typical" if case == "3d" else case]
        if case == "typical":
            nails = []
            for nid, x, y, d, kind, label in rows2d:
                n = OrderedDict([("id", nid), ("x", x), ("y", y), ("diameter", d), ("kind", kind)])
                if label is not None:
                    n["label"] = label
                if nid in (5, 7):
                    # corner nails (spec 010): one on an outer ring (5), one on a hole (7)
                    n["corner"] = True
                nails.append(n)
        elif case == "min":
            nails = []
        elif case == "max":
            nails = [OrderedDict([("id", k), ("x", p[0]), ("y", p[1]), ("diameter", 2), ("kind", "boundary")])
                     for k, p in enumerate(fe["doc"]["outline"]["polyline"])]
        elif case == "3d":
            nails = [nail3(1, 100, 100, 100, 2, "boundary", u"V0", [0, 0, 1], 10, "exterior", 0, 0.25, 0.25),
                     nail3(0, 100, -100, -100, EPS, "boundary", None, [1, 0, 0], 0, "exterior", 0, 0, 0),
                     nail3(U32, -100, 100, -100, 100, "boundary", None, [0, 1, 0], BIG_MM, "exterior", 3, 0.5, 0.5),
                     nail3(2, 0, 0, 0, 2, "interior", None, [0, 0, -1], 5, "interior", 1, 1, 0)]
        else:
            nails = copy.deepcopy(corner)
        x_mm, y_mm = LAYOUT_OFFSETS.get(case, (0, 0))
        doc = OrderedDict([("id", lid[case]), ("name", text_value(case, u"Layout " + case, 256)),
                           ("frame", fe["id"]), ("nail_count", len(nails)), ("x_mm", x_mm), ("y_mm", y_mm)])
        if case == "max":
            # The motif of spec 010 (ADR 0042): the largest values of the hatching.
            doc["motif"] = OrderedDict([("pattern", "hatching"),
                                        ("hatching", OrderedDict([("angle_deg", 180), ("step_mm", 100)]))])
        fe["layouts"].append(dict(case=case, id=lid[case], doc=doc, nails=OrderedDict([("nails", nails)])))
    layouts_by_case = dict((le["case"], le) for fe in m.frames for le in fe["layouts"])

    # --- images: (case, colour mode, shape, source format, width, height, target, thumbnail format and size)
    img_rows = [("typical", "gray", "landscape", "png", 64, 48, True, True),
                ("min", "bw", "circle", "jpeg", 1, 1, False, False),
                ("max", "color", "free", "png", 160, 160, True, True),
                ("absent", "gray", "portrait", "png", 12, 16, False, False),
                ("text-combining", "color", "square", "webp", 1, 1, False, False),
                ("text-emoji", "gray", "landscape", "png", 16, 16, False, False),
                ("text-spaces", "bw", "circle", "png", 8, 8, False, False),
                ("text-longest", "color", "portrait", "png", 8, 8, False, False)]
    for case, mode, shp, sfmt, w, h, target, thumbfmt in img_rows:
        i = iid[case]
        doc = OrderedDict([("id", i), ("name", text_value(case, u"Image", 256)), ("color_mode", mode),
                           ("shape", shp), ("width_px", w), ("height_px", h)])
        # width_cm: the largest allowed value on "max", the smallest above 0 on "min", left out on "absent".
        if case != "absent":
            doc["width_cm"] = {"max": 1000, "min": 0.001}.get(case, 12.5)
        ent = dict(case=case, id=i, source=None, target=None)
        if sfmt:
            ext = {"png": "png", "jpeg": "jpg", "webp": "webp"}[sfmt]
            if sfmt == "png":
                ch = 3 if mode == "color" else 1
                data, gen = png_bytes(w, h, ch), {"format": "png", "width": w, "height": h, "channels": ch}
            else:
                data, gen = (JPEG_1X1 if sfmt == "jpeg" else WEBP_1X1), None
            src = OrderedDict([("entry", "images/%d/source.%s" % (i, ext))])
            if case != "text-spaces":                  # source with only its entry name
                src["format"] = sfmt
                src["size"] = len(data)
            doc["source"] = src
            ent["source"] = (ext, data, gen)
        if target:
            data = png_bytes(w, h, 1)
            tg = OrderedDict([("entry", "images/%d/target.png" % i)])
            if case == "typical":
                tg["format"] = "png"
                tg["size"] = len(data)
            doc["target"] = tg
            ent["target"] = (data, {"format": "png", "width": w, "height": h, "channels": 1})
        tw, th = min(w, 128), min(h, 128)
        tdata = png_bytes(tw, th, 1)
        thumb = OrderedDict([("entry", "images/%d/thumb.png" % i)])
        if thumbfmt:
            thumb["format"] = "png"
            thumb["size"] = len(tdata)
        doc["thumbnail"] = thumb
        ent["thumb"] = (tdata, {"format": "png", "width": tw, "height": th, "channels": 1})
        ent["doc"] = doc
        m.images.append(ent)

    # --- results
    def spool_ref(case, length):
        return OrderedDict([("spool", sid[case]), ("length_mm", length)])

    def combos(nails, nspools, levels):
        recs, k = [], 0
        for s in range(nspools):
            for rot in (0, 1):
                for typ in (1, 0, 2):            # start, segment, end: every rotation and type of every spool
                    recs.append((nails[k % len(nails)], rot, typ, s, [0, 1, 2, 255][k % 4] if levels else 0))
                    k += 1
        return recs

    def short(nails):
        return [(nails[0], 0, 1, 0, 0), (nails[1], 0, 0, 0, 0), (nails[2], 1, 2, 0, 0)]

    typ_nails = [n["id"] for n in layouts_by_case["typical"]["nails"]["nails"]]
    small_nails = [0, 1, 2, 3]
    ico_nails = [n["id"] for n in layouts_by_case["max"]["nails"]["nails"]]
    d3_nails = [n["id"] for n in layouts_by_case["3d"]["nails"]["nails"]]
    # As many steps as the largest number of bookmarks of a result (256), so that the max result can hold them all.
    big = [(ico_nails[(k * 7) % len(ico_nails)], (k // 3) % 2, 1 if k < 3 else 2 if k >= 253 else 0, k % 3, 0)
           for k in range(256)]

    def view(proj, pos, target, up, size_or_fov, weight):
        v = OrderedDict([("position", pos), ("target", target), ("up", up), ("projection", proj)])
        v["size" if proj == "orthographic" else "fov_deg"] = size_or_fov
        v["weight"] = weight
        return v
    views = {
        "view-typical": [view("orthographic", [0, 0, 500], [0, 0, 0], [0, 1, 0], 400, 1),
                         view("perspective", [0, 500, 500], [0, 0, 0], [0, 0, 1], 60, 0.5)],
        "view-min": [view("orthographic", [-BIG_MM, -BIG_MM, -BIG_MM], [10, 20, 30], [0.6, 0, 0.8], EPS, 0),
                     view("perspective", [-BIG_MM, -BIG_MM, -BIG_MM], [10, 20, 30], [0.6, 0, 0.8], EPS, 0)],
        "view-max": [view("orthographic", [BIG_MM, BIG_MM, BIG_MM], [-100, -200, -300], [0, 0.6, 0.8], BIG_MM, 1000),
                     view("perspective", [BIG_MM, BIG_MM, BIG_MM], [-100, -200, -300], [0, 0.6, 0.8], 179.999, 1000)]}
    created = {"typical": "2026-11-17T09:30:00Z", "min": "1970-01-01T00:00:00Z",
               "max": "9999-12-31T23:59:59.999999999Z"}
    # The nails of every anchored run: ten boundary nails on the points of the heart outline, the frame the anchored
    # String takes (ANCHORED_FRAME), so that each nail lies on the frame the result names (validator nail.outside_frame).
    _, heart_w, heart_h, _ = spec2d["outline-heart"]
    heart_points = stored_heart(heart_w, heart_h)["polyline"]
    anchored_nails = [OrderedDict([("id", k), ("x", heart_points[k * len(heart_points) // 10][0]),
                                   ("y", heart_points[k * len(heart_points) // 10][1]), ("diameter", 2),
                                   ("kind", "boundary")]) for k in range(10)]
    for case in result_cases:
        three = case.startswith("view-")
        anchored = case in RESULT_ANCHORED
        # an anchored run has no layout: its String takes the anchored set of image "2" on the support without layouts
        fcase = "outline-heart" if anchored else ("3d-typical" if three else ("typical" if case == "levels" else case))
        lcase = "3d" if three else ("typical" if case == "levels" else case)
        fe = frames_by_case[fcase]
        le = None if anchored else layouts_by_case[lcase]
        levels = case == "levels"
        if anchored:
            spools, seq = [spool_ref("typical", 100)], short(small_nails)
            images = [OrderedDict([("image", iid["absent"])])]
        elif case in ("typical", "levels"):
            spools, seq = [spool_ref("typical", 1000.5), spool_ref("absent", 250)], combos(typ_nails, 2, levels)
            images = [OrderedDict([("image", iid["typical"])])]
        elif case == "min":
            spools, seq = [spool_ref("min", EPS)], []
            images = [OrderedDict([("image", iid["min"])])]
        elif case == "max":
            spools = [spool_ref("max", BIG_LEN), spool_ref("typical", 199999.5), spool_ref("absent", 5)]
            seq = big
            images = [OrderedDict([("image", iid["max"])])]
        elif three:
            spools, seq = [spool_ref("typical", 100)], short(d3_nails)
            names = {"view-typical": ["typical", "absent"], "view-min": ["min", "typical"], "view-max": ["max", "typical"]}[case]
            images = [OrderedDict([("image", iid[c]), ("view", views[case][k])]) for k, c in enumerate(names)]
        else:
            spools, seq = [spool_ref("typical", 100)], short(small_nails)
            images = [OrderedDict([("image", iid[case])])]
        doc = OrderedDict([("id", rid[case]), ("name", text_value(case, u"Result " + case, 256)),
                           ("created_at", created.get(case, "2026-11-17T09:30:00.5Z")), ("frame", fe["id"])])
        # exactly one of layout and nails (result.schema.json): a fixed run names its layout, an anchored run its nails
        if anchored:
            doc["nails"] = OrderedDict([("entry", "results/%d/nails.json" % rid[case])])
        else:
            doc["layout"] = le["id"]
        doc.update([("images", images), ("spools", spools), ("steps", len(seq)), ("levels", levels)])
        if case != "absent":           # the String snapshot is optional: the absent case leaves it out
            doc["string"] = _result_string(case, RESULT_ANCHORED.get(case))
        tdata = png_bytes(32, 32, 1)
        thumb = OrderedDict([("entry", "results/%d/thumb.png" % rid[case])])
        if case in ("typical", "max", "levels"):
            thumb["format"] = "png"
            thumb["size"] = len(tdata)
        doc["thumbnail"] = thumb
        # The members of a vector run (spec 010, data-model E-10): the stop reason, the strings and the nails it added.
        # The stop reasons 2, 3 and 4 are set by the cases that no other member of a vector run needs.
        # The editor writes the four counts for every result: an empty list and 0 when the run added or left out nothing.
        doc["added_nails"] = []
        doc["added_strings"] = 0
        doc["duplicated_strings"] = 0
        doc["left_out_strings"] = 0
        if case == "typical":
            doc["stop_reason"] = 6
            doc["added_nails"] = [OrderedDict([("index", 9), ("x_um", 1500), ("y_um", -2500)])]
            doc["added_strings"] = 1
            doc["duplicated_strings"] = 2
            doc["left_out_strings"] = 3
        elif case == "min":
            doc["stop_reason"] = 1
            doc["added_nails"] = [OrderedDict([("index", 0), ("x_um", -2147483648), ("y_um", -2147483648)])]
        elif case == "max":
            doc["stop_reason"] = 5
            doc["added_nails"] = [OrderedDict([("index", U32), ("x_um", 2147483647), ("y_um", 2147483647)])]
            doc["added_strings"] = 100000
            doc["duplicated_strings"] = 100000
            doc["left_out_strings"] = 100000
        elif case == "levels":
            doc["stop_reason"] = 2
        elif case == "view-typical":
            doc["stop_reason"] = 3
        elif case == "view-min":
            doc["stop_reason"] = 4
        settings = None
        if case != "absent":
            settings = OrderedDict([("algorithm", "greedy"), ("seed", 42 + rid[case] % 1000), ("resolution", "standard"),
                                    ("preprocessing", OrderedDict([("gamma", 1)])),
                                    ("engine_versions", OrderedDict([("loomora", "0.1.0")]))])
            st = OrderedDict([("entry", "results/%d/settings.json" % rid[case])])
            if case in ("typical", "max"):
                st["size"] = len(canon(settings))
            doc["settings"] = st
        if case == "typical":
            doc["bookmarks"] = [_od(("step", 3)), _od(("step", 7))]
        elif case == "max":
            doc["bookmarks"] = [_od(("step", k + 1)) for k in range(len(seq))]
        # an anchored run writes its nails in results/<rid>/nails.json, on the outline of its frame (the heart). Its
        # sequence names some of them.
        nails = OrderedDict([("nails", anchored_nails)]) if anchored else None
        m.results.append(dict(case=case, id=rid[case], doc=doc, seq=sequence_bin(seq, levels, case in ("typical", "min", "max")),
                              thumb=(tdata, {"format": "png", "width": 32, "height": 32, "channels": 1}),
                              settings=settings, nails=nails))
    m.unknown["x-acme/notes.txt"] = b"Unknown entry, kept as it is.\n"
    return m


# ---- jobs and manifest ------------------------------------------------------------------------------------

def _adj(**kw):
    return OrderedDict([(k, kw[k]) for k in ("brightness", "contrast", "gamma", "blur", "threshold", "grayscale",
                                             "invert", "invert_mode", "type", "mode")])


def _od(*pairs):
    return OrderedDict(pairs)


# The compute members of a String in the order of the document (ADR 0025, 0026 and 0028), with the String members
# of the path that _jobs moves to the String (STRING_MEMBERS).
PATH_ORDER = ("mode", "algorithm", "fill_pattern", "hatching", "polygonal_patterns", "least_squares", "metaheuristic",
              "max_length_m", "error_threshold_pct", "start_nail", "line_count", "string_diameter_mm",
              "contrast", "resolution", "engine", "strategy", "seed", "compare_strategies", "frame", "layout", "anchored",
              "image", "spools", "result_name")
# The members that the cases share with the typical one.
PATH_TYPICAL = dict(mode="photo", max_length_m=500, error_threshold_pct=5, start_nail=None, line_count=3000,
                    string_diameter_mm=0.3, contrast=10, engine="auto", strategy="sequential",
                    seed=42, compare_strategies=False)
# The free-text members of the text cases take the texts of the text cases, the same as the manifest's.
JOBS_TEXT = OrderedDict([("text-combining", TEXTS["text-combining"]), ("text-emoji", TEXTS["text-emoji"]),
                         ("text-spaces", TEXTS["text-spaces"]), ("text-longest", longest(256))])


def _path(**kw):
    unknown = [k for k in kw if k not in PATH_ORDER]
    if unknown:
        raise MatrixError("the compute members have no member %s (see PATH_ORDER)" % ", ".join(sorted(unknown)))
    return _od(*[(k, kw[k]) for k in PATH_ORDER if k in kw])


def _path_other(**kw):
    """The compute members of the cases that change the fill pattern or the algorithm: the typical values, a String with
    fixed nails (frame 1, layout 1, image 1) and spool 1, no result name."""
    values = dict(PATH_TYPICAL, resolution="standard", frame=1, layout=1, image=1, spools=[1])
    values.update(kw)
    return _path(**values)


def _hatching(angle, step):
    return _od(("angle_deg", angle), ("step_mm", step))


def _polygonal(shape, cell):
    return _od(("shape", shape), ("cell_size_mm", cell))


def _least_squares(lam, non_negative):
    return _od(("regularisation_lambda", lam), ("non_negative", non_negative))


def _metaheuristic(variant, iterations):
    return _od(("variant", variant), ("iterations", iterations))


NAIL_SEED = "a3f19c07e5b2d468"   # the seed of the anchored nails: 16 lowercase hex digits (ADR 0033, ADR 0046)


def _layouts():
    """The layouts of the typical case: layout 1 combines its outline with the grid, layout 2 leaves the outline
    member out (absent is false)."""
    return _od(("1", _od(("min_distance_mm", 2.5), ("nail_diameter_mm", 2), ("outline", True))),
               ("2", _od(("min_distance_mm", 3), ("nail_diameter_mm", 2.5))))


def _geometry(rotation, flip_horizontal, flip_vertical):
    return _od(("rotation", rotation), ("flip_horizontal", flip_horizontal), ("flip_vertical", flip_vertical))


def _anchored(obj=None, max_nails=300, seed=NAIL_SEED, min_distance=2, nail_diameter=1):
    """The rules of an anchored set (spec 014, data-model.md, Anchored rules), without the image that owns them (the
    result snapshot holds them without it). `obj` is the object named like the placement, as (name, value). The typical
    density when None."""
    if obj is None:
        obj = ("density", _od(("method", "blue_noise"), ("percent", 60)))
    return _od(("placement", obj[0]), ("max_nails", max_nails), ("seed", seed), ("min_distance_mm", min_distance),
               ("nail_diameter_mm", nail_diameter), obj)


def _anchored_set(image, rules):
    """The anchored set of compute.json for the rules `rules` (the kwargs of _anchored) of image `image`: its member
    `image` first, then the rules (ADR 0048)."""
    return _od(("image", image), *_anchored(**rules).items())


def _image_two(rules):
    """The adjustments and geometry of image "2", the image of the anchored rules `rules` (the kwargs of _anchored, an
    empty dict for the typical density). Density places its nails by the tones of a photograph, so a density image is a
    photograph. The other rules keep a solid shape in colour, which the core accepts for edge, motif and mesh with contours."""
    obj = rules.get("obj")
    density = obj is None or obj[0] == "density"
    second = _adj(brightness=0, contrast=0, gamma=1, blur=0, threshold=100, grayscale=False, invert=True,
                  invert_mode="manual", type="photograph" if density else "solid_shapes", mode="color")
    return _od(("adjustments", second), ("geometry", _geometry(0, False, False)))


def _images():
    """Image "1" is a photograph in grey. Image "2" is a photograph in colour (the typical density, see _image_two).
    Both give every adjustment member and the geometry."""
    first = _adj(brightness=10, contrast=-5, gamma=1.2, blur=0.5, threshold=128, grayscale=True, invert=False,
                 invert_mode="auto", type="photograph", mode="gray")
    return _od(("1", _od(("adjustments", first), ("geometry", _geometry(90, True, True)))),
               ("2", _image_two({})))


def _min_image():
    """The image of the min case: every adjustment at its smallest value, the geometry at 0 without flip. A photograph,
    because its String takes fixed nails and a solid shape needs an anchored set (string.solid_needs_anchored)."""
    return _od(("adjustments", _adj(brightness=-100, contrast=-100, gamma=0.1, blur=0, threshold=0, grayscale=False,
                                    invert=False, invert_mode="auto", type="photograph", mode="gray")),
               ("geometry", _geometry(0, False, False)))


def _max_image():
    """The image of the max case: every adjustment at its largest value, the rotation just below 360 with both flips."""
    return _od(("adjustments", _adj(brightness=100, contrast=100, gamma=3, blur=100, threshold=255, grayscale=True,
                                    invert=True, invert_mode="manual", type="photograph", mode="color")),
               ("geometry", _geometry(360 - EPS, True, True)))


# The String members of the path (spec 014, contracts/compute-json.md, section 1.1), and the placement and name that
# every case gives its String.
STRING_MEMBERS = ("frame", "layout", "anchored", "image", "spools")
STRING_NAME = "Portrait"
STRING_PLACEMENT = _od(("zoom", 100), ("pan", _od(("x", 0), ("y", 0))),
                       ("crop", _od(("left", 0.1), ("top", 0.1), ("width", 0.8), ("height", 0.8))))
# The placements of the smallest and of the largest String: the min and max cases of compute.json and of the results.
PLACEMENT_MIN = _od(("zoom", 5), ("pan", _od(("x", -1000), ("y", -1000))),
                    ("crop", _od(("left", -10), ("top", -10), ("width", EPS), ("height", EPS))))
PLACEMENT_MAX = _od(("zoom", 2000), ("pan", _od(("x", 1000), ("y", 1000))),
                    ("crop", _od(("left", 10), ("top", 10), ("width", 10), ("height", 10))))
# A String takes fixed nails or an anchored set, never both (contracts/compute-json.md, Nail source). An anchored String
# takes the support without layouts (id 7, the outline-heart case), the set "1" of image "2" (ADR 0048).
ANCHORED_FRAME = 7
ANCHORED_IMAGE = 2


def _string(path, name=STRING_NAME, placement=STRING_PLACEMENT):
    """A String of compute.json: its members of STRING_MEMBERS (support, nail source, image, spools), then its name,
    placement and compute members (the other members of the path)."""
    string = [(k, path[k]) for k in STRING_MEMBERS if k in path]
    string += [("name", name), ("placement", placement),
               ("compute", _od(*[(k, v) for k, v in path.items() if k not in STRING_MEMBERS]))]
    return _od(*string)


def _jobs(layouts, images, path, name=STRING_NAME, placement=STRING_PLACEMENT, next_id=2, key="1", anchored=None):
    """compute.json of a case: the layouts, images and anchored sets (`anchored`, or none), one String under `key` and
    next_string_id. next_anchored_id is the greatest set id plus one (1 with no set), so no id is reused."""
    doc = _od(("version", 1), ("network", _od(("mode", "local"))), ("layouts", layouts), ("images", images))
    if anchored is not None:
        doc["anchored"] = anchored
    # the greatest set id plus one, 1 while no set exists (ADR 0048, point 4: the ids start at 1)
    doc["next_anchored_id"] = max([int(k) for k in (anchored or {})] + [0]) + 1
    doc["strings"] = _od((key, _string(path, name, placement)))
    doc["next_string_id"] = next_id
    return doc


# The set of the anchored variants that is not "1": the String of the variant takes it, so the matrix holds two set ids
# (the field of the String has a value between its smallest and its largest).
VARIANT_SET_KEY = {"anchored-edge-optional": "2"}


def _typical(case, anchored=None, set_key="1"):
    """The typical case, and the text cases (the same values, with a text in the two names). `anchored` (the rules of
    the set, see ANCHORED_VARIANTS) gives the String that set instead of the fixed nails of layout 1. Every case holds
    a set: without `anchored` it is the typical density, which no String takes, so the text cases carry an item too."""
    text = JOBS_TEXT.get(case)
    name = STRING_NAME if text is None else text
    extra = {} if text is None else {"result_name": text}
    support = dict(frame=1, layout=1, image=1)
    images = _images()
    rules = {} if anchored is None else anchored
    if anchored is not None:
        support = dict(frame=ANCHORED_FRAME, anchored=int(set_key), image=ANCHORED_IMAGE)
        images["2"] = _image_two(anchored)
    path = _path(**dict(PATH_TYPICAL, fill_pattern="hatching", hatching=_hatching(45, 5),
                        algorithm="least_squares", least_squares=_least_squares(0.1, False),
                        resolution="high_quality", spools=[1, 2], **dict(support, **extra)))
    sets = _od((set_key, _anchored_set(ANCHORED_IMAGE, rules)))
    return _jobs(_layouts(), images, path, name=name, anchored=sets)


# The rules of the anchored set of each variant (spec 014), with the String that takes them: the smallest and largest
# values of each object, the optional black and white threshold left out, and the motif.
ANCHORED_VARIANTS = {
    "anchored-density-min": dict(obj=("density", _od(("method", "voronoi_halftoning"), ("percent", 0)))),
    "anchored-density-max": dict(obj=("density", _od(("method", "poisson_disk_sampling"), ("percent", 100)))),
    "anchored-edge-min": dict(obj=("edge", _od(("detector", "sobel"), ("low_threshold", 0), ("high_threshold", 0),
                                               ("black_white_threshold", 0))), max_nails=50, min_distance=0.5),
    "anchored-edge-optional": dict(obj=("edge", _od(("detector", "canny"), ("low_threshold", 40),
                                                    ("high_threshold", 120))), nail_diameter=0.5),
    "anchored-edge-typical": dict(obj=("edge", _od(("detector", "canny"), ("low_threshold", 40),
                                                   ("high_threshold", 120), ("black_white_threshold", 100)))),
    "anchored-mesh-typical": dict(obj=("mesh", _od(("method", "adaptive_grid"), ("grid_spacing_mm", 10)))),
    "anchored-mesh-max": dict(obj=("mesh", _od(("method", "delaunay_triangulation"), ("grid_spacing_mm", 100)))),
    "anchored-motif": dict(obj=("motif", _od(("pattern", "hatching"), ("hatching", _hatching(45, 5))))),
}
# The smallest and the largest anchored rules (ADR 0033): the min and max cases of compute.json take them, and the
# results of anchored runs take them too.
ANCHORED_MIN = dict(obj=("mesh", _od(("method", "adaptive_grid"), ("grid_spacing_mm", 1))), max_nails=5,
                    min_distance=EPS, nail_diameter=EPS, seed="0000000000000000")
ANCHORED_MAX = dict(obj=("edge", _od(("detector", "canny"), ("low_threshold", 255), ("high_threshold", 255),
                                     ("black_white_threshold", 255))),
                    max_nails=100000, min_distance=1000, nail_diameter=100, seed="ffffffffffffffff")
# The results of anchored runs (spec 014, ADR 0046): no layout, the nails in results/<rid>/nails.json, and the anchored
# rules in the String snapshot. Each case holds one object of the placement. Together they reach every member of the
# anchored rules of the result schema: the smallest and largest values, each enumeration value, and the optional
# members left out (the black and white threshold of anchored-edge-optional, the objects of the other placements).
RESULT_ANCHORED = OrderedDict([
    ("anchored-typical", {}),
    ("anchored-min", ANCHORED_MIN),
    ("anchored-density-min", ANCHORED_VARIANTS["anchored-density-min"]),
    ("anchored-density-max", ANCHORED_VARIANTS["anchored-density-max"]),
    ("anchored-edge-min", ANCHORED_VARIANTS["anchored-edge-min"]),
    ("anchored-edge-optional", ANCHORED_VARIANTS["anchored-edge-optional"]),
    ("anchored-edge-typical", ANCHORED_VARIANTS["anchored-edge-typical"]),
    ("anchored-max", ANCHORED_MAX),
    ("anchored-mesh-typical", ANCHORED_VARIANTS["anchored-mesh-typical"]),
    ("anchored-mesh-max", ANCHORED_VARIANTS["anchored-mesh-max"]),
    ("anchored-motif", ANCHORED_VARIANTS["anchored-motif"]),
])


def jobs_doc(case):
    """The jobs file of a case. The typical case, the text cases and the smallest and largest cases (the first and the
    last value of each closed token list, the smallest and the largest numbers) come first; the other cases hold the
    fill pattern and the algorithm that the three others do not reach, and the anchored sets with the Strings that take
    them."""
    if case == "empty":
        return _od(("version", 1))
    if case in ANCHORED_VARIANTS:
        return _typical("typical", anchored=ANCHORED_VARIANTS[case], set_key=VARIANT_SET_KEY.get(case, "1"))
    if case == "typical" or case in JOBS_TEXT:
        return _typical(case)
    if case == "min":
        layouts = _od(("0", _od(("min_distance_mm", EPS), ("nail_diameter_mm", EPS), ("outline", False))))
        # image "1" carries the smallest anchored set (ADR 0033): ids start at 1 (ADR 0048, point 4)
        images = _od(("0", _min_image()), ("1", _image_two(ANCHORED_MIN)))
        # the smallest anchored set: set "1" of image "1", which no String takes, so the String of image "0"
        # keeps the fixed nails of layout 0 (a String cannot take both)
        anchored = _od(("1", _anchored_set(1, ANCHORED_MIN)))
        # the smallest mesh spacing (1 mm) and count (5): the smallest values the object takes (ADR 0033)
        path = _path(**dict(PATH_TYPICAL, algorithm="greedy", fill_pattern="none", max_length_m=EPS,
                            error_threshold_pct=0, start_nail=0, line_count=1,
                            string_diameter_mm=EPS, contrast=-100, resolution="standard", engine="cpu",
                            strategy="interleaved", seed=0, compare_strategies=True, frame=0, layout=0, image=0,
                            spools=[0], result_name=u"x"))
        return _jobs(layouts, images, path, placement=PLACEMENT_MIN, next_id=1, key="0", anchored=anchored)
    if case == "max":
        layouts = _od((str(U32), _od(("min_distance_mm", 1000), ("nail_diameter_mm", 100), ("outline", True))))
        # the largest anchored set (ADR 0033): set U32 of image U32, taken by String "2" on support 7 (no layout), beside
        # String "1" on the largest fixed nails
        images = _od(("1", _images()["1"]), (str(U32), _max_image()))
        anchored = _od((str(U32), _anchored_set(U32, ANCHORED_MAX)))
        compute = dict(PATH_TYPICAL, mode="vector", algorithm="metaheuristic", fill_pattern="eulerian_path",
                       metaheuristic=_metaheuristic("simulated_annealing", 1000000), max_length_m=100000,
                       error_threshold_pct=100, start_nail=U32, line_count=100000,
                       string_diameter_mm=100, contrast=100, resolution="low_memory", engine="gpu",
                       strategy="sequential", seed=2147483647, compare_strategies=True, result_name=longest(256))
        path = _path(**dict(compute, frame=U32, layout=U32, image=U32, spools=[0, 1, U32]))
        doc = _jobs(layouts, images, path, placement=PLACEMENT_MAX, next_id=U32 + 1, anchored=anchored)
        doc["strings"]["2"] = _string(_path(**dict(compute, frame=ANCHORED_FRAME, anchored=U32, image=U32,
                                                   spools=[0, 1, U32])), name=u"Anchored", placement=PLACEMENT_MAX)
        return doc
    if case == "triangulation":
        return _jobs(_layouts(), _images(), _path_other(fill_pattern="triangulation", algorithm="greedy"))
    if case == "hatching-min":
        path = _path_other(fill_pattern="hatching", hatching=_hatching(0, 1), algorithm="least_squares",
                           least_squares=_least_squares(0, True))
        return _jobs(_layouts(), _images(), path)
    if case == "hatching-max":
        path = _path_other(fill_pattern="hatching", hatching=_hatching(180, 100), algorithm="metaheuristic",
                           metaheuristic=_metaheuristic("genetic_algorithm", 1))
        return _jobs(_layouts(), _images(), path)
    if case == "polygon-squares":
        path = _path_other(fill_pattern="polygonal_patterns", polygonal_patterns=_polygonal("squares", 1),
                           algorithm="least_squares", least_squares=_least_squares(1000, False))
        return _jobs(_layouts(), _images(), path)
    if case == "polygon-diamonds":
        path = _path_other(fill_pattern="polygonal_patterns", polygonal_patterns=_polygonal("diamonds", 100),
                           algorithm="metaheuristic", metaheuristic=_metaheuristic("genetic_algorithm", 10000))
        return _jobs(_layouts(), _images(), path)
    if case == "polygon-honeycomb":
        path = _path_other(fill_pattern="polygonal_patterns", polygonal_patterns=_polygonal("honeycomb", 10),
                           algorithm="greedy")
        return _jobs(_layouts(), _images(), path)
    if case == "edge-no-threshold":
        # an older file of the anchored edge: black_white_threshold left out (spec 008, Otsu default)
        return _typical("typical", anchored=dict(obj=("edge", _od(("detector", "canny"), ("low_threshold", 40),
                                                                 ("high_threshold", 120)))))
    if case == "path-optional":
        # ADR 0039: string_diameter_mm and contrast are optional compute members, so a file may leave them out;
        # the geometry of an image is optional too (its defaults are 0, false and false)
        doc = _typical("typical")
        for member in ("string_diameter_mm", "contrast"):
            del doc["strings"]["1"]["compute"][member]
        del doc["images"]["1"]["geometry"]
        return doc
    raise MatrixError("no jobs case %s" % case)


def refusal_cases():
    """The compute.json documents the schemas must refuse (ADR 0033): the typical document with one defect. Each one
    names the field the refusal reports; refusal_failures checks that the schema refuses it on that field."""
    doc = jobs_doc("typical")
    doc["layouts"]["1"]["min_distance_mm"] = 0      # greater than 0 (FR-002, ADR 0033)
    return OrderedDict([("min-distance-zero", OrderedDict([
        ("kind", "jobs"), ("field", "layouts.*.min_distance_mm"),
        ("reason", "min_distance_mm 0 is not greater than 0 (ADR 0033, FR-002)"), ("document", doc)]))])


def refusal_failures(cases):
    out = []
    for name, case in cases.items():
        errs = []
        validate(JOBS_SCHEMA, case["document"], "", None, errs)
        if not any(e.startswith(case["field"] + ":") for e in errs):
            out.append("refusal %s: the schema does not refuse %s (errors: %s)" % (name, case["field"], errs))
    return out


# The export settings of the manifest (project-format.md section 3) per manifest case, None: no `export` member.
# `checked` names result cases, which assemble() turns into the identifiers of those the model holds. The text cases leave members out and set the
# printer name, and together with min and max they reach every token and the smallest and largest numbers.
def _export(safety=None, feed=None, transfer=None, template=None, nail_file=None, nail_plan=None):
    """The `export` member. transfer: (profile, results, checked result cases). template: (paper, output, printer,
    margin_mm, overlap_mm). nail_file: (format, feed_rate). nail_plan: the paper."""
    out = OrderedDict()
    if safety is not None:
        out["safety_margin_percent"] = safety
    if feed is not None:
        out["feed_rate"] = feed
    if transfer is not None:
        out["transfer"] = _od(*zip(("profile", "results", "checked"), transfer))
    if template is not None:
        out["template"] = _od(*zip(("paper", "output", "printer", "margin_mm", "overlap_mm"), template))
    if nail_file is not None:
        out["nail_file"] = _od(*zip(("format", "feed_rate"), nail_file))
    if nail_plan is not None:
        out["nail_plan"] = _od(("paper", nail_plan))
    return out


def export_settings(case):
    def template(printer_case):
        return ("A4", "pdf", text_value(printer_case, u"Office printer", 1024), 10, 5)
    if case == "typical":
        return _export(5, 1500, ("full", "selected", ["typical", "absent"]), template(case), ("gcode", 1500), "A4")
    if case == "min":
        return _export(0, EPS, ("light", "all", []), ("A3", "printer", u"", 0, 0), ("csv", EPS), "A3")
    if case == "max":
        return _export(100, 100000, ("full", "selected", ["min", "max", "typical"]),
                       ("A4", "pdf", longest(1024), 50, BIG_MM), ("json", 100000), "A4")
    if case == "text-combining":
        return _export(template=template(case), nail_file=("dxf", 1500))
    if case == "text-emoji":
        return _export(template=template(case), nail_file=("svg", 1500))
    if case == "text-spaces":
        return _export(template=template(case))
    if case == "text-longest":
        return _export(12.5, 250)
    raise MatrixError("no export settings for the manifest case %s" % case)


def manifest_fields(case):
    gen = OrderedDict([("application", u"Loomora"), ("version", u"0.1.0"), ("platform", u"windows"),
                       ("architecture", u"x86_64")])
    ext = OrderedDict([("acme.note", u"kept as it is"), ("acme.count", 3)])
    if case == "min":
        return dict(title=u"", project_id="00000000-0000-4000-8000-000000000000", created_at="1970-01-01T00:00:00Z",
                    modified_at="1970-01-01T00:00:00Z", generator=OrderedDict((k, u"") for k in gen), extensions=None)
    if case == "max":
        return dict(title=longest(1024), project_id="ffffffff-ffff-4fff-bfff-ffffffffffff",
                    created_at="9999-12-31T23:59:59.999999999Z", modified_at="9999-12-31T23:59:59.999999999Z",
                    generator=OrderedDict((k, longest(UNLIMITED_TEXT)) for k in gen), extensions=ext)
    title = u"Living room"
    if case in TEXTS or case == "text-longest":
        title = text_value(case, title, 1024)
        gen = OrderedDict((k, text_value(case, v, UNLIMITED_TEXT)) for k, v in gen.items())
    return dict(title=title, project_id="9b1deb4d-3b7d-4bad-9bdd-2b0d7b3dcb6d", created_at="2026-11-17T09:00:00Z",
                modified_at="2026-11-17T09:30:00.5Z", generator=gen, extensions=ext)


def spec_json(doc):
    return {"compare": "json", "json": doc}


def spec_bytes(data, gen=None, compare="bytes"):
    return {"compare": compare, "data": data, "gen": gen}


def materialize(spec):
    if spec["compare"] == "json":
        return canon(spec["json"])
    return spec["data"]


def anchored_item_name(case):
    """The name of the anchored set items of a case: the text of the case, and one character for the smallest case."""
    return u"x" if case == "min" else text_value(case, u"Anchored", 256)


def anchored_items(jobs, manifest_case, image_ids):
    """The item entries of the anchored sets of compute.json (ADR 0048), as (entry name, document) pairs in the order of
    the sets: images/<image>/anchored/<set>/anchored.json, with the members id, name and image. A set of an image that
    the archive does not hold gets no entry: readable_matrix keeps the identifier 4294967295 in compute.json only."""
    out = []
    for key, rules in (jobs or {}).get("anchored", {}).items():
        image = rules["image"]
        if image in image_ids:
            doc = _od(("id", int(key)), ("name", anchored_item_name(manifest_case)), ("image", image))
            out.append(("images/%d/anchored/%s/anchored.json" % (image, key), doc))
    return out


def assemble(model, manifest_case="typical", jobs=None, light=False, empty=False):
    """Entries of the project (name -> spec) in the order of the format, manifest included."""
    mf = manifest_fields(manifest_case)
    E = OrderedDict()
    E["mimetype"] = spec_bytes(MIMETYPE)
    E["manifest.json"] = None
    spools = [] if empty else [copy.deepcopy(s) for s in model.spools]
    E["spools.json"] = spec_json(OrderedDict([("spools", spools)]))
    frames = [] if empty else sorted(model.frames, key=lambda e: e["id"])
    images = [] if empty else sorted(model.images, key=lambda e: e["id"])
    results = [] if empty else sorted(model.results, key=lambda e: e["id"])
    features = set()
    for fe in frames:
        doc = copy.deepcopy(fe["doc"])
        mesh = doc.get("mesh")
        if light and mesh is not None:
            mesh.pop("construction", None)
            mesh.pop("attached_source", None)
            if "has_uvs" in mesh:
                mesh["has_uvs"] = False
        if mesh is not None:
            features.add("surface_mesh")
        base = "frames/%d/" % fe["id"]
        E[base + "frame.json"] = spec_json(doc)
        if fe["mesh"] is not None:
            E[base + "mesh.bin"] = spec_bytes(fe["mesh_light"] if light else fe["mesh"])
        if fe["mesh_src"] is not None and not light:
            E[base + "mesh-source." + fe["mesh_src"][0]] = spec_bytes(fe["mesh_src"][1])
        for le in sorted(fe["layouts"], key=lambda e: e["id"]):
            lb = base + "layouts/%d/" % le["id"]
            E[lb + "layout.json"] = spec_json(copy.deepcopy(le["doc"]))
            E[lb + "nails.json"] = spec_json(copy.deepcopy(le["nails"]))
    for ie in images:
        doc = copy.deepcopy(ie["doc"])
        base = "images/%d/" % ie["id"]
        if light:
            doc.pop("source", None)
            doc.pop("target", None)
        E[base + "image.json"] = spec_json(doc)
        if ie["source"] and not light:
            E[base + "source." + ie["source"][0]] = spec_bytes(ie["source"][1], ie["source"][2])
        if ie["target"] and not light:
            E[base + "target.png"] = spec_bytes(ie["target"][0], ie["target"][1])
        E[base + "thumb.png"] = spec_bytes(ie["thumb"][0], ie["thumb"][1], "thumbnail")
    for name, doc in anchored_items(None if empty else jobs, manifest_case, set(ie["id"] for ie in images)):
        E[name] = spec_json(doc)
    for re_ in results:
        doc = copy.deepcopy(re_["doc"])
        base = "results/%d/" % re_["id"]
        if light:
            doc.pop("settings", None)
        if doc["levels"]:
            features.add("string_levels")
        if len(doc["images"]) > 1:
            features.add("multi_view_target")
        E[base + "result.json"] = spec_json(doc)
        if re_["nails"] is not None:
            E[base + "nails.json"] = spec_json(copy.deepcopy(re_["nails"]))
        E[base + "sequence.bin"] = spec_bytes(re_["seq"])
        E[base + "thumb.png"] = spec_bytes(re_["thumb"][0], re_["thumb"][1], "thumbnail")
        if re_["settings"] is not None and not light:
            E[base + "settings.json"] = spec_json(copy.deepcopy(re_["settings"]))
    for name, data in model.unknown.items():
        if not light:           # a light export drops the entries this version does not define (spec 002)
            E[name] = spec_bytes(data)
    if jobs is not None and not empty:    # compute.json is kept by a light export too (ADR 0029)
        E["compute.json"] = spec_json(jobs)

    entries = OrderedDict()
    for name, spec in E.items():
        if name not in ("mimetype", "manifest.json"):
            data = materialize(spec)
            entries[name] = OrderedDict([("size", len(data)), ("sha256", sha256(data))])
    layouts = [le for fe in frames for le in fe["layouts"]]

    def nxt(items):
        return (max(e["id"] for e in items) + 1) if items else 1
    man = OrderedDict([
        ("format", OrderedDict([("name", "loomora"), ("major", 1), ("minor", 0)])),
        ("min_reader", "1.0"), ("project_id", mf["project_id"]), ("title", mf["title"]),
        ("created_at", mf["created_at"]), ("modified_at", mf["modified_at"]), ("generator", mf["generator"]),
        ("profile", "light" if light else "full"), ("editable", not light),
        ("counts", OrderedDict([("frames", len(frames)), ("layouts", len(layouts)), ("images", len(images)),
                                ("spools", len(spools)), ("results", len(results))])),
        ("next_id", OrderedDict([("frame", nxt(frames)), ("layout", nxt(layouts)), ("image", nxt(images)),
                                 ("spool", nxt(spools)), ("result", nxt(results))])),
        ("order", OrderedDict([("frames", [e["id"] for e in model.frames] if frames else []),
                               ("layouts", [le["id"] for e in model.frames for le in e["layouts"]] if frames else []),
                               ("images", [e["id"] for e in model.images] if images else []),
                               ("spools", [s["id"] for s in spools]),
                               ("results", [e["id"] for e in model.results] if results else [])])),
        ("required_features", sorted(features)), ("entries", entries)])
    if not empty:           # an empty project has no export settings
        export = export_settings(manifest_case)
        transfer = export.get("transfer")
        if transfer is not None:
            ids = dict((e["case"], e["id"]) for e in results)
            transfer["checked"] = [ids[c] for c in transfer["checked"] if c in ids]
        man["export"] = export
    if mf["extensions"] is not None:
        man["extensions"] = mf["extensions"]
    E["manifest.json"] = spec_json(man)
    ordered = OrderedDict()
    for name in ("mimetype", "manifest.json"):
        ordered[name] = E[name]
    for name, spec in E.items():
        if name not in ordered:
            ordered[name] = spec
    return ordered


VARIANTS = [
    ("text-combining", dict(manifest_case="text-combining", jobs="text-combining")),
    ("text-emoji", dict(manifest_case="text-emoji", jobs="text-emoji")),
    ("text-spaces", dict(manifest_case="text-spaces", jobs="text-spaces")),
    ("text-longest", dict(manifest_case="text-longest", jobs="text-longest")),
    ("min", dict(manifest_case="min", jobs="min")),
    ("max", dict(manifest_case="max", jobs="max")),
    ("jobs-empty", dict(jobs="empty")),
    ("empty", dict(empty=True)),
    ("light", dict(light=True, jobs="typical")),
    ("jobs-triangulation", dict(jobs="triangulation")),
    ("jobs-hatching-min", dict(jobs="hatching-min")),
    ("jobs-hatching-max", dict(jobs="hatching-max")),
    ("jobs-polygon-squares", dict(jobs="polygon-squares")),
    ("jobs-polygon-diamonds", dict(jobs="polygon-diamonds")),
    ("jobs-polygon-honeycomb", dict(jobs="polygon-honeycomb")),
    ("jobs-edge-no-threshold", dict(jobs="edge-no-threshold")),
    ("jobs-path-optional", dict(jobs="path-optional")),
    ("anchored-density-min", dict(jobs="anchored-density-min")),
    ("anchored-density-max", dict(jobs="anchored-density-max")),
    ("anchored-edge-min", dict(jobs="anchored-edge-min")),
    ("anchored-edge-optional", dict(jobs="anchored-edge-optional")),
    ("anchored-edge-typical", dict(jobs="anchored-edge-typical")),
    ("anchored-mesh-typical", dict(jobs="anchored-mesh-typical")),
    ("anchored-mesh-max", dict(jobs="anchored-mesh-max")),
    ("anchored-motif", dict(jobs="anchored-motif")),
]
VARIANT_TEXT = {
    "text-combining": "title, generator, computed name, result name and anchored set name with a combining character",
    "text-emoji": "title, generator, computed name, result name and anchored set name with an emoji outside the BMP",
    "text-spaces": "title, generator, computed name, result name and anchored set name with leading and trailing spaces",
    "text-longest": "title (1024), generator, computed name, result name (256 bytes) and anchored set name at the longest "
                    "length",
    "min": "smallest values of the manifest and of compute.json (the first value of each closed token list, the "
           "smallest anchored set, set 1 of image 1, which no String takes), no extensions member, String 0 with "
           "next_string_id 1",
    "max": "largest values of the manifest and of compute.json (the last value of each closed token list, the largest "
           "anchored set, set U32 of image U32, taken by String 2 on support 7 beside String 1 on the largest layout)",
    "jobs-empty": "compute.json holds only its version",
    "empty": "no frame, image, spool or result: zero counts, next_id 1, no compute.json",
    "light": "light profile: no source or target image, no settings, no mesh source or construction, no UV "
             "section, no unknown extension entry (compute.json is kept, ADR 0029)",
    "jobs-triangulation": "compute.json: triangulation fill pattern and greedy algorithm, on the fixed nails of layout 1",
    "jobs-hatching-min": "compute.json: hatching at its smallest angle and step, least squares at lambda 0 (non-negative), "
                         "on the fixed nails of layout 1",
    "jobs-hatching-max": "compute.json: hatching at its largest angle and step, metaheuristic (genetic algorithm, one "
                         "iteration), on the fixed nails of layout 1",
    "jobs-polygon-squares": "compute.json: polygonal patterns, squares of 1 mm, least squares at lambda 1000, on the fixed "
                            "nails of layout 1",
    "jobs-polygon-diamonds": "compute.json: polygonal patterns, diamonds of 100 mm, metaheuristic (genetic algorithm, "
                             "10000 iterations), on the fixed nails of layout 1",
    "jobs-polygon-honeycomb": "compute.json: polygonal patterns, honeycomb of 10 mm, greedy, on the fixed nails of layout 1",
    "jobs-edge-no-threshold": "compute.json: image 2 with anchored canny edges and black_white_threshold left out (an older "
                              "file, Otsu default), taken by a String whose support has no layouts",
    "anchored-density-min": "compute.json: image 2, a photograph, with anchored density, voronoi halftoning at 0 percent",
    "anchored-density-max": "compute.json: image 2, a photograph, with anchored density, poisson disk sampling at 100 percent",
    "anchored-edge-min": "compute.json: image 2 with anchored sobel edges, thresholds at 0 and at most 50 nails",
    "anchored-edge-optional": "compute.json: image 2 with anchored canny edges and no black and white threshold, in set 2, "
                              "the String's set (the other variants use set 1)",
    "anchored-edge-typical": "compute.json: image 2 with anchored canny edges and the typical thresholds",
    "anchored-mesh-typical": "compute.json: image 2 with an anchored adaptive grid mesh at 10 mm",
    "anchored-mesh-max": "compute.json: image 2 with an anchored delaunay mesh at 100 mm",
    "anchored-motif": "compute.json: image 2 with an anchored motif",
    "jobs-path-optional": "compute.json: string_diameter_mm and contrast of the String's compute and the geometry of image 1 left out (ADR 0039: optional, "
                          "accepted and ignored)",
}


def build_all():
    model = build_model()
    base = assemble(model, "typical", jobs_doc("typical"))
    variants = OrderedDict()
    for name, kw in VARIANTS:
        kw = dict(kw)
        if "jobs" in kw:
            kw["jobs"] = jobs_doc(kw["jobs"])
        var = assemble(model, **kw)
        remove = [n for n in base if n not in var]
        replace = OrderedDict((n, s) for n, s in var.items()
                              if n not in base or s["compare"] != base[n]["compare"]
                              or materialize(s) != materialize(base[n]))
        variants[name] = OrderedDict([("description", VARIANT_TEXT[name]), ("remove", remove), ("replace", replace)])
    return model, base, variants


# ---- coverage over the whole matrix -------------------------------------------------------------------------

_ENTRY_KINDS = [(re.compile(r"^manifest\.json$"), "manifest"), (re.compile(r"^frames/\d+/frame\.json$"), "frame"),
                (re.compile(r"^frames/\d+/layouts/\d+/layout\.json$"), "layout"),
                (re.compile(r"^images/\d+/image\.json$"), "image"),
                (re.compile(r"^images/\d+/anchored/\d+/anchored\.json$"), "anchored"),
                (re.compile(r"^results/\d+/result\.json$"), "result"),
                (re.compile(r"^compute\.json$"), "jobs"), (re.compile(r"^spools\.json$"), "spools"),
                (re.compile(r"^frames/\d+/layouts/\d+/nails\.json$"), "nails"),
                (re.compile(r"^results/\d+/nails\.json$"), "nails")]


def entry_kind(name):
    for rx, kind in _ENTRY_KINDS:
        if rx.match(name):
            return kind
    return None


def collect(nodes, entries_list):
    recs = OrderedDict((k, Rec()) for k in nodes)
    errs = []
    for label, entries in entries_list:
        for name, spec in entries.items():
            kind = entry_kind(name)
            if kind is None or spec["compare"] != "json":
                continue
            doc = spec["json"]
            e = []
            if kind == "spools":
                if sorted(doc) != ["spools"]:
                    e.append("spools.json holds other members than `spools`")
                for item in doc.get("spools", []):
                    validate(nodes["spool"], item, "", recs["spool"], e)
            elif kind == "nails":
                if sorted(doc) != ["nails"]:
                    e.append("nails.json holds other members than `nails`")
                for item in doc.get("nails", []):
                    validate(nodes["nail"], item, "", recs["nail"], e)
            else:
                validate(nodes[kind], doc, "", recs[kind], e)
            errs.extend("%s %s: %s" % (label, name, x) for x in e)
    return recs, errs


def generate(schema_dir):
    """Model, entries, variants and the field list; raises MatrixError when a field has no matrix value."""
    schemas = load_schemas(schema_dir)
    nodes = kind_nodes(schemas)
    problems = []
    for kind, node in nodes.items():
        check_keywords(node, kind, problems)
    if problems:
        raise MatrixError("\n".join(problems))
    model, base, variants = build_all()
    entries_list = [("matrix", base)] + [(n, v["replace"]) for n, v in variants.items()]
    recs, errs = collect(nodes, entries_list)
    if errs:
        raise MatrixError("matrix values the schemas do not allow:\n  " + "\n  ".join(errs[:40]))
    fails = coverage_failures(nodes, recs)
    if fails:
        raise MatrixError("fields without matrix value:\n  " + "\n  ".join(fails))
    fails = refusal_failures(refusal_cases())
    if fails:
        raise MatrixError("refusal cases the schemas accept:\n  " + "\n  ".join(fails))
    fields =[kind + "." + path for kind, node in nodes.items() for path, _s, _r in iter_fields(node)
              if kind + "." + path not in NEVER_SET]
    return model, base, variants, fields


# ---- output file -------------------------------------------------------------------------------------------------

def spec_to_file(spec, name=""):
    data = materialize(spec)
    out = OrderedDict([("compare", spec["compare"]), ("size", len(data)), ("sha256", sha256(data))])
    if spec["compare"] == "json":
        out["json"] = spec["json"]
        if name == "manifest.json":      # the listing of the entries is derived: see "compare" in the rules
            out["json"] = OrderedDict((k, v) for k, v in spec["json"].items() if k != "entries")
    elif spec.get("gen"):
        out["generate"] = spec["gen"]
    else:
        try:
            text = data.decode("ascii")
            if not all(c == "\n" or 32 <= ord(c) < 127 for c in text):
                raise ValueError("binary")
            out["text"] = text
        except ValueError:
            out["base64"] = base64.b64encode(data).decode("ascii")
    return out


def dumps(obj, indent=0, width=118):
    flat = json.dumps(obj, ensure_ascii=True, separators=(", ", ": "))
    if len(flat) + indent <= width or not isinstance(obj, (dict, list)) or not obj:
        return flat
    pad = " " * (indent + 2)
    if isinstance(obj, dict):
        body = [pad + json.dumps(k, ensure_ascii=True) + ": " + dumps(v, indent + 2, width) for k, v in obj.items()]
        return "{\n" + ",\n".join(body) + "\n" + " " * indent + "}"
    return "[\n" + ",\n".join(pad + dumps(v, indent + 2, width) for v in obj) + "\n" + " " * indent + "]"


def build_document(schema_dir):
    model, base, variants, fields = generate(schema_dir)
    mf = manifest_fields("typical")
    rows = OrderedDict()
    rows["frame"] = [OrderedDict([("case", e["case"]), ("id", e["id"]), ("entry", "frames/%d/frame.json" % e["id"])])
                     for e in model.frames]
    rows["layout"] = [OrderedDict([("case", le["case"]), ("id", le["id"]), ("frame", le["doc"]["frame"]),
                                   ("entry", "frames/%d/layouts/%d/layout.json" % (e["id"], le["id"])),
                                   ("nails", "frames/%d/layouts/%d/nails.json" % (e["id"], le["id"]))])
                      for e in model.frames for le in e["layouts"]]
    rows["image"] = [OrderedDict([("case", e["case"]), ("id", e["id"]), ("entry", "images/%d/image.json" % e["id"])])
                     for e in model.images]
    rows["spool"] = [OrderedDict([("case", c), ("id", d["id"])]) for c, d in zip(model.spool_cases, model.spools)]
    rows["result"] = [OrderedDict([("case", e["case"]), ("id", e["id"]), ("entry", "results/%d/result.json" % e["id"])])
                      for e in model.results]
    rows["nail"] = OrderedDict([
        ("2D nails", "in the nails.json of layout `typical`: typical, min, max, absent (no label), text-*, exclusion boundary, interior"),
        ("3D nails", "in the nails.json of layout `3d`: typical, min, max, interior, every 3D field set")])
    doc = OrderedDict()
    doc["version"] = MATRIX_VERSION
    doc["generator"] = "tools/gen_field_matrix.py --write (do not edit by hand)"
    doc["rules"] = OrderedDict([
        ("cases", "typical, min, max, absent (optional fields left out), text-combining, text-emoji, text-spaces, "
                  "text-longest, levels and view-* (fixed nails), plus rows for the enumeration values those do not reach. "
                  "anchored-* results: anchored String, no layout, nails in results/<id>/nails.json"),
        ("exclusive minimum", "the smallest value used is %s" % EPS),
        ("unbounded", "numbers without upper bound: lengths up to %d mm, string length up to %d mm, images up to "
                      "160 x 160 px, meshes up to 162 vertices, sequences up to 256 steps" % (BIG_MM, BIG_LEN)),
        ("text", "free text: maxLength of the schema, %d when it sets none" % UNLIMITED_TEXT),
        ("jobs", "compute.json (ADR 0029): its ranges and closed token lists are defined "
                 "in the generator and are frozen by ADR 0025, ADR 0026 and ADR 0028 (practical maxima: gamma 3, blur 100, "
                 "line_count 100000)"),
        ("compare", "json: field by field; bytes: SHA-256; thumbnail: PNG shape only; manifest `entries` (not stored here): the names of the entries expected, size and SHA-256 against the content stored"),
        ("refusals", "compute.json documents the schemas must refuse: each one names the field the refusal reports"),
        ("exempt", OrderedDict(sorted(EXEMPT_VALUES.items()))),
        ("never set", OrderedDict(sorted(NEVER_SET.items()))),
        ("always written", OrderedDict(sorted(ALWAYS_WRITTEN.items()))),
        ("empty is absent", OrderedDict(sorted(EMPTY_IS_ABSENT.items())))])
    doc["texts"] = OrderedDict(TEXTS)
    doc["project"] = OrderedDict([("title", mf["title"]), ("project_id", mf["project_id"]),
                                  ("created_at", mf["created_at"]), ("modified_at", mf["modified_at"]),
                                  ("profile", "full"), ("editable", True), ("generator", mf["generator"]),
                                  ("extensions", mf["extensions"])])
    doc["rows"] = rows
    doc["fields"] = fields
    doc["entries"], doc["variants"] = files_of(base, variants)
    doc["refusals"] = refusal_cases()
    return doc


def files_of(base, variants):
    """The "entries" and "variants" members of the matrix file for `base` and `variants` (as build_all gives them)."""
    entries = OrderedDict((n, spec_to_file(s, n)) for n, s in base.items())
    out = OrderedDict()
    for name, v in variants.items():
        out[name] = OrderedDict([
            ("description", v["description"]), ("remove", v["remove"]),
            ("replace", OrderedDict((n, spec_to_file(s, n)) for n, s in v["replace"].items()))])
    return entries, out


def render(doc):
    return (dumps(doc) + "\n").encode("utf-8")


# ---- the values of the UI scenario (spec 004, T095, T096) ---------------------------------------------------------

# How the controls of the WinUI 3 application reach each field of the matrix. A rule is (fnmatch pattern of the
# field, class, detail); the first rule that matches wins. The classes are
#   typed        the scenario types the matrix value into the control `detail`, saves, restarts, reopens and reads it back
#   read         the scenario reads the value back through the control `detail` (the field is derived, not typed)
#   derived      the application derives the value (from the image, the shape, the content); expect_file compares it
#   unreachable  no control types it (the reason is the detail); expect_file still checks that the saved file kept it
#   blocked      left out until an owner decision (the reason is the detail)
# The nailing area fields of the Nails page (spec 011, ADR 0044) replace the nail layouts page; the matrix does not type them yet.
LAYOUT_BLOCKED = ("there is no Nail layouts page (spec 011, ADR 0044): the nailing area fields of the Nails page are not typed "
                  "by this matrix yet")
UI_RULES = [
    ("manifest.title", "typed", "project.title-box"),
    ("manifest.profile", "unreachable", "chosen with the Save as options (scenario export-profiles)"),
    ("manifest.editable", "derived", "follows the profile"),
    ("manifest.extensions*", "unreachable", "kept as it is: the application has no control for the extension members"),
    ("manifest.export*", "unreachable", "the export settings: no export page is typed by this matrix, expect_file checks "
                                        "that the saved file kept them"),
    ("manifest.*", "derived", "set by the application when it saves (identifier, dates, generator, counts, order, next_id, entries, format)"),
    ("frame.id", "derived", "allocated by the editor"),
    ("frame.name", "typed", "supports.name-box"),
    ("frame.kind", "unreachable", "fixed when the support is created; the 3D, planned kind is read-only"),
    ("frame.dimensions.width_mm", "typed", "shape.width-number"),
    ("frame.dimensions.height_mm", "typed", "shape.height-number"),
    ("frame.dimensions.depth_mm", "unreachable", "3D, planned: read-only"),
    ("frame.dimensions", "derived", "the two dimensions above"),
    ("frame.background", "unreachable", "no control with an automation id for the background colour of a support"),
    ("frame.outline.type", "typed", "shape.shape-combo"),
    ("frame.outline.params", "typed", "shape.* number boxes (width, height, points, inner radius)"),
    ("frame.outline.polyline*", "derived", "resolved by the backend shape module from the outline"),
    ("frame.outline", "derived", "the outline members above"),
    ("frame.exclusions*", "unreachable", "the nailing area controls take another support and a position, not the type and size of an exclusion"),
    ("frame.surface", "unreachable", "3D, planned: read-only"),
    ("frame.body", "unreachable", "3D, planned: read-only"),
    ("frame.mesh*", "unreachable", "3D, planned: read-only"),
    ("layout.id", "derived", "allocated by the editor"),
    ("layout.name", "blocked", LAYOUT_BLOCKED),
    ("layout.frame", "blocked", LAYOUT_BLOCKED),
    ("layout.nail_count", "blocked", LAYOUT_BLOCKED),
    ("layout.motif*", "blocked", LAYOUT_BLOCKED),
    ("layout.x_mm", "blocked", LAYOUT_BLOCKED),
    ("layout.y_mm", "blocked", LAYOUT_BLOCKED),
    ("nail.*", "unreachable", "the Nails page has no nail table (the nails come from Generate or the table import); "
                              "the 3D fields have no control"),
    ("image.id", "derived", "allocated by the editor"),
    ("image.name", "typed", "images.import-image-button: the name is the file name without its extension"),
    ("image.width_px", "derived", "read from the imported image after its orientation is applied"),
    ("image.height_px", "derived", "read from the imported image after its orientation is applied"),
    ("image.width_cm", "typed", "images.anchored-width-number"),
    ("image.color_mode", "unreachable", "suggested by the backend; the image editor window has no control with an automation id"),
    ("image.shape", "unreachable", "suggested by the backend; the image editor window has no control with an automation id"),
    ("image.source*", "derived", "the imported file, stored as it is (check image-upright)"),
    ("image.target*", "derived", "the upright image the application writes (check image-upright)"),
    ("image.thumbnail*", "derived", "the 256 px thumbnail the application writes (check image-upright)"),
    ("anchored.id", "derived", "allocated by the editor"),
    ("anchored.*", "blocked", "anchored nail sets (ADR 0048): the Images page edits one set per image; no scenario types the sets yet"),
    ("spool.id", "derived", "allocated by the editor"),
    ("spool.name", "typed", "spools.name-box"),
    ("spool.color", "unreachable", "the colour button opens a colour picker: the runner types no colour"),
    ("spool.opacity", "unreachable", "compute.opacity-number (Compute path page, Spools section)"),
    ("spool.material", "unreachable", "no control"),
    ("spool.domain", "unreachable", "no control"),
    ("spool.diameter_mm", "typed", "spools.diameter-number"),
    ("spool.available_length_mm", "typed", "spools.length-number (in metres)"),
    ("result.name", "typed", "the Rename item of the menu of a result row (transfer.result<N>-actions-button)"),
    ("result.id", "derived", "allocated by the editor"),
    ("result.bookmarks*", "unreachable", "the Workshop bookmarks are not typed by this matrix"),
    ("result.*", "unreachable", "produced by Compute path (blocked: T083, T086, T087), not typed"),
    ("jobs.layouts.*.outline", "typed", "supports.fixed-outline-check"),
    ("jobs.strings.*.compute.*", "blocked", "compute.json: the compute members of a String (ADR 0026 and ADR 0028, the Compute path page stores them, T083, T086, T087) are typed by no scenario yet"),
    ("jobs.*", "blocked", "compute.json: no scenario types it yet (its members and closed token lists are frozen by ADR 0025, 0026 and 0028)"),
]

# The case lists of the scenario. A case that no control can type has its reason in the SKIPPED table.
UI_FRAME_CASES = ["typical", "absent", "text-combining", "text-emoji", "text-spaces", "outline-heart",
                  "outline-star"]
UI_FRAME_SKIPPED = OrderedDict([
    ("min", "the name is empty: a list row cannot be selected by an empty name; 0.001 mm is under the minimum the controls take"),
    ("max", "the support is an ellipse of 100000 x 60000 mm and the controls accept 10 to 2000 mm: Save refuses it, even to rename it"),
    ("text-longest", "its name is the same 256 characters as the name of the max support, which a list selection by name always reaches first, and the max support cannot be renamed"),
    ("outline-svg", "free silhouette from an SVG file: the controls pick a file, not the points of the matrix"),
    ("outline-polygon", "free polygon: no control types the points of the matrix"),
    ("3d-*", "3D, planned: listed read-only, no control edits it")])
UI_SPOOL_CASES = ["typical", "absent", "text-combining", "text-emoji", "text-spaces"]
UI_SPOOL_SKIPPED = OrderedDict([
    ("min", "the name is empty: a list row cannot be selected by an empty name"),
    ("max", "the editor shows 2 mm and 10000 m (its largest values) for the 100 mm and 1000000 m of the matrix: Save would change values that results depend on"),
    ("text-longest", "its name is the one of the max spool, which a selection by name reaches first, and the max spool cannot be edited")])
UI_IMAGE_CASES = ["typical", "text-combining", "text-emoji", "text-spaces"]
# The image the Images part imports to check the orientation (tools/gen_ui_scenarios.py --fixtures writes it): a
# 32 x 16 px JPEG with EXIF orientation 6, so 16 x 32 px once upright, like the images of the name variants.
UI_ORIENTATION_FILE = u"images/exif-orientation-6.jpg"
UI_ORIENTATION_NAME = u"exif-orientation-6"
UI_IMAGE_W, UI_IMAGE_H = 16, 32
UI_IMAGE_SKIPPED = OrderedDict([
    ("min", "the name is empty: a file name cannot be empty"),
    ("max", "the name has 256 characters: a file name holds 255"),
    ("absent", "same name as typical: only the optional members of the image differ, which the import does not choose"),
    ("text-longest", "the name has 256 characters: a file name holds 255")])
UI_RESULT_RENAMED = ["typical", "max", "absent", "text-combining", "text-emoji", "text-longest", "levels"]
UI_RESULT_SKIPPED = OrderedDict([
    ("min", "the name is empty: the rename dialog refuses an empty name"),
    ("text-spaces", "the rename dialog trims the name: the leading and trailing spaces of the matrix cannot be typed"),
    ("view-*", "the result is on a 3D, planned support: its menu is disabled")])
UI_RESULT_DELETED = "levels"

# The settings of data-model.md (settings.json of the application data folder, never in a project file): every token
# of every setting, in three rounds so that each value is set, kept across a restart and read back.
UI_SETTINGS = OrderedDict([
    ("theme", OrderedDict([("system", "settings.follow-windows-radio"), ("light", "settings.light-theme-radio"),
                           ("dark", "settings.dark-theme-radio")])),
    ("winding", OrderedDict([("travel", "settings.relative-to-travel-radio"), ("dial", "settings.dial-radio"),
                             ("technical", "settings.technical-cw-or-ccw-radio")])),
    ("pace_beep", "settings.pace-beep-toggle"),
    ("visual_pulse", "settings.visual-pulse-on-each-step-toggle"),
])
UI_SETTINGS_ROUNDS = [
    OrderedDict([("theme", "light"), ("winding", "technical"), ("pace_beep", True), ("visual_pulse", True)]),
    OrderedDict([("theme", "dark"), ("winding", "dial"), ("pace_beep", False), ("visual_pulse", False)]),
    OrderedDict([("theme", "system"), ("winding", "travel"), ("pace_beep", True), ("visual_pulse", False)]),
]
UI_SETTINGS_NOT_TYPED = OrderedDict([
    ("recent", "filled by opening projects (scenario settings), not typed"),
    ("language", "disabled in this version, English only"),
    ("voice", "disabled in this version, always off")])

# What the scenario leaves out until a decision of the owner.
UI_BLOCKED = OrderedDict([
    ("jobs", "every field of compute.json except layouts.*.outline (typed by the Fixed nails check box): the other layouts "
             "members, anchored sets, images and their adjustments, strings and their compute members, network.mode: no scenario types "
             "them yet, so the scenario compares none of them (the members are frozen by ADR 0025, 0026 and 0028)"),
    ("compute-nails", "Compute nails: the pages are not built (T083, T086, T087)"),
    ("compute-path", "Compute path: its parameters are frozen by ADR 0026 and ADR 0028; no scenario types them yet (T083, T086, T087)"),
    ("network", "Network: its only project field is network.mode of compute.json; the remote controls are disabled "
                "(scenario disabled-features)")])


def classify(field):
    for pattern, cls, detail in UI_RULES:
        if fnmatch.fnmatchcase(field, pattern):
            return cls, detail
    return None, None


def build_values(model, fields):
    """The values file of the UI scenario: the matrix values of the fields the controls reach, per kind, and the
    class of every field of the matrix. Raises MatrixError when a field matches no rule."""
    coverage = OrderedDict()
    missing = []
    for field in fields:
        cls, detail = classify(field)
        if cls is None:
            missing.append(field)
            continue
        coverage[field] = OrderedDict([("class", cls), ("detail", detail)])
    if missing:
        raise MatrixError("fields with no UI rule (add one to UI_RULES):\n  " + "\n  ".join(missing))
    out = OrderedDict()
    out["version"] = MATRIX_VERSION
    out["generator"] = "tools/gen_field_matrix.py --write-values (do not edit by hand)"
    out["matrix"] = "core/tests/format/field_matrix.json"
    titles = OrderedDict()
    for case in ["typical", "min", "max", "text-combining", "text-emoji", "text-spaces", "text-longest"]:
        titles[case] = manifest_fields(case)["title"]
    out["project"] = OrderedDict([("title-box", "project.title-box"), ("titles", titles)])

    images = []
    for case in UI_IMAGE_CASES:
        doc = [e for e in model.images if e["case"] == case][0]["doc"]
        # The image file is named after the image: the application names the image after its file. The application keeps
        # the name trimmed (the editor of an image stores its trimmed name, as OK and Back do).
        images.append(OrderedDict([("case", case), ("file", u"images/%s.jpg" % doc["name"]), ("name", doc["name"].strip())]))
    out["images"] = OrderedDict([("list", "images.image-list"), ("images", images), ("skipped", UI_IMAGE_SKIPPED)])
    # What the saved file holds for the images the Images part imports (the case "ui-images" of --check --kind images):
    # the EXIF image first, then one image per name variant, in the order of the import (the order of the
    # identifiers). Every image is 16 x 32 px once its orientation is applied.
    out["images"]["orientation"] = OrderedDict([("file", UI_ORIENTATION_FILE), ("name", UI_ORIENTATION_NAME)])
    expected = [OrderedDict([("name", UI_ORIENTATION_NAME), ("width_px", UI_IMAGE_W), ("height_px", UI_IMAGE_H)])]
    for pic in images:
        expected.append(OrderedDict([("name", pic["name"]), ("width_px", UI_IMAGE_W), ("height_px", UI_IMAGE_H)]))
    out["images"]["expected"] = expected

    frames = []
    for case in UI_FRAME_CASES:
        doc = [e for e in model.frames if e["case"] == case][0]["doc"]
        outline = doc["outline"]
        controls = []
        if outline["type"] == "heart":
            controls = [("shape.shape-combo", "Heart", "frame.outline.type"),
                        ("shape.width-number", doc["dimensions"]["width_mm"], "frame.dimensions.width_mm"),
                        ("shape.height-number", doc["dimensions"]["height_mm"], "frame.dimensions.height_mm")]
        elif outline["type"] == "star":
            params = outline["params"]
            # A star is sized by its shorter side: its one field (shape.diameter-number) sets the width and the height.
            assert params["width_mm"] == params["height_mm"], "the star of the matrix is a square"
            controls = [("shape.shape-combo", "Star", "frame.outline.type"),
                        ("shape.points-number", params["points"], "frame.outline.params"),
                        ("shape.inner-number", params["inner_percent"], "frame.outline.params"),
                        ("shape.diameter-number", params["width_mm"], "frame.dimensions.width_mm, height_mm")]
        elif outline["type"] == "rectangle":
            controls = [("shape.shape-combo", "Rectangle", "frame.outline.type"),
                        ("shape.width-number", doc["dimensions"]["width_mm"], "frame.dimensions.width_mm"),
                        ("shape.height-number", doc["dimensions"]["height_mm"], "frame.dimensions.height_mm")]
        item = OrderedDict([("case", case), ("id", doc["id"]), ("name", doc["name"])])
        # The shape of a support that layouts or results use is only read back: changing it removes results.
        item["shape_typed"] = outline["type"] in ("heart", "star")
        item["controls"] = [OrderedDict([("id", c[0]), ("value", c[1]), ("field", c[2])]) for c in controls]
        frames.append(item)
    out["frames"] = OrderedDict([("list", "supports.support-list"), ("name-box", "supports.name-box"),
                                 ("items", frames), ("skipped", UI_FRAME_SKIPPED)])

    used = set()                               # the spools a result uses: changing their geometry removes results
    for r in model.results:
        for s in r["doc"]["spools"]:
            used.add(s["spool"])
    spools = []
    for case in UI_SPOOL_CASES:
        doc = model.spools[model.spool_cases.index(case)]
        item = OrderedDict([("case", case), ("id", doc["id"]), ("name", doc["name"])])
        item["read_back"] = doc["name"] not in [i["name"] for i in spools]
        if doc["id"] not in used:
            item["diameter_mm"] = doc["diameter_mm"]
        if "available_length_mm" in doc and (doc["id"] not in used or case == "typical"):
            item["length_m"] = num(doc["available_length_mm"] / 1000.0)
        spools.append(item)
    out["spools"] = OrderedDict([("list", "spools.spool-list"), ("name-box", "spools.name-box"),
                                 ("diameter-number", "spools.diameter-number"), ("length-number", "spools.length-number"),
                                 ("items", spools), ("skipped", UI_SPOOL_SKIPPED)])

    results = []
    for case in UI_RESULT_RENAMED:
        doc = [e for e in model.results if e["case"] == case][0]["doc"]
        results.append(OrderedDict([("case", case), ("id", doc["id"]), ("name", doc["name"])]))
    deleted = [e for e in model.results if e["case"] == UI_RESULT_DELETED][0]["doc"]
    rows = []
    for e in model.results:
        rows.append(OrderedDict([("id", e["id"]), ("name", e["doc"]["name"]), ("steps", e["doc"]["steps"]),
                                 ("spools", len(e["doc"]["spools"])), ("three_d", e["case"].startswith("view-"))]))
    out["results"] = OrderedDict([("list", "transfer.results-list"), ("all", [e["id"] for e in model.results]),
                                  ("rows", rows),
                                  ("renamed", results),
                                  ("deleted", OrderedDict([("case", UI_RESULT_DELETED), ("id", deleted["id"]),
                                                           ("name", deleted["name"])])),
                                  ("skipped", UI_RESULT_SKIPPED)])
    out["settings"] = OrderedDict([("rounds", [OrderedDict(r) for r in UI_SETTINGS_ROUNDS]),
                                   ("controls", UI_SETTINGS), ("not-typed", UI_SETTINGS_NOT_TYPED)])
    out["blocked"] = UI_BLOCKED
    out["fields"] = coverage
    return out


def render_values(doc):
    return (json.dumps(doc, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


def values_document(matrix_path):
    """The values document for the field list of the committed matrix file and a freshly built model."""
    with open(matrix_path, "rb") as fh:
        fields = json.loads(fh.read().decode("utf-8"), object_pairs_hook=OrderedDict)["fields"]
    return build_values(build_model(), fields)


def run_values(args):
    try:
        data = render_values(values_document(args.matrix))
    except MatrixError as exc:
        print("FAIL %s" % exc, file=sys.stderr)
        return 1
    except (IOError, OSError) as exc:
        print("error: %s" % exc, file=sys.stderr)
        return 2
    if args.write_values:
        parent = os.path.dirname(args.values)
        if parent and not os.path.isdir(parent):
            os.makedirs(parent)
        with open(args.values, "wb") as fh:
            fh.write(data)
        print("wrote %s (%d bytes)" % (args.values, len(data)))
        return 0
    try:
        with open(args.values, "rb") as fh:
            current = fh.read().replace(b"\r\n", b"\n")
    except (IOError, OSError):
        print("FAIL %s does not exist: run --write-values" % args.values, file=sys.stderr)
        return 1
    if current != data:
        print("FAIL %s is out of date: run python tools/gen_field_matrix.py --write-values" % args.values,
              file=sys.stderr)
        return 1
    doc = json.loads(data.decode("utf-8"), object_pairs_hook=OrderedDict)
    try:
        refused = ui_images_selftest(doc["images"]["expected"])
    except MatrixError as exc:
        print("FAIL %s" % exc, file=sys.stderr)
        return 1
    print("ok   the checker of the case ui-images accepts 1 project and refuses %d kinds of bad one" % refused)
    counts = OrderedDict()
    for entry in doc["fields"].values():
        counts[entry["class"]] = counts.get(entry["class"], 0) + 1
    print("ok   %s is up to date; %d matrix fields classified (%s)"
          % (args.values, len(doc["fields"]), ", ".join("%d %s" % (n, c) for c, n in sorted(counts.items()))))
    return 0


# ---- --check -----------------------------------------------------------------------------------------------------

class Archive(object):
    def __init__(self, path):
        self.zf = zipfile.ZipFile(path)
        self.infos = [i for i in self.zf.infolist() if not i.filename.endswith("/")]
        self.cache = {}

    def names(self):
        return [i.filename for i in self.infos]

    def read(self, name):
        if name not in self.cache:
            self.cache[name] = self.zf.read(name)
        return self.cache[name]


def _same(a, b):
    if isinstance(a, bool) != isinstance(b, bool):
        return False
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return a == b
    return type(a) == type(b) and a == b


def _strip(path):
    return re.sub(r"\[\d+\]", "[]", path)


def _tname(v):
    if isinstance(v, bool):
        return "a boolean"
    return {dict: "an object", list: "an array", type(u""): "a string", type(None): "null"}.get(type(v), "a number")


def _short(v):
    s = json.dumps(v, ensure_ascii=True)
    return s if len(s) <= 60 else s[:57] + "..."


def compare_json(exp, act, path, kind, ctx, fails, ignore, skip=()):
    """Field-by-field comparison. The size of an entry reference (`source.size`) is compared with the size of
    the entry in the archive, not with the expected number."""
    key = kind + "." + _strip(path) if path else kind
    if path and key in ignore:
        return
    if isinstance(exp, dict):
        if not isinstance(act, dict):
            fails.append((key, "expected an object, got %s" % _tname(act)))
            return
        for k, v in exp.items():
            p = path + "." + k if path else k
            fk = kind + "." + _strip(p)
            if k in skip and not path:
                continue
            if k not in act:
                if fk not in ignore:
                    fails.append((kind + "." + p, "missing (expected %s)" % _short(v)))
                continue
            if k == "size" and isinstance(exp.get("entry"), type(u"")) and isinstance(act.get("entry"), type(u"")):
                entry = act["entry"]
                if entry in ctx["names"] and fk not in ignore:
                    held = len(ctx["archive"].read(entry))
                    if not _same(act["size"], held):
                        fails.append((kind + "." + p, "says %s bytes, the entry %s holds %d" % (act["size"], entry, held)))
                continue
            compare_json(v, act[k], p, kind, ctx, fails, ignore)
        for k in act:
            p = path + "." + k if path else k
            if k not in exp and not (k in skip and not path) and kind + "." + _strip(p) not in ignore:
                fails.append((kind + "." + p, "unexpected field (value %s)" % _short(act[k])))
    elif isinstance(exp, list):
        if not isinstance(act, list):
            fails.append((key, "expected an array, got %s" % _tname(act)))
            return
        if len(exp) != len(act):
            fails.append((key, "expected %d items, got %d" % (len(exp), len(act))))
            return
        for k, (e, a) in enumerate(zip(exp, act)):
            compare_json(e, a, "%s[%d]" % (path, k), kind, ctx, fails, ignore)
    elif not _same(exp, act):
        fails.append((key, "expected %s, got %s" % (_short(exp), _short(act))))


def apply_variant(matrix, name):
    if name == "matrix":
        return OrderedDict(matrix["entries"])
    var = matrix["variants"][name]
    entries = OrderedDict((n, s) for n, s in matrix["entries"].items() if n not in var["remove"])
    for n, s in var["replace"].items():
        entries[n] = s
    return entries


def png_dims(data):
    if len(data) >= 24 and data[:8] == b"\x89PNG\r\n\x1a\n" and data[12:16] == b"IHDR":
        return struct.unpack(">II", data[16:24])
    return None


def check_manifest_entries(got, expected, arc, fails, scoped=False):
    """With scoped (--kind), the list of entries is not compared with the matrix (the entries of the other
    kinds are out of the comparison): the size and the hash of each entry that is listed and present are."""
    want = set(n for n in expected if n not in ("mimetype", "manifest.json"))
    have = got.get("entries")
    if not isinstance(have, dict):
        fails.append(("manifest.entries", "missing or not an object"))
        return
    if not scoped:
        for n in sorted(want - set(have)):
            fails.append(("manifest.entries", "does not list %s" % n))
        for n in sorted(set(have) - want):
            fails.append(("manifest.entries", "lists unexpected entry %s" % n))
    for n, info in have.items():
        if n not in arc.names() or not isinstance(info, dict):
            continue
        data = arc.read(n)
        if info.get("size") != len(data):
            fails.append(("manifest.entries.%s.size" % n, "says %s, the entry holds %d bytes" % (info.get("size"), len(data))))
        if info.get("sha256") != sha256(data):
            fails.append(("manifest.entries.%s.sha256" % n, "differs from the content of the entry"))


_READABLE = []


def readable_matrix():
    """The matrix with the identifier 4294967295 of the items (frame, layout, image, spool, result) replaced by
    4294967294, the content of the files --build writes for every variant (see build_files): the reader refuses
    a project holding an item 4294967295, so such a file cannot be a reference that is expected to pass. The nail
    identifiers and the compute.json values keep 4294967295. Regenerated with the generator code (so the binary
    entries, the manifest `next_id` and the entry names follow), as build_files does."""
    if not _READABLE:
        saved = FIXED_IDS["max"]
        FIXED_IDS["max"] = U32 - 1
        try:
            _model, base, variants = build_all()
        finally:
            FIXED_IDS["max"] = saved
        entries, var = files_of(base, variants)
        _READABLE.append(OrderedDict([("entries", entries), ("variants", var)]))
    return _READABLE[0]


SCOPES = ("project", "frames", "layouts", "nails", "images", "spools", "results", "jobs", "extensions")
SCOPE_ALIASES = {"supports": "frames", "support": "frames", "frame": "frames", "layout": "layouts", "nail": "nails",
                 "image": "images", "spool": "spools", "result": "results", "manifest": "project",
                 "extension": "extensions"}
# the manifest members that summarize the other entries: not compared by --kind project
SUMMARY_MEMBERS = ("counts", "next_id", "order", "required_features")


def scope_name(kind):
    """The canonical kind name of --kind, None when it is not one."""
    kind = SCOPE_ALIASES.get(kind, kind)
    return kind if kind in SCOPES else None


def scope_of(name):
    """The kind an archive entry belongs to (see --kind)."""
    if name in ("mimetype", "manifest.json"):
        return "project"
    if name == "spools.json":
        return "spools"
    if name == "compute.json":
        return "jobs"
    if name.startswith("results/"):              # including results/<id>/nails.json of an anchored run
        return "results"
    if name.endswith("/nails.json"):
        return "nails"
    if re.match(r"^frames/\d+/layouts/", name):
        return "layouts"
    if name.startswith("frames/"):
        return "frames"
    if name.startswith("images/"):
        return "images"
    return "extensions"


def result_id_of(name):
    """The result identifier of an entry results/<id>/..., None for any other entry."""
    m = re.match(r"^results/(\d+)/", name)
    return int(m.group(1)) if m else None


def as_written(name, spec):
    """The content the application writes for the entry `name` of the matrix. The matrix leaves the domain of a
    spool out when the case is "absent" (the reader gives the default, exterior); the application writes the member
    for every spool, with that default (owner decision of spec 004), so a saved file is expected to hold it."""
    if name != "spools.json" or spec["compare"] != "json":
        return spec
    doc = copy.deepcopy(spec["json"])
    for spool in doc["spools"]:
        spool.setdefault("domain", "exterior")
    return dict(spec, json=doc)


def check_archive(path, matrix, variant, ignore, scope=None, results=None):
    """List of (where, what) differences between a produced file and the matrix. A file that holds an item of
    identifier 4294967295 (matrix-max-id.loomora) is compared with the matrix as it is, every other file with
    readable_matrix(). With a scope (a canonical kind name of --kind) only the entries of that kind are compared;
    with `results` (a set of identifiers, scope results) only those results are expected and the file may hold no other."""
    try:
        arc = Archive(path)
    except (zipfile.BadZipfile, IOError, OSError) as exc:
        return [(os.path.basename(path), "not a readable ZIP archive: %s" % exc)]
    fails = []
    names = arc.names()
    if any(n.startswith(("frames/%d/" % U32, "images/%d/" % U32, "results/%d/" % U32)) for n in names):
        expected = apply_variant(matrix, variant)         # the matrix as it is: matrix-max-id.loomora
    else:
        expected = apply_variant(readable_matrix(), variant)
    if scope is not None:
        expected = OrderedDict((n, s) for n, s in expected.items() if scope_of(n) == scope)
        names = [n for n in names if scope_of(n) == scope]
        if results is not None:
            expected = OrderedDict((n, s) for n, s in expected.items() if result_id_of(n) in results)
    if scope in (None, "project"):
        if not names or names[0] != "mimetype":
            fails.append(("mimetype", "is not the first entry"))
        elif arc.infos[0].compress_type != zipfile.ZIP_STORED:
            fails.append(("mimetype", "is compressed"))
    for n in expected:
        if n not in names:
            fails.append((n, "missing entry"))
    for n in names:
        if n not in expected:
            fails.append((n, "unexpected entry"))
    ctx = {"archive": arc, "names": set(names)}
    for name, spec in expected.items():
        if name not in names:
            continue
        spec = as_written(name, spec)
        data = arc.read(name)
        mode = spec["compare"]
        local = []
        if mode == "json":
            try:
                got = json.loads(data.decode("utf-8"))
            except (ValueError, UnicodeDecodeError) as exc:
                fails.append((name, "not valid UTF-8 JSON: %s" % exc))
                continue
            kind = entry_kind(name) or ("settings" if name.endswith("/settings.json") else "entry")
            skip = ()
            if name == "manifest.json":
                skip = ("entries",) + (SUMMARY_MEMBERS if scope == "project" else ())
            compare_json(spec["json"], got, "", kind, ctx, local, ignore, skip)
            if name == "manifest.json" and isinstance(got, dict):
                check_manifest_entries(got, expected, arc, local, scope is not None)
        elif mode == "thumbnail":
            dims = png_dims(data)
            if dims is None:
                local.append((name, "is not a PNG file"))
            elif max(dims) > THUMB_MAX_SIDE or len(data) > THUMB_MAX_BYTES:
                local.append((name, "thumbnail is %dx%d px, %d bytes (limit %d px, %d bytes)"
                              % (dims[0], dims[1], len(data), THUMB_MAX_SIDE, THUMB_MAX_BYTES)))
        elif sha256(data) != spec["sha256"]:
            local.append((name, "content differs (sha256 %s, expected %s; %d bytes, expected %d)"
                          % (sha256(data)[:12], spec["sha256"][:12], len(data), spec["size"])))
        for where, what in local:
            fails.append((where if where == name else "%s: %s" % (name, where), what))
    return fails


# The cases of --check that are not a variant of the matrix: what a UI scenario expects of the file it saved, built
# from the values file (build_values) because the images it imports are not the images of the matrix (each image of
# the matrix has its own size and mode). "ui-images" goes with --kind images.
UI_CASES = ("ui-images",)


def ui_images_problems(data, expected, label="the project"):
    """The differences between the images/<id>/image.json entries of a project (bytes) and the expected images, a
    list of (where, what) that name the field (`image.name`, `image.width_px`, `image.height_px`) the way check_archive
    names the fields of the matrix. `expected` is a list of {name, width_px, height_px} in the order of the import,
    which is the order of the identifiers. Only these three fields are compared: the others (colour mode, shape,
    source, target, thumbnail) are the application's own, checked by the checks image-upright and validate."""
    try:
        arc = Archive(io.BytesIO(data))
    except (zipfile.BadZipfile, IOError, OSError) as exc:
        return [(label, "not a readable ZIP archive: %s" % exc)]
    entries = sorted((int(m.group(1)), n) for n in arc.names()
                     for m in [re.match(r"^images/(\d+)/image\.json$", n)] if m)
    if len(entries) != len(expected):
        return [("image", "expected %d images, got %d" % (len(expected), len(entries)))]
    fails = []
    for (_, entry), want in zip(entries, expected):
        try:
            got = json.loads(arc.read(entry).decode("utf-8"))
        except (ValueError, UnicodeDecodeError) as exc:
            fails.append((entry, "not valid UTF-8 JSON: %s" % exc))
            continue
        for field in ("name", "width_px", "height_px"):
            if not isinstance(got, dict) or field not in got:
                fails.append(("%s: image.%s" % (entry, field), "missing (expected %s)" % _short(want[field])))
            elif not _same(want[field], got[field]):
                fails.append(("%s: image.%s" % (entry, field),
                              "expected %s, got %s" % (_short(want[field]), _short(got[field]))))
    return fails


def ui_images_expected(values_path):
    with open(values_path, "rb") as fh:
        return json.loads(fh.read().decode("utf-8"))["images"]["expected"]


def ui_images_selftest(expected):
    """The checker of the case ui-images accepts a project that holds the expected fields and names the field
    (name, width_px or height_px) of a project that lost it, missing or changed; returns the number of bad projects."""
    def project(images):
        out = io.BytesIO()
        with zipfile.ZipFile(out, "w") as zf:
            for i, meta in enumerate(images):
                zf.writestr("images/%d/image.json" % (i + 1), json.dumps(meta))
        return out.getvalue()

    def good():
        return [dict((k, e[k]) for k in ("name", "width_px", "height_px")) for e in expected]

    if ui_images_problems(project(good()), expected):
        raise MatrixError("the checker of the case ui-images refuses a project that holds the expected images")
    bad = 0
    for field in ("name", "width_px", "height_px"):
        missing = good()
        del missing[-1][field]
        other = good()
        other[0][field] = u"other" if field == "name" else 1
        for how, images in (("missing", missing), ("changed", other)):
            bad += 1
            if not any(w.endswith("image.%s" % field) for w, _ in ui_images_problems(project(images), expected)):
                raise MatrixError("the checker of the case ui-images does not name image.%s for a %s member" % (field, how))
    bad += 1
    if not ui_images_problems(project(good()[:-1]), expected):
        raise MatrixError("the checker of the case ui-images accepts a project that lost an image")
    return bad


def run_check_ui_images(args, files):
    try:
        expected = ui_images_expected(args.values)
    except (IOError, OSError, ValueError, KeyError) as exc:
        print("error: cannot read the images of the values file %s: %s" % (args.values, exc), file=sys.stderr)
        return 2
    status = 0
    for path in files:
        try:
            with open(path, "rb") as fh:
                fails = ui_images_problems(fh.read(), expected, os.path.basename(path))
        except (IOError, OSError) as exc:
            fails = [(os.path.basename(path), "cannot be read: %s" % exc)]
        if fails:
            status = 1
            print("FAIL %s (case %s, kind images): %d difference(s)" % (path, args.variant, len(fails)))
            for where, what in fails[:50]:
                print("  %s: %s" % (where, what))
        else:
            print("ok   %s (case %s, kind images, %d images)" % (path, args.variant, len(expected)))
    return status


def run_check(args):
    try:
        with open(args.matrix, "rb") as fh:
            matrix = json.loads(fh.read().decode("utf-8"))
    except (IOError, OSError, ValueError) as exc:
        print("error: cannot read the matrix %s: %s" % (args.matrix, exc), file=sys.stderr)
        return 2
    if args.variant != "matrix" and args.variant not in UI_CASES and args.variant not in matrix.get("variants", {}):
        print("error: unknown variant %r (see --list-variants)" % args.variant, file=sys.stderr)
        return 2
    scope = None
    if args.kind is not None:
        scope = scope_name(args.kind)
        if scope is None:
            print("error: unknown kind %r (one of: %s)" % (args.kind, ", ".join(SCOPES)), file=sys.stderr)
            return 2
    if args.variant in UI_CASES and scope != "images":
        print("error: the case %s goes with --kind images" % args.variant, file=sys.stderr)
        return 2
    results = None
    if args.results is not None:
        if scope != "results":
            print("error: --results goes with --kind results", file=sys.stderr)
            return 2
        try:
            results = set(int(t) for t in args.results.split(","))
        except ValueError:
            print("error: --results takes result identifiers separated by commas, got %r" % args.results, file=sys.stderr)
            return 2
        known = set()
        for source in (matrix, readable_matrix()):
            known.update(result_id_of(n) for n in apply_variant(source, args.variant))
        unknown = sorted(results - known)
        if unknown:
            print("error: not a result of the matrix: %s (known: %s)"
                  % (", ".join(str(i) for i in unknown), ", ".join(str(i) for i in sorted(i for i in known if i is not None))),
                  file=sys.stderr)
            return 2
    target = args.check
    if os.path.isdir(target):
        files = sorted(os.path.join(target, f) for f in os.listdir(target) if f.endswith(".loomora"))
        if not files:
            print("error: no .loomora file in %s" % target, file=sys.stderr)
            return 2
    elif os.path.isfile(target):
        files = [target]
    else:
        print("error: %s is not a file or a folder" % target, file=sys.stderr)
        return 2
    if args.variant in UI_CASES:
        return run_check_ui_images(args, files)
    ignore = set(args.ignore or [])
    status = 0
    for path in files:
        fails = check_archive(path, matrix, args.variant, ignore, scope, results)
        if fails:
            status = 1
            print("FAIL %s (variant %s%s): %d difference(s)"
                  % (path, args.variant, ", kind " + scope if scope else "", len(fails)))
            for where, what in fails[:50]:
                print("  %s: %s" % (where, what))
            if len(fails) > 50:
                print("  ... and %d more" % (len(fails) - 50))
        else:
            print("ok   %s (variant %s%s)" % (path, args.variant, ", kind " + scope if scope else ""))
    return status


# ---- main --------------------------------------------------------------------------------------------------------

def write_loomora(path, entries, compresslevel=None):
    """Writes one project (name -> spec, as assemble() returns it) with zipfile only: the mimetype first and
    stored, the other entries deflated at `compresslevel` (None: the zlib default), fixed timestamps, so the same
    matrix gives the same bytes."""
    with zipfile.ZipFile(path, "w") as zf:
        for name, spec in entries.items():
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            info.compress_type = zipfile.ZIP_STORED if name == "mimetype" else zipfile.ZIP_DEFLATED
            zf.writestr(info, materialize(spec), compresslevel=compresslevel)


def build_files(directory):
    """<variant>.loomora (matrix.loomora and one per variant) and matrix-max-id.loomora, whole projects (the matrix
    file itself holds the differences only). Needs no schema.

    The reader rejects next_id 4294967296 (it reads a manifest `next_id` as a u32, the schema allows up to
    4294967296), which a project holding an item of identifier 4294967295 needs: so every <variant>.loomora uses
    4294967294 for the matrix identifier 4294967295 (and next_id 4294967295, the "no identifier left" value), and
    matrix-max-id.loomora is the base matrix as it is, with 4294967295 (the test field_matrix.id_max).

    The deflate level is 0, which the writer of the application never uses: a save that compresses an unchanged entry
    again, in place of copying its bytes, gives other bytes whatever the zlib of this Python."""
    if not os.path.isdir(directory):
        os.makedirs(directory)
    written = []
    jobs = jobs_doc("typical")
    cases = [("matrix", dict(manifest_case="typical", jobs=jobs))]
    for name, kw in VARIANTS:
        kw = dict(kw)
        if "jobs" in kw:
            kw["jobs"] = jobs_doc(kw["jobs"])
        cases.append((name, kw))
    saved = FIXED_IDS["max"]
    try:
        for max_id, only_matrix, suffix in ((U32 - 1, False, ""), (U32, True, "-max-id")):
            FIXED_IDS["max"] = max_id
            model = build_model()
            for name, kw in cases:
                if only_matrix and name != "matrix":
                    continue
                path = os.path.join(directory, name + suffix + ".loomora")
                write_loomora(path, assemble(model, **kw), compresslevel=0)
                written.append(path)
    finally:
        FIXED_IDS["max"] = saved
    return written


def parse_args(argv=None):
    p = argparse.ArgumentParser(
        prog="gen_field_matrix.py",
        description="Generate and check the field matrix of the .loomora format (spec 004, T009).",
        epilog="Exit status: 0 ok, 1 a check failed, 2 usage error or schema directory not found.")
    p.add_argument("--write", action="store_true", help="generate the matrix file from the schemas")
    p.add_argument("--check-schemas", dest="check_schemas", action="store_true",
                   help="fail when a schema field has no matrix value or the matrix file is out of date")
    p.add_argument("--check", metavar="FILE_OR_DIR",
                   help="compare a produced .loomora (or every .loomora of a folder) with the matrix")
    p.add_argument("--write-values", dest="write_values", action="store_true",
                   help="generate the values file of the UI scenario roundtrip-matrix")
    p.add_argument("--check-values", dest="check_values", action="store_true",
                   help="fail when the values file is out of date or a matrix field matches no UI rule")
    p.add_argument("--values", default=DEFAULT_VALUES, help="the values file (default: tests/ui/matrix-values.json)")
    p.add_argument("--list-variants", dest="list_variants", action="store_true", help="print the variant names")
    p.add_argument("--build", metavar="DIR", help="write matrix.loomora and one <variant>.loomora per variant into DIR")
    p.add_argument("--variant", default="matrix", help="variant to compare with (--check), default: matrix")
    p.add_argument("--kind", metavar="KIND",
                   help="compare only the entries of this kind (--check): %s" % ", ".join(SCOPES))
    p.add_argument("--results", metavar="ID[,ID...]",
                   help="with --kind results: compare only these results, the file may hold no other (--check)")
    p.add_argument("--ignore", action="append", metavar="KIND.FIELD", help="field not compared (--check), repeatable")
    p.add_argument("--schemas", default=DEFAULT_SCHEMAS,
                   help="folder of the spec 002 schemas (default: the docs submodule)")
    p.add_argument("--matrix", default=DEFAULT_MATRIX,
                   help="the matrix file (default: core/tests/format/field_matrix.json)")
    return p.parse_args(argv)


def main(argv=None):
    try:
        args = parse_args(argv)
    except SystemExit as exc:
        return 0 if exc.code in (0, None) else 2
    if sum([bool(args.write), bool(args.check_schemas), bool(args.check), bool(args.list_variants),
            bool(args.build), bool(args.write_values), bool(args.check_values)]) != 1:
        print("error: give exactly one of --write, --check-schemas, --check, --list-variants, --build, "
              "--write-values, --check-values (see --help)",
              file=sys.stderr)
        return 2
    if args.list_variants:
        print("matrix")
        for name, _kw in VARIANTS:
            print(name)
        return 0
    if args.build:
        for path in build_files(args.build):
            print("wrote %s" % path)
        return 0
    if args.check:
        return run_check(args)
    if args.write_values or args.check_values:
        return run_values(args)
    try:
        doc = build_document(args.schemas)
    except SchemaError as exc:
        print("error: %s" % exc, file=sys.stderr)
        return 2
    except MatrixError as exc:
        print("FAIL %s" % exc, file=sys.stderr)
        return 1
    data = render(doc)
    if args.write:
        parent = os.path.dirname(args.matrix)
        if parent and not os.path.isdir(parent):
            os.makedirs(parent)
        with open(args.matrix, "wb") as fh:
            fh.write(data)
        print("wrote %s (%d bytes, %d fields, %d entries, %d variants)"
              % (args.matrix, len(data), len(doc["fields"]), len(doc["entries"]), len(doc["variants"])))
        return 0
    try:
        with open(args.matrix, "rb") as fh:
            current = fh.read().replace(b"\r\n", b"\n")
    except (IOError, OSError):
        print("FAIL %s does not exist: run --write" % args.matrix, file=sys.stderr)
        return 1
    if current != data:
        print("FAIL %s is out of date: run python tools/gen_field_matrix.py --write" % args.matrix, file=sys.stderr)
        return 1
    print("ok   every schema field has a matrix value (%d fields); %s is up to date" % (len(doc["fields"]), args.matrix))
    return 0


if __name__ == "__main__":
    sys.exit(main())
