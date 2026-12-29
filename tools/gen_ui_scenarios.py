#!/usr/bin/env python
"""Generator of the open scenarios of tests/ui/scenarios/ and of the fixtures they open (spec 004, T035).

Usage:
  python tools/gen_ui_scenarios.py                       write open-valid.json and open-invalid.json
  python tools/gen_ui_scenarios.py --check               fail when a committed scenario differs from the
                                                         generated one, when a scenario names a fixture
                                                         that the corpus or refgen no longer produces, or
                                                         when the committed copy of composition/heart.loomora
                                                         differs from its source
  python tools/gen_ui_scenarios.py --fixtures [DIR] [--refgen EXE] [--path-fixture EXE]
                                                         write the fixtures into DIR (default
                                                         tests/ui/fixtures, git ignores them except the committed
                                                         composition/heart.loomora, not written here): corpus/ (the
                                                         files of tools/gen_invalid_corpus.py that a scenario
                                                         opens), errors/ (a locked and a read-only copy of
                                                         the basic reference),
                                                         matrix/ (the field matrix
                                                         project and its variants, written by
                                                         tools/gen_field_matrix.py --build: the source of
                                                         export-profiles) and, with --refgen, refgen/
                                                         (the outputs of the host program loomora_refgen) and images/ (a small JPEG with
                         EXIF orientation 6, generated here: see image_jpeg), and workshop/ (long-result.loomora,
                         see long_result_bytes), and large/ and usual/ (the performance projects of
                         tools/gen_large_project.py: large-project.json, usual-project-timing.json), and nails/
                         (nails-project.loomora, see nails_project_bytes; refgen/basic.loomora gets the
                         String Test, see add_basic_string), path/ (path-unsaved.loomora, see
                         path_unsaved_bytes, path-gpu-refused.loomora, see path_project_bytes, solid-vector.loomora, see vector_project_bytes), and with --path-fixture, the
                         path-reference.loomora of spec 006, with the String Test (the outputs of the host
                         program loomora_path_fixture, which also writes path-reference-small.loomora: not used by a
                         scenario)
  python tools/gen_ui_scenarios.py --refgen-dir DIR      check the expected content built into this tool
                                                         against the real outputs of loomora_refgen in DIR
  python tools/gen_ui_scenarios.py --check-image-fields FILE --images JSON
                                                         compare the image.name, image.width_px and
                                                         image.height_px of the saved project FILE with the
                                                         expected images (the expect_file check "image-fields")
  python tools/gen_ui_scenarios.py --check-no-settings FILE  check that no application setting is written into the saved project
  python tools/gen_ui_scenarios.py --check-upright FILE  check the image that the Images part of roundtrip-matrix
                                                         imported (images/exif-orientation-6.jpg) in a saved
                                                         project FILE: stored upright, no metadata anywhere
                                                         (the expect_file check "image-upright")

The scenario list follows the corpus: every `valid-*` and `warning-*` file of tools/gen_invalid_corpus.py
is opened by open-valid, every `invalid-*` and `hostile-*` file is refused by open-invalid with the code
the corpus index expects (`code`), and the reference projects are the ones named in the header comment of
core/tests/refgen.cpp. A corpus file of a kind this tool does not know, or an invalid file without an
expected code, makes the tool fail instead of being skipped silently. The `large-*` and `truncate-*` files
are not opened by the UI scenarios (thresholds and cut files belong to the core tests).

The expected content of a corpus file is read back from the file itself with the standard library
(manifest, JSON entries), independently of the backend; the one of a refgen reference is the table
REFGEN below, which `--refgen-dir` checks against the real files.

The image of the Images part (T051) is a 32 x 16 px grayscale JPEG, white on its left half and black on its
right half, whose EXIF orientation is 6 (rotate 90 degrees clockwise to display): shown upright it is 16 px wide
and 32 px high, white on top and black below. It also carries a camera make, a software name and a GPS latitude,
the metadata that must never reach a project file (FR-010). The JPEG is written here with the standard library
(a baseline encoder for flat 8 x 8 blocks) and checked by --check (structure, EXIF, decoded blocks), so that no
binary is committed. --check-upright is the independent checker of the saved project: standard library only.

The Support, Images and String scenarios (spec 014, NAILS_SCENARIOS), the String Run, Parameters and Data scenarios (string-*.json, spec 014, STRING_SCENARIOS and STRING_ENGINE_SCENARIOS) and the Positioning scenarios (positioning-*.json, spec 013, POSITIONING_SCENARIOS) are written by the same command, and so are the Supports, Images and Spools scenarios and the accessibility names of the window (PAGE_SCENARIOS). engine_time_text is the
reference of the time rule of the engine line (seconds with one decimal below one minute, else minutes and seconds, spec 009):
the page must give the same text, and check_engine_time (run by --check) tests the rule on its edge values.

Standard library only. Nothing generated is committed except the scenario files.
Exit status: 0 on success, 1 on a failed check, 2 on a usage error.
"""
import argparse
import io
import hashlib
import json
import math
import os
import re
import stat
import struct
import subprocess
import sys
import zipfile
import zlib
from collections import OrderedDict, namedtuple

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SCENARIOS = os.path.join(ROOT, "tests", "ui", "scenarios")
FIXTURES = os.path.join(ROOT, "tests", "ui", "fixtures")
REFGEN_CPP = os.path.join(ROOT, "core", "tests", "refgen.cpp")
if HERE not in sys.path:
    sys.path.insert(0, HERE)

OPEN_MS = 10000
SPOOL_ROWS_MS = 10000  # the spool rows load late (dependents step 350): every spool expectation waits this long
CURRENT = "corpus/valid-basic.loomora"  # the project that is open while a bad file is refused
CURRENT_TITLE = "Reference"

# The fixtures of errors/ (open-errors.json): both are the basic reference; the
# first is locked by the scenario, the second gets the read-only attribute at generation time.
ERROR_FIXTURES = ("errors/locked.loomora", "errors/readonly.loomora")

# The fixtures of matrix/ (export-profiles.json): the files of tools/gen_field_matrix.py --build.
MATRIX_FIXTURES = ("matrix/matrix.loomora", "matrix/light.loomora")

# The fixtures of images/ (roundtrip-matrix.json, Images part): written by image_jpeg().
IMAGE_FIXTURES = ("images/exif-orientation-6.jpg",)
# The WebP image of the fallbacks scenario (fallbacks.json): the bytes WEBP_1X1 of tools/gen_field_matrix.py, as they are.
WEBP_FIXTURES = ("images/webp-1x1.webp",)
# One more copy of that image per name variant of the matrix: the application names an image after its file
# (tests/ui/matrix-values.json, images.images).
VALUES_FILE = os.path.join(ROOT, "tests", "ui", "matrix-values.json")


def image_fixture_names():
    with open(VALUES_FILE, encoding="utf-8") as f:
        values = json.load(f)
    return IMAGE_FIXTURES + tuple(p["file"] for p in values["images"]["images"])

# The fixtures of workshop/ (workshop-progress.json): written by long_result_bytes(), checked by check_workshop().
WORKSHOP_FIXTURES = ("workshop/long-result.loomora",)
LONG_RESULT = "Long result"
LONG_STEPS = 1210                    # the scenario goes to step 1,204: a few steps beyond 1,200

# The fixture of nails/ (the Support, Images and String scenarios, spec 014): written by nails_project_bytes(), checked by
# check_nails_project().
NAILS_FIXTURES = ("nails/nails-project.loomora",)
NAILS_PATH = NAILS_FIXTURES[0]
NAILS_TITLE = "Nails project"
NAILS_SUPPORT_A = "Square 50"           # frame 1: a 2D square of NAILS_SUPPORT_MM, with the two stored nailing areas
NAILS_SUPPORT_B = "Circle 200"          # frame 2: a 2D circle of CIRCLE_DIAMETER_MM, with no stored nailing area
NAILS_SUPPORT_MM = 50
NAILS_NAILING_AREA_RECT = "Nailing area 1"              # layout 1 of frame 1: the four corners of a 20 x 10 mm rectangle, used by 1 String
NAILS_NAILING_AREA_CIRCLE = "Nailing area 2"            # layout 2 of frame 1: NAILS_CIRCLE_NAILS nails on a circle, used by 1 String
NAILS_RECT_NAILS_MM = ((-10, -5), (10, -5), (10, 5), (-10, 5))
NAILS_CIRCLE_NAILS = 6
NAILS_CIRCLE_RADIUS_MM = 12
NAILS_MIN_DISTANCE_MM = 5               # the layout settings of compute.json, the same for both nailing areas
NAILS_NAIL_DIAMETER_MM = 2
NAILS_RECT_AREA_MM = (20 + 2 * NAILS_NAIL_DIAMETER_MM, 10 + 2 * NAILS_NAIL_DIAMETER_MM)  # Nailing area 1: nails' extent plus a margin
NAILS_CIRCLE_AREA_MM = 2 * NAILS_CIRCLE_RADIUS_MM + 2 * NAILS_NAIL_DIAMETER_MM            # Nailing area 2: the circle plus a margin
NAILS_IMAGE = "Portrait"              # image 1: a photograph
NAILS_SOLID = "Shapes"                  # image 2: solid shapes
NAILS_IMAGE_PX = 32                   # both images are squares of this size: a grey gradient, and a black centred square (Shapes)
NAILS_IMAGE_TYPES = {1: "photograph", 2: "solid_shapes"}
# The Strings of compute.json, as (name, frame, layout, image): layout None when the support has no fixed nail set, and
# the String then takes the anchored set NAILS_ANCHORED_SET of its image (string_nail_source).
NAILS_STRINGS = (("Portrait rectangle", 1, 1, 1), ("Portrait circle", 1, 2, 1), ("Shapes on circle", 2, None, 2))
# The anchored set of the solid-shapes image 2: its id, and its rules (contracts/compute-json.md, section 1; ADR 0048).
NAILS_ANCHORED_SET = 1
NAILS_ANCHORED = OrderedDict([("placement", "edge"), ("max_nails", 300), ("seed", "0123456789abcdef"),
                              ("min_distance_mm", 5), ("nail_diameter_mm", 2),
                              ("edge", OrderedDict([("detector", "canny"), ("low_threshold", 50), ("high_threshold", 150)]))])
# The one spool of the nails project, chosen by every String.
NAILS_SPOOL = OrderedDict([("id", 1), ("name", "Spool 1"), ("color", "#336699"), ("opacity", 0.5), ("diameter_mm", 0.3),
                           ("available_length_mm", 200000)])
NAILS_SOLID_ENTRY = "Shapes, Solid shapes"

# The support Circle 200 of the path projects (PATH_SUPPORT) and of the nails project: a circle of this diameter.
CIRCLE_DIAMETER_MM = 400               # radius 200 mm: 1256.6 mm long, room for the 200 nails at 5 mm

# The String of refgen/basic.loomora, used by the scenarios that open that reference.
# loomora_refgen writes no String, so add_basic_string adds compute.json with it: complete,
# on the support 1 (Square 50), the layout 1 (Circle 200) and the image 1 (Portrait) of the project.
BASIC_STRING = "Test"
REFGEN_BASIC = "refgen/basic.loomora"
# The image type of the Portrait, saved with the String (images.1.adjustments.type, as the application saves it at
# import): a photograph, which the Images page shows before the size (ImagesPage.Summary, TypeText).
BASIC_IMAGE_TYPE = "photograph"
BASIC_IMAGE_TEXT = "Photograph"


# The fixture of string-run-save-stop.json (spec 006 T045): written by the host program loomora_path_fixture, given with
# --path-fixture (built by CMake on the host: core/tests/path/fixtures/loomora_path_fixture.cpp), and known here so
# that a scenario that lists it passes --check.
PATH_FIXTURES = ("path-reference.loomora",)

# The fixture of string-run-unsaved.json (String tab): written by path_unsaved_bytes() into path/, checked by
# check_path_unsaved(). Its compute.json holds the image type only (ADR 0025), no String: the run must read what the editor holds.
PATH_UNSAVED_FIXTURES = ("path/path-unsaved.loomora",)
PATH_UNSAVED_TITLE = "Path unsaved"

# The fixture of save-warnings-notice.json: written by warned_spools_bytes() into save/, checked by check_warned_spools().
# The basic reference with SPOOLS_OVER_THRESHOLD spools: the format warns above 1,000 items per kind (requirements
# specification, mandatory validation on import), on opening and on saving, so that Save as carries one warning.
WARNED_SPOOLS_FIXTURES = ("save/spools-over-threshold.loomora",)
WARN_ITEMS_PER_KIND = 1000
SPOOLS_OVER_THRESHOLD = WARN_ITEMS_PER_KIND + 1

# The String of the path projects that the scenarios open (path_project_bytes, path_compute): the one the fixtures hold.
PATH_STRING = "Test"
# The engine scenarios of spec 009, on the String tab (string-engine-*.json). The first three open ENGINE_FIXTURE (the
# project of path-reference, with the String PATH_STRING). The fourth opens ENGINE_REFUSED_FIXTURE, a project the GPU
# refuses on every adapter: written by path_project_bytes(ENGINE_REFUSED_SPEC), checked by check_engine_refused().
ENGINE_FIXTURE = PATH_FIXTURES[0]
ENGINE_REFUSED_FIXTURE = "path/path-gpu-refused.loomora"
ENGINE_FIXTURES = (ENGINE_REFUSED_FIXTURE,)
# The fixture of string-run-vector.json: a solid-shapes image, the String PATH_STRING and one spool (vector_project_bytes).
VECTOR_FIXTURES = ("path/solid-vector.loomora",)
# Edge values of the time rule of the engine line (spec 009): elapsed_ms, then the text the rule gives.
ENGINE_TIME_CASES = ((0, "0.0 s"), (59940, "59.9 s"), (59999, "59.9 s"), (60000, "1 min 0 s"),
                     (61500, "1 min 1 s"), (3600000, "60 min 0 s"))
PATH_SUPPORT = "Circle 200"            # the support the scenario selects: the circle of CIRCLE_DIAMETER_MM
PATH_LAYOUT = "Ring"                   # the layout the scenario selects: RING_NAILS nails on a ring, numbered from 1
RING_NAILS = 16
RING_RADIUS_MM = 150                   # inside the support (radius 200 mm)
RING_NAIL_DIAMETER_MM = 2
PATH_IMAGE = "Photo"                 # the image the scenario selects: square, like the support
PATH_IMAGE_PX = 32

# The fixtures of large/ and usual/ (large-project.json, usual-project-timing.json): written by tools/gen_large_project.py
# (about 14 MB and 1 MB; the large one takes about 10 s to write).
PERF_FIXTURES = (("large/large-project.loomora", "large"), ("usual/usual-project.loomora", "usual"))

# The fixture of composition/ is committed, not written here (tests/ui/fixtures/.gitignore keeps it). It copies the
# input of tools/gen_string_placements.py and must stay identical to it.
COMMITTED_FIXTURE = "composition/heart.loomora"
COMMITTED_SOURCE = os.path.join(ROOT, "tests", "placement", "composition", "heart.loomora")

CORPUS_KINDS = ("valid", "warning", "invalid", "hostile", "large", "truncate")

# Expected content of the references of core/tests/refgen.cpp (read from basic_project.hpp and
# multi_project.hpp, and checked by --refgen-dir). A frame is (name, is_3d); a result is
# (name, its_frame_is_3d). "editable" is false for a light project. The *_details are the second cell of the row of
# the list of the page (see the comment of DETAIL_3D, below); --refgen-dir checks them against the real files.
_SPOOLS6 = ["Spool %d" % i for i in range(1, 7)]
_MULTI_FRAMES = [("Square 50", False), ("Wide 60", False), ("Cube 100", True)]
_MULTI_LAYOUTS = ["Circle 200", "Heart 190", "Ring 100", "Ring 50", "Top ring"]
_MULTI_IMAGES = ["Portrait", "Landscape", "Color", "Square"]
_MULTI_RESULTS = [("Heart", False), ("Circle", False), ("Ring", False), ("Cube", True), ("Circle again", False)]
# The side in pixels of the Portrait of the references that have one (core/tests/refgen.cpp, kPortraitSide): a
# String crops at least 16 px of its image. The other images of the references keep 8 x 8 px.
REFGEN_SIZE = 64
_PORTRAIT = "%d \u00d7 %d px" % (REFGEN_SIZE, REFGEN_SIZE)
_SIZE = "8 \u00d7 8 px"
_STRING = ", 0.3 mm, 200 m"
_RGB = ["#000000" + _STRING, "#ff0000" + _STRING, "#0000ff" + _STRING]
_MULTI_DETAILS = dict(image_details=[_PORTRAIT] + [_SIZE] * 3,
                      spool_details=[c + _STRING for c in ("#000000", "#ff0000", "#0000ff", "#00aa00", "#ffaa00", "#808080")],
                      result_facts=["400 steps, 2 spools", "600 steps, 3 spools", "300 steps, 2 spools",
                                    "240 steps, 2 spools", "500 steps, 4 spools"])
REFGEN = {
    "basic": dict(title="Living room", editable=True, frames=[("Square 50", False)], layouts=["Circle 200"],
                  images=["Portrait"], spools=["Spool 1", "Spool 2", "Spool 3"],
                  results=[("Portrait on circle", False)], image_details=[_PORTRAIT],
                  spool_details=_RGB, result_facts=["5000 steps, 3 spools"]),
    "empty": dict(title="", editable=True, frames=[], layouts=[], images=[], spools=[], results=[],
                  image_details=[], spool_details=[], result_facts=[]),
    "escape40": dict(title="Forty spools", editable=True, frames=[("Square 50", False)], layouts=["Circle 200"],
                     images=["Portrait"], spools=["Spool %d" % i for i in range(1, 41)],
                     results=[("Portrait on circle", False)], image_details=[_PORTRAIT],
                     spool_details=[_RGB[i % 3] for i in range(40)], result_facts=["400 steps, 40 spools"]),
    "multi": dict(title="Several items", editable=True, frames=_MULTI_FRAMES, layouts=_MULTI_LAYOUTS,
                  images=_MULTI_IMAGES, spools=_SPOOLS6, results=_MULTI_RESULTS, **_MULTI_DETAILS),
    "multi-light": dict(title="Several items", editable=False, frames=_MULTI_FRAMES, layouts=_MULTI_LAYOUTS,
                        images=_MULTI_IMAGES, spools=_SPOOLS6, results=_MULTI_RESULTS, **_MULTI_DETAILS),
    "one": dict(title="Several items", editable=False, frames=[("Cube 100", True)], layouts=["Top ring"],
                images=["Color", "Square"], spools=["Spool 5", "Spool 6"], results=[("Cube", True)],
                image_details=[_SIZE] * 2,
                spool_details=["#ffaa00" + _STRING, "#808080" + _STRING], result_facts=["240 steps, 2 spools"]),
}


class Fail(Exception):
    pass


# ---- the sources: corpus and refgen --------------------------------------------------------------
def corpus_cases():
    import gen_invalid_corpus as gic
    cases = []
    for c in gic.CASES:
        if c.kind not in CORPUS_KINDS:
            raise Fail("corpus file %s has the kind %r that gen_ui_scenarios.py does not know" % (c.filename, c.kind))
        cases.append(c)
    return cases


def refgen_names():
    """The `DIR/<name>.loomora` files named in the header comment of refgen.cpp (not the `-xN` scaled one)."""
    names = []
    with open(REFGEN_CPP, encoding="utf-8") as f:
        for line in f:
            if not line.startswith("//"):
                break
            for name in re.findall(r"DIR/([a-z0-9][a-z0-9-]*)\.loomora", line):
                if name not in names:
                    names.append(name)
    if not names:
        raise Fail("no reference file named in the header comment of %s" % REFGEN_CPP)
    return names


def describe(data):
    """The content of a .loomora file as the pages list it, read with zipfile and json only."""
    z = zipfile.ZipFile(io.BytesIO(data))

    def j(name):
        return json.loads(z.read(name).decode("utf-8"))

    man = j("manifest.json")
    order = man.get("order", {})
    names = z.namelist()

    def find(pattern, ident):
        rx = re.compile(pattern % ident)
        hits = [n for n in names if rx.fullmatch(n)]
        if len(hits) != 1:
            raise Fail("entry for id %s (%s): %d candidates" % (ident, pattern, len(hits)))
        return hits[0]

    if "compute.json" in names:
        raise Fail("a fixture with a compute.json entry: the Images page adds its type to the row, describe() does not know them")
    frames = []
    frame_3d = {}
    for i in order.get("frames", []):
        f = j(find(r"frames/%d/frame\.json", i))
        frames.append((f["name"], f["kind"] == "3d"))
        frame_3d[i] = f["kind"] == "3d"
    layouts = []
    for i in order.get("layouts", []):
        layouts.append(j(find(r"frames/\d+/layouts/%d/layout\.json", i))["name"])
    images, image_details = [], []
    for i in order.get("images", []):
        image = j(find(r"images/%d/image\.json", i))
        images.append(image["name"])
        image_details.append(image_detail(image))
    spool_by_id = dict((s["id"], s) for s in j("spools.json")["spools"]) if "spools.json" in names else {}
    spools = [spool_by_id[i]["name"] for i in order.get("spools", [])]
    spool_details = [spool_detail(spool_by_id[i]) for i in order.get("spools", [])]
    results, result_facts = [], []
    for i in order.get("results", []):
        r = j(find(r"results/%d/result\.json", i))
        results.append((r["name"], frame_3d.get(r["frame"], False)))
        result_facts.append(result_detail(r))
    return dict(title=man["title"], editable=bool(man.get("editable", True)), frames=frames, layouts=layouts,
                images=images, spools=spools, results=results,
                image_details=image_details, spool_details=spool_details, result_facts=result_facts)


# The second cell of a row of a list, as the pages show it (Images: ImagesPage.Summary; Spools: SpoolItem.Summary;
# Workshop: ResultRow.Facts; 3D frames: "3D, planned"). Empty when the row has only its name.
DETAIL_3D = "3D, planned"


def image_detail(image):
    width, height = image.get("width_px", 0), image.get("height_px", 0)
    return "%d \u00d7 %d px" % (width, height) if width > 0 and height > 0 else ""


def spool_detail(spool):
    diameter = ("%.3f" % spool["diameter_mm"]).rstrip("0")
    if diameter.endswith("."):
        diameter += "0"
    length = spool.get("available_length_mm")
    length = "no length set" if length is None else ("%.3f" % (length / 1000.0)).rstrip("0").rstrip(".") + " m"
    return "%s, %s mm, %s" % (spool.get("color", "#000000"), diameter, length)


def result_detail(result):
    steps, spools = result.get("steps", 0), len(result.get("spools", []))
    return "%d step%s, %d spool%s" % (steps, "" if steps == 1 else "s", spools, "" if spools == 1 else "s")


def check_refgen_dir(path):
    for name in refgen_names():
        file = os.path.join(path, name + ".loomora")
        with open(file, "rb") as f:
            got = describe(f.read())
        want = REFGEN[name]
        for key in sorted(want):
            if got[key] != want[key]:
                raise Fail("%s: %s is %r, the table of this tool says %r" % (file, key, got[key], want[key]))
    return len(refgen_names())


# ---- the image with an EXIF orientation (T051) -------------------------------------------------
STORED_W, STORED_H = 32, 16           # the pixels as the file stores them
UPRIGHT_W, UPRIGHT_H = 16, 32         # the image once the orientation 6 is applied
WHITE, BLACK = 240, 16                # left half and right half of the stored image
METADATA_MARKERS = (b"LoomoraCam", b"TestCamFW", b"Exif\x00\x00")   # none may reach a project file

# Standard luminance DC table of ITU T.81 (K.3.3.1); the AC table of the image holds only the end of block
# and the zero run symbols, because every block is flat (no AC coefficient).
_DC_BITS = [0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0]
_DC_VALS = list(range(12))
_AC_BITS = [0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
_AC_VALS = [0x00, 0xF0]


def _huffman_codes(bits, vals):
    """symbol -> (code, length), the canonical codes of a JPEG table."""
    codes, code, k = {}, 0, 0
    for length in range(1, 17):
        for _ in range(bits[length - 1]):
            codes[vals[k]] = (code, length)
            code += 1
            k += 1
        code <<= 1
    return codes


def _exif_segment():
    """The APP1 payload: a little-endian TIFF with Make, Orientation 6, Software and a GPS latitude."""
    make, software = b"LoomoraCam\x00", b"TestCamFW\x00"
    ifd0 = 8
    n0 = 4
    data0 = ifd0 + 2 + n0 * 12 + 4
    make_at, soft_at = data0, data0 + len(make)
    gps_at = soft_at + len(software)
    if gps_at % 2:
        gps_at += 1
    data_gps = gps_at + 2 + 2 * 12 + 4

    def entry(tag, typ, count, value):
        return struct.pack("<HHII", tag, typ, count, value)

    tiff = b"II" + struct.pack("<HI", 42, ifd0)
    tiff += struct.pack("<H", n0)
    tiff += entry(0x010F, 2, len(make), make_at)                      # Make
    tiff += entry(0x0112, 3, 1, 6)                                    # Orientation (SHORT, value in place)
    tiff += entry(0x0131, 2, len(software), soft_at)                  # Software
    tiff += entry(0x8825, 4, 1, gps_at)                               # GPSInfo pointer
    tiff += struct.pack("<I", 0)
    tiff += make + software
    tiff += b"\x00" * (gps_at - len(tiff))
    tiff += struct.pack("<H", 2)
    tiff += entry(0x0001, 2, 2, 0x4E)                                 # GPSLatitudeRef "N\0"
    tiff += entry(0x0002, 5, 3, data_gps)                             # GPSLatitude, 3 RATIONALs
    tiff += struct.pack("<I", 0)
    tiff += struct.pack("<6I", 48, 1, 51, 1, 0, 1)
    return b"Exif\x00\x00" + tiff


def _segment(marker, payload):
    return b"\xff" + bytes(bytearray([marker])) + struct.pack(">H", len(payload) + 2) + payload


def image_jpeg():
    """A baseline grayscale JPEG, STORED_W x STORED_H px, white left half and black right half, with an EXIF
    segment of orientation 6, a camera make, a software name and a GPS latitude. Every 8 x 8 block is flat, so
    it holds a DC coefficient only (quantizer 8: the coefficient is the pixel value minus 128)."""
    dc, ac = _huffman_codes(_DC_BITS, _DC_VALS), _huffman_codes(_AC_BITS, _AC_VALS)
    bits = []

    def put(code, length):
        bits.extend(((code >> i) & 1) for i in range(length - 1, -1, -1))

    previous = 0
    for _row in range(STORED_H // 8):
        for col in range(STORED_W // 8):
            level = (WHITE if col * 8 < STORED_W // 2 else BLACK) - 128
            diff = level - previous
            previous = level
            size = abs(diff).bit_length()
            put(*dc[size])
            if size:
                put(diff if diff > 0 else diff + (1 << size) - 1, size)
            put(*ac[0x00])
    while len(bits) % 8:
        bits.append(1)
    scan = bytearray()
    for i in range(0, len(bits), 8):
        byte = 0
        for b in bits[i:i + 8]:
            byte = (byte << 1) | b
        scan.append(byte)
        if byte == 0xFF:
            scan.append(0)
    out = b"\xff\xd8" + _segment(0xE1, _exif_segment())
    out += _segment(0xDB, b"\x00" + b"\x08" * 64)
    out += _segment(0xC0, struct.pack(">BHHB", 8, STORED_H, STORED_W, 1) + b"\x01\x11\x00")
    out += _segment(0xC4, b"\x00" + bytes(bytearray(_DC_BITS)) + bytes(bytearray(_DC_VALS)))
    out += _segment(0xC4, b"\x10" + bytes(bytearray(_AC_BITS)) + bytes(bytearray(_AC_VALS)))
    out += _segment(0xDA, b"\x01\x01\x00\x00\x3f\x00")
    return out + bytes(scan) + b"\xff\xd9"


def jpeg_segments(data):
    """[(marker, payload)] up to the start of scan, then ("scan", entropy bytes) and the end marker."""
    if data[:2] != b"\xff\xd8":
        raise Fail("not a JPEG: no start of image")
    pos, out = 2, []
    while pos < len(data):
        if data[pos] != 0xFF:
            raise Fail("JPEG: no marker at offset %d" % pos)
        marker = data[pos + 1]
        if marker == 0xD9:
            out.append((marker, b""))
            return out
        length = struct.unpack(">H", data[pos + 2:pos + 4])[0]
        payload = data[pos + 4:pos + 2 + length]
        if len(payload) != length - 2:
            raise Fail("JPEG: the segment %02X is cut" % marker)
        out.append((marker, payload))
        pos += 2 + length
        if marker == 0xDA:
            end = data.rfind(b"\xff\xd9")
            out.append(("scan", data[pos:end]))
            pos = end
    raise Fail("JPEG: no end of image")


def jpeg_size(data):
    """(width, height) of the first start of frame."""
    for marker, payload in jpeg_segments(data):
        if marker in (0xC0, 0xC1, 0xC2):
            height, width = struct.unpack(">HH", payload[1:5])
            return width, height
    raise Fail("JPEG: no start of frame")


def jpeg_orientation(data):
    """The EXIF orientation of the JPEG, None when it has no EXIF segment or no orientation."""
    for marker, payload in jpeg_segments(data):
        if marker == 0xE1 and payload[:6] == b"Exif\x00\x00":
            tiff = payload[6:]
            end = "<" if tiff[:2] == b"II" else ">"
            ifd = struct.unpack(end + "I", tiff[4:8])[0]
            for k in range(struct.unpack(end + "H", tiff[ifd:ifd + 2])[0]):
                tag, _typ, _count, value = struct.unpack(end + "HHI4s", tiff[ifd + 2 + 12 * k:ifd + 14 + 12 * k])
                if tag == 0x0112:
                    return struct.unpack(end + "H", value[:2])[0]
    return None


def decode_flat_blocks(data):
    """The pixel value of each 8 x 8 block of a image_jpeg() file (rows of blocks), decoded from its
    entropy-coded data with the tables the file declares: the check that the JPEG is what it says."""
    segments = jpeg_segments(data)
    scan = [p for m, p in segments if m == "scan"][0]
    raw, i = bytearray(), 0
    while i < len(scan):
        raw.append(scan[i])
        i += 2 if scan[i] == 0xFF and i + 1 < len(scan) and scan[i + 1] == 0 else 1
    stream = "".join("{0:08b}".format(b) for b in raw)
    tables = {}
    for m, payload in segments:
        if m == 0xC4:
            counts, vals = list(bytearray(payload[1:17])), list(bytearray(payload[17:]))
            tables[payload[0]] = dict((format(c, "0%db" % n), v) for v, (c, n) in _huffman_codes(counts, vals).items())
    width, height = jpeg_size(data)
    quant = list(bytearray([p for m, p in segments if m == 0xDB][0][1:]))[0]
    state = {"pos": 0}

    def read(table):
        for n in range(1, 17):
            word = stream[state["pos"]:state["pos"] + n]
            if word in table:
                state["pos"] += n
                return table[word]
        raise Fail("JPEG: no Huffman code at bit %d" % state["pos"])

    previous, blocks = 0, []
    for _row in range(height // 8):
        line = []
        for _col in range(width // 8):
            size = read(tables[0x00])
            diff = 0
            if size:
                value = int(stream[state["pos"]:state["pos"] + size], 2)
                state["pos"] += size
                diff = value if value >> (size - 1) else value - (1 << size) + 1
            previous += diff
            if read(tables[0x10]) != 0x00:
                raise Fail("JPEG: a block has an AC coefficient")
            line.append(previous * quant // 8 + 128)
        blocks.append(line)
    return blocks


def check_image():
    """The generated image is the one the Images part imports: structure, EXIF, decoded blocks."""
    data = image_jpeg()
    if jpeg_size(data) != (STORED_W, STORED_H):
        raise Fail("the image is %dx%d px, not %dx%d" % (jpeg_size(data) + (STORED_W, STORED_H)))
    if jpeg_orientation(data) != 6:
        raise Fail("the image has the EXIF orientation %r, not 6" % (jpeg_orientation(data),))
    for marker in METADATA_MARKERS:
        if marker not in data:
            raise Fail("the image does not carry the metadata %r" % (marker,))
    blocks = decode_flat_blocks(data)
    want = [[WHITE if c * 8 < STORED_W // 2 else BLACK for c in range(STORED_W // 8)] for _ in range(STORED_H // 8)]
    if blocks != want:
        raise Fail("the blocks of the image decode to %r, not %r" % (blocks, want))
    return len(data)


# ---- the independent checker of the stored image (expect_file check "image-upright") -----------
def png_pixels(data):
    """(width, height, luma(x, y)) of an 8-bit non-interlaced PNG, standard library only."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise Fail("not a PNG file")
    pos, idat, palette, header = 8, b"", None, None
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        elif kind == b"PLTE":
            palette = body
        elif kind in (b"eXIf", b"tEXt", b"zTXt", b"iTXt"):
            raise Fail("the PNG holds a %s chunk (metadata)" % kind.decode("ascii"))
        pos += 12 + length
    width, height, depth, ctype, _c, _f, interlace = header
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(ctype)
    if depth != 8 or interlace != 0 or channels is None:
        raise Fail("PNG: bit depth %d, colour type %d, interlace %d are not read by this checker"
                   % (depth, ctype, interlace))
    raw, stride, rows, prev = zlib.decompress(idat), width * channels, [], bytearray(width * channels)
    for y in range(height):
        ftype = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - channels] if i >= channels else 0
            b = prev[i]
            c = prev[i - channels] if i >= channels else 0
            if ftype == 1:
                line[i] = (line[i] + a) & 255
            elif ftype == 2:
                line[i] = (line[i] + b) & 255
            elif ftype == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif ftype == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
            elif ftype != 0:
                raise Fail("PNG: unknown filter %d" % ftype)
        rows.append(line)
        prev = line

    def luma(x, y):
        px = rows[y][x * channels:(x + 1) * channels]
        if ctype == 3:
            index = px[0] * 3
            px = palette[index:index + 3]
        return sum(px[:3]) // 3 if ctype in (2, 3, 6) else px[0]
    return width, height, luma


def band(luma, width, y0, y1):
    """Mean luminance of the rows y0..y1 (excluded) over the middle half of the width."""
    values = [luma(x, y) for y in range(y0, y1) for x in range(width // 4, width - width // 4)]
    return sum(values) // len(values)


def upright_problems(part, name, data):
    """What is wrong with one stored image (a list of texts, empty when it is upright and clean)."""
    problems = []
    for marker in METADATA_MARKERS:
        if marker in data:
            problems.append("%s holds the metadata %r" % (name, marker))
    if data[:2] == b"\xff\xd8":
        try:
            width, height = jpeg_size(data)
            if (width, height) != (UPRIGHT_W, UPRIGHT_H):
                problems.append("%s is a %dx%d JPEG, expected the upright %dx%d"
                                % (name, width, height, UPRIGHT_W, UPRIGHT_H))
            if jpeg_orientation(data) is not None:
                problems.append("%s keeps an EXIF orientation" % name)
        except (Fail, struct.error, IndexError) as e:
            problems.append("%s: %s" % (name, e))
        return problems
    try:
        width, height, luma = png_pixels(data)
    except (Fail, struct.error, zlib.error, IndexError) as e:
        return problems + ["%s (%s): %s" % (name, part, e)]
    if width * 2 != height:
        return problems + ["%s (%s) is %dx%d px, expected the upright 1:2 portrait (%dx%d at full size)"
                           % (name, part, width, height, UPRIGHT_W, UPRIGHT_H)]
    top, bottom = band(luma, width, 0, height // 4), band(luma, width, height - height // 4, height)
    if top < 190 or bottom > 70:
        problems.append("%s (%s) is not white on top and black below (top %d, bottom %d)" % (name, part, top, bottom))
    return problems


def check_upright_bytes(data, label="the project"):
    """check_upright on the bytes of a project file. Returns the number of images checked."""
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
    except (zipfile.BadZipfile, OSError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    names = z.namelist()
    problems, count = [], 0
    for name in names:
        content = z.read(name)
        for marker in METADATA_MARKERS:
            if marker in content:
                problems.append("%s holds the metadata %r" % (name, marker))
    for name in names:
        if not re.fullmatch(r"images/\d+/image\.json", name):
            continue
        count += 1
        meta = json.loads(z.read(name).decode("utf-8"))
        if (meta.get("width_px"), meta.get("height_px")) != (UPRIGHT_W, UPRIGHT_H) or meta.get("shape") != "portrait":
            problems.append("%s says %rx%r px, shape %r, expected %dx%d portrait"
                            % (name, meta.get("width_px"), meta.get("height_px"), meta.get("shape"), UPRIGHT_W, UPRIGHT_H))
        for part in ("source", "target", "thumbnail"):
            ref = meta.get(part)
            if ref is None:
                continue
            if ref.get("entry") not in names:
                problems.append("%s lists the %s entry %s that the file does not hold" % (name, part, ref.get("entry")))
                continue
            problems += upright_problems(part, ref["entry"], z.read(ref["entry"]))
    if count == 0:
        problems.append("the project holds no image")
    if problems:
        raise Fail("; ".join(problems))
    return count


def image_field_problems(data, expected, label="the project"):
    """The differences between the image.json entries of a project (bytes) and the expected images, a list of
    texts that each name the field (`image.name`, `image.width_px`, `image.height_px`), in the way the matrix
    checker names them. `expected` is a list of {"name", "width_px", "height_px"} in the order the images were
    imported, which is the order of their identifiers."""
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
    except (zipfile.BadZipfile, OSError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    entries = sorted((int(m.group(1)), n) for n in z.namelist() for m in [re.fullmatch(r"images/(\d+)/image\.json", n)] if m)
    if len(entries) != len(expected):
        return ["image: expected %d images, got %d" % (len(expected), len(entries))]
    problems = []
    for (_, entry), want in zip(entries, expected):
        meta = json.loads(z.read(entry).decode("utf-8"))
        for field in ("name", "width_px", "height_px"):
            if field not in meta:
                problems.append("image.%s: %s is missing (expected %r)" % (field, entry, want[field]))
            elif meta[field] != want[field] or type(meta[field]) is not type(want[field]):
                problems.append("image.%s: %s expected %r, got %r" % (field, entry, want[field], meta[field]))
    return problems


def check_image_fields(path, expected):
    """The Images part of roundtrip-matrix imported one image per name of the matrix: every saved image.json
    holds the name and the size in pixels the matrix expects (expect_file check "image-fields"). Returns the
    number of images checked."""
    with open(path, "rb") as f:
        problems = image_field_problems(f.read(), expected, path)
    if problems:
        raise Fail("; ".join(problems))
    return len(expected)


def check_image_fields_checker():
    """The checker of the image fields accepts a project that holds them and refuses one that lost the name or a
    size, whatever the way (missing member, empty or other value)."""
    expected = [{"name": u"Café", "width_px": UPRIGHT_W, "height_px": UPRIGHT_H},
                {"name": u"  padded  ", "width_px": UPRIGHT_W, "height_px": UPRIGHT_H}]

    def project(images):
        out = io.BytesIO()
        with zipfile.ZipFile(out, "w") as z:
            for i, meta in enumerate(images):
                z.writestr("images/%d/image.json" % i, json.dumps(meta))
        return out.getvalue()

    def good():
        return [dict(e) for e in expected]

    if image_field_problems(project(good()), expected):
        raise Fail("the image fields checker refuses a project that holds the fields")
    lost = []
    for field in ("name", "width_px", "height_px"):
        missing = good()
        del missing[1][field]
        other = good()
        other[0][field] = u"" if field == "name" else 1
        lost += [(field, "missing", missing), (field, "other", other)]
    for field, how, images in lost:
        problems = image_field_problems(project(images), expected)
        if not any(p.startswith("image.%s:" % field) for p in problems):
            raise Fail("the image fields checker does not name image.%s for a %s member" % (field, how))
    if not image_field_problems(project(good()[:1]), expected):
        raise Fail("the image fields checker accepts a project that lost an image")
    return len(lost) + 2


def check_upright(path):
    """The Images part of roundtrip-matrix imported images/exif-orientation-6.jpg into a project: every image
    of the saved file is stored upright (image.json size, target, thumbnail and a PNG source decoded; a JPEG
    source by its size and a missing orientation), and no entry of the file holds metadata."""
    with open(path, "rb") as f:
        return check_upright_bytes(f.read(), path)


SETTINGS_KEYS = ("theme", "winding", "pace_beep", "visual_pulse", "recent")


def settings_problems(data, label="the project"):
    """Where a project (bytes) holds an application setting (data-model.md, settings.json of the application data
    folder: theme, winding, pace_beep, visual_pulse, recent): a root entry named settings.json, a member of that name
    in a JSON entry at any depth, or the text of a setting name in any entry. The settings of a result
    (results/<n>/settings.json) are the result's own, not the application's. Returns a list of texts."""
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
    except (zipfile.BadZipfile, OSError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    problems = []

    def members(node, entry, path):
        if isinstance(node, dict):
            for key, value in node.items():
                if key in SETTINGS_KEYS:
                    problems.append("%s holds the member %s%s" % (entry, path, key))
                members(value, entry, "%s%s." % (path, key))
        elif isinstance(node, list):
            for i, value in enumerate(node):
                members(value, entry, "%s%d." % (path, i))

    for name in z.namelist():
        if name == "settings.json":
            problems.append("the file holds the entry settings.json")
        content = z.read(name)
        for text in (b"pace_beep", b"visual_pulse"):
            if text in content:
                problems.append("%s holds the text %s" % (name, text.decode("ascii")))
        if name.endswith(".json"):
            try:
                members(json.loads(content.decode("utf-8")), name, "")
            except ValueError:
                pass  # not JSON text: the validator of the format reports it, this check looks for settings only
    return problems


def check_no_settings(path):
    """expect_file check "no-settings": no application setting is written into the saved project. Returns the number
    of entries checked."""
    with open(path, "rb") as f:
        data = f.read()
    problems = settings_problems(data, path)
    if problems:
        raise Fail("; ".join(problems))
    return len(zipfile.ZipFile(io.BytesIO(data)).namelist())


def check_no_settings_checker():
    """The settings checker accepts a project with the settings of a result and refuses one that holds an
    application setting in a file, a member or a text. Returns the number of cases tried."""
    def project(entries):
        out = io.BytesIO()
        with zipfile.ZipFile(out, "w") as z:
            for name, content in entries:
                z.writestr(name, content)
        return out.getvalue()

    base = [("manifest.json", json.dumps({"title": "T", "settings": {"entry": "results/1/settings.json"}})),
            ("results/1/settings.json", json.dumps({"width_mm": 1}))]
    if settings_problems(project(base)):
        raise Fail("the settings checker refuses a project that holds no application setting")
    bad = [base + [("settings.json", "{}")],
           [("manifest.json", json.dumps({"theme": "dark"}))],
           [("manifest.json", json.dumps({"extensions": [{"x": {"recent": []}}]}))],
           [("notes.txt", "pace_beep")],
           [("a/b.json", json.dumps({"visual_pulse": True}))]]
    for entries in bad:
        if not settings_problems(project(entries)):
            raise Fail("the settings checker accepts a project that holds an application setting: %r" % (entries[-1],))
    return len(bad) + 1


def png_file(width, height, rows):
    """A PNG (8-bit RGBA) of the given pixel rows, for the self-test of the checker."""
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + b"".join(bytes(bytearray([v, v, v, 255])) for v in row) for row in rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def check_checker():
    """The checker of the stored image accepts an upright project and refuses a sideways one, an upside-down
    one and one that holds metadata (so that a regression of the application cannot go unseen)."""
    def project(rows, width, height, extra=None, source=None):
        out = io.BytesIO()
        with zipfile.ZipFile(out, "w") as z:
            image = {"width_px": width, "height_px": height, "shape": "portrait" if height > width else "landscape",
                     "target": {"entry": "images/1/target.png"}, "thumbnail": {"entry": "images/1/thumb.png"}}
            if source is not None:
                image["source"] = {"entry": "images/1/source.jpg"}
                z.writestr("images/1/source.jpg", source)
            z.writestr("images/1/image.json", json.dumps(image))
            png = png_file(width, height, rows)
            z.writestr("images/1/target.png", png)
            z.writestr("images/1/thumb.png", png)
            if extra:
                z.writestr("x-test/notes.bin", extra)
        return out.getvalue()

    def upright(width, height, flip=False):
        return [[WHITE if (y < height // 2) != flip else BLACK for _ in range(width)] for y in range(height)]

    check_upright_bytes(project(upright(UPRIGHT_W, UPRIGHT_H), UPRIGHT_W, UPRIGHT_H), "the upright project")
    sideways = [[WHITE if x < STORED_W // 2 else BLACK for x in range(STORED_W)] for _ in range(STORED_H)]
    cases = [
        ("a sideways image", project(sideways, STORED_W, STORED_H)),
        ("an upside-down image", project(upright(UPRIGHT_W, UPRIGHT_H, True), UPRIGHT_W, UPRIGHT_H)),
        ("a stored EXIF segment", project(upright(UPRIGHT_W, UPRIGHT_H), UPRIGHT_W, UPRIGHT_H, source=image_jpeg())),
        ("a camera make in another entry", project(upright(UPRIGHT_W, UPRIGHT_H), UPRIGHT_W, UPRIGHT_H,
                                                    extra=b"LoomoraCam")),
    ]
    for label, data in cases:
        try:
            check_upright_bytes(data, label)
        except Fail:
            continue
        raise Fail("the upright checker accepts %s" % label)
    return len(cases) + 1


# ---- the workshop project (workshop-progress) ----------------------------------------------------
def varint_at(data, pos):
    """(value, position after it) of the LEB128 varint at pos of data (project-format.md, section 1)."""
    value, shift = 0, 0
    while True:
        byte = data[pos]
        pos += 1
        value |= (byte & 0x7F) << shift
        shift += 7
        if not byte & 0x80:
            return value, pos


def sequence_steps(seq, levels):
    """The number of records of a sequence.bin, read record by record (project-format.md, section 5.1): the
    header, the count, every record (nail varint, flags, and a level byte when the header says so), the CRC-32."""
    if seq[:4] != b"LMSQ" or seq[4:5] != b"\x01":
        raise Fail("sequence.bin does not start with LMSQ and version 1")
    if bool(seq[5] & 1) != levels:
        raise Fail("sequence.bin: its levels bit is %d, the result says %r" % (seq[5] & 1, levels))
    try:
        count, pos = varint_at(seq, 6)
        for _ in range(count):
            _nail, pos = varint_at(seq, pos)
            pos += 2 if levels else 1
    except IndexError:
        raise Fail("sequence.bin is cut")
    if pos != len(seq) - 4:
        raise Fail("sequence.bin: the records end at byte %d, the CRC-32 is at byte %d" % (pos, len(seq) - 4))
    if struct.unpack("<I", seq[pos:])[0] != zlib.crc32(seq[:pos]) & 0xFFFFFFFF:
        raise Fail("sequence.bin: the CRC-32 does not match")
    return count


def long_result_bytes():
    """workshop/long-result.loomora, the project of the workshop-progress scenario: the typical 2D frame, its
    layout, image and spool of tools/gen_field_matrix.py (the rest of the matrix is left out) and one result
    named LONG_RESULT of LONG_STEPS steps: a start, segments that weave the nails of the layout in an irregular
    order (identifier 4294967295 left out, the reader's largest) and an end, all on the typical
    spool. Written by gen_field_matrix.write_loomora (zipfile, fixed timestamps): the same bytes at every run."""
    import gen_field_matrix as gfm
    model = gfm.build_model()
    frame = next(f for f in model.frames if f["case"] == "typical")
    layout = next(le for le in frame["layouts"] if le["case"] == "typical")
    image = next(i for i in model.images if i["case"] == "typical")
    spool = model.spools[model.spool_cases.index("typical")]
    nails = [n["id"] for n in layout["nails"]["nails"] if n["id"] != gfm.U32]
    if len(nails) < 2:
        raise Fail("the typical layout has %d nails to weave, two at least are needed" % len(nails))
    records = []
    at = 0
    for i in range(LONG_STEPS):
        typ = 1 if i == 0 else 2 if i == LONG_STEPS - 1 else 0          # start, segment, end (sequence_bin)
        # An irregular walk over the nails, never the same nail twice in a row: the nails do not repeat with a
        # period shorter than the 20 steps the I am lost wizard searches, so a few nails find one step.
        at = (at + 1 + (i * 7 + i // 3) % (len(nails) - 1)) % len(nails)
        records.append((nails[at], 0, typ, 0, 0))
    rid = 1
    tdata = gfm.png_bytes(32, 32, 1)
    settings = OrderedDict([("algorithm", "greedy"), ("seed", 42 + rid), ("resolution", "standard"),
                            ("preprocessing", OrderedDict([("gamma", 1)])),
                            ("engine_versions", OrderedDict([("loomora", "0.1.0")]))])
    doc = OrderedDict([("id", rid), ("name", LONG_RESULT), ("created_at", "2026-11-17T09:30:00Z"),
                       ("frame", frame["id"]), ("layout", layout["id"]),
                       ("images", [OrderedDict([("image", image["id"])])]),
                       ("spools", [OrderedDict([("spool", spool["id"]), ("length_mm", 1000.5)])]),
                       ("steps", len(records)), ("levels", False)])
    doc["thumbnail"] = OrderedDict([("entry", "results/%d/thumb.png" % rid), ("format", "png"), ("size", len(tdata))])
    doc["settings"] = OrderedDict([("entry", "results/%d/settings.json" % rid), ("size", len(gfm.canon(settings)))])
    model.results = [dict(case="long", id=rid, doc=doc, seq=gfm.sequence_bin(records, False),
                          thumb=(tdata, {"format": "png", "width": 32, "height": 32, "channels": 1}),
                          settings=settings, nails=None)]
    model.frames, model.images = [frame], [image]
    model.spools, model.spool_cases = [spool], ["typical"]
    model.unknown = OrderedDict()
    buf = io.BytesIO()
    gfm.write_loomora(buf, gfm.assemble(model, "typical"))
    return buf.getvalue()


def check_workshop(data):
    """workshop/long-result.loomora parses without Loomora: the zip (CRC-32 of every entry), manifest.json, and the
    sequence.bin of every result. It holds one result named LONG_RESULT whose steps equal its record count and are
    at least LONG_STEPS. Returns the number of steps of that result."""
    label = WORKSHOP_FIXTURES[0]
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
        if z.testzip() is not None:
            raise Fail("%s: an entry fails its CRC-32" % label)
        man = json.loads(z.read("manifest.json").decode("utf-8"))
        if man.get("format", {}).get("name") != "loomora":
            raise Fail("%s: the manifest is not a loomora manifest" % label)
        found = []
        for rid in man["order"]["results"]:
            doc = json.loads(z.read("results/%d/result.json" % rid).decode("utf-8"))
            steps = sequence_steps(z.read("results/%d/sequence.bin" % rid), doc["levels"])
            if doc["steps"] != steps:
                raise Fail("%s: result %d says %d steps, its sequence holds %d" % (label, rid, doc["steps"], steps))
            found.append((doc["name"], steps))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    named = [steps for name, steps in found if name == LONG_RESULT]
    if len(named) != 1:
        raise Fail("%s holds %d results named %s, expected one" % (label, len(named), LONG_RESULT))
    if named[0] < LONG_STEPS:
        raise Fail("%s: the result %s has %d steps, expected at least %d" % (label, LONG_RESULT, named[0], LONG_STEPS))
    return named[0]


# ---- Strings of compute.json (nails, path and vector projects) -------------------------------------------------
def add_basic_string(data):
    """refgen/basic.loomora as loomora_refgen writes it, with compute.json added: the String BASIC_STRING on the
    support 1, the layout 1 and the image 1 of the project, placed whole (string_record). loomora_refgen writes
    no String (its host program is not changed for it), so the entry is added to the archive here, and the manifest
    lists it with its size and SHA-256, as the entries of gen_field_matrix.assemble do. Returns the new bytes."""
    import gen_field_matrix as gfm
    src = zipfile.ZipFile(io.BytesIO(data))
    files = OrderedDict((info.filename, src.read(info.filename)) for info in src.infolist())
    if "compute.json" in files:
        raise Fail("%s already holds a compute.json" % REFGEN_BASIC)
    # The image type the application saves at import (images.1.adjustments.type, ImagesPage.SetAdjustments): the singular-
    # point placement requires it (spec 008, FR-002; params.cpp).
    jobs = OrderedDict([("version", 1), ("next_string_id", 2),
                        ("strings", OrderedDict([("1", with_compute(string_record(BASIC_STRING, 1, 1, 1)))])),
                        ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
                            [("type", BASIC_IMAGE_TYPE)]))]))]))])
    compute = gfm.canon(jobs)
    man = json.loads(files["manifest.json"].decode("utf-8"), object_pairs_hook=OrderedDict)
    man["entries"]["compute.json"] = OrderedDict([("size", len(compute)), ("sha256", gfm.sha256(compute))])
    files["manifest.json"] = gfm.canon(man)
    files["compute.json"] = compute
    buf = io.BytesIO()
    gfm.write_loomora(buf, OrderedDict((name, gfm.spec_bytes(content)) for name, content in files.items()))
    return buf.getvalue()


def check_basic_string(data):
    """refgen/basic.loomora read with zipfile and json only: the zip (CRC-32 of every entry), the manifest's entries (size
    and SHA-256 of each), and the String BASIC_STRING of compute.json with its complete placement. It is complete
    when its support, its layout and its image are in the project (frames/1, frames/1/layouts/1, images/1)."""
    label = REFGEN_BASIC
    basic = REFGEN["basic"]
    frame_name, layout_name, image_name = basic["frames"][0][0], basic["layouts"][0], basic["images"][0]
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
        if z.testzip() is not None:
            raise Fail("%s: an entry fails its CRC-32" % label)
        names = set(z.namelist())

        def j(name):
            return json.loads(z.read(name).decode("utf-8"))
        man = j("manifest.json")
        if set(man["entries"]) != names - {"mimetype", "manifest.json"}:
            raise Fail("%s: the manifest lists %s, the archive holds %s" % (label, sorted(man["entries"]), sorted(names)))
        for name, entry in man["entries"].items():
            content = z.read(name)
            if entry["size"] != len(content) or entry["sha256"] != hashlib.sha256(content).hexdigest():
                raise Fail("%s: the manifest size or SHA-256 of %s does not match the entry" % (label, name))
        for part in ("frames/1/frame.json", "frames/1/layouts/1/layout.json", "images/1/image.json"):
            if part not in names:
                raise Fail("%s: %s is missing, so the String would be incomplete" % (label, part))
        if j("frames/1/frame.json")["name"] != frame_name or j("frames/1/layouts/1/layout.json")["name"] != layout_name:
            raise Fail("%s: the support or the layout is not %r and %r" % (label, frame_name, layout_name))
        image = j("images/1/image.json")
        if image["name"] != image_name or image["width_px"] != REFGEN_SIZE or image["height_px"] != REFGEN_SIZE:
            raise Fail("%s: the image is %r of %r x %r px, expected %r of %d x %d px" % (
                label, image["name"], image["width_px"], image["height_px"], image_name, REFGEN_SIZE, REFGEN_SIZE))
        jobs = j("compute.json")
        if jobs.get("version") != 1 or jobs.get("next_string_id") != 2:
            raise Fail("%s: compute.json has the version %r and next_string_id %r" % (label, jobs.get("version"),
                                                                                 jobs.get("next_string_id")))
        found = {k: (s["name"], s["frame"], s["layout"], s["image"]) for k, s in jobs["strings"].items()}
        if found != {"1": (BASIC_STRING, 1, 1, 1)}:
            raise Fail("%s: the Strings are %r" % (label, found))
        if jobs["strings"]["1"] != with_compute(string_record(BASIC_STRING, 1, 1, 1)):
            raise Fail("%s: the String %s is not the default one: %r" % (label, BASIC_STRING, jobs["strings"]["1"]))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError, TypeError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))


def nails_circle_points():
    """The NAILS_CIRCLE_NAILS nails of Nailing area 2, on a circle of NAILS_CIRCLE_RADIUS_MM (mm, from the centre of the support)."""
    return [(NAILS_CIRCLE_RADIUS_MM * math.cos(2 * math.pi * k / NAILS_CIRCLE_NAILS),
             NAILS_CIRCLE_RADIUS_MM * math.sin(2 * math.pi * k / NAILS_CIRCLE_NAILS)) for k in range(NAILS_CIRCLE_NAILS)]


def nails_image(k, name, black=False):
    """Image k of the nails project: a square PNG of NAILS_IMAGE_PX px, with its image.json, source, target and thumbnail. The
    target is the upright image the application writes: the same pixels here, as the image has no adjustment. It is a grey
    gradient, or with black, a black square of half the side on white, whose edges the Edge fill finds (Shapes)."""
    import gen_field_matrix as gfm
    side = NAILS_IMAGE_PX
    png = vector_png(side, side // 2) if black else gfm.png_bytes(side, side, 1)
    gen = {"format": "png", "width": side, "height": side, "channels": 1}
    return dict(case="nails", id=k, source=("png", png, gen), target=(png, gen), thumb=(png, gen),
                doc=OrderedDict([("id", k), ("name", name), ("color_mode", "gray"), ("shape", "square"),
                                 ("width_px", side), ("height_px", side),
                                 ("source", OrderedDict([("entry", "images/%d/source.png" % k), ("format", "png"),
                                                         ("size", len(png))])),
                                 ("target", OrderedDict([("entry", "images/%d/target.png" % k), ("format", "png"),
                                                         ("size", len(png))])),
                                 ("thumbnail", OrderedDict([("entry", "images/%d/thumb.png" % k), ("format", "png"),
                                                            ("size", len(png))]))]))


def nails_layout(frame, layout, name, points):
    """Layout `layout` of frame `frame`, named `name`, with one interior nail at each point (mm from the centre)."""
    import gen_field_matrix as gfm
    nails = [OrderedDict([("id", k), ("x", gfm.num(x)), ("y", gfm.num(y)), ("diameter", NAILS_NAIL_DIAMETER_MM),
                          ("kind", "interior")]) for k, (x, y) in enumerate(points, 1)]
    return dict(case="nails", id=layout, nails=OrderedDict([("nails", nails)]),
                doc=OrderedDict([("id", layout), ("name", name), ("frame", frame), ("nail_count", len(nails))]))


def string_nail_source(layout):
    """The member that names the nail source of a String: (layout, None) for a fixed nail set, (None, NAILS_ANCHORED_SET)
    when the support has no fixed nail set (the String takes the anchored set of its image, ADR 0048)."""
    return (layout, None) if layout is not None else (None, NAILS_ANCHORED_SET)


def string_record(name, frame, layout, image):
    """A String of compute.json (contracts/compute-json.md, section 1.1): the support `frame`, its nail source (string_nail_source
    of `layout`), the image `image` placed whole at the centre, and the spool NAILS_SPOOL."""
    rec = OrderedDict([("name", name), ("frame", frame)])
    layout, anchored = string_nail_source(layout)
    if layout is not None:
        rec["layout"] = layout
    if anchored is not None:
        rec["anchored"] = anchored
    rec["image"] = image
    rec["placement"] = OrderedDict([("zoom", 100.0), ("pan", OrderedDict([("x", 0.0), ("y", 0.0)])),
                                    ("crop", OrderedDict([("left", 0.0), ("top", 0.0), ("width", 1.0), ("height", 1.0)]))])
    rec["spools"] = [NAILS_SPOOL["id"]]
    return rec


def with_compute(rec):
    """A String record with the compute object the format requires (compute_path members of check_compute_path, jobs.cpp), the
    values the page writes by default: no per-fill or per-algorithm object, as the page does for the chosen pattern."""
    rec["compute"] = OrderedDict([("mode", "photo"), ("algorithm", "greedy"), ("fill_pattern", "none"),
                                  ("max_length_m", 300.0), ("error_threshold_pct", 1), ("start_nail", None),
                                  ("line_count", 3000), ("resolution", "standard"), ("engine", "auto"),
                                  ("strategy", "sequential"), ("seed", 42), ("compare_strategies", False)])
    return rec


def nails_layout_settings():
    """The compute.json layouts of the nails project: the settings of both layouts and the nailing area each one stores (the
    shape the application saves with a fixed nail set), so that a nail plan can be drawn for it."""
    setting = OrderedDict([("min_distance_mm", NAILS_MIN_DISTANCE_MM), ("nail_diameter_mm", NAILS_NAIL_DIAMETER_MM)])
    rect = OrderedDict([("shape", "rectangle"), ("width_mm", NAILS_RECT_AREA_MM[0]), ("height_mm", NAILS_RECT_AREA_MM[1])])
    circle = OrderedDict([("shape", "circle"), ("width_mm", NAILS_CIRCLE_AREA_MM), ("height_mm", NAILS_CIRCLE_AREA_MM)])
    return OrderedDict([("1", OrderedDict(setting, shape=rect)), ("2", OrderedDict(setting, shape=circle))])


def nails_anchored_sets():
    """The top-level anchored object of compute.json of the nails project: the set NAILS_ANCHORED_SET of image 2 with the
    rules NAILS_ANCHORED (ADR 0048: the rules of a set name their image)."""
    return OrderedDict([(str(NAILS_ANCHORED_SET), OrderedDict([("image", 2)] + list(NAILS_ANCHORED.items())))])


def nails_project_bytes():
    """nails/nails-project.loomora, the project of the scenarios of spec 014: the support NAILS_SUPPORT_A (frame 1, a square of
    NAILS_SUPPORT_MM mm) with the fixed nail sets NAILS_NAILING_AREA_RECT (layout 1, 4 nails) and NAILS_NAILING_AREA_CIRCLE
    (layout 2, NAILS_CIRCLE_NAILS nails), the support NAILS_SUPPORT_B (frame 2, a circle) with no fixed nail set, the images
    NAILS_IMAGE (a photograph) and NAILS_SOLID (solid shapes, with the anchored set NAILS_ANCHORED_SET of NAILS_ANCHORED), the
    Strings of NAILS_STRINGS on the spool NAILS_SPOOL, all in compute.json. No result. Built with the entries of the field matrix
    (gen_field_matrix.assemble) and written by its write_loomora (zipfile, fixed timestamps): the same bytes at every run."""
    import gen_field_matrix as gfm
    model = gfm.Model()
    model.spools = [NAILS_SPOOL]
    model.images = [nails_image(1, NAILS_IMAGE), nails_image(2, NAILS_SOLID, black=True)]
    rect_layout = nails_layout(1, 1, NAILS_NAILING_AREA_RECT, NAILS_RECT_NAILS_MM)
    circle_layout = nails_layout(1, 2, NAILS_NAILING_AREA_CIRCLE, nails_circle_points())
    model.frames = [
        dict(case="nails", id=1, mesh=None, mesh_light=None, mesh_src=None, layouts=[rect_layout, circle_layout],
             doc=OrderedDict([("id", 1), ("name", NAILS_SUPPORT_A), ("kind", "2d"),
                              ("dimensions", OrderedDict([("width_mm", NAILS_SUPPORT_MM), ("height_mm", NAILS_SUPPORT_MM)])),
                              ("background", "#ffffff"),
                              ("outline", gfm.shape("rectangle", NAILS_SUPPORT_MM, NAILS_SUPPORT_MM)),
                              ("exclusions", []), ("surface", "plane")])),
        dict(case="nails", id=2, mesh=None, mesh_light=None, mesh_src=None, layouts=[],
             doc=OrderedDict([("id", 2), ("name", NAILS_SUPPORT_B), ("kind", "2d"),
                              ("dimensions", OrderedDict([("width_mm", CIRCLE_DIAMETER_MM), ("height_mm", CIRCLE_DIAMETER_MM)])),
                              ("background", "#ffffff"),
                              ("outline", gfm.shape("circle", CIRCLE_DIAMETER_MM, CIRCLE_DIAMETER_MM)),
                              ("exclusions", []), ("surface", "plane")])),
    ]
    images = OrderedDict((str(k), OrderedDict([("adjustments", OrderedDict([("type", t)]))]))
                         for k, t in sorted(NAILS_IMAGE_TYPES.items()))
    jobs = OrderedDict([("version", 1), ("network", OrderedDict([("mode", "local")])),
                        ("layouts", nails_layout_settings()), ("images", images),
                        ("anchored", nails_anchored_sets()), ("next_anchored_id", NAILS_ANCHORED_SET + 1)])
    jobs["strings"] = OrderedDict((str(k), with_compute(string_record(name, frame, layout, image)))
                                  for k, (name, frame, layout, image) in enumerate(NAILS_STRINGS, 1))
    jobs["next_string_id"] = len(NAILS_STRINGS) + 1   # greater than every key of strings (contracts/compute-json.md, 1.1)
    entries = gfm.assemble(model, "typical", jobs)
    entries["manifest.json"]["json"]["title"] = NAILS_TITLE
    buf = io.BytesIO()
    gfm.write_loomora(buf, entries)
    return buf.getvalue()


def check_nails_project(data):
    """nails/nails-project.loomora read with zipfile and json only: the zip (CRC-32 of every entry), the title and the counts
    of the manifest, the two supports (no fixed nail set on the second), the two images and the anchored set of the solid one,
    the nails of the two fixed nail sets (their points, at least the minimum distance apart), the layout settings, the spool and
    the Strings of compute.json. Returns the number of nails of the two fixed nail sets."""
    label = NAILS_FIXTURES[0]
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
        if z.testzip() is not None:
            raise Fail("%s: an entry fails its CRC-32" % label)

        def j(name):
            return json.loads(z.read(name).decode("utf-8"))
        man = j("manifest.json")
        want = {"frames": 2, "layouts": 2, "images": 2, "spools": 1, "results": 0}
        if man["title"] != NAILS_TITLE or dict(man["counts"]) != want:
            raise Fail("%s: the title is %r and the counts are %r" % (label, man["title"], man["counts"]))
        frames = [j("frames/%d/frame.json" % k) for k in (1, 2)]
        if [f["name"] for f in frames] != [NAILS_SUPPORT_A, NAILS_SUPPORT_B] or any(f["kind"] != "2d" for f in frames):
            raise Fail("%s: the supports are %r" % (label, [f["name"] for f in frames]))
        if (frames[0]["dimensions"] != {"width_mm": NAILS_SUPPORT_MM, "height_mm": NAILS_SUPPORT_MM}
                or frames[1]["dimensions"] != {"width_mm": CIRCLE_DIAMETER_MM, "height_mm": CIRCLE_DIAMETER_MM}):
            raise Fail("%s: the support dimensions are %r and %r" % (label, frames[0]["dimensions"], frames[1]["dimensions"]))
        if any(n.startswith("frames/2/layouts/") for n in z.namelist()):
            raise Fail("%s: the support %s holds a nailing area, none is expected" % (label, NAILS_SUPPORT_B))
        expected = {1: NAILS_RECT_NAILS_MM, 2: nails_circle_points()}
        for k, name in ((1, NAILS_NAILING_AREA_RECT), (2, NAILS_NAILING_AREA_CIRCLE)):
            layout = j("frames/1/layouts/%d/layout.json" % k)
            pts = [(n["x"], n["y"]) for n in j("frames/1/layouts/%d/nails.json" % k)["nails"]]
            if layout["name"] != name or layout["frame"] != 1 or layout["nail_count"] != len(expected[k]):
                raise Fail("%s: layout %d is %r on frame %r with %r nails" % (label, k, layout["name"], layout["frame"],
                                                                              layout["nail_count"]))
            if len(pts) != len(expected[k]) or any(abs(x - ex) > 0.01 or abs(y - ey) > 0.01
                                                   for (x, y), (ex, ey) in zip(pts, expected[k])):
                raise Fail("%s: the nails of %s are not the expected ones" % (label, name))
            if min(math.hypot(a[0] - b[0], a[1] - b[1]) for i, a in enumerate(pts) for b in pts[i + 1:]) < NAILS_MIN_DISTANCE_MM:
                raise Fail("%s: two nails of %s are closer than %d mm" % (label, name, NAILS_MIN_DISTANCE_MM))
        if [s["id"] for s in j("spools.json")["spools"]] != [NAILS_SPOOL["id"]]:
            raise Fail("%s: the spools are not the one spool %r" % (label, NAILS_SPOOL["id"]))
        jobs = j("compute.json")
        if jobs["layouts"] != nails_layout_settings():
            raise Fail("%s: the layout settings of compute.json are %r" % (label, jobs["layouts"]))
        if "compositions" in jobs or "next_composition_id" in jobs:
            raise Fail("%s: compute.json still holds compositions" % label)
        found = {k: (s["name"], s["frame"], s.get("layout"), s.get("anchored"), s["image"], tuple(s["spools"]))
                 for k, s in jobs["strings"].items()}
        want_strings = {str(k): (name, frame) + string_nail_source(layout) + (image, (NAILS_SPOOL["id"],))
                        for k, (name, frame, layout, image) in enumerate(NAILS_STRINGS, 1)}
        if found != want_strings or jobs["next_string_id"] != len(NAILS_STRINGS) + 1:
            raise Fail("%s: the Strings are %r, next_string_id %r" % (label, found, jobs["next_string_id"]))
        images = [j("images/%d/image.json" % k) for k in (1, 2)]
        if ([p["name"] for p in images] != [NAILS_IMAGE, NAILS_SOLID]
                or any(p["width_px"] != NAILS_IMAGE_PX or p["height_px"] != NAILS_IMAGE_PX for p in images)):
            raise Fail("%s: the images are %r" % (label, [p["name"] for p in images]))
        if any("anchored" in part for part in jobs["images"].values()):
            raise Fail("%s: an image of compute.json still holds anchored rules" % label)
        if jobs.get("anchored") != nails_anchored_sets() or jobs.get("next_anchored_id") != NAILS_ANCHORED_SET + 1:
            raise Fail("%s: the anchored sets of compute.json are %r, next_anchored_id %r" % (
                label, jobs.get("anchored"), jobs.get("next_anchored_id")))
        item = j("images/2/anchored/%d/anchored.json" % NAILS_ANCHORED_SET)
        if item.get("id") != NAILS_ANCHORED_SET or item.get("image") != 2 or not item.get("name"):
            raise Fail("%s: the item of the anchored set is %r" % (label, item))
        types = {k: v["adjustments"]["type"] for k, v in jobs["images"].items()}
        if types != {str(k): t for k, t in NAILS_IMAGE_TYPES.items()}:
            raise Fail("%s: the image types are %r" % (label, types))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError, TypeError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    return len(expected[1]) + len(expected[2])


# ---- the path projects (string-run-unsaved, string-engine-forced-gpu-refused) -----------------
# A GPU buffer holds at most 2048 MB (max_buffer_mb, data-model.md) and a canvas pixel takes 4 bytes, so no usable
# adapter takes more than GPU_MAX_PIXELS canvas pixels: a standard canvas above it is refused on every GPU (engine_choice.cpp).
GPU_MAX_PIXELS = 2048 * 1024 * 1024 // 4
# A project of this family: its title, its support (name, diameter in mm), the radius in mm of the ring of nails, the
# string diameter in mm (None: the typical spool of tools/gen_field_matrix.py, 0.3 mm), and the name of the String
# that compute.json holds (None: its compute.json holds the image type only, no String).
PathSpec = namedtuple("PathSpec", "title support support_mm ring_mm string_mm string_name")
PathSpec.__new__.__defaults__ = (None,)
PATH_MIN_DISTANCE_MM = 1               # the layout settings of compute.json of a path project with a String
PATH_UNSAVED_SPEC = PathSpec(PATH_UNSAVED_TITLE, PATH_SUPPORT, CIRCLE_DIAMETER_MM, RING_RADIUS_MM, None)
# 2320 mm at 0.1 mm per pixel: 23,200 px per side, 538,240,000 px, above GPU_MAX_PIXELS.
# The String makes Start enabled.
ENGINE_REFUSED_SPEC = PathSpec("Path GPU refused", "Circle 2320", 2320, 1000, 0.1, PATH_STRING)


def path_project_bytes(spec):
    """The project of spec: one 2D circle support of spec.support_mm, one nail layout PATH_LAYOUT of RING_NAILS interior
    nails on a circle of spec.ring_mm, numbered from 1, one image PATH_IMAGE (a square grey PNG of PATH_IMAGE_PX px:
    its source, its target and its thumbnail) and one spool (the typical spool of tools/gen_field_matrix.py, with the
    diameter spec.string_mm when it is set). Without spec.string_name the compute.json holds the image type only (ADR 0025).
    With it, a compute.json holds that String (support 1, layout 1, image 1), the settings of the
    layout and the image type, as add_basic_string does. Built with the entries of
    the field matrix (gen_field_matrix.assemble) and written by its write_loomora (zipfile, fixed timestamps): the same
    bytes at every run."""
    import gen_field_matrix as gfm
    model = gfm.Model()
    side = PATH_IMAGE_PX
    image_png = gfm.png_bytes(side, side, 1)
    image_gen = {"format": "png", "width": side, "height": side, "channels": 1}
    image = OrderedDict([("id", 1), ("name", PATH_IMAGE), ("color_mode", "gray"), ("shape", "square"),
                           ("width_px", side), ("height_px", side),
                           ("source", OrderedDict([("entry", "images/1/source.png"), ("format", "png"),
                                                   ("size", len(image_png))])),
                           ("target", OrderedDict([("entry", "images/1/target.png"), ("format", "png"),
                                                   ("size", len(image_png))])),
                           ("thumbnail", OrderedDict([("entry", "images/1/thumb.png"), ("format", "png"),
                                                      ("size", len(image_png))]))])
    model.images = [dict(case="path", id=1, source=("png", image_png, image_gen),
                         target=(image_png, image_gen), thumb=(image_png, image_gen), doc=image)]
    nails = [OrderedDict([("id", k),
                          ("x", gfm.num(spec.ring_mm * math.cos(2 * math.pi * k / RING_NAILS))),
                          ("y", gfm.num(spec.ring_mm * math.sin(2 * math.pi * k / RING_NAILS))),
                          ("diameter", RING_NAIL_DIAMETER_MM), ("kind", "interior")])
             for k in range(1, RING_NAILS + 1)]
    layout = dict(case="path", id=1, nails=OrderedDict([("nails", nails)]),
                  doc=OrderedDict([("id", 1), ("name", PATH_LAYOUT), ("frame", 1), ("nail_count", RING_NAILS)]))
    model.frames = [dict(case="path", id=1, mesh=None, mesh_light=None, mesh_src=None, layouts=[layout],
                         doc=OrderedDict([("id", 1), ("name", spec.support), ("kind", "2d"),
                                          ("dimensions", OrderedDict([("width_mm", spec.support_mm),
                                                                      ("height_mm", spec.support_mm)])),
                                          ("background", "#ffffff"),
                                          ("outline", gfm.shape("circle", spec.support_mm, spec.support_mm)),
                                          ("exclusions", []), ("surface", "plane")]))]
    typical = gfm.build_model()
    spool = typical.spools[typical.spool_cases.index("typical")]
    if spec.string_mm is not None:
        spool = OrderedDict(spool, diameter_mm=spec.string_mm)
    model.spools = [spool]
    model.spool_cases = ["typical"]
    entries = gfm.assemble(model, "typical", path_compute(spec))
    entries["manifest.json"]["json"]["title"] = spec.title
    buf = io.BytesIO()
    gfm.write_loomora(buf, entries)
    return buf.getvalue()


def path_compute(spec):
    """The compute.json document of a path project of spec: the String on the support 1, the layout 1 and the image 1,
    the settings of the layout and the type of the image. Without spec.string_name only the type of the image."""
    if spec.string_name is None:
        return OrderedDict([("version", 1), ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
            [("type", BASIC_IMAGE_TYPE)]))]))]))])
    return OrderedDict([("version", 1), ("next_string_id", 2),
                        ("layouts", OrderedDict([("1", OrderedDict([("min_distance_mm", PATH_MIN_DISTANCE_MM),
                                                                   ("nail_diameter_mm", RING_NAIL_DIAMETER_MM)]))])),
                        ("strings", OrderedDict([("1", with_compute(string_record(spec.string_name, 1, 1, 1)))])),
                        ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
                            [("type", BASIC_IMAGE_TYPE)]))]))]))])


def check_path_project(data, label, spec):
    """A project of path_project_bytes read with zipfile and json only: the zip (CRC-32 of every entry), the manifest (title,
    counts, and the size and SHA-256 of every entry it lists), the compute.json of path_compute, the support of spec, the layout and its nails
    on the circle of spec.ring_mm, the image (square, with a square PNG target: the support's aspect ratio) and the one
    spool. Returns the number of nails."""
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
        if z.testzip() is not None:
            raise Fail("%s: an entry fails its CRC-32" % label)
        names = set(z.namelist())

        def j(name):
            return json.loads(z.read(name).decode("utf-8"))
        man = j("manifest.json")
        want = {"frames": 1, "layouts": 1, "images": 1, "spools": 1, "results": 0}
        if man["title"] != spec.title or dict(man["counts"]) != want:
            raise Fail("%s: the title is %r and the counts are %r" % (label, man["title"], man["counts"]))
        if "compute.json" not in names:
            raise Fail("%s: compute.json is absent" % label)
        if j("compute.json") != json.loads(json.dumps(path_compute(spec))):
            raise Fail("%s: compute.json is not the one of path_compute (the String %s)" % (label, spec.string_name))
        if set(man["entries"]) != names - {"mimetype", "manifest.json"}:
            raise Fail("%s: the manifest lists %s, the archive holds %s" % (label, sorted(man["entries"]), sorted(names)))
        for name, entry in man["entries"].items():
            content = z.read(name)
            if entry["size"] != len(content) or entry["sha256"] != hashlib.sha256(content).hexdigest():
                raise Fail("%s: the manifest size or SHA-256 of %s does not match the entry" % (label, name))
        frame = j("frames/1/frame.json")
        if frame["name"] != spec.support or frame["kind"] != "2d" or frame["exclusions"] != []:
            raise Fail("%s: the frame is %r, expected %r with no exclusion zone" % (label, frame["name"], spec.support))
        if frame["dimensions"] != {"width_mm": spec.support_mm, "height_mm": spec.support_mm}:
            raise Fail("%s: the frame is %r, expected a circle of %d mm" % (label, frame["dimensions"], spec.support_mm))
        layout = j("frames/1/layouts/1/layout.json")
        if layout["name"] != PATH_LAYOUT or layout["nail_count"] != RING_NAILS:
            raise Fail("%s: the layout is %r with %r nails" % (label, layout["name"], layout["nail_count"]))
        pts = [(n["x"], n["y"]) for n in j("frames/1/layouts/1/nails.json")["nails"]]
        if len(pts) != RING_NAILS or any(abs(math.hypot(x, y) - spec.ring_mm) > 0.01 for x, y in pts):
            raise Fail("%s: the layout does not hold %d nails on the circle of %d mm" % (label, RING_NAILS, spec.ring_mm))
        image = j("images/1/image.json")
        if image["name"] != PATH_IMAGE or image["width_px"] != PATH_IMAGE_PX or image["height_px"] != PATH_IMAGE_PX:
            raise Fail("%s: the image is %r, expected %r of %d px" % (label, image["name"], PATH_IMAGE, PATH_IMAGE_PX))
        for part in ("images/1/source.png", "images/1/target.png", "images/1/thumb.png"):
            if part not in names:
                raise Fail("%s: %s is missing" % (label, part))
        target = z.read("images/1/target.png")
        width, height = struct.unpack(">II", target[16:24])
        if target[:8] != b"\x89PNG\r\n\x1a\n" or target[12:16] != b"IHDR" or width != height or width != PATH_IMAGE_PX:
            raise Fail("%s: the target of the image is not a square PNG of %d px" % (label, PATH_IMAGE_PX))
        if len(j("spools.json")["spools"]) != 1:
            raise Fail("%s: the project does not hold one spool" % label)
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError, TypeError, struct.error) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    return len(pts)


def path_unsaved_bytes():
    """path/path-unsaved.loomora, the project of the string-run-unsaved scenario (see path_project_bytes)."""
    return path_project_bytes(PATH_UNSAVED_SPEC)


def check_path_unsaved(data):
    """path/path-unsaved.loomora read as check_path_project says. Returns the number of nails."""
    return check_path_project(data, PATH_UNSAVED_FIXTURES[0], PATH_UNSAVED_SPEC)


def check_engine_refused(data):
    """path/path-gpu-refused.loomora: a check_path_project of ENGINE_REFUSED_SPEC, with its spool of the string diameter, and a
    standard canvas (one pixel per string diameter, canvas.cpp) above GPU_MAX_PIXELS, so that every usable adapter refuses
    it. Returns the canvas size in pixels per side."""
    label, spec = ENGINE_REFUSED_FIXTURE, ENGINE_REFUSED_SPEC
    check_path_project(data, label, spec)
    try:
        spool = json.loads(zipfile.ZipFile(io.BytesIO(data)).read("spools.json").decode("utf-8"))["spools"][0]
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    if spool["diameter_mm"] != spec.string_mm:
        raise Fail("%s: the spool is %r mm, expected %r" % (label, spool["diameter_mm"], spec.string_mm))
    width_um, string_um = round(spec.support_mm * 1000), round(spec.string_mm * 1000)
    side = -(-width_um // string_um)   # ceil(width / pixel), the standard canvas of canvas_size
    if side * side <= GPU_MAX_PIXELS:
        raise Fail("%s: the standard canvas is %d x %d px, not above the %d px of the largest GPU buffer"
                   % (label, side, side, GPU_MAX_PIXELS))
    return side


# ---- the solid vector project (string-run-vector) ---------------------------------------------
# A square support of 100 mm with a solid shapes image of 64 x 64 px, black in its centred square of 50 mm (32 px) and
# white around it, the nail layout VECTOR_LAYOUT of 4 interior nails, 2 mm wide, the String PATH_STRING on the anchored
# nail set VECTOR_ANCHORED of the image (a hatching motif), and one spool of 0.2 mm. Written by vector_project_bytes(),
# checked by check_vector_project().
VECTOR_TITLE = "Solid vector"
VECTOR_SUPPORT = "Square 100"
VECTOR_SIDE_MM = 100
VECTOR_IMAGE = "Solid"
VECTOR_PX = 64
VECTOR_BLACK_PX = VECTOR_PX // 2       # 32 px, the 50 mm square of the 100 mm support
VECTOR_LAYOUT = "Vector layout"
VECTOR_NAILS_MM = ((-25, 0), (25, 0), (0, -25), (0, 25))
VECTOR_NAIL_MM = 2
VECTOR_MIN_DISTANCE_MM = 2
VECTOR_STRING_MM = 0.2
VECTOR_IMAGE_TYPE = "solid_shapes"
# The hatching of the anchored set of the image, and the set (ADR 0048: its rules name their image). The step is at least
# the minimum distance of the set and the spool diameter, which the core checks (core/src/placement/motif.cpp).
VECTOR_HATCH = OrderedDict([("angle_deg", 45.0), ("step_mm", 5.0)])
VECTOR_ANCHORED = OrderedDict([("placement", "motif"), ("max_nails", 300), ("seed", "a3f19c07e5b2d468"),
                               ("min_distance_mm", VECTOR_MIN_DISTANCE_MM), ("nail_diameter_mm", VECTOR_NAIL_MM),
                               ("motif", OrderedDict([("pattern", "hatching"), ("hatching", VECTOR_HATCH)]))])


def vector_png(side, black):
    """A grey PNG of side x side px, black (0) in the centred square of black px and white (255) around it, written with
    stored deflate blocks (the bytes do not depend on the zlib build)."""
    import gen_field_matrix as gfm
    lo, hi = (side - black) // 2, (side + black) // 2
    raw = bytearray()
    for y in range(side):
        raw.append(0)
        for x in range(side):
            raw.append(0 if lo <= x < hi and lo <= y < hi else 255)

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", side, side, 8, 0, 0, 0, 0))
            + chunk(b"IDAT", gfm._stored_zlib(bytes(raw))) + chunk(b"IEND", b""))


def vector_string_record():
    """The String PATH_STRING of the solid vector project: complete, with the compute object the format requires (the
    members of check_compute_path, core/src/jobs/jobs.cpp), so that the stored String is valid and Start is enabled before
    any edit. It takes the anchored set of its image (string_record), and its hatching mirrors the motif of that set, as
    the page writes it: the fill of a String is the pattern of its set."""
    rec = string_record(PATH_STRING, 1, None, 1)
    rec["compute"] = OrderedDict([("mode", "vector"), ("algorithm", "greedy"), ("fill_pattern", "hatching"),
                                  ("hatching", OrderedDict(VECTOR_HATCH)),
                                  ("max_length_m", 300.0), ("error_threshold_pct", 1), ("start_nail", None),
                                  ("line_count", 3000), ("resolution", "standard"), ("engine", "auto"),
                                  ("strategy", "sequential"), ("seed", 42), ("compare_strategies", False)])
    return rec


def vector_compute():
    """The compute.json of the solid vector project: the layout settings, the String PATH_STRING on the image 1 with no
    layout (the String takes the anchored set of the image), the image 1 of the type solid shapes, and that anchored set."""
    return OrderedDict([("version", 1), ("next_string_id", 2),
                        ("layouts", OrderedDict([("1", OrderedDict([("min_distance_mm", VECTOR_MIN_DISTANCE_MM),
                                                                   ("nail_diameter_mm", VECTOR_NAIL_MM)]))])),
                        ("strings", OrderedDict([("1", vector_string_record())])),
                        ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
                            [("type", VECTOR_IMAGE_TYPE)]))]))])),
                        ("anchored", OrderedDict([(str(NAILS_ANCHORED_SET),
                                                   OrderedDict([("image", 1)] + list(VECTOR_ANCHORED.items())))])),
                        ("next_anchored_id", NAILS_ANCHORED_SET + 1)])


def vector_project_bytes():
    """path/solid-vector.loomora, the project of string-run-vector (see the block above). Built with the entries of the
    field matrix (gen_field_matrix.assemble) and written by its write_loomora: the same bytes at every run."""
    import gen_field_matrix as gfm
    model = gfm.Model()
    png = vector_png(VECTOR_PX, VECTOR_BLACK_PX)
    gen = {"format": "png", "width": VECTOR_PX, "height": VECTOR_PX, "channels": 1}
    image = OrderedDict([("id", 1), ("name", VECTOR_IMAGE), ("color_mode", "gray"), ("shape", "square"),
                           ("width_px", VECTOR_PX), ("height_px", VECTOR_PX)] +
                          [(part, OrderedDict([("entry", "images/1/%s.png" % file), ("format", "png"), ("size", len(png))]))
                           for part, file in (("source", "source"), ("target", "target"), ("thumbnail", "thumb"))])
    model.images = [dict(case="vector", id=1, source=("png", png, gen), target=(png, gen), thumb=(png, gen), doc=image)]
    nails = [OrderedDict([("id", k), ("x", gfm.num(x)), ("y", gfm.num(y)),
                          ("diameter", VECTOR_NAIL_MM), ("kind", "interior")])
             for k, (x, y) in enumerate(VECTOR_NAILS_MM, 1)]
    layout = dict(case="vector", id=1, nails=OrderedDict([("nails", nails)]),
                  doc=OrderedDict([("id", 1), ("name", VECTOR_LAYOUT), ("frame", 1), ("nail_count", len(nails))]))
    model.frames = [dict(case="vector", id=1, mesh=None, mesh_light=None, mesh_src=None, layouts=[layout],
                         doc=OrderedDict([("id", 1), ("name", VECTOR_SUPPORT), ("kind", "2d"),
                                          ("dimensions", OrderedDict([("width_mm", VECTOR_SIDE_MM),
                                                                      ("height_mm", VECTOR_SIDE_MM)])),
                                          ("background", "#ffffff"),
                                          ("outline", gfm.shape("rectangle", VECTOR_SIDE_MM, VECTOR_SIDE_MM)),
                                          ("exclusions", []), ("surface", "plane")]))]
    typical = gfm.build_model()
    spool = typical.spools[typical.spool_cases.index("typical")]
    model.spools = [OrderedDict(spool, diameter_mm=VECTOR_STRING_MM)]
    model.spool_cases = ["typical"]
    entries = gfm.assemble(model, "typical", vector_compute())
    entries["manifest.json"]["json"]["title"] = VECTOR_TITLE
    buf = io.BytesIO()
    gfm.write_loomora(buf, entries)
    return buf.getvalue()


def check_vector_project(data):
    """path/solid-vector.loomora read with zipfile and json only: the zip (CRC-32 of every entry), the manifest (title,
    counts, size and SHA-256 of every entry), the 2D square support with no exclusion zone, the layout and its nails
    (inside the support, at least the minimum distance apart), the image (VECTOR_PX px, its target holds the black centre
    square and white around it), one spool of VECTOR_STRING_MM and compute.json, which holds the String on the anchored set of
    the image. Returns the number of nails."""
    label = VECTOR_FIXTURES[0]
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
        if z.testzip() is not None:
            raise Fail("%s: an entry fails its CRC-32" % label)
        names = set(z.namelist())

        def j(name):
            return json.loads(z.read(name).decode("utf-8"))
        man = j("manifest.json")
        want = {"frames": 1, "layouts": 1, "images": 1, "spools": 1, "results": 0}
        if man["title"] != VECTOR_TITLE or dict(man["counts"]) != want:
            raise Fail("%s: the title is %r and the counts are %r" % (label, man["title"], man["counts"]))
        if set(man["entries"]) != names - {"mimetype", "manifest.json"}:
            raise Fail("%s: the manifest lists %s, the archive holds %s" % (label, sorted(man["entries"]), sorted(names)))
        for name, entry in man["entries"].items():
            content = z.read(name)
            if entry["size"] != len(content) or entry["sha256"] != hashlib.sha256(content).hexdigest():
                raise Fail("%s: the manifest size or SHA-256 of %s does not match the entry" % (label, name))
        frame = j("frames/1/frame.json")
        side = {"width_mm": VECTOR_SIDE_MM, "height_mm": VECTOR_SIDE_MM}
        if frame["name"] != VECTOR_SUPPORT or frame["kind"] != "2d" or frame["exclusions"] != [] or frame["dimensions"] != side:
            raise Fail("%s: the frame is %r, expected %r of %r with no exclusion zone" % (label, frame["name"], VECTOR_SUPPORT, side))
        layout = j("frames/1/layouts/1/layout.json")
        if layout["name"] != VECTOR_LAYOUT or layout["nail_count"] != len(VECTOR_NAILS_MM):
            raise Fail("%s: the layout is %r with %r nails" % (label, layout["name"], layout["nail_count"]))
        pts = [(n["x"], n["y"]) for n in j("frames/1/layouts/1/nails.json")["nails"]]
        half = VECTOR_SIDE_MM / 2.0
        if len(pts) != len(VECTOR_NAILS_MM) or any(abs(x) > half or abs(y) > half for x, y in pts):
            raise Fail("%s: the layout does not hold %d nails inside the support" % (label, len(VECTOR_NAILS_MM)))
        for a in range(len(pts)):
            for b in range(a + 1, len(pts)):
                if math.hypot(pts[a][0] - pts[b][0], pts[a][1] - pts[b][1]) < VECTOR_MIN_DISTANCE_MM:
                    raise Fail("%s: two nails are closer than %d mm" % (label, VECTOR_MIN_DISTANCE_MM))
        image = j("images/1/image.json")
        if image["name"] != VECTOR_IMAGE or image["width_px"] != VECTOR_PX or image["height_px"] != VECTOR_PX:
            raise Fail("%s: the image is %r, expected %r of %d px" % (label, image["name"], VECTOR_IMAGE, VECTOR_PX))
        for part in ("images/1/source.png", "images/1/target.png", "images/1/thumb.png"):
            if part not in names:
                raise Fail("%s: %s is missing" % (label, part))
        if not vector_centre_black(z.read("images/1/target.png"), VECTOR_PX, VECTOR_BLACK_PX):
            raise Fail("%s: the target of the image is not black in its centred square of %d px" % (label, VECTOR_BLACK_PX))
        if len(j("spools.json")["spools"]) != 1 or j("spools.json")["spools"][0]["diameter_mm"] != VECTOR_STRING_MM:
            raise Fail("%s: the project does not hold one spool of %g mm" % (label, VECTOR_STRING_MM))
        if j("compute.json") != json.loads(json.dumps(vector_compute())):
            raise Fail("%s: compute.json is not the one of vector_compute" % label)
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError, TypeError, struct.error, zlib.error) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    return len(pts)


def vector_centre_black(png, side, black):
    """True when the grey PNG written by vector_png is black (0) in its centred square of black px and white (255) around it."""
    if png[:8] != b"\x89PNG\r\n\x1a\n" or png[24:25] != b"\x08" or png[25:26] != b"\x00":
        raise Fail("the target of the image is not an 8-bit grey PNG")
    length = struct.unpack(">I", png[33:37])[0]
    raw = zlib.decompress(png[41:41 + length])
    lo, hi = (side - black) // 2, (side + black) // 2
    for y in range(side):
        row = raw[y * (side + 1) + 1:(y + 1) * (side + 1)]
        for x in range(side):
            if row[x] != (0 if lo <= x < hi and lo <= y < hi else 255):
                return False
    return True



def warned_spools_bytes():
    """save/spools-over-threshold.loomora: the basic reference (tools/loomora_pyfmt.py) with SPOOLS_OVER_THRESHOLD spools, so
    that the one warning of the file is the count of spools above the threshold."""
    import loomora_pyfmt as pf
    project = pf.basic_project()
    project.set("spools.json", OrderedDict([("spools", [pf.spool(i, "Spool %d" % i)
                                                         for i in range(1, SPOOLS_OVER_THRESHOLD + 1)])]))
    return project.build()


def check_warned_spools(data):
    """save/spools-over-threshold.loomora read with tools/check_loomora.py: valid, with SPOOLS_OVER_THRESHOLD spools and one
    issue, a warn.count. Returns the number of spools."""
    import check_loomora as cl
    report = cl.check_bytes(data, WARNED_SPOOLS_FIXTURES[0])
    issues = [(i.severity, i.code) for i in report.issues]
    if not report.valid or issues != [("warning", "warn.count")]:
        raise Fail("%s: expected a valid project with the one warning warn.count, got %r" % (WARNED_SPOOLS_FIXTURES[0], issues))
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
        spools = len(json.loads(z.read("spools.json").decode("utf-8"))["spools"])
        counted = json.loads(z.read("manifest.json").decode("utf-8"))["counts"]["spools"]
    except (zipfile.BadZipfile, OSError, ValueError, KeyError) as e:
        raise Fail("%s is not a readable project: %s" % (WARNED_SPOOLS_FIXTURES[0], e))
    if spools != SPOOLS_OVER_THRESHOLD or counted != SPOOLS_OVER_THRESHOLD:
        raise Fail("%s holds %d spools (manifest: %d), expected %d" % (WARNED_SPOOLS_FIXTURES[0], spools, counted,
                                                                          SPOOLS_OVER_THRESHOLD))
    return spools


# ---- scenario text -------------------------------------------------------------------------------
def dumps_scenario(name, description, assumptions, files, steps, gpu_report=None, double_env=None, requires=None,
                   timeout_s=None):
    """The scenario text. gpu_report "unusable" or "software" adds the key that makes the UI test runner install that GPU
    report (UiTest/GpuReportSeam.cs).
    double_env (a dict of environment variables) adds the key that runs the scenario on the test-double build with them.
    requires (a requirement name, "gpu-engine") adds the key that the runner checks against the build (run_ui_tests.py).
    timeout_s (seconds) adds the key that gives the scenario its own timeout instead of the runner's default.
    """
    lines = ["{", '  "name": %s,' % json.dumps(name)]
    if timeout_s is not None:
        lines.append('  "timeout_s": %d,' % timeout_s)
    lines.append('  "description": %s,' % json.dumps(description))
    if gpu_report is not None:
        lines.append('  "gpu_report": %s,' % json.dumps(gpu_report))
    if double_env is not None:
        lines.append('  "double_env": %s,' % json.dumps(double_env))
    if requires is not None:
        lines.append('  "requires": %s,' % json.dumps(requires))
    lines.append('  "assumptions": [')
    lines.append(",\n".join("    " + json.dumps(a) for a in assumptions))
    lines.append("  ],")
    if files:
        lines.append('  "files": [')
        lines.append(",\n".join("    " + json.dumps(f) for f in files))
        lines.append("  ],")
    else:
        lines.append('  "files": [],')
    steps = with_report_checks(steps)
    lines.append('  "steps": [')
    lines.append(",\n".join("    " + json.dumps(s, ensure_ascii=False) for s in steps))
    lines.append("  ]")
    lines.append("}")
    return "\n".join(lines) + "\n"


def open_steps(path):
    return [{"pick": path},
            {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS}]


# The report window (ReportDialog, project.report-panel) opens after an Open that has a warning or an error, or the light
# profile. Each step that opens a project file checks it once the title is read: a clean file shows no window (the absence
# is looked up for REPORT_ABSENT_MS), a file with warnings shows exactly the warnings of the step, then the window is closed.
REPORT_PANEL = "project.report-panel"
REPORT_ABSENT_MS = 2000
REPORT_LOOKAHEAD = 12

# The exact report of the files that open with warnings: the rows of project.warnings-list, joined by line breaks.
# matrix/matrix.loomora (tools/gen_field_matrix.py, case typical) holds an entry the format does not define and a frame
# whose box is off the origin.
MATRIX_WARNINGS = ("warn.unknown_entry: the entry x-acme/notes.txt is not defined by this version of the format. It is kept "
                   "(x-acme/notes.txt)\n"
                   "warn.origin_offset: the bounding box of the frame is centred at x = 0.5 mm, not at the origin "
                   "(tolerance 0.01 mm) (frames/12/frame.json)")
# The light copies (no source image, no settings) and the warning corpus files: the exact report of each one.
KNOWN_WARNINGS = {"matrix/matrix.loomora": MATRIX_WARNINGS,
                  'refgen/multi-light.loomora': 'warn.light_project: this is a light copy: it has no source images and no settings and cannot be edited (manifest.json)',
                  'refgen/one.loomora': 'warn.light_project: this is a light copy: it has no source images and no settings and cannot be edited (manifest.json)',
                  'corpus/warning-warn.light_project.loomora': 'warn.light_project: this is a light copy: it has no source images and no settings and cannot be edited (manifest.json)',
                  'corpus/warning-warn.light_project-mesh3d.loomora': 'warn.light_project: this is a light copy: it has no source images and no settings and cannot be edited (manifest.json)',
                  'corpus/warning-warn.unknown_entry.loomora': 'warn.unknown_entry: the entry x-acme/note.txt is not defined by this version of the format. It is kept (x-acme/note.txt)',
                  'corpus/warning-warn.nail_distance.loomora': 'warn.nail_distance: nails 0 and 7 are 1 mm apart, closer than the sum of their radii (2 mm) (frames/1/layouts/1/nails.json)',
                  'corpus/warning-warn.timestamp.loomora': 'warn.timestamp: created_at 2026-02-31T00:00:00Z is not a real date and time (checked: days of the month, hour, minute, second 00-59) (manifest.json)',
                  'corpus/warning-warn.timestamp-leap-second.loomora': 'warn.timestamp: modified_at 2026-06-30T23:59:60Z is not a real date and time (checked: days of the month, hour, minute, second 00-59) (manifest.json)',
                  'corpus/warning-warn.timestamp-result.loomora': 'warn.timestamp: created_at 2025-02-29T09:30:00Z is not a real date and time (checked: days of the month, hour, minute, second 00-59) (results/1/result.json)',
                  'corpus/warning-warn.origin_offset.loomora': 'warn.origin_offset: the bounding box of the frame is centred at x = 10 mm, not at the origin (tolerance 0.01 mm) (frames/1/frame.json)',
                  'corpus/warning-warn.thumbnail_size.loomora': 'warn.thumbnail_size: the thumbnail is not a PNG within 256 x 256 px and 64 KiB (images/1/thumb.png)',
                  'corpus/warning-warn.unknown_entry-reserved.loomora': 'warn.unknown_entry: the entry x-loomora/jobs.json is not defined by this version of the format. It is kept (x-loomora/jobs.json)'}


def open_report_steps(steps, i):
    """The report check of the Open at index i of steps: the exact warnings of the file picked just before it, if known."""
    picked = None
    for j in range(i - 1, max(-1, i - 4), -1):
        if "pick" in steps[j]:
            picked = steps[j]["pick"]
            break
    return report_steps(KNOWN_WARNINGS.get(picked))


def report_steps(warnings=None):
    """The steps that check the report window after an Open: no window when warnings is None, else the window with the
    exact text warnings (the rows of project.warnings-list joined by line breaks), closed afterwards."""
    if warnings is None:
        return [{"expect_absent": REPORT_PANEL, "timeout_ms": REPORT_ABSENT_MS}]
    return [{"expect": "project.warnings-list", "value": warnings, "timeout_ms": OPEN_MS},
            {"invoke": "project.close-report-button"},
            {"expect_absent": REPORT_PANEL, "timeout_ms": REPORT_ABSENT_MS}]


def mentions_report(step):
    """True when the step checks the report window itself: its absence, its close, or a positive check of its lists.
    An absence of the errors or warnings list alone does not show the window, so it does not count."""
    if step.get("expect_absent") == REPORT_PANEL or step.get("expect_named") == REPORT_PANEL:
        return True
    if step.get("invoke") == "project.close-report-button":
        return True
    return step.get("expect") in ("project.warnings-list", "project.errors-list", "project.report-source-text")


PROJECT_OPEN = "project.open-project-button"
ACTION_KEYS = ("go", "pick", "invoke", "set", "answer", "wait", "expect_list", "expect_file", "expect_pdf_text",
               "timer", "timer_stop", "second_window")


def is_action(step):
    """A step that acts or reads the pages: once one comes after an Open, the window must already be checked."""
    return any(key in step for key in ACTION_KEYS)


def report_anchor(steps, i):
    """The index of the step after which the report check of the Open at i goes: the title expectation that follows the
    Open before the next action, else the Open itself. None when the Open is checked already: a report step comes
    before the next action (within REPORT_LOOKAHEAD steps), or right after the title expectation."""
    anchor = i
    for j in range(i + 1, min(len(steps), i + 1 + REPORT_LOOKAHEAD)):
        if mentions_report(steps[j]):
            return None
        if is_action(steps[j]):
            break
        if steps[j].get("expect") == "project.title-box":
            anchor = j
            if j + 1 < len(steps) and mentions_report(steps[j + 1]):
                return None
            break
    return anchor


def with_report_checks(steps):
    """The steps with the report check after each Open of a project file that has none already (see report_anchor)."""
    anchors = {}
    for i, step in enumerate(steps):
        if step.get("invoke") == PROJECT_OPEN:
            anchor = report_anchor(steps, i)
            if anchor is not None:
                anchors[anchor] = open_report_steps(steps, i)
    out = []
    for i, step in enumerate(steps):
        out.append(step)
        if i in anchors:
            out.extend(anchors[i])
    return out


def expect_pdf_text(path, text):
    """The expect_pdf_text step: one content stream of the PDF file path holds the text (the runner inflates them)."""
    return {"expect_pdf_text": {"path": path, "text": text}}


def rows(items, details=None):
    """The rows of an expect_list: the name, then the detail the page shows under or next to it (when it has one)."""
    if details is None:
        return [[x] for x in items]
    return [[x, d] if d else [x] for x, d in zip(items, details)]


def expected_pages(path, exp, clean=False, close_report=False):
    """The steps that open a file and read its pages. clean: the file has no error and no warning, so no report is shown.
    close_report: the file shows the report popup (a light project), which is modal and is closed after the pages are read."""
    steps = open_steps(path)
    steps.append({"expect": "project.title-box", "value": exp["title"], "timeout_ms": OPEN_MS})
    steps.append({"expect_absent": "project.errors-list"})
    if clean:
        steps.append({"expect_absent": "project.report-panel"})
    frame_rows = [[name, DETAIL_3D] if is_3d else [name] for name, is_3d in exp["frames"]]
    workshop = [(r[0], facts) for r, facts in zip(exp["results"], exp["result_facts"]) if not r[1]]
    steps += [{"go": "shell.nav-images"},
              {"expect_list": "images.image-list", "rows": rows(exp["images"], exp["image_details"])},
              {"go": "shell.nav-supports"}, {"expect_list": "supports.support-list", "rows": frame_rows},
              {"go": "shell.nav-spools"},
              {"expect_list": "spools.spool-list", "rows": rows(exp["spools"], exp["spool_details"]), "timeout_ms": SPOOL_ROWS_MS},
              {"go": "shell.nav-workshop"},
              {"expect_list": "workshop.available-list", "rows": rows([n for n, _ in workshop], [f for _, f in workshop])},
              {"expect_file": path, "check": "same-bytes"}]
    # A file with an exact report (KNOWN_WARNINGS) is closed right after its Open (report_steps), not here.
    if close_report and path not in KNOWN_WARNINGS:
        steps.append({"invoke": "project.close-report-button"})
    return steps


def gen_open_valid(cases):
    names = refgen_names()
    missing = [n for n in names if n not in REFGEN]
    extra = [n for n in REFGEN if n not in names]
    if missing or extra:
        raise Fail("refgen.cpp names %s but the table REFGEN has %s (missing %s, unknown %s)"
                   % (names, sorted(REFGEN), missing, extra))
    files, steps, count = [], [], 0
    for name in names:
        path = "refgen/%s.loomora" % name
        files.append(path)
        exp = REFGEN[name]
        if name == "basic":  # the composed file (add_basic_string) holds the image type of its Portrait
            exp = dict(exp, image_details=[BASIC_IMAGE_TEXT + ", " + d for d in exp["image_details"]])
        steps += expected_pages(path, exp, clean=name == "basic", close_report=not exp["editable"])
        count += 1
    for c in cases:
        if c.kind not in ("valid", "warning"):
            continue
        meta = c.meta()
        if c.kind == "warning" and (not meta["code"] or meta["severity"] != "warning"):
            raise Fail("corpus file %s is a warning file without a warning code" % c.filename)
        path = "corpus/" + c.filename
        files.append(path)
        exp = describe(c.build())
        steps += expected_pages(path, exp, clean=c.kind == "valid" and exp["editable"],
                                close_report=c.kind == "valid" and not exp["editable"])
        if c.kind == "warning" and path not in KNOWN_WARNINGS:
            raise Fail("%s is a warning file without its exact report in KNOWN_WARNINGS" % path)
        count += 1
    assumptions = [
        "the run takes about 250 s (414 steps): timeout_s gives it 600 s, instead of the 120 s default of tools/run_ui_tests.py",
        "the files are fixtures: python tools/gen_ui_scenarios.py --fixtures [--refgen <loomora_refgen>] writes them into tests/ui/fixtures/ (refgen/ for the outputs of loomora_refgen, corpus/ for tools/gen_invalid_corpus.py). They are not committed",
        "every file is opened with Open in the title bar. A file that was not edited is not unsaved, so no prompt appears between two files",
        "the report popup is shown only for a file with an error, a warning or a light profile: a clean full file (refgen basic, the valid full corpus files) shows no report (project.report-panel is absent), and project.errors-list is absent when the file has no error. A warning-only file lists its code in project.warnings-list",
        "a row of expect_list is the list of the cells the page shows for one item: the name, then its detail when it has one (Images: the size, Spools: colour, diameter and length, Workshop: steps and spools, 3D frames: '3D, planned'), each read from the file itself by tools/gen_ui_scenarios.py",
        "the report popup is read when it opens and closed before the next step (it is modal)",
        "the Supports list shows every item, a 3D one read-only. The Workshop available list shows only the results of 2D frames (a result of a 3D frame is not offered to the workshop, FR-013)",
        "same-bytes: opening a file leaves its bytes and modification time unchanged (FR-004)",
        "expected content of a corpus file is read from the file itself by tools/gen_ui_scenarios.py. The one of a refgen reference is its REFGEN table, checked against the real outputs by --refgen-dir",
    ]
    desc = ("Every loomora_refgen reference (%s), every valid-* and every warning-* file of the corpus opens and each page lists the "
            "expected items. %d files." % (", ".join(names), count))
    return count, dumps_scenario("open-valid", desc, assumptions, files, steps, timeout_s=600)


def expected_code(meta):
    """The text the error list must hold: the code of the contract table, or the family prefix ("schema.") when the
    contract does not name the sub-code (corpus.json `contract_code` is false), as tools/check_cli_validate.py reads it."""
    if meta.get("contract_code"):
        return meta["code"]
    if meta["code"] == "schema.number":  # the library reports a non-finite number as num.not_finite (check_cli_validate.py)
        return "num.not_finite"
    return (meta.get("family") or meta["code"].split(".")[0]) + "."


def gen_open_invalid(cases):
    files = [CURRENT]
    steps = open_steps(CURRENT)
    steps.append({"expect": "project.title-box", "value": CURRENT_TITLE, "timeout_ms": OPEN_MS})
    count = 0
    for c in cases:
        if c.kind not in ("invalid", "hostile"):
            continue
        meta = c.meta()
        if not meta["code"] or meta["severity"] != "error":
            raise Fail("corpus file %s has no expected issue code (code %r, severity %r)"
                       % (c.filename, meta["code"], meta["severity"]))
        path = "corpus/" + c.filename
        files.append(path)
        steps += [{"pick": path},
                  {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS},
                  {"expect": "project.errors-list", "contains": expected_code(meta), "timeout_ms": OPEN_MS},
                  {"expect": "project.title-box", "value": CURRENT_TITLE},
                  {"expect_file": path, "check": "same-bytes"},
                  {"invoke": "project.close-report-button"}]
        count += 1
    steps.append({"expect_no_file": "*.tmp-*"})
    assumptions = [
        "the files are fixtures written by python tools/gen_ui_scenarios.py --fixtures into tests/ui/fixtures/corpus/ (not committed)",
        "the current project is " + CURRENT + " (title " + CURRENT_TITLE + ", not edited, so no unsaved-changes prompt). After each refused file the title is read back unchanged",
        "the code expected for a file is the code of the corpus index (tools/gen_invalid_corpus.py) when the contract names it (contract_code). Otherwise only its family prefix is expected (for example schema.), because the sub-codes of the zip, manifest, schema, seq and mesh families are written in the report as the backend names them (the rule of tools/check_cli_validate.py)",
        "contains on a list id compares a part of the rows' texts joined by line breaks (the contract states it for an InfoBar message: the same step is read on the report lists, whose rows are texts that carry the issue code)",
        "close-report clears the report so that a code left by the previous file cannot satisfy the next check",
        "same-bytes: a refused file is left as it was (bytes and modification time)",
        "no temporary file is left in the work directory by a refusal",
    ]
    desc = ("Every invalid-* and hostile-* file of the corpus is refused with the expected issue code in the report. The open project "
            "stays the same. %d files." % count)
    return count, dumps_scenario("open-invalid", desc, assumptions, files, steps)


def gen_roundtrip_matrix():
    """roundtrip-matrix.json, from the values file tests/ui/matrix-values.json (tools/gen_roundtrip_scenario.py)."""
    import gen_roundtrip_scenario as grs
    description, assumptions, files, steps = grs.build()
    return len(files), dumps_scenario("roundtrip-matrix", description, assumptions, files, steps, timeout_s=1500)


# ---- the Support, Images and String scenarios (spec 014, T012) -------------------------------------
# name, description, assumptions (the expected results), files and steps of each scenario: dumps_scenario writes them.
# The row menus of the lists are named by the id of the item: supports.support<N>-actions-button, images.image<N>-actions-button.
NAILS_IMPORTED_IMAGE = 3    # the id that "+" gives the image it imports into NAILS_PATH (the project holds the images 1 and 2)
NAILS_IMAGE_FILE = IMAGE_FIXTURES[0]
NAILS_SETUP_ASSUMPTION = ("fixture nails/nails-project.loomora (written by python tools/gen_ui_scenarios.py --fixtures, not "
                          "committed): the support Square 50 (id 1) with the fixed nail sets Nailing area 1 (4 nails) and Nailing "
                          "area 2 (6 nails), the support Circle 200 (id 2) with no fixed nail set, the images Portrait (a photograph, "
                          "id 1) and Shapes (solid shapes with anchored rules, id 2), the Strings Portrait rectangle, Portrait circle "
                          "and Shapes on circle, and one spool")


def edit_support(n):
    """Opens the editor of the support of id n from its row menu."""
    return [{"invoke": "supports.support%d-actions-button" % n, "timeout_ms": 10000}, {"invoke": "supports.edit-menu-item"}]


def edit_image(n):
    """Opens the editor of the image of id n from its row menu."""
    return [{"invoke": "images.image%d-actions-button" % n, "timeout_ms": 10000}, {"invoke": "images.edit-menu-item"}]


def import_image_steps():
    """Goes to the Images list and imports NAILS_IMAGE_FILE with "+": the editor opens on Source, and Anchored nails is then shown."""
    return [{"go": "shell.nav-images"}, {"pick": NAILS_IMAGE_FILE},
            {"invoke": "images.import-image-button", "timeout_ms": 10000},
            {"expect_enabled": "images.edit-name-box", "timeout_ms": 10000},
            {"go": "images.tab-anchored", "timeout_ms": 10000},
            {"invoke": "images.anchored-add-set-button", "timeout_ms": 10000},
            {"expect_enabled": "images.anchored-fill-combo", "timeout_ms": 10000}]



NAILS_SCENARIOS = (
    (
        "support-fixed-nails-tabs",
        "US1 of spec 014, FR-003, FR-004 and FR-008: the support editor opens on Shape, the Fixed nails sub-tab lists the fixed nail "
        "sets of the support, and a stored set is read only. Both sub-tabs show one stage of the support: Shape draws the support "
        "alone, Fixed nails adds the nailing area and the nails of the chosen set. Nothing is saved: the file keeps its bytes.",
        [
            NAILS_SETUP_ASSUMPTION,
            "FR-003: the sub-tabs are supports.tab-shape and supports.tab-fixed-nails, in this order, and Shape holds the name box "
            "(supports.name-box)",
            "FR-008: a stored fixed nail set is read only: its nailing area combo (supports.fixed-area-combo) is disabled, and - "
            "(supports.fixed-remove-set-button) stays available",
            "the fixed nail sets are in the dropdown supports.fixed-set-combo, which opens on the first set of the support",
            "the stage supports.stage is the one stage of the editor. On Shape it is named after the size of the support and draws "
            "no nailing area (supports.nailing-area) and no nails (supports.nails): JobStage collapses both while it has none. On "
            "Fixed nails it draws the nailing area and the 4 nails of Nailing area 1",
            "expect_file same-bytes: no value is changed and nothing is saved",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [{"go": "shell.nav-supports"}] + edit_support(1) + [
            {"expect_enabled": "supports.tab-shape", "timeout_ms": 10000},
            {"expect_enabled": "supports.tab-fixed-nails"},
            {"expect_enabled": "supports.name-box"},
            {"expect": "supports.stage", "contains": "Support ", "timeout_ms": 10000},
            {"expect_absent": "supports.nailing-area", "timeout_ms": 1000},
            {"expect_absent": "supports.nails", "timeout_ms": 1000},
            {"go": "supports.tab-fixed-nails"},
            {"expect": "supports.fixed-set-combo", "value": NAILS_NAILING_AREA_RECT, "timeout_ms": 10000},
            {"set": "supports.fixed-set-combo", "value": NAILS_NAILING_AREA_RECT},
            {"expect": "supports.fixed-set-combo", "value": NAILS_NAILING_AREA_RECT},
            {"expect": "supports.nailing-area", "timeout_ms": 10000},
            {"expect": "supports.nails", "timeout_ms": 10000},
            {"expect_disabled": "supports.fixed-area-combo"},
            {"expect_enabled": "supports.fixed-remove-set-button"},
            {"go": "supports.tab-shape"},
            {"expect_absent": "supports.nails", "timeout_ms": 2000},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "images-plus-import",
        "US2 of spec 014, FR-010: the + button imports an image and opens its editor on Source, where Anchored nails shows no choice in its "
        "Fill list (the placeholder Choose a fill), with no choice to make. The title closes the editor at once. Remove in the row menu "
        "removes the new image.",
        [
            NAILS_SETUP_ASSUMPTION,
            "fixture images/exif-orientation-6.jpg (written by --fixtures) is the file that the picker returns",
            "the new image takes the id %d" % NAILS_IMPORTED_IMAGE,
            "FR-010: the editor opens on Source (images.edit-name-box). A new image has no anchored nail set: on Anchored nails "
            "(images.tab-anchored), images.anchored-add-set-button adds one, whose Fill list (images.anchored-fill-combo, the "
            "placeholder Choose a fill) has no fill chosen. A set with no fill holds no rules, so the title (shell.page-title-button) "
            "closes the editor at once",
            "Remove (images.remove-menu-item) of the row lists the anchored nail set of the new image in the dependents dialog, "
            "whose dependents.confirm-button removes the image, and the list has no row %d" % NAILS_IMPORTED_IMAGE,
            "expect_file same-bytes: the import and the removal save nothing to the project file",
        ],
        [NAILS_PATH, NAILS_IMAGE_FILE],
        open_steps(NAILS_PATH) + import_image_steps() + [
            {"expect": "images.anchored-fill-combo", "value": ""},
            {"invoke": "shell.page-title-button"},
            {"expect_enabled": "images.import-image-button", "timeout_ms": 10000},
            {"invoke": "images.image%d-actions-button" % NAILS_IMPORTED_IMAGE, "timeout_ms": 10000},
            {"invoke": "images.remove-menu-item"},
            {"invoke": "dependents.confirm-button", "timeout_ms": 10000},
            {"expect_enabled": "images.import-image-button", "timeout_ms": 10000},
            {"expect_absent": "images.image%d-actions-button" % NAILS_IMPORTED_IMAGE},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "images-anchored-rules",
        "US2 of spec 014, FR-013 to FR-015: an Edge fill chosen on a new image fills its maximum with the default 500, an empty maximum "
        "keeps the editor open, and a valid maximum is kept with the image on Back. No nail is placed on this sub-tab. The Edge and "
        "Nails controls stay enabled after a value change (the preview run does not turn them off), and the minimum distance defaults "
        "to 10 mm.",
        [
            NAILS_SETUP_ASSUMPTION,
            "fixture images/exif-orientation-6.jpg (written by --fixtures) is the file that the picker returns",
            "the new image takes the id %d" % NAILS_IMPORTED_IMAGE,
            "FR-015: choosing Edge fills images.anchored-max-number with 500",
            "US2 AS6: an empty maximum refuses Back, so the editor stays open with the maximum enabled",
            "FR-013: the rules saved on Back come back when the image is edited again: Edge and a maximum of 300",
            "expect_file same-bytes: Back changes the project in memory only, the file keeps its bytes",
        ],
        [NAILS_PATH, NAILS_IMAGE_FILE],
        open_steps(NAILS_PATH) + import_image_steps() + [
            {"set": "images.anchored-fill-combo", "value": "Edge"},
            {"expect": "images.anchored-min-distance-number", "value": 10, "timeout_ms": 10000},
            {"set": "images.anchored-diameter-number", "value": 1.2},
            {"expect_enabled": "images.anchored-diameter-number", "timeout_ms": 10000},
            {"expect_enabled": "images.anchored-set-combo", "timeout_ms": 10000},
            {"expect": "images.anchored-max-number", "value": 500},
            {"set": "images.anchored-max-number", "value": ""},
            {"invoke": "shell.page-title-button"},
            {"expect_enabled": "images.anchored-max-number"},
            {"set": "images.anchored-max-number", "value": 300},
            {"invoke": "shell.page-title-button"},
            {"expect_enabled": "images.import-image-button", "timeout_ms": 10000},
        ] + edit_image(NAILS_IMPORTED_IMAGE) + [
            {"go": "images.tab-anchored"},
            {"expect": "images.anchored-fill-combo", "value": "Edge"},
            {"expect": "images.anchored-max-number", "value": 300},
            {"invoke": "shell.page-title-button"},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "images-customisation",
        "US4 of spec 014, FR-011 and FR-012: the Customisation sub-tab of an image holds its orientation and tone groups. Rotate left "
        "reads -90 degrees, a tone change is shown, and Reset all edits restores the rotation and the tones to their defaults.",
        [
            NAILS_SETUP_ASSUMPTION,
            "FR-011: Rotate left (images.rotate-left-button) gives a rotation of -90 degrees (images.rotation-slider)",
            "FR-011: Reset all edits (images.reset-edits-button) restores the rotation and the brightness to 0",
            "the Orientation and Tone groups are collapsed by default (contracts/ui.md section 3): each is opened by invoke on its "
            "section id before its controls are read",
            "expect_file same-bytes: no edit is saved",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [{"go": "shell.nav-images"}] + edit_image(2) + [
            {"go": "images.tab-customisation"},
            {"expect_enabled": "images.orientation-section", "timeout_ms": 10000},
            {"invoke": "images.orientation-section"},
            {"invoke": "images.rotate-left-button"},
            {"expect": "images.rotation-slider", "value": -90},
            {"invoke": "images.tone-section"},
            {"set": "images.brightness-slider", "value": 20},
            {"expect": "images.brightness-slider", "value": 20},
            {"invoke": "images.reset-edits-button"},
            {"expect": "images.rotation-slider", "value": 0},
            {"expect": "images.brightness-slider", "value": 0},
            {"go": "images.tab-source"},
            {"expect_enabled": "images.edit-name-box"},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "string-exclusive-source",
        "US3 of spec 014, FR-019, FR-020 and FR-026: a String on a support with fixed nail sets takes one of them, and a String on a "
        "support with no fixed nail set takes the anchored nails of its image, and its Start button is enabled.",
        [
            NAILS_SETUP_ASSUMPTION,
            "US3 AS2: Portrait circle takes the support Square 50 with its fixed nail set Nailing area 2, and Shapes on circle takes "
            "Circle 200 with the image Shapes, which has anchored nails",
            "FR-020: on Shapes on circle the Fixed nail set dropdown (string.fixed-set-combo) is disabled and empty, because the image "
            "Shapes has anchored nails and a String takes one nail source",
            "FR-026: on Shapes on circle, Start (string.start-button) is enabled on the Run sub-tab",
            "expect_file same-bytes: no String is saved by these steps",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [{"go": "shell.nav-string"}] + [
            {"expect_enabled": "string.add-button", "timeout_ms": 10000},
            {"set": "string.string-list", "value": "Portrait circle"},
            {"expect": "string.name-box", "value": "Portrait circle", "timeout_ms": 10000},
            {"expect": "string.support-combo", "value": NAILS_SUPPORT_A},
            {"expect": "string.fixed-set-combo", "value": NAILS_NAILING_AREA_CIRCLE},
            {"expect_enabled": "string.image-combo"},
            {"invoke": "shell.page-title-button"},
            {"set": "string.string-list", "value": "Shapes on circle"},
            {"expect": "string.name-box", "value": "Shapes on circle"},
            {"expect": "string.support-combo", "value": NAILS_SUPPORT_B},
            {"expect": "string.image-combo", "value": NAILS_SOLID_ENTRY},
            {"expect_disabled": "string.fixed-set-combo"},
            {"go": "string.tab-run"},
            {"expect_enabled": "string.start-button"},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "support-delete-confirmation",
        "FR-043 of spec 014: removing a support asks first. Cancel deletes nothing, and Remove all deletes the support with the items "
        "that depend on it.",
        [
            NAILS_SETUP_ASSUMPTION,
            "the support Square 50 is used by the Strings Portrait rectangle and Portrait circle, and owns the fixed nail sets Nailing "
            "area 1 and Nailing area 2: the dependents dialog lists them by name",
            "Cancel (dependents.cancel-button) leaves the support in the list",
            "Remove all (dependents.confirm-button) removes the support, its row is gone and Circle 200 stays",
            "expect_file same-bytes: the removal is not saved",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [{"go": "shell.nav-supports"}] + [
            {"invoke": "supports.support1-actions-button", "timeout_ms": 10000},
            {"answer": "Cancel"},
            {"invoke": "supports.remove-menu-item"},
            {"expect_enabled": "supports.support1-actions-button", "timeout_ms": 10000},
            {"invoke": "supports.support1-actions-button"},
            {"answer": "Remove all"},
            {"invoke": "supports.remove-menu-item"},
            {"expect_absent": "supports.support1-actions-button", "timeout_ms": 10000},
            {"expect_enabled": "supports.support2-actions-button"},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),    (
        "images-plus-choice-saved-later",
        "US2 of spec 014, FR-010, with the case of nails-unsaved-image: an image imported with + is kept in the project in memory "
        "without a save, and the import shows no notice. The Fill list has no choice by default (its placeholder Choose a fill). "
        "The choice made, Edge, is stored at once, and Back then lists the image. "
        "The file on disk keeps its bytes, and the choice shows when the image is edited again.",
        [
            NAILS_SETUP_ASSUMPTION,
            "fixture images/exif-orientation-6.jpg (written by --fixtures) is the file that the picker returns, and the new image takes "
            "the id %d" % NAILS_IMPORTED_IMAGE,
            "shell.notice-bar is hidden before the import and after it: the Images list is the feedback",
            "FR-010: the Fill list shows no choice by default (images.anchored-fill-combo, its placeholder Choose a fill), and the choice "
            "made (Edge) is stored at once",
            "expect_file same-bytes: the import and Back change the project in memory only, the file keeps its bytes",
        ],
        [NAILS_PATH, NAILS_IMAGE_FILE],
        open_steps(NAILS_PATH) + [{"expect_absent": "shell.notice-bar"}] + import_image_steps() + [
            {"expect_absent": "shell.notice-bar"},
            {"set": "images.anchored-fill-combo", "value": "Edge"},
            {"invoke": "shell.page-title-button"},
            {"expect_enabled": "images.image%d-actions-button" % NAILS_IMPORTED_IMAGE, "timeout_ms": 10000},
            {"invoke": "images.image%d-actions-button" % NAILS_IMPORTED_IMAGE, "timeout_ms": 10000},
            {"invoke": "images.edit-menu-item"},
            {"go": "images.tab-anchored"},
            {"expect": "images.anchored-fill-combo", "value": "Edge", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
)


def gen_nails():
    """The Support, Images and String scenarios (spec 014), as {file name: (file count, text)}."""
    out = {}
    for name, description, assumptions, files, steps in NAILS_SCENARIOS + COVERAGE_SCENARIOS:
        out[name + ".json"] = (len(files), dumps_scenario(name, description, assumptions, files, steps))
    return out


# ---- the engine time rule of spec 009 (the engine line of the String Run and Parameters, see string-engine-*.json) ----
def engine_time_text(elapsed_ms):
    """The time after a run: seconds with one decimal below one minute ("59.9 s"), else minutes and seconds
    ("1 min 1 s"). Digits past the shown ones are cut, not rounded. Raises ValueError unless elapsed_ms is a
    whole, non-negative number of milliseconds."""
    if type(elapsed_ms) is not int or elapsed_ms < 0:
        raise ValueError("elapsed_ms must be a whole number of milliseconds, not %r" % (elapsed_ms,))
    if elapsed_ms < 60000:
        tenths = elapsed_ms // 100
        return "%d.%d s" % (tenths // 10, tenths % 10)
    minutes, seconds = divmod(elapsed_ms // 1000, 60)
    return "%d min %d s" % (minutes, seconds)


def engine_time_refused(value):
    """True when engine_time_text refuses the value."""
    try:
        engine_time_text(value)
    except ValueError:
        return True
    return False


def check_engine_time():
    """engine_time_text gives the expected text on every edge value and refuses a float, a negative and a bool.
    Returns the number of edge values."""
    for elapsed_ms, text in ENGINE_TIME_CASES:
        got = engine_time_text(elapsed_ms)
        if got != text:
            raise Fail("engine_time_text(%d) is %r, expected %r" % (elapsed_ms, got, text))
    for bad in (59.94, -1, True):
        if not engine_time_refused(bad):
            raise Fail("engine_time_text accepts %r" % (bad,))
    return len(ENGINE_TIME_CASES)


# ---- the String scenarios (spec 014, T012): the String tab with its Data, Parameters and Run sub-tabs ---------------
# They replace the Compute path scenarios (compute-*.json, deleted) and the engine scenarios of spec 009
# (compute-engine-*.json, deleted). The engine line (GPU or CPU) is on the Parameters sub-tab of the String tab.
# The ids that the scenarios name are those of contracts/ui.md, section 4, and of tests/ui/automation-ids.md (String section).
# The run state is read from the text of string.start-button (run_idle_steps, run_running_steps): one button, Start
# while no run is in progress, Stop while one is. A finished run and a stopped run both read Start. A finished run is
# saved in the project, a stopped run is not. The text reads Stop from the moment the click starts the run, before the
# nail rules are saved: run_idle_steps after an invoke waits for the end of the run. The lines shown and the colour are
# read from the name of string.path-strings, a child of the stage.
# Open point (T014): contracts/ui.md has no id for the lines shown or the support fill.
def run_idle_steps(timeout_ms):
    """No run in progress: the button reads Start and is enabled. The text is waited for, so this also waits for a run to end."""
    return [{"expect": "string.start-button", "value": "Start", "timeout_ms": timeout_ms}, {"expect_enabled": "string.start-button"}]


def run_running_steps(timeout_ms):
    """A run in progress: the button reads Stop and is enabled."""
    return [{"expect": "string.start-button", "value": "Stop", "timeout_ms": timeout_ms}, {"expect_enabled": "string.start-button"}]


ENGINE_DOUBLE_ENV = {"string-engine-auto-cpu": {"LOOMORA_TEST_GPU_REPORT": "unusable"},
                     "string-engine-forced-gpu-refused": {"LOOMORA_TEST_GPU_MEMORY_BYTES": "9500000000"}}
# The engine scenarios that run with the unusable GPU report installed by the test runner (UiTest/GpuReportSeam.cs).
UNUSABLE_GPU_SCENARIOS = ("string-engine-gpu-unusable", "string-engine-auto-cpu")
# The engine scenarios that run on the software adapter (WARP), which the test runner installs (UiTest/GpuReportSeam.cs),
# so that they run on a machine without a graphics card.
SOFTWARE_GPU_SCENARIOS = ("string-engine-gpu-usable", "string-engine-forced-gpu-refused")
# The scenarios that need a build with the GPU engine: the runner skips them, with the reason, on a build without it.
GPU_ENGINE_SCENARIOS = ("string-engine-gpu-usable",)
def string_open_steps(path, name):
    """The steps that open the project at path and select the String name on the String list (contracts/ui.md, section 4)."""
    return open_steps(path) + [{"go": "shell.nav-string"}, {"set": "string.string-list", "value": name},
                               {"expect": "string.name-box", "value": name, "timeout_ms": 10000}]


def string_engine_steps(path):
    """The steps that open the String PATH_STRING of the project at path and its Quality and engine section on Parameters."""
    return string_open_steps(path, PATH_STRING) + [{"go": "string.tab-parameters"},
                                                   {"invoke": "string.quality-and-engine-section"}]


def string_engine_gpu_usable():
    description = ("String tab engine control with a usable GPU (spec 009, US2, on the Parameters sub-tab of spec 014): Auto "
                   "chooses the GPU, the text before the run names it, GPU can be chosen, and the text after the run names the GPU "
                   "and the time.")
    assumptions = [
        "the scenario key gpu_report is software: the test runner installs a usable report of the software adapter (WARP, "
        "Microsoft Basic Render Driver) and the run names it, so the GPU engine runs on any machine, a hosted runner "
        "without a graphics card included (spec 009, research D9 and D12). The hardware adapter is the subject of the "
        "hardware tests of the core.",
        "the run asks for 50 lines (string.lines-number): WARP draws a few lines per second on a small machine.",
        "the page opens on Auto, so the text before the run is Engine: GPU (<adapter>). The adapter name is not known to "
        "this tool: each expect checks the fixed part of the text with contains.",
        "the first expect waits for the capability answer: Checking the graphics card... shows until it comes. The 10 s "
        "timeout covers the shader compile (0.1 to 1 s).",
        "the String PATH_STRING of the fixture path-reference.loomora is selected on the String list, then its Parameters "
        "sub-tab opens the Quality and engine section (string.quality-and-engine-section, collapsed by default), which holds "
        "the engine control (string.engine-combo) and its line (string.engine-text). Start is on the Run sub-tab.",
        "the GPU item is checked by setting it: the set must succeed and the text must then name the GPU.",
        "after the run the text is Engine: GPU (<adapter>), <time>. The time is not known to this tool: the time rule "
        "is checked by engine_time_text, not by this scenario.",
        "Engine requested and Engine used in the parameters of the saved result are not checked: the parameters view has "
        "no automation id yet (open point), so no step names it.",
    ]
    steps = string_engine_steps(ENGINE_FIXTURE) + [
        {"expect": "string.engine-text", "contains": "Engine: GPU (", "timeout_ms": 10000},
        {"expect": "string.engine-combo", "value": "Auto"},
        {"set": "string.engine-combo", "value": "GPU"},
        {"expect": "string.engine-combo", "value": "GPU"},
        {"expect": "string.engine-text", "contains": "Engine: GPU (", "timeout_ms": 10000},
        {"set": "string.lines-number", "value": 50},
        {"go": "string.tab-run"},
        {"expect_enabled": "string.start-button"},
        {"invoke": "string.start-button", "timeout_ms": 10000},
        *run_idle_steps(60000),
        {"go": "string.tab-parameters"},
        {"expect": "string.engine-text", "contains": "Engine: GPU (", "timeout_ms": 10000},
        {"expect": "string.engine-text", "contains": "), ", "timeout_ms": 10000},
    ]
    return "string-engine-gpu-usable", description, assumptions, [ENGINE_FIXTURE], steps


def string_engine_gpu_unusable():
    description = ("String tab engine control with no usable GPU (spec 009, US2, on the Parameters sub-tab of spec 014): Auto "
                   "falls back to the CPU and the text gives the reason, CPU can be chosen with its exact text, and the run goes "
                   "on the CPU.")
    assumptions = [
        "the scenario key gpu_report is unusable: before the first step the test runner replaces the report of "
        "loomora_path_gpu_info that the page reads by an unusable one, whatever the machine has. This is a test-only seam of "
        "the runner, the product code reads no test flag.",
        "the GPU item is disabled, with the reason of the report as its tooltip and as the text under the control. The "
        "tooltip sits on the item and no step reads a combo item, so only the text is checked (open point).",
        "the reason is the report's reason, one line. Its text is not known to this tool: the expect reads the fixed part "
        "Engine: CPU. with contains.",
        "after a run on the CPU chosen by hand the text is Engine: CPU, <time>. No reason follows, because CPU was not "
        "chosen by Auto. The time is checked by engine_time_text, not by this scenario.",
        "the String PATH_STRING is selected and its Quality and engine section opened, as in string-engine-gpu-usable.json.",
    ]
    steps = string_engine_steps(ENGINE_FIXTURE) + [
        {"expect": "string.engine-combo", "value": "Auto"},
        {"expect": "string.engine-text", "contains": "Engine: CPU. ", "timeout_ms": 10000},
        {"go": "string.tab-run"},
        {"expect_enabled": "string.start-button"},
        {"go": "string.tab-parameters"},
        {"set": "string.engine-combo", "value": "CPU"},
        {"expect": "string.engine-combo", "value": "CPU"},
        {"expect": "string.engine-text", "value": "Engine: CPU."},
        {"go": "string.tab-run"},
        {"invoke": "string.start-button", "timeout_ms": 10000},
        *run_idle_steps(60000),
        {"go": "string.tab-parameters"},
        {"expect": "string.engine-text", "contains": "Engine: CPU, ", "timeout_ms": 10000},
    ]
    return "string-engine-gpu-unusable", description, assumptions, [ENGINE_FIXTURE], steps


def string_engine_auto_cpu():
    description = ("String tab engine control on Auto with no usable GPU (spec 009, US2, Auto on the CPU): the text before the run "
                   "is Engine: CPU. with the reason, and the text after the run is Engine: CPU, with the time and the reason.")
    assumptions = [
        "the scenario key gpu_report is unusable, as in string-engine-gpu-unusable.json: the test runner replaces the report "
        "that the page reads by an unusable one before the first step (test-only seam), whatever the machine has.",
        "the key double_env sets LOOMORA_TEST_GPU_REPORT to unusable on the test-double build (tools/run_ui_tests.py): the "
        "library finds no Direct3D 12 (path/gpu/gpu_runtime.cpp, test double only), so its Auto choice is the CPU with the "
        "reason of its report, whatever the machine has. The page and the library see the same state.",
        "the reason is the report's reason and is not known to this tool: each expect reads the fixed "
        "part of the text with contains.",
        "after the run the reason follows the time (Engine: CPU, <time>. <reason>): the fixed part Engine: CPU, is checked, "
        "the time by engine_time_text, the reason is not checked.",
    ]
    steps = string_engine_steps(ENGINE_FIXTURE) + [
        {"expect": "string.engine-combo", "value": "Auto"},
        {"expect": "string.engine-text", "contains": "Engine: CPU. ", "timeout_ms": 10000},
        {"go": "string.tab-run"},
        {"invoke": "string.start-button", "timeout_ms": 10000},
        *run_idle_steps(60000),
        {"go": "string.tab-parameters"},
        {"expect": "string.engine-text", "contains": "Engine: CPU, ", "timeout_ms": 10000},
    ]
    return "string-engine-auto-cpu", description, assumptions, [ENGINE_FIXTURE], steps


def string_engine_forced_gpu_refused():
    description = ("String tab engine control with GPU forced on a String that the GPU does not fit (spec 009, "
                   "contracts/ui-compute-path-engine.md, Failure at Start, on the Parameters sub-tab of spec 014): the refusal "
                   "shows under the engine control, Start stays enabled, and CPU runs.")
    assumptions = [
        "the scenario key gpu_report is software, as in string-engine-gpu-usable.json: the GPU is usable on any machine (WARP), "
        "a hosted runner without a graphics card included, so the refusal is the fit of the project (single buffer limit, "
        "data-model.md) and not the capability.",
        "the key double_env sets LOOMORA_TEST_GPU_MEMORY_BYTES to 9500000000 on the test-double build: a GPU request is "
        "checked and created with that memory (PathComputationSession.AvailableFor), so the job takes the standard level "
        "whatever the host has. The standard level of this project needs 9,150,254,848 bytes (Job::estimate_bytes), so "
        "9.5 GB is above it. Without the key the host's free memory decides the level: with less than 9.15 GB, the job runs "
        "at a lower level that the GPU fits. The CPU run keeps the memory of the host.",
        "tests/ui/fixtures/path/path-gpu-refused.loomora is written by --fixtures (path_project_bytes of ENGINE_REFUSED_SPEC): "
        "a 2320 mm support with a 0.1 mm string and the String Test (support 1, layout 1, image 1, spool 1) gives a standard "
        "canvas of 23,200 px per side (538,240,000 px), above the 536,870,912 px that the largest GPU buffer holds (2048 MB at "
        "4 bytes per pixel), so every usable adapter refuses it.",
        "the String Test is selected on the String list and the page opens its Quality and engine section on Parameters. The "
        "refusal is LOOMORA_ERR_INVALID_ITEM or LOOMORA_ERR_NO_MEMORY with a message that starts with engine: , shown in "
        "string.engine-text, the live region under the control.",
    ]
    steps = string_engine_steps(ENGINE_REFUSED_FIXTURE) + [
        {"expect": "string.engine-text", "contains": "Engine: GPU (", "timeout_ms": 10000},
        {"set": "string.engine-combo", "value": "GPU"},
        {"go": "string.tab-run"},
        {"expect_enabled": "string.start-button", "timeout_ms": 10000},
        {"invoke": "string.start-button", "timeout_ms": 10000},
        {"go": "string.tab-parameters"},
        {"expect": "string.engine-text", "contains": "engine: ", "timeout_ms": 10000},
        {"go": "string.tab-run"},
        {"expect_enabled": "string.start-button"},
        {"go": "string.tab-parameters"},
        {"set": "string.engine-combo", "value": "CPU"},
        {"go": "string.tab-run"},
        {"invoke": "string.start-button", "timeout_ms": 10000},
        *run_idle_steps(180000),
    ]
    return "string-engine-forced-gpu-refused", description, assumptions, [ENGINE_REFUSED_FIXTURE], steps


STRING_SCENARIOS = (
    string_engine_gpu_usable(),
    string_engine_gpu_unusable(),
    string_engine_auto_cpu(),
    string_engine_forced_gpu_refused(),
    (
        "string-run-save-stop",
        "String tab run (spec 006, spec 014 US3): the String Test of the path reference opens on Run, Start runs it to Finished, "
        "and the finished run is saved in the project: the Workshop lists it. Start reads Stop while a run goes on. A second run "
        "is stopped and not saved. A third run disables the parameters while it goes on, and Stop ends it.",
        [
            "tests/ui/fixtures/path-reference.loomora is the fixture of spec 006 T045 (python tools/gen_ui_scenarios.py --fixtures "
            "--path-fixture <loomora_path_fixture> writes it, not committed): one 2D frame with one nail layout of at least 2 nails, "
            "one image with a target of the frame's aspect ratio, exactly one spool, and the String Test on them (its support, "
            "layout and image, so Start is enabled).",
            "the String Test is opened on the String list. The job reads the saved project, and the page saves the String before "
            "the run starts (Start saves the String, contracts/ui.md, section 4), so the run needs no separate save step.",
            "the name is typed in string.result-name-box with set (text value) before the run. A finished run is saved under it: "
            "there is no Save step.",
            "A finished run shows Start again (run_idle_steps: the text of string.start-button is Start and the button is enabled). "
            "The run of the fixture is short, and the 60 s timeout covers a slow machine. string.run-status-text gives the reason the "
            "run ended as a sentence, which depends on the algorithm, so only the final period is checked (contains \".\").",
            "the saved result is the first result of the project (id 1), its Workshop start button name contains the name typed on "
            "the page. The step count of the saved result is not asserted: it is checked by tools/check_path_sequence.py.",
            "the second and third blocks set string.lines-number to 100000 so that the run lasts longer than the poll interval "
            "before Stop is pressed. Not verified by a UI run yet (no UI run was ordered).",
            "one spool is chosen, so the weaving strategy (string.weaving-group, shown with two or more spools) is absent from the "
            "Parameters sub-tab. The Compare sequential and interleaved check (string.compare-check) stays disabled with its reason.",
            "a stopped run is not saved: the Workshop lists no second result (workshop.result2-start-button is absent). Stop keeps "
            "the lines, and the prompt Discard the unsaved computation? appears on the next Start. Its Keep button keeps the stopped "
            "computation and starts no run (answer Keep before the invoke, as dependents.json does). The third block answers Discard, "
            "which starts a new run.",
            "not in this file, for lack of a runner step: the second window of T068, Save refused with zero lines, the "
            "close-window and removal prompts, and the lower-resolution notice under limited memory (no memory simulation step).",
            "open point: contracts/ui.md has no id for the lines shown. A stop is read from the text of string.start-button, and its "
            "reason and the unsaved part from string.run-status-text (Stopped by you. The computation is not saved.).",
        ],
        [PATH_FIXTURES[0]],
        open_steps(PATH_FIXTURES[0]) + [
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": PATH_STRING},
            {"go": "string.tab-run"},
            {"set": "string.result-name-box", "value": "Path test"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_idle_steps(60000),
            {"expect": "string.run-status-text", "contains": ".", "timeout_ms": 10000},
            {"go": "shell.nav-workshop"},
            {"expect": "workshop.result1-start-button", "contains": "Path test", "timeout_ms": 10000},
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": PATH_STRING},
            {"go": "string.tab-parameters"},
            {"expect_absent": "string.weaving-group"},
            {"expect_disabled": "string.compare-check", "reason": "Comparison of the weaving orders: planned"},
            {"set": "string.lines-number", "value": 100000},
            {"go": "string.tab-run"},
            {"set": "string.result-name-box", "value": "Path stopped"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_running_steps(30000),
            {"invoke": "string.start-button", "timeout_ms": 1000},
            *run_idle_steps(30000),
            {"expect": "string.run-status-text", "value": "Stopped by you. The computation is not saved.", "timeout_ms": 10000},
            {"answer": "Keep"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_idle_steps(1000),
            {"go": "shell.nav-workshop"},
            {"expect_absent": "workshop.result2-start-button", "timeout_ms": 10000},
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": PATH_STRING},
            {"go": "string.tab-parameters"},
            {"set": "string.lines-number", "value": 100000},
            {"go": "string.tab-run"},
            {"answer": "Discard"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_running_steps(30000),
            {"go": "string.tab-parameters"},
            {"expect_disabled": "string.lines-number", "reason": "A computation is running"},
            {"expect_disabled": "string.start-nail-number", "reason": "A computation is running"},
            {"go": "string.tab-run"},
            {"expect_disabled": "string.result-name-box", "reason": "A computation is running"},
            {"invoke": "string.start-button", "timeout_ms": 1000},
            *run_idle_steps(30000),
        ],
    ),
    (
        "string-run-unsaved",
        "String tab run on a project saved with a compute.json that holds the image type only (no String): "
        "the String is added on the String tab and saved in the project as it stands, and it selects the one support, the one "
        "fixed nail set and the one image of the project. Its run reads what the editor holds, not the saved file, so it finishes. "
        "The result name starts with New path when the project holds no result name.",
        [
            "tests/ui/fixtures/path/path-unsaved.loomora is saved with a compute.json that holds the image type of its image only, "
            "and holds one 2D support named Circle 200, one fixed nail set named Ring with 16 nails numbered from 1 on the support, "
            "one image named Photo (a photograph, square) and one spool named Cotton string of 0.3 mm. It is written by "
            "tools/gen_ui_scenarios.py --fixtures (path_unsaved_bytes).",
            "the String is added with string.add-button: the one support, the one image and the one fixed nail set of the project "
            "are selected by the editor (contracts/ui.md, FR-019): Circle 200, Photo, Photograph and Ring are expected. Its name is "
            "typed in string.name-box: Ring outline. The spool is chosen on the Data sub-tab (string.spool-list), as no spool is "
            "selected by default.",
            "Start saves the String into the editor and runs on the project as it stands: no save of the file between the String "
            "and the run, so the file on disk still has no String.",
            "the support Circle 200 is checked first in its editor: its colour is #ffffff, and the outlines of the player "
            "read fill #ffffff (the colour picker is not driven by the runner)",
            "the name box of the result shows New path: the page sets the default when the project holds no result name.",
            "A finished run shows Start again (run_idle_steps) and is saved in the project. The saved "
            "result is the first result of the project and is listed in the Workshop under its name.",
        ],
        [PATH_UNSAVED_FIXTURES[0]],
        open_steps(PATH_UNSAVED_FIXTURES[0]) + [
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support1-actions-button", "timeout_ms": 10000},
            {"invoke": "supports.edit-menu-item"},
            {"expect": "supports.colour-hex-text", "value": "#ffffff", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"go": "shell.nav-string"},
            {"invoke": "string.add-button", "timeout_ms": 10000},
            {"set": "string.name-box", "value": "Ring outline"},
            {"expect": "string.support-combo", "value": PATH_SUPPORT, "timeout_ms": 10000},
            {"expect": "string.fixed-set-combo", "value": PATH_LAYOUT},
            {"expect": "string.image-combo", "value": "%s, Photograph" % PATH_IMAGE},
            {"set": "string.spool-list", "value": "Cotton string"},
            {"go": "string.tab-run"},
            {"expect": "string.result-name-box", "value": "New path", "timeout_ms": 10000},
            {"expect_enabled": "string.start-button", "timeout_ms": 10000},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_idle_steps(60000),
            {"go": "shell.nav-workshop"},
            {"expect": "workshop.result1-start-button", "contains": "New path", "timeout_ms": 10000},
            {"invoke": "workshop.result1-start-button", "timeout_ms": 10000},
            {"expect": "workshop.path-title-text", "contains": "New path", "timeout_ms": 10000},
            {"expect": "workshop.step-text", "contains": "Step 1 of", "timeout_ms": 10000},
            {"expect": "workshop.whole-image.support-outline", "contains": "fill #ffffff", "timeout_ms": 10000},
            {"expect": "workshop.zoom-image.support-outline", "contains": "fill #ffffff", "timeout_ms": 10000},
        ],
    ),
    (
        "string-run-vector",
        "String tab run with a solid-shapes image from its anchored nail set with a hatching motif (spec 010, ADR 0042): the "
        "Parameters sub-tab shows the fill line and no photograph panel, a vector run finishes and the saved result is listed in "
        "the Workshop.",
        [
            "tests/ui/fixtures/path/solid-vector.loomora (python tools/gen_ui_scenarios.py --fixtures writes it, vector_project_bytes): "
            "the title Solid vector, a 2D frame of 100 mm side with no exclusion zone, an image of 64 x 64 px in black and white saved "
            "as solid shapes, the nail layout Vector layout of 4 nails, exactly one spool of 0.2 mm, the anchored nail set Anchored of "
            "the image (a hatching motif at 45 degrees with a step of 5 mm), and the String Test on that set, complete, so Start is "
            "enabled.",
            "the String Test is opened on the String list. The fill of a String comes from its anchored nail set (Images > Anchored "
            "nails > Motif pattern), so the String page has no fill control: string.hatching-radio, string.hatch-angle-number and "
            "string.hatch-step-number are gone from tests/ui/automation-ids.md.",
            "a vector run is the one of a solid-shapes String whose set has a motif: the Parameters sub-tab shows its fill in "
            "string.vector-fill-text, and the photograph panel is hidden, so string.algorithm-section is absent.",
        ],
        [VECTOR_FIXTURES[0]],
        open_steps(VECTOR_FIXTURES[0]) + [
            {"expect": "project.title-box", "value": VECTOR_TITLE, "timeout_ms": 10000},
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": PATH_STRING},
            {"expect": "string.name-box", "value": PATH_STRING, "timeout_ms": 10000},
            {"go": "string.tab-parameters"},
            {"expect": "string.vector-fill-text", "value": "The fill comes from the motif of the anchored nail set: Hatching.",
             "timeout_ms": 10000},
            {"expect_absent": "string.algorithm-section"},
            {"go": "string.tab-run"},
            {"set": "string.result-name-box", "value": "Vector test"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_idle_steps(60000),
            {"go": "shell.nav-workshop"},
            {"expect": "workshop.result1-start-button", "contains": "Vector test", "timeout_ms": 10000},
        ],
    ),
    (
        "string-preview-viewer",
        "String tab preview (spec 006, FR-010): a tap on the drawing of the path, once the run is finished, opens the path viewer at "
        "the computation size, 90 % of the window and centred. A tap at the corner of the stage, outside the image, does nothing. "
        "The close button hides the viewer.",
        [
            "tests/ui/fixtures/path-reference.loomora is the fixture of the String run scenario: its canvas is 2500 by 2500 px "
            "(500 mm / 0.2 mm), and the centre of the stage is the centre of the image at the base view.",
            "the viewer is string.path-viewer, an overlay of the shell window, hidden before the first tap and after the close "
            "button. Its size and position are not checked: the runner has no step that reads a bounding rectangle yet.",
            "the drawing is the image string.path-viewer-image, whose name reads Path drawing at computation size, W x H px. The "
            "tap is the tap verb on string.stage: the centre of the stage is on the image, the corner (fractions 0.03 and "
            "0.03 with the at field) is outside it, so the corner tap does nothing, with the viewer shown or not.",
            "the lower and higher levels (2 px: 5000 by 5000 px, 0.5 px: 1250 by 1250 px) are not covered: each needs its own run.",
        ],
        [PATH_FIXTURES[0]],
        string_open_steps(PATH_FIXTURES[0], PATH_STRING) + [
            {"go": "string.tab-run"},
            {"set": "string.result-name-box", "value": "Viewer test"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_idle_steps(60000),
            {"expect_absent": "string.path-viewer"},
            {"tap": "string.stage", "at": {"x": 0.03, "y": 0.03}, "timeout_ms": 10000},
            {"expect_absent": "string.path-viewer"},
            {"tap": "string.stage", "timeout_ms": 10000},
            {"expect": "string.path-viewer", "timeout_ms": 10000},
            {"expect": "string.path-viewer-image", "contains": "2500 x 2500 px", "timeout_ms": 10000},
            {"tap": "string.stage", "at": {"x": 0.03, "y": 0.03}, "timeout_ms": 10000},
            {"expect": "string.path-viewer", "timeout_ms": 10000},
            {"invoke": "string.path-viewer-close-button", "timeout_ms": 10000},
            {"expect_absent": "string.path-viewer"},
        ],
    ),
    (
        "string-preview-result-view",
        "String tab preview, result view (spec 006): the normal view shows the support fill as the background with the strings "
        "drawn over it, and the image of the stage stays visible. A click on the drawing opens the path viewer, and its close "
        "button returns to the normal view with the same strings.",
        [
            "tests/ui/fixtures/path-reference.loomora, as in string-preview-viewer.json: 500 lines are asked on Parameters, a finished "
            "run holds 500 lines, and the canvas is 2500 by 2500 px.",
            "the support fill is read from string.support-fill, the Path of the job stage under the String prefix. Its colour "
            "is not checked: the page gives the support background in a later change.",
            "the image is imgedit.preview-image, inside the Image border, and it stays visible in the normal view: expect checks "
            "that the runner finds it there.",
            "the strings are string.path-strings, a child of string.stage, read through their name (lines shown N), as in "
            "string-preview-layer.json.",
        ],
        [PATH_FIXTURES[0]],
        string_open_steps(PATH_FIXTURES[0], PATH_STRING) + [
            {"go": "string.tab-parameters"},
            {"set": "string.lines-number", "value": 500},
            {"go": "string.tab-run"},
            {"set": "string.result-name-box", "value": "Result view"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_idle_steps(60000),
            # the path is redrawn after the run ends: the slider refuses a layer above the lines drawn so far
            {"expect": "string.path-strings", "contains": "lines shown 500", "timeout_ms": 10000},
            {"set": "string.layer-slider", "value": 500},
            {"expect": "string.support-fill", "contains": "Support fill", "timeout_ms": 10000},
            {"expect": "string.path-strings", "contains": "lines shown 500", "timeout_ms": 10000},
            {"expect": "imgedit.preview-image", "timeout_ms": 10000},
            {"expect_absent": "string.path-viewer"},
            {"tap": "string.stage", "timeout_ms": 10000},
            {"expect": "string.path-viewer", "timeout_ms": 10000},
            {"expect": "string.path-viewer-image", "contains": "2500 x 2500 px", "timeout_ms": 10000},
            {"invoke": "string.path-viewer-close-button", "timeout_ms": 10000},
            {"expect_absent": "string.path-viewer"},
            {"expect": "string.path-strings", "contains": "lines shown 500", "timeout_ms": 10000},
            {"expect": "imgedit.preview-image", "timeout_ms": 10000},
        ],
    ),
    (
        "string-preview-layer",
        "String tab preview, layer slider (spec 006, FR-025): the Layer slider of the Run sub-tab draws the first N lines of the "
        "job, and 0 shows none. The stage gives the slider's value to its strings (JobStage.SetStringLines), so every value of the "
        "slider changes the drawn lines.",
        [
            "tests/ui/fixtures/path-reference.loomora, as in string-preview-viewer.json. The page asks for 500 lines "
            "(string.lines-number, on Parameters), a count the run reaches: with the fixture's 3000 lines it stops at its maximum "
            "length of 300 m, after 893 lines, and the slider's maximum is the number of lines of the path.",
            "the number of strings is read from the name of string.path-strings (lines shown N), a child of the stage. "
            "Each value is set with the set verb, so the scenario covers the wiring of the slider and not its "
            "range.",
            "the run is short and finishes (progress phase Finished). The 60 s timeout covers a slow machine.",
        ],
        [PATH_FIXTURES[0]],
        string_open_steps(PATH_FIXTURES[0], PATH_STRING) + [
            {"go": "string.tab-parameters"},
            {"set": "string.lines-number", "value": 500},
            {"go": "string.tab-run"},
            {"set": "string.result-name-box", "value": "Layer test"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_idle_steps(60000),
            # the path is redrawn after the run ends: the slider refuses a layer above the lines drawn so far
            {"expect": "string.path-strings", "contains": "lines shown 500", "timeout_ms": 10000},
            {"set": "string.layer-slider", "value": 250},
            {"expect": "string.path-strings", "contains": "lines shown 250", "timeout_ms": 10000},
            {"set": "string.layer-slider", "value": 500},
            {"expect": "string.path-strings", "contains": "lines shown 500", "timeout_ms": 10000},
            {"set": "string.layer-slider", "value": 2},
            {"expect": "string.path-strings", "contains": "lines shown 2", "timeout_ms": 10000},
            {"set": "string.layer-slider", "value": 1},
            {"expect": "string.path-strings", "contains": "lines shown 1", "timeout_ms": 10000},
            {"set": "string.layer-slider", "value": 7},
            {"expect": "string.path-strings", "contains": "lines shown 7", "timeout_ms": 10000},
            {"set": "string.layer-slider", "value": 0},
            {"expect": "string.path-strings", "contains": "lines shown 0", "timeout_ms": 10000},
            {"set": "string.layer-slider", "value": 500},
            {"expect": "string.path-strings", "contains": "lines shown 500", "timeout_ms": 10000},
        ],
    ),
    (
        "string-preview-colour",
        "String tab preview, colour (spec 006): the strings of the job are drawn in the colour of its spool and with the opacity of "
        "that spool. The fixture's one spool is Black 0.2 mm, colour #101010, opacity 0.6. The scenario sets the opacity to 0.5 on "
        "Parameters before the run, so the strings are drawn in #101010 at 0.5.",
        [
            "tests/ui/fixtures/path-reference.loomora, as in string-preview-viewer.json: its spool is Black 0.2 mm, colour #101010, "
            "opacity 0.6, the only spool of the project and the spool of the job (the String Test uses it).",
            "the opacity 0.5 is set on Parameters (string.opacity-number) and written to the spool at once in the session, unsaved "
            "like the other edits: the computation reads the project as it stands. The spool has no dependent result, so no dialog "
            "is asked.",
            "the strings are string.path-strings, whose name carries the colour, the opacity and the number of lines shown. "
            "The runner reads that name.",
        ],
        [PATH_FIXTURES[0]],
        string_open_steps(PATH_FIXTURES[0], PATH_STRING) + [
            {"go": "string.tab-parameters"},
            {"expect": "string.opacity-number", "value": 0.6, "timeout_ms": 10000},
            {"set": "string.opacity-number", "value": 0.5},
            {"set": "string.lines-number", "value": 500},
            {"go": "string.tab-run"},
            {"set": "string.result-name-box", "value": "Colour test"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_idle_steps(60000),
            # the path is redrawn after the run ends: the slider refuses a layer above the lines drawn so far
            {"expect": "string.path-strings", "contains": "lines shown 500", "timeout_ms": 10000},
            {"set": "string.layer-slider", "value": 500},
            {"expect": "string.path-strings", "contains": "#101010", "timeout_ms": 10000},
            {"expect": "string.path-strings", "contains": "opacity 0.5", "timeout_ms": 10000},
        ],
    ),
    (
        "string-defaults",
        "String tab defaults (spec 014, FR-024, FR-031): the String Test of refgen/basic.loomora keeps the maximum string length it "
        "holds (300 m), so its Parameters show 300 m. A new String shows the length of its first spool (200 m) from the core. A value "
        "the person sets (50 m) is kept after the tab and the page are left and opened again.",
        [
            "fixture refgen/basic.loomora (python tools/gen_ui_scenarios.py --fixtures --refgen writes it, not committed): the title "
            "Living room, the String Test (support 1, layout 1, image 1 and spool 1, added by add_basic_string) with a line count of "
            "3000 and a maximum length of 300 m (the compute schema requires both members), and three spools Spool 1, Spool 2 and "
            "Spool 3 of 0.3 mm and 200 m.",
            "the maximum length default of a new String is the length of its first spool, in metres (loomora_jobs_string_defaults, "
            "contracts/c-api.md section 7.1). The number of lines default is not asserted: it depends on the nails of the layout.",
            "a new String holds no spool: the first spool is chosen on the Data sub-tab (string.spool-list), as no spool is selected "
            "by default (FR-019, FR-024).",
            "string.string-diameter-text holds one line per spool of the String, so its value is Spool 1: 0.3 mm. It sits in the Quality "
            "and engine group, which is not expanded at first: the group is opened by invoke on its section id, as "
            "string-quality-and-engine does.",
            "the value 50 is saved by the page when it is set, so the project holds max_length_m and the default does not apply "
            "when the page is opened again.",
        ],
        [REFGEN_BASIC],
        open_steps(REFGEN_BASIC) + [
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": BASIC_STRING},
            {"expect": "string.name-box", "value": BASIC_STRING, "timeout_ms": 10000},
            {"go": "string.tab-parameters"},
            {"invoke": "string.quality-and-engine-section"},
            {"expect": "string.string-diameter-text", "value": "Spool 1: 0.3 mm", "timeout_ms": 10000},
            {"expect": "string.maximum-string-length-number", "value": 300, "timeout_ms": 10000},
            {"set": "string.maximum-string-length-number", "value": 50},
            {"go": "shell.nav-spools"},
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": BASIC_STRING},
            {"go": "string.tab-parameters"},
            {"expect": "string.maximum-string-length-number", "value": 50, "timeout_ms": 10000},
            {"go": "shell.nav-spools"},
            {"go": "shell.nav-string"},
            {"invoke": "string.add-button"},
            {"set": "string.spool-list", "value": "Spool 1", "timeout_ms": 10000},
            {"go": "string.tab-parameters"},
            {"expect": "string.maximum-string-length-number", "value": 200, "timeout_ms": 10000},
        ],
    ),
    (
        "string-opacity",
        "String tab spool opacity (spec 006, spec 014 FR-024): the opacity of a spool is edited on the Parameters sub-tab of the "
        "String (string.opacity-number, from 0.001 to 1). A valid value is saved in that spool at once, after the dependents "
        "dialog when a result uses the spool. A value of 0.0005 is refused with its message, and the spool keeps 0.5.",
        [
            "fixture refgen/basic.loomora (python tools/gen_ui_scenarios.py --fixtures --refgen writes it, not committed): three spools "
            "Spool 1, Spool 2 and Spool 3, one result Portrait on circle that uses Spool 1, and the String Test that uses Spool 1.",
            "the opacity field shows the opacity of the first spool of the String, the spool of the String, and is shown only while a "
            "spool is chosen.",
            "a changed opacity is a change that the result Portrait on circle depends on: the write asks through the dependents "
            "dialog (dependents.results-list), and the step confirms it.",
            "a refused value is not written: the page's problem text (string.problem-text) shows its message after the next save "
            "of the page, the Run sub-tab, when the result name is set.",
        ],
        [REFGEN_BASIC],
        open_steps(REFGEN_BASIC) + [
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": BASIC_STRING},
            {"go": "string.tab-parameters"},
            {"set": "string.opacity-number", "value": 0.5},
            {"expect": "dependents.results-list", "contains": "\"Portrait on circle\"", "timeout_ms": 10000},
            {"invoke": "dependents.confirm-button"},
            {"go": "shell.nav-spools"},
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": BASIC_STRING},
            {"go": "string.tab-parameters"},
            {"expect": "string.opacity-number", "value": 0.5, "timeout_ms": 10000},
            {"set": "string.opacity-number", "value": 0.0005},
            {"go": "string.tab-run"},
            {"set": "string.result-name-box", "value": "Opacity test"},
            {"go": "string.tab-parameters"},
            {"expect": "string.problem-text", "contains": "Opacity: must be from 0.001 to 1.", "timeout_ms": 10000},
            {"expect": "string.opacity-number", "value": 0.0005, "timeout_ms": 10000},
            {"go": "shell.nav-spools"},
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": BASIC_STRING},
            {"go": "string.tab-parameters"},
            {"expect": "string.opacity-number", "value": 0.5, "timeout_ms": 10000},
        ],
    ),
    (
        "string-quality-and-engine",
        "String tab Quality and engine section (spec 009, spec 014 FR-024): the string diameter is not typed, a read-only line "
        "gives the diameter of each chosen spool, and the section has no contrast and no transparency box. The resolution and "
        "engine controls stay.",
        [
            "tests/ui/fixtures/path/path-unsaved.loomora holds one spool, Cotton string, of 0.3 mm, and one image named Photo, and no "
            "String. A new String is added on the String tab, and its spool is chosen on the Data sub-tab (string.spool-list).",
            "the Quality and engine section is collapsed by default: invoke on its id opens it.",
            "expect_absent passes when the control is not found within its timeout, so it is checked after the sibling control "
            "string.resolution-combo: the absence is then not a page that did not load.",
            "nothing is saved: the scenario only reads the controls, so the project stays as the fixture holds it.",
        ],
        [PATH_UNSAVED_FIXTURES[0]],
        open_steps(PATH_UNSAVED_FIXTURES[0]) + [
            {"go": "shell.nav-string"},
            {"invoke": "string.add-button", "timeout_ms": 10000},
            {"set": "string.spool-list", "value": "Cotton string"},
            {"go": "string.tab-parameters"},
            {"invoke": "string.quality-and-engine-section"},
            {"expect_enabled": "string.resolution-combo", "timeout_ms": 10000},
            {"expect": "string.string-diameter-text", "value": "Cotton string: 0.3 mm", "timeout_ms": 10000},
        ],
    ),
    (
        "string-anchored-run",
        "String tab run with anchored nails (spec 014, FR-025, FR-028): the String Shapes on circle has the image Shapes, which has "
        "anchored rules (a maximum of 300 nails) and no fixed nail set on its support. Its run places anchored nails, and the Run "
        "sub-tab shows the number placed over the maximum, under the stage check boxes, once the placement ends.",
        [
            NAILS_SETUP_ASSUMPTION,
            "the image Shapes is a black centred square of half its side on white (nails_image, black): the Edge fill finds its "
            "edges, so the placement places nails along them, inside the support Circle 200 (400 mm). At least 2 nails are "
            "needed (FR-030).",
            "the anchored count is string.anchored-count-text, Nails placed: <n> of 300 (NAILS_ANCHORED), under the stage check boxes, shown once the "
            "placement ends. "
            "The number placed is not known to this tool: the expect checks the fixed part with contains.",
            "the stage check boxes Show nails (string.show-nails-check) and Show image (string.show-image-check) are checked by "
            "default. Show nails is cleared and checked again, so that the box is seen to show and hide the nails.",
            "the run is not longer than the 60 s timeout on the Windows 10 reference machine (SC-009 is measured by the core "
            "benchmark, not here).",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [
            {"go": "shell.nav-string"}, {"set": "string.string-list", "value": "Shapes on circle"},
            {"expect": "string.name-box", "value": "Shapes on circle", "timeout_ms": 10000},
            {"expect": "string.support-combo", "value": NAILS_SUPPORT_B},
            {"expect": "string.image-combo", "value": NAILS_SOLID_ENTRY},
            {"expect_disabled": "string.fixed-set-combo"},
            {"go": "string.tab-run"},
            {"expect_enabled": "string.start-button", "timeout_ms": 10000},
            {"set": "string.result-name-box", "value": "Anchored test"},
            {"invoke": "string.start-button", "timeout_ms": 10000},
            *run_idle_steps(60000),
            {"expect": "string.anchored-count-text", "contains": "of %d" % NAILS_ANCHORED["max_nails"], "timeout_ms": 10000},
            {"expect": "string.show-nails-check", "value": True},
            {"expect": "string.show-image-check", "value": True},
            {"set": "string.show-nails-check", "value": False},
            {"expect": "string.show-nails-check", "value": False},
            {"set": "string.show-nails-check", "value": True},
            {"go": "shell.nav-workshop"},
            {"expect": "workshop.result1-start-button", "contains": "Anchored test", "timeout_ms": 10000},
        ],
    ),
)


def gen_string():
    """The String scenarios (spec 014) and the engine scenarios of spec 009 on the String tab, as {file name: (file count, text)}."""
    out = {}
    for name, description, assumptions, files, steps in STRING_SCENARIOS:
        gpu_report = ("unusable" if name in UNUSABLE_GPU_SCENARIOS
                      else "software" if name in SOFTWARE_GPU_SCENARIOS else None)
        requires = "gpu-engine" if name in GPU_ENGINE_SCENARIOS else None
        out[name + ".json"] = (len(files), dumps_scenario(name, description, assumptions, files, steps, gpu_report,
                                                          ENGINE_DOUBLE_ENV.get(name), requires))
    return out


# ---- the Positioning page (spec 013, T015) ----------------------------------------------------------
# ---- coverage of the Support and String tabs (spec 014, FR-005 to FR-008, FR-019, FR-036, FR-043, SC-001) ----------
COVERAGE_SCENARIOS = (
    (
        "support-fixed-nails-generate",
        "US1 of spec 014, FR-005 to FR-007: a new fixed nail set is computed on a support as its values change, and its nails are stored "
        "by the first successful run. A support that a String uses with an image that has anchored rules keeps its fixed nail sets, "
        "whose nails are computed as on any other support. Once computed, the set stays editable while no String uses it. Nothing is saved.",
        [
            NAILS_SETUP_ASSUMPTION,
            "FR-007: Square 50 is used by the Strings Portrait rectangle and Portrait circle with the photograph Portrait, which has no "
            "anchored rules, so its new set named Square fresh is computed and stored",
            "FR-007: Circle 200 is used by Shapes on circle with the solid-shapes image Shapes, which has anchored rules, and that does not "
            "block its fixed nails: the new set named Circle fresh is computed and stored, and supports.fixed-reason-text stays hidden",
            "FR-008: a fixed nail set is read only while a String uses it: the computed set keeps its name and stays editable "
            "(supports.fixed-area-combo is enabled), while Nailing area 1, which a String uses, is read only",
            "Fixed nails opens on the first set of Square 50, and + (supports.fixed-add-set-button) starts a new set. Circle 200 has no "
            "set, so its Fixed nails opens with no set: the dropdown is empty, no field is shown and + starts a new set, which the dropdown "
            "names after its nailing area (Rectangle 200 \u00d7 150 mm)",
            "the fields are in three blocks that open one at a time, the first open: Layout (supports.fixed-layout-block), which "
            "holds the shape, the fill, the placement and Combine with outline, Size and position (supports.fixed-size-block), which "
            "holds the grid spacing, the shape sizes and options, X and Y, and Nails (supports.fixed-nails-block). A field "
            "of a closed block is not shown, so the steps open its block first, and opening a block closes the one that was open",
            "supports.fixed-report-text is a polite live region: its text is not read, the stored set is the check. It is hidden until "
            "a run reports, so it is checked right after the run of Square fresh",
            "the content of a block stays shown until the closing animation of its expander ends, so the steps wait before they "
            "check that a control of a closed block is absent",
            "A run starts with each change of a value, so the steps do not wait for a button: the step waits until the dropdown of the "
            "sets (supports.fixed-set-combo) shows the stored set Square fresh",
            "expect_file same-bytes: the runs change the project in memory only",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [{"go": "shell.nav-supports"}] + edit_support(1) + [
            {"go": "supports.tab-fixed-nails"},
            {"invoke": "supports.fixed-add-set-button", "timeout_ms": 10000},
            {"expect": "supports.fixed-set-combo", "value": "Rectangle 200 \u00d7 150 mm"},
            {"expect": "supports.fixed-area-combo"},
            {"expect_absent": "supports.fixed-count-number", "timeout_ms": 1000},
            {"set": "supports.fixed-set-combo", "value": "Square fresh"},
            {"set": "supports.fixed-area-combo", "value": "Circle"},
            {"expect": "supports.fixed-area-combo", "value": "Circle"},
            {"set": "supports.fixed-fill-combo", "value": "Outline"},
            {"invoke": "supports.fixed-size-block"},
            {"set": "supports.fixed-area-diameter-number", "value": 150},
            {"invoke": "supports.fixed-nails-block"},
            {"wait": 1000},
            {"expect_absent": "supports.fixed-area-combo", "timeout_ms": 1000},
            {"set": "supports.fixed-count-number", "value": 12},
            {"expect": "supports.fixed-set-combo", "value": "Square fresh", "timeout_ms": 60000},
            {"expect_enabled": "supports.fixed-area-combo"},
            {"expect_live": "supports.fixed-report-text", "setting": "polite"},
            {"set": "supports.fixed-set-combo", "value": NAILS_NAILING_AREA_RECT},
            {"expect_disabled": "supports.fixed-area-combo", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
        ] + edit_support(2) + [
            {"go": "supports.tab-fixed-nails"},
            {"expect_enabled": "supports.fixed-add-set-button", "timeout_ms": 10000},
            {"invoke": "supports.fixed-add-set-button"},
            {"expect": "supports.fixed-set-combo", "value": "Rectangle 200 \u00d7 150 mm", "timeout_ms": 10000},
            {"set": "supports.fixed-set-combo", "value": "Circle fresh"},
            {"set": "supports.fixed-area-combo", "value": "Circle"},
            {"set": "supports.fixed-fill-combo", "value": "Outline"},
            {"invoke": "supports.fixed-size-block"},
            {"set": "supports.fixed-area-diameter-number", "value": 150},
            {"invoke": "supports.fixed-nails-block"},
            {"wait": 1000},
            {"expect_absent": "supports.fixed-area-combo", "timeout_ms": 1000},
            {"set": "supports.fixed-count-number", "value": 12},
            {"expect": "supports.fixed-set-combo", "value": "Circle fresh", "timeout_ms": 60000},
            {"expect_absent": "supports.fixed-reason-text", "timeout_ms": 1000},
            {"expect_enabled": "supports.fixed-area-combo"},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "support-fixed-nails-rename-delete",
        "FR-008 and FR-043 of spec 014: a fixed nail set is renamed by typing its name in the dropdown of the sets, which stores the name "
        "when the box loses focus or Enter is pressed, and the page title returns to the supports. The - button beside the dropdown "
        "of the sets deletes the chosen set through the dependents dialog: Cancel keeps the set, and Remove all removes it with the "
        "String that uses it. Nothing is saved.",
        [
            NAILS_SETUP_ASSUMPTION,
            "FR-008: the name typed in the dropdown supports.fixed-set-combo is stored when the box loses focus or Enter is pressed, and "
            "the page title (shell.page-title-button) returns to the supports list. Nailing area 1 is used by a String, so only its name "
            "changes. The editor opened again shows the set under its new name",
            "FR-044: Nailing area 2 is used by the String Portrait circle, so - (supports.fixed-remove-set-button) lists it in "
            "dependents.results-list, and Cancel (dependents.cancel-button) keeps the set",
            "Remove all (dependents.confirm-button) removes the set and the String in memory only",
            "expect_file same-bytes: the removal is not saved",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [{"go": "shell.nav-supports"}] + edit_support(1) + [
            {"go": "supports.tab-fixed-nails"},
            {"set": "supports.fixed-set-combo", "value": NAILS_NAILING_AREA_RECT},
            {"set": "supports.fixed-set-combo", "value": "Rectangle nails"},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {"expect": "supports.support-list", "timeout_ms": 10000},
        ] + edit_support(1) + [
            {"go": "supports.tab-fixed-nails"},
            {"set": "supports.fixed-set-combo", "value": "Rectangle nails", "timeout_ms": 10000},
            {"expect": "supports.fixed-set-combo", "value": "Rectangle nails", "timeout_ms": 10000},
            {"set": "supports.fixed-set-combo", "value": NAILS_NAILING_AREA_CIRCLE},
            {"invoke": "supports.fixed-remove-set-button", "timeout_ms": 10000},
            {"expect": "dependents.results-list", "contains": "\"Portrait circle\"", "timeout_ms": 10000},
            {"invoke": "dependents.cancel-button"},
            {"expect": "supports.fixed-set-combo", "value": NAILS_NAILING_AREA_CIRCLE, "timeout_ms": 10000},
            {"invoke": "supports.fixed-remove-set-button", "timeout_ms": 10000},
            {"invoke": "dependents.confirm-button", "timeout_ms": 10000},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "positioning-nail-plan-fixed-set",
        "FR-036 of spec 014 and spec 013: the nail plan of a fixed nail set is exported as a PDF file from the Nail positioning page. "
        "The export is enabled for a set with nails. Nothing is saved: the file keeps its bytes.",
        [
            NAILS_SETUP_ASSUMPTION,
            "The plan is on the Nail positioning page: positioning.nail-plan-button opens its view, which holds "
            "positioning.plan-paper-combo (A4 by default) and positioning.export-plan-button",
            "Nailing area 2 has 6 nails, so positioning.export-plan-button is enabled once the layout is chosen in "
            "nails-positioning-layout-combo",
            "expect_file plan.pdf without a check passes when the file exists: the structure of the plan is not checked here",
            "expect_file same-bytes at the end: the export changes nothing in the project",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [
            {"go": "shell.nav-positioning"},
            {"set": "nails-positioning-layout-combo", "value": NAILS_NAILING_AREA_CIRCLE, "timeout_ms": 10000},
            {"invoke": "positioning.nail-plan-button", "timeout_ms": 10000},
            {"expect_enabled": "positioning.export-plan-button", "timeout_ms": 60000},
            {"expect": "positioning.plan-paper-combo", "value": "A4"},
            {"pick": "plan.pdf"},
            {"invoke": "positioning.export-plan-button", "timeout_ms": 60000},
            {"expect_file": "plan.pdf"},
            {"expect_live": "positioning.export-plan-status-text", "setting": "polite"},
            {"invoke": "positioning.plan-back-button", "timeout_ms": 10000},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "string-dropdown-entries",
        "FR-019 and FR-020 of spec 014: the dropdowns of the Data sub-tab offer the supports, the fixed nail sets of the chosen support "
        "and the images of the project. A change of support clears the fixed nail set, and the set is then chosen again. "
        "Nothing is saved: the file keeps its bytes.",
        [
            NAILS_SETUP_ASSUMPTION,
            "FR-019: the String Portrait circle takes Square 50 with its fixed nail set Nailing area 2 and the photograph Portrait",
            "FR-020: Circle 200 has no fixed nail set, so the Fixed nail set dropdown (string.fixed-set-combo) is disabled, with the "
            "reason, after the support change, and the set is chosen again after the change back to Square 50",
            "the disabled entries of the Support and Image dropdowns (a support with fixed nails for a Shapes image) have no step "
            "that reads one entry, so they are not checked here (open point, T014)",
        ],
        [NAILS_PATH],
        string_open_steps(NAILS_PATH, "Portrait circle") + [
            {"expect": "string.fixed-set-combo", "value": NAILS_NAILING_AREA_CIRCLE},
            {"set": "string.support-combo", "value": NAILS_SUPPORT_B},
            {"expect_disabled": "string.fixed-set-combo", "reason": "This support has no fixed nail set."},
            {"set": "string.support-combo", "value": NAILS_SUPPORT_A},
            {"expect_enabled": "string.fixed-set-combo"},
            {"set": "string.fixed-set-combo", "value": NAILS_NAILING_AREA_RECT},
            {"expect": "string.fixed-set-combo", "value": NAILS_NAILING_AREA_RECT},
            {"set": "string.image-combo", "value": "%s, Photograph" % NAILS_IMAGE},
            {"expect": "string.image-combo", "value": "%s, Photograph" % NAILS_IMAGE},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
)


POSITIONING_FIXTURE = "matrix/matrix.loomora"   # the field matrix project: its layout typical has nails with labels
POSITIONING_LAYOUT = "Layout typical"           # the layout of the case typical (tools/gen_field_matrix.py)
POSITIONING_LABEL = "N1"                        # the label of nail 1 of that layout (its rows2d entry)
POSITIONING_SCENARIOS = (
    (
        "positioning-template-labels",
        "US4 acceptance 1 and SC-008 of spec 013: the Nail template of the Nail positioning page, exported as a PDF file, prints "
        "the label of a nail (N1) on its sheets. The check reads the content streams of the PDF, so it proves that the label is "
        "drawn, not where it sits. Nothing is saved: the file keeps its bytes.",
        [
            "fixture matrix/matrix.loomora (python tools/gen_ui_scenarios.py --fixtures writes it with tools/gen_field_matrix.py "
            "--build), the project titled Living room. Its layout Layout typical (case typical of tools/gen_field_matrix.py) has "
            "nails with labels: nail 1 is labelled N1, nail 7 E1 and nail 8 I1, and nail 2 has no label",
            "The Nail template takes its layout from the Nail layout box (nails-positioning-layout-combo, PositioningPage.xaml.cs). "
            "The scenario sets Layout typical, so the layout of the first result is not used",
            "The Nail template panel opens with positioning.nail-template-button. positioning.pdf-file-radio selects the PDF output, "
            "and positioning.template-export-button (labelled Export PDF...) writes labels.pdf, a file of the work folder",
            "expect_pdf_text inflates each stream of labels.pdf as zlib data (FlateDecode) and passes when one of them holds N1 as "
            "bytes. core/src/exports/pdf_writer.cpp (Content::text) writes the label as the string (N1) Tj",
            "Not covered, on purpose: that the identifier of nail 1 (1) is not printed in place of its label. expect_pdf_text has "
            "no negative form, so this check waits for that form",
            "Not covered: the place of the numbers, the crosshair and the sheets (core/tests/exports/test_nail_template.cpp checks "
            "them), and the labels I1 and E1 of the same layout",
            "expect_file same-bytes: no value is changed and nothing is saved, so the project keeps its bytes",
        ],
        [POSITIONING_FIXTURE],
        open_steps(POSITIONING_FIXTURE) + [
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-positioning"},
            {"set": "nails-positioning-layout-combo", "value": POSITIONING_LAYOUT, "timeout_ms": 10000},
            {"invoke": "positioning.nail-template-button", "timeout_ms": 10000},
            {"set": "positioning.pdf-file-radio", "value": True},
            {"pick": "labels.pdf"},
            {"invoke": "positioning.template-export-button", "timeout_ms": 10000},
            {"expect": "shell.notice-bar", "contains": "Nail template exported to \"labels.pdf\"", "timeout_ms": 10000},
            {"expect_file": "labels.pdf"},
            expect_pdf_text("labels.pdf", POSITIONING_LABEL),
            {"expect_file": POSITIONING_FIXTURE, "check": "same-bytes"},
        ],
    ),
)


def gen_positioning():
    """The Positioning page scenarios, as {file name: (file count, text)}."""
    return {name + ".json": (len(files), dumps_scenario(name, description, assumptions, files, steps))
            for name, description, assumptions, files, steps in POSITIONING_SCENARIOS}


# ---- the new project and the first-run flow (ProjectCommands.NewAsync, Prototype/Navigation.cs FirstRunFlow) -----------
# The Supports page opens on its list after New project. The first support opens the Images tab on its list, the first
# image the Spools tab on its list, and the first spool the String tab on its list. The flow starts no add action: the
# scenarios press the + buttons themselves.
FIRST_RUN_SCENARIOS = (
    (
        "new-project-opens-supports-page",
        "New project on the Home page opens the Supports page on its list, and no add action starts: the shape picker of a new "
        "support is not shown, and the Add support button is enabled. That button opens the shape picker. The Rectangle tile opens "
        "the editor of a new support, which loads its zone fields. The position fields of a zone are framed with the shared "
        "FieldFrame style: a page whose resources cannot be found stops the application when it opens, so the Supports page, "
        "its picker and its editor must load without error.",
        [
            "no fixture: the project is created by New project on the Home page and nothing is saved, so no prompt is asked",
            "the Supports page is shown: its section title (shell.page-title) reads Supports, the shape picker "
            "(supports.shape-picker) is not shown, and supports.add-support-button is enabled (FirstRunFlow.StartSection opens the "
            "list and does not start the Add action)",
            "supports.add-support-button opens the shape picker, and the Rectangle tile of the picker (supports.shape-rectangle) "
            "opens the editor of a new support on a Rectangle of 200 mm by 200 mm. The Exclusion zones section is disabled "
            "(not implemented): its header reads Exclusion zones (not implemented) and it cannot be expanded or edited",
            "The page title (shell.page-title-button) of the editor of a new support returns to the list, where supports.add-support-button "
            "is enabled again, and the picker has no back button of its own",
        ],
        [],
        [
            {"invoke": "home.new-project-button"},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_absent": "supports.shape-picker", "timeout_ms": 1000},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
        ],
    ),
    (
        "new-project-title-focus",
        "New project on the Home page opens the Supports page on its list, without starting the Add action, and gives the focus to "
        "the project title box, with its whole text selected, so that the person names the project at once. The title box holds "
        "the default name Project title. The shape picker is not shown and does not take the focus.",
        [
            "no fixture: the project is created by New project on the Home page and nothing is saved, so no prompt is asked",
            "the title box is the TextBox project.title-box of the title bar. Its text is the default name, all of it selected",
            "the Supports page is shown: its section title (shell.page-title) reads Supports, and the shape picker "
            "(supports.shape-picker) is not shown",
            "expect_focus checks that the focused element is the control with this id, and with \"selected\": \"all\" that the whole "
            "text of a TextBox is selected",
        ],
        [],
        [
            {"invoke": "home.new-project-button"},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_absent": "supports.shape-picker", "timeout_ms": 1000},
            {"expect": "project.title-box", "value": "Project title", "timeout_ms": 10000},
            {"expect_focus": "project.title-box", "selected": "all", "timeout_ms": 10000},
        ],
    ),
    (
        "new-project-title-focus-titlebar",
        "New project in the title bar opens the Supports page on its list, as the Home page button does (it runs the same "
        "command), without starting the Add action, and gives the focus to the project title, with its whole text selected, so "
        "that the person names the project at once. The button runs the same command as Ctrl+N (ShellWindow accelerator), so this "
        "scenario covers both.",
        [
            "no fixture: the project is created by New project in the title bar and nothing is saved, so no prompt is asked",
            "the title box is the TextBox project.title-box of the title bar. Its text is the default name, all of it selected",
            "the Supports page is shown on its list (shell.page-title reads Supports), from the Home page, and the shape picker "
            "(supports.shape-picker) is not shown",
            "Ctrl+N itself is not sent by this runner (no key step, SendInput is not used). Its accelerator calls ProjectCommands.NewAsync, the command of the button",
        ],
        [],
        [
            {"invoke": "project.new-project-button"},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_absent": "supports.shape-picker", "timeout_ms": 1000},
            {"expect": "project.title-box", "value": "Project title", "timeout_ms": 10000},
            {"expect_focus": "project.title-box", "selected": "all", "timeout_ms": 10000},
        ],
    ),
    (
        "support-add-saves",
        "Adding a 2D support from its picker tile, then Fixed nails (supports.tab-fixed-nails) and the page title (shell.page-title-button) "
        "returns to the list, keeps the application running. The first support of the project opens no other page: the Images tab is "
        "opened from its nav item, and the Supports page is still there when it is shown again. The first row of the list must not end "
        "the application: its thumbnail Clip is a RectangleGeometry of its own, never shared. The project is not saved.",
        [
            "no fixture: the project is created by New project on the Home page, as new-project-opens-supports-page.json does: the "
            "Supports page is shown on its list, with supports.add-support-button enabled",
            "the Add support button (supports.add-support-button) opens the shape picker, and the Clover tile (supports.shape-clover) "
            "adds a new support of 200 mm at once (SupportsPage.AddSupportAsync, Session.EditAsync) and opens its editor. The Fixed nails "
            "sub-tab (supports.tab-fixed-nails) opens Fixed nails, and the page title (shell.page-title-button) returns to the list",
            "the first support of the project opens no other page (the first-run flow no longer navigates after an add), and no file "
            "picker opens: a picker that opens with no pick step armed fails the scenario (PickerHook), so the scenario has no pick step",
            "the Images tab (shell.nav-images) shows its list, empty, and the Supports tab is shown again (shell.nav-supports): the "
            "application stayed alive, and the page holds its Add support button, enabled",
        ],
        [],
        [
            {"invoke": "home.new-project-button", "timeout_ms": 10000},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker-grid", "timeout_ms": 10000},
            {"invoke": "supports.shape-clover", "timeout_ms": 10000},
            {"expect": "supports.tab-fixed-nails", "timeout_ms": 10000},
            {"go": "supports.tab-fixed-nails", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {"wait": 3000},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"go": "shell.nav-images", "timeout_ms": 10000},
            {"expect_list": "images.image-list", "rows": [], "timeout_ms": 10000},
            {"go": "shell.nav-supports", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
        ],
    ),
    (
        "support-fixed-nails-title-first-run",
        "The Rectangle tile adds a new support at once. The Fixed nails sub-tab (supports.tab-fixed-nails) opens Fixed nails, and the "
        "page title (shell.page-title-button) returns to the list of supports, with no other page opened. The project is not saved.",
        [
            "no fixture: the project is created by New project on the Home page, as support-add-saves.json does",
            "The Rectangle tile (supports.shape-rectangle) adds the Rectangle of 200 mm and opens its editor. The Fixed nails sub-tab "
            "(supports.tab-fixed-nails) opens Fixed nails, whose + button (supports.fixed-add-set-button) is shown, with no set",
            "The page title (shell.page-title-button) returns to the supports list (shell.page-title reads Supports): the first support "
            "of the project opens no other page, as no first-run flow navigates after an add",
        ],
        [],
        [
            {"invoke": "home.new-project-button", "timeout_ms": 10000},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"go": "supports.tab-fixed-nails", "timeout_ms": 10000},
            {"expect": "supports.fixed-add-set-button", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
        ],
    ),
    (
        "first-run-flow",
        "The first-run flow of a new project, step by step. New project opens the Supports page on its list. The Rectangle tile adds "
        "the first support, and the page title (shell.page-title-button) returns to the list. The + of the Images tab imports the image: "
        "its editor opens on Source, Anchored nails shows the placeholder Choose a fill with no choice made, and the page title closes the "
        "editor. The + of the Spools "
        "tab starts a spool, and the String tab opens on its list, with no String started. Adding an element never opens the next tab: "
        "each tab is opened from its nav item. The flow starts no add action itself, and nothing is saved.",
        [
            "no fixture: the project is created by New project on the Home page and nothing is saved, so no prompt is asked",
            "images/exif-orientation-6.jpg (python tools/gen_ui_scenarios.py --fixtures writes it, not committed) answers the file "
            "picker that the + of the Images tab opens (pick)",
            "the Rectangle of 200 mm is added with no zone by its tile (supports.shape-rectangle), the Fixed nails sub-tab (supports.tab-fixed-nails) opens, and the page title (shell.page-title-button) returns to the supports list with no fixed nail set",
            "the Images tab (shell.nav-images) is shown on its list, empty. After the import the editor opens on Source (images.edit-name-box), and Anchored nails (images.tab-anchored) shows no Fill list, as a new image has no anchored nail set",
            "the Spools tab (shell.nav-spools) is shown on its list: spools.name-box is absent (the image opens no spool editor) and the list is empty. The spool is saved with its default name Spool (spools.save-spool-button)",
            "the String tab (shell.nav-string) opens on its list: string.string-list is empty (no String is created), string.add-button is enabled, and no editor is opened, so string.support-combo is absent",
        ],
        ["images/exif-orientation-6.jpg"],
        [
            {"invoke": "home.new-project-button", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_absent": "supports.shape-picker", "timeout_ms": 1000},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"go": "supports.tab-fixed-nails", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"go": "shell.nav-images", "timeout_ms": 10000},
            {"expect_list": "images.image-list", "rows": [], "timeout_ms": 10000},
            {"pick": "images/exif-orientation-6.jpg"},
            {"invoke": "images.import-image-button", "timeout_ms": 10000},
            {"expect_enabled": "images.edit-name-box", "timeout_ms": 10000},
            {"go": "images.tab-anchored", "timeout_ms": 10000},
            {"expect_enabled": "images.anchored-add-set-button", "timeout_ms": 10000},
            {"expect_absent": "images.anchored-fill-combo", "timeout_ms": 1000},
            {"invoke": "shell.page-title-button"},
            {"expect_enabled": "images.import-image-button", "timeout_ms": 10000},
            {"go": "shell.nav-spools", "timeout_ms": 10000},
            {"expect_absent": "spools.name-box", "timeout_ms": 1000},
            {"expect_list": "spools.spool-list", "rows": [], "timeout_ms": 10000},
            {"invoke": "spools.add-spool-button", "timeout_ms": 10000},
            {"expect": "spools.name-box", "value": "Spool", "timeout_ms": 10000},
            {"invoke": "spools.save-spool-button", "timeout_ms": 10000},
            {"go": "shell.nav-string", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "String", "timeout_ms": 10000},
            {"expect_list": "string.string-list", "rows": [], "timeout_ms": 10000},
            {"expect_enabled": "string.add-button", "timeout_ms": 10000},
            {"expect_absent": "string.support-combo", "timeout_ms": 1000},
        ],
    ),
    (
        "first-run-not-first",
        "When the object is not the first one, the flow does not change: a second support and a second spool keep the page "
        "shown, with its list. The project is refgen/basic.loomora, which holds one support and three spools.",
        [
            "fixture refgen/basic.loomora (python tools/gen_ui_scenarios.py --fixtures --refgen writes it, not committed): the title "
            "Living room, the support Square 50 and three spools, so OK on a new support or a new spool is not the first of its kind",
            "the Clover tile of the picker (supports.shape-clover) adds a second support at once, then OK on Fixed nails, and the "
            "Supports page stays shown with its Add support button enabled",
            "the spool saved with OK (spools.save-spool-button, name Spool) keeps the Spools page shown, with its Add spool button (spools.add-spool-button) enabled",
        ],
        ["refgen/basic.loomora"],
        [
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker-grid", "timeout_ms": 10000},
            {"invoke": "supports.shape-clover", "timeout_ms": 10000},
            {"expect": "supports.tab-fixed-nails", "timeout_ms": 10000},
            {"go": "supports.tab-fixed-nails", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
            {"go": "shell.nav-spools"},
            {"invoke": "spools.add-spool-button", "timeout_ms": 10000},
            {"expect": "spools.save-spool-button", "value": "Add spool", "timeout_ms": 10000},
            {"invoke": "spools.save-spool-button", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "Spools", "timeout_ms": 10000},
            {"expect_enabled": "spools.add-spool-button", "timeout_ms": 10000},
        ],
    ),
)


def gen_first_run():
    """The new project and first-run flow scenarios, as {file name: (file count, text)}."""
    return {name + ".json": (len(files), dumps_scenario(name, description, assumptions, files, steps))
            for name, description, assumptions, files, steps in FIRST_RUN_SCENARIOS}


# ---- the Supports, Images and Spools pages, the features they share with the other pages, and the accessibility
# names of the window: each entry holds the steps and expectations of its scenario file ----
PAGE_SCENARIOS = (
    (
        "3d-preserved",
        "A project with a 3D frame, its mesh, a 3D layout and results of that frame (the field matrix "
        "project, matrix/matrix.loomora: frames 11 to 20 are 3D, frame 11 has its mesh, mesh source and the "
        "3D layout 7, results 8, 9 and 10 are computed on them) opens unchanged (the 3D layout is kept in the "
        "file, and no page shows it: the product has no Nail layouts page, spec 011). The frames are listed "
        "read-only as '3D, planned', the 3D support choice is not offered, the "
        "3D results are not offered to the workshop or the path export page (the nail positioning page has no "
        "result list: it exports a layout of a 2D support), their check boxes of the Project page are "
        "disabled as '3D, planned', and Save, Save as full and Save as light carry the 3D frames, the layout "
        "and the results unchanged (compared with the independent checker). 54 steps.",
        [
            "the fixture is matrix/matrix.loomora (python tools/gen_ui_scenarios.py --fixtures writes it with "
            "tools/gen_field_matrix.py --build). Its 3D case is the matrix rows 3d-typical to 3d-text-longest "
            "(frames 11 to 20), the layout 3d (7, kept in the file, shown by no page: the product has no Nail "
            "layouts page, spec 011) and the results view-typical, view-min and view-max (8, 9, 10)",
            "the rows follow the display order of the manifest of the matrix (python tools/gen_ui_scenarios.py "
            "--check reads core/tests/format/field_matrix.json and compares them again). A row holds only the "
            "cells the data model fixes: the name, the label '3D, planned' of a 3D frame, and the steps and "
            "spools of a Workshop row (read from result.json of the fixture, in the form ResultRow.Facts shows)",
            "the Export options moved to the Transfer page, which is not available yet: the Project page has no "
            "export option, and the Transfer item is disabled (expect_disabled, reason as in "
            "disabled-features.json)",
            "listed read-only: a 3D frame is a row with the second cell '3D, planned' (the same words as the 3D "
            "radio button). A 3D result is listed by the check boxes of the Export options on the Transfer page "
            "(transfer.result8-check, 9 and 10: waiting for the Transfer implementation), disabled, named, with "
            "'3D, planned' in the help text. There is no other list of every result in the application",
            "not offered: workshop.available-list and path-export.path-combo list the nine results of 2D frames "
            "in display order, then the eleven anchored results (their frame is the 2D heart outline, spec 014 "
            "FR-033), and none of the three 3D results (a closed combo box realizes only the container of its "
            "selected item, so expect_list cannot read it: each 2D result name is chosen with set and read back "
            "with expect. The absence of a 3D result from the combo is not checked, no step can prove an absent "
            "item, and the Workshop list above shows the nine 2D results and the eleven anchored results. The "
            "result with an empty name is not chosen, its label is not stated by the scenario)",
            "the 3D support choice is not offered: 3D supports are planned (\u00a72.3). "
            "The + button opens the shape picker (supports.shape-picker), which has no kind choice and whose page "
            "title returns to the list. No action on a 3D row can be tried, since a 3D row opens no editor",
            "The export of the Project page (the Save as button saves the project itself "
            "and ignores the profile) moved to the Transfer page (transfer.export-button, "
            "transfer.export-report-text). The 3D checks of the exports wait for the Transfer implementation",
            "Save in place: the title is edited, the project is saved and reopened after a restart. The 3D "
            "entries of the saved file equal the matrix, which is what the file carried before",
            "same-bytes: opening the project leaves its bytes and modification time unchanged (FR-004)",
        ],
        [
            "matrix/matrix.loomora",
        ],
        [
            {"pick": "matrix/matrix.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {
                "expect": "project.warnings-list",
                "value": "warn.unknown_entry: the entry x-acme/notes.txt is not defined by this version of the format. It is kept (x-acme/notes.txt)\nwarn.origin_offset: the bounding box of the frame is centred at x = 0.5 mm, not at the origin (tolerance 0.01 mm) (frames/12/frame.json)",
                "timeout_ms": 10000,
            },
            {"invoke": "project.close-report-button"},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"expect_file": "matrix/matrix.loomora", "check": "same-bytes"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [
                    ["Frame typical"],
                    [""],
                    [
                        "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
                    ],
                    ["Frame absent"],
                    ["Cafe\u0301 re\u0301sume\u0301 A\u030a"],
                    ["Loom \U0001f9f5 \U0001f9f6 weave \U0001f9f5"],
                    ["  padded  text  "],
                    [
                        "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
                    ],
                    ["Frame outline-heart"],
                    ["Frame outline-star"],
                    ["Frame outline-svg"],
                    ["Frame outline-polygon"],
                    ["Frame 3d-typical", "3D, planned"],
                    ["", "3D, planned"],
                    [
                        "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
                        "3D, planned",
                    ],
                    ["Frame 3d-extrusion", "3D, planned"],
                    ["Frame 3d-revolution", "3D, planned"],
                    ["Frame 3d-csg", "3D, planned"],
                    ["Cafe\u0301 re\u0301sume\u0301 A\u030a", "3D, planned"],
                    ["Loom \U0001f9f5 \U0001f9f6 weave \U0001f9f5", "3D, planned"],
                    ["  padded  text  ", "3D, planned"],
                    [
                        "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
                        "3D, planned",
                    ],
                ],
            },
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {
                "expect_disabled": "shell.nav-transfer",
                "reason": "Transfer to a phone or a machine is not available in this version.",
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Result typical", "12 steps, 2 spools"],
                    ["", "0 steps, 1 spool"],
                    [
                        "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
                        "256 steps, 3 spools",
                    ],
                    ["Result absent", "3 steps, 1 spool"],
                    ["Cafe\u0301 re\u0301sume\u0301 A\u030a", "3 steps, 1 spool"],
                    ["Loom \U0001f9f5 \U0001f9f6 weave \U0001f9f5", "3 steps, 1 spool"],
                    ["  padded  text  ", "3 steps, 1 spool"],
                    [
                        "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
                        "3 steps, 1 spool",
                    ],
                    ["Result levels", "12 steps, 2 spools"],
                    ["Result anchored-typical", "3 steps, 1 spool"],
                    ["Result anchored-min", "3 steps, 1 spool"],
                    ["Result anchored-density-min", "3 steps, 1 spool"],
                    ["Result anchored-density-max", "3 steps, 1 spool"],
                    ["Result anchored-edge-min", "3 steps, 1 spool"],
                    ["Result anchored-edge-optional", "3 steps, 1 spool"],
                    ["Result anchored-edge-typical", "3 steps, 1 spool"],
                    ["Result anchored-max", "3 steps, 1 spool"],
                    ["Result anchored-mesh-typical", "3 steps, 1 spool"],
                    ["Result anchored-mesh-max", "3 steps, 1 spool"],
                    ["Result anchored-motif", "3 steps, 1 spool"],
                ],
            },
            {"go": "shell.nav-path-export"},
            {"set": "path-export.path-combo", "value": "Result typical"},
            {"expect": "path-export.path-combo", "value": "Result typical"},
            {
                "set": "path-export.path-combo",
                "value": "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
            },
            {
                "expect": "path-export.path-combo",
                "value": "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
            },
            {"set": "path-export.path-combo", "value": "Result absent"},
            {"expect": "path-export.path-combo", "value": "Result absent"},
            {"set": "path-export.path-combo", "value": "Cafe\u0301 re\u0301sume\u0301 A\u030a"},
            {"expect": "path-export.path-combo", "value": "Cafe\u0301 re\u0301sume\u0301 A\u030a"},
            {"set": "path-export.path-combo", "value": "Loom \U0001f9f5 \U0001f9f6 weave \U0001f9f5"},
            {"expect": "path-export.path-combo", "value": "Loom \U0001f9f5 \U0001f9f6 weave \U0001f9f5"},
            {"set": "path-export.path-combo", "value": "  padded  text  "},
            {"expect": "path-export.path-combo", "value": "  padded  text  "},
            {
                "set": "path-export.path-combo",
                "value": "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
            },
            {
                "expect": "path-export.path-combo",
                "value": "0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdefghij0123456789abcdef",
            },
            {"set": "path-export.path-combo", "value": "Result levels"},
            {"expect": "path-export.path-combo", "value": "Result levels"},
            {"pick": "matrix/matrix.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {
                "expect": "project.warnings-list",
                "value": "warn.unknown_entry: the entry x-acme/notes.txt is not defined by this version of the format. It is kept (x-acme/notes.txt)\nwarn.origin_offset: the bounding box of the frame is centred at x = 0.5 mm, not at the origin (tolerance 0.01 mm) (frames/12/frame.json)",
                "timeout_ms": 10000,
            },
            {"invoke": "project.close-report-button"},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {
                "expect_disabled": "shell.nav-transfer",
                "reason": "Transfer to a phone or a machine is not available in this version.",
            },
            {"pick": "matrix/matrix.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {
                "expect": "project.warnings-list",
                "value": "warn.unknown_entry: the entry x-acme/notes.txt is not defined by this version of the format. It is kept (x-acme/notes.txt)\nwarn.origin_offset: the bounding box of the frame is centred at x = 0.5 mm, not at the origin (tolerance 0.01 mm) (frames/12/frame.json)",
                "timeout_ms": 10000,
            },
            {"invoke": "project.close-report-button"},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"set": "project.title-box", "value": "Living room edited"},
            {"expect_enabled": "project.save-button", "help": "Writes the changes", "timeout_ms": 10000},
            {"invoke": "project.save-button", "timeout_ms": 10000},
            {"expect_enabled": "project.save-button", "help": "like Save as", "timeout_ms": 10000},
            {"restart": True},
            {"pick": "matrix/matrix.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room edited", "timeout_ms": 10000},
            {
                "expect": "project.warnings-list",
                "value": "warn.unknown_entry: the entry x-acme/notes.txt is not defined by this version of the format. It is kept (x-acme/notes.txt)\nwarn.origin_offset: the bounding box of the frame is centred at x = 0.5 mm, not at the origin (tolerance 0.01 mm) (frames/12/frame.json)",
                "timeout_ms": 10000,
            },
            {"invoke": "project.close-report-button"},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"expect_file": "matrix/matrix.loomora", "check": "validate"},
            {"expect_file": "matrix/matrix.loomora", "check": "matrix:frames", "case": "matrix"},
            {"expect_file": "matrix/matrix.loomora", "check": "matrix:layouts", "case": "matrix"},
            {"expect_file": "matrix/matrix.loomora", "check": "matrix:nails", "case": "matrix"},
            {"expect_file": "matrix/matrix.loomora", "check": "matrix:results", "case": "matrix"},
        ],
    ),
    (
        "dependents",
        "A change or a removal that would also remove results asks first. On the reference project multi (3 "
        "frames, 5 layouts, 4 images, 6 spools, 5 results) the frame Square 50 is changed and Wide 60 "
        "removed, the image Portrait is removed, the spool Spool 1 is changed and Spool 6 removed: the dialog "
        "lists the dependent results, Cancel changes nothing, the same action then confirmed removes them "
        "(and the layouts of a removed frame), and the project saved afterwards is valid. A rename of a frame "
        "or a spool, and a change of the available length of a spool, remove nothing and show no dialog. The "
        "fixed nail sets of a removed support are listed with it. The Strings that use a removed item are "
        "checked in support-delete-confirmation and support-fixed-nails-rename-delete.",
        [
            "the fixture is refgen/multi.loomora (python tools/gen_ui_scenarios.py --fixtures --refgen "
            "<loomora_refgen>). Its relations (core/tests/multi_project.hpp, build_multi): Heart is on Square 50, "
            "layout Heart 190, image Portrait, spools 1 and 2. Circle on Square 50, Circle 200, Landscape, spools "
            "2, 3, 4. Ring on Wide 60, Ring 100, Portrait, spools 1 and 4. Cube on the 3D frame Cube 100, layout "
            "Top ring, images Color and Square, spools 5 and 6. Circle again on Square 50, Circle 200, Color, "
            "spools 1, 3, 5, 6. The layout Ring 50 is used by no result",
            "which changes remove results follows the table 'Which changes count' of "
            "docs/implementation/specs/002-loomora-file-format/data-model.md: a frame geometry change removes the "
            "results of the layouts of the frame and keeps the layouts, a frame removal removes its layouts and "
            "their results, a layout change or removal removes the results that use it, an image removal removes "
            "the results that use it, a spool diameter change or removal removes the results that select it. A "
            "name and an available_length_mm remove nothing",
            "the dialog is the one of Session/DependentsDialog.cs: dependents.results-list holds one text per "
            "dependent item with its name between quotes (a layout and a result alike, as a frame removal lists "
            "its layouts), dependents.confirm-button is 'Remove the results' and dependents.cancel-button is "
            "'Cancel'. None of the three is in automation-ids.md, and the dialog is read with expect contains on "
            "the group dependents.results-list, which the runner must read as the joined texts of its children. A "
            "name is looked for between quotes so that Heart is not found in Heart 190",
            "the action that raises the dialog is invoked, the dialog is read, then answered with an invoke of "
            "its button, answer is not used because it would close the dialog before it is read",
            "Cancel closes the dialog and leaves the editor of the item open with the typed value (the change was "
            "not made): the scenario goes back to the list with the Back button of the editor before it reads the "
            "lists again. Cancel changes nothing: after it the lists of the Supports, Images and Spools pages and "
            "the Workshop available list are read again and equal those of the opened project. The same action is "
            "then repeated and confirmed, so a Cancel also leaves the editor usable",
            "workshop.available-list shows the results of 2D frames in display order (the Cube result, on a 3D "
            "frame, is never listed), so the removal of Cube is read through the dialog only",
            "a change is typed into the editor of the selected item and applied by the Fixed nails sub-tab of a "
            "support (supports.tab-fixed-nails, which stores it and opens Fixed nails. A Cancel leaves the change "
            "pending, so the page title asks again. A second Cancel keeps the editor open with its input, and the typed value is "
            "set back (width 500, diameter 0.3) before the title returns to the list, and the step after a "
            "confirm goes through shell.nav-supports to show the list) and by the Save button of a spool "
            "(save-spool), which shows the list again. A removal uses the remove button (remove-support) or, for "
            "an image, a layout and a spool, the Delete or Remove item of the menu of its row. A selected row of "
            "the Supports list opens its editor, and a spool in the same way with spools.spool<N>-actions-button "
            "(N the identifier of the spool: Spool 1 to Spool 6 are 1 to 6) and spools.edit-menu-item or "
            "spools.delete-menu-item",
            "the product has no Nail layouts page (spec 011, FR-001): no step opens a layout or changes a nailing "
            "area",
            "after a confirmation, and after a change without a dialog, the project is saved with Save as to "
            "dependents-<case>.loomora and checked with the backend (check validate). Save as also clears the "
            "unsaved state, so the next Open shows no prompt. Save as runs on a worker, so the step before the "
            "file check waits for project.saved-notice to name the file",
            "a list row is read as the cells it shows: the name, then its detail when it has one (Images: the "
            "size, Spools: colour, diameter and length, Workshop: steps and spools, 3D frames: '3D, planned'). "
            "The Images page shows a name and a size, as large-project.json expects too",
            "an image is removed only: the Images page edits nothing (requirements 4.1), so no step changes a "
            "stored image",
            "the Remove item of the row menu (supports.remove-menu-item) opens the dependents dialog directly: "
            "the separate 'Remove support?' dialog is deleted (contracts/ui.md, section 5, research R9), so no "
            "answer step is used before it. The editor of a support has no Remove button "
            "(the removal is only in the list)",
        ],
        [
            "refgen/multi.loomora",
        ],
        [
            {"pick": "refgen/multi.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Several items", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support1-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"set": "shape.width-number", "value": 450},
            {"go": "supports.tab-fixed-nails"},
            {"expect": "dependents.results-list", "contains": "\"Heart\""},
            {"expect": "dependents.results-list", "contains": "\"Circle\""},
            {"expect": "dependents.results-list", "contains": "\"Circle again\""},
            {"invoke": "dependents.cancel-button"},
            {"invoke": "shell.page-title-button"},
            {"invoke": "dependents.cancel-button"},
            {"expect": "shape.width-number", "value": 450},
            {"set": "shape.width-number", "value": 500},
            {"invoke": "shell.page-title-button"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Heart", "400 steps, 2 spools"],
                    ["Circle", "600 steps, 3 spools"],
                    ["Ring", "300 steps, 2 spools"],
                    ["Circle again", "500 steps, 4 spools"],
                ],
            },
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support1-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"set": "shape.width-number", "value": 450},
            {"go": "supports.tab-fixed-nails"},
            {"expect": "dependents.results-list", "contains": "\"Heart\""},
            {"expect": "dependents.results-list", "contains": "\"Circle\""},
            {"expect": "dependents.results-list", "contains": "\"Circle again\""},
            {"invoke": "dependents.confirm-button"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {"expect_list": "workshop.available-list", "rows": [["Ring", "300 steps, 2 spools"]]},
            {"pick": "dependents-frame-change.loomora"},
            {"invoke": "project.save-as-button", "timeout_ms": 10000},
            {"expect_file": "dependents-frame-change.loomora", "check": "validate"},
            {"pick": "refgen/multi.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Several items", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support2-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"set": "supports.name-box", "value": "Wide 60 renamed"},
            {"go": "supports.tab-fixed-nails"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60 renamed"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Heart", "400 steps, 2 spools"],
                    ["Circle", "600 steps, 3 spools"],
                    ["Ring", "300 steps, 2 spools"],
                    ["Circle again", "500 steps, 4 spools"],
                ],
            },
            {"pick": "dependents-frame-rename.loomora"},
            {"invoke": "project.save-as-button", "timeout_ms": 10000},
            {"expect_file": "dependents-frame-rename.loomora", "check": "validate"},
            {"pick": "refgen/multi.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Several items", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support2-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.support2-actions-button"},
            {"invoke": "supports.remove-menu-item"},
            {"expect": "dependents.results-list", "contains": "\"Ring 100\""},
            {"expect": "dependents.results-list", "contains": "\"Ring 50\""},
            {"expect": "dependents.results-list", "contains": "\"Ring\""},
            {"invoke": "dependents.cancel-button"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Heart", "400 steps, 2 spools"],
                    ["Circle", "600 steps, 3 spools"],
                    ["Ring", "300 steps, 2 spools"],
                    ["Circle again", "500 steps, 4 spools"],
                ],
            },
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support2-actions-button"},
            {"invoke": "supports.remove-menu-item"},
            {"expect": "dependents.results-list", "contains": "\"Ring 100\""},
            {"expect": "dependents.results-list", "contains": "\"Ring 50\""},
            {"expect": "dependents.results-list", "contains": "\"Ring\""},
            {"invoke": "dependents.confirm-button"},
            {"go": "shell.nav-supports"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"], ["Cube 100", "3D, planned"]]},
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Heart", "400 steps, 2 spools"],
                    ["Circle", "600 steps, 3 spools"],
                    ["Circle again", "500 steps, 4 spools"],
                ],
            },
            {"pick": "dependents-frame-remove.loomora"},
            {"invoke": "project.save-as-button", "timeout_ms": 10000},
            {"expect_file": "dependents-frame-remove.loomora", "check": "validate"},
            {"pick": "refgen/multi.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Several items", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-images"},
            {"invoke": "images.image1-actions-button"},
            {"invoke": "images.remove-menu-item"},
            {"expect": "dependents.results-list", "contains": "\"Heart\""},
            {"expect": "dependents.results-list", "contains": "\"Ring\""},
            {"invoke": "dependents.cancel-button"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Heart", "400 steps, 2 spools"],
                    ["Circle", "600 steps, 3 spools"],
                    ["Ring", "300 steps, 2 spools"],
                    ["Circle again", "500 steps, 4 spools"],
                ],
            },
            {"go": "shell.nav-images"},
            {"invoke": "images.image1-actions-button"},
            {"invoke": "images.remove-menu-item"},
            {"expect": "dependents.results-list", "contains": "\"Heart\""},
            {"expect": "dependents.results-list", "contains": "\"Ring\""},
            {"invoke": "dependents.confirm-button"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [["Landscape", "8 \u00d7 8 px"], ["Color", "8 \u00d7 8 px"], ["Square", "8 \u00d7 8 px"]],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [["Circle", "600 steps, 3 spools"], ["Circle again", "500 steps, 4 spools"]],
            },
            {"pick": "dependents-image-remove.loomora"},
            {"invoke": "project.save-as-button", "timeout_ms": 10000},
            {"expect_file": "dependents-image-remove.loomora", "check": "validate"},
            {"pick": "refgen/multi.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Several items", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-spools"},
            {"invoke": "spools.spool1-actions-button"},
            {"invoke": "spools.edit-menu-item"},
            {"set": "spools.diameter-number", "value": 0.4},
            {"invoke": "spools.save-spool-button"},
            {"expect": "dependents.results-list", "contains": "\"Heart\""},
            {"expect": "dependents.results-list", "contains": "\"Ring\""},
            {"expect": "dependents.results-list", "contains": "\"Circle again\""},
            {"invoke": "dependents.cancel-button"},
            {"invoke": "shell.page-title-button"},
            {"invoke": "dependents.cancel-button"},
            {"expect": "spools.diameter-number", "value": 0.4},
            {"set": "spools.diameter-number", "value": 0.3},
            {"invoke": "shell.page-title-button"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Heart", "400 steps, 2 spools"],
                    ["Circle", "600 steps, 3 spools"],
                    ["Ring", "300 steps, 2 spools"],
                    ["Circle again", "500 steps, 4 spools"],
                ],
            },
            {"go": "shell.nav-spools"},
            {"invoke": "spools.spool1-actions-button"},
            {"invoke": "spools.edit-menu-item"},
            {"set": "spools.diameter-number", "value": 0.4},
            {"invoke": "spools.save-spool-button"},
            {"expect": "dependents.results-list", "contains": "\"Heart\""},
            {"expect": "dependents.results-list", "contains": "\"Ring\""},
            {"expect": "dependents.results-list", "contains": "\"Circle again\""},
            {"invoke": "dependents.confirm-button"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.4 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {"expect_list": "workshop.available-list", "rows": [["Circle", "600 steps, 3 spools"]]},
            {"pick": "dependents-spool-change.loomora"},
            {"invoke": "project.save-as-button", "timeout_ms": 10000},
            {"expect_file": "dependents-spool-change.loomora", "check": "validate"},
            {"pick": "refgen/multi.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Several items", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-spools"},
            {"invoke": "spools.spool2-actions-button"},
            {"invoke": "spools.edit-menu-item"},
            {"set": "spools.name-box", "value": "Spool 2 renamed"},
            {"set": "spools.length-number", "value": 250},
            {"invoke": "spools.save-spool-button"},
            # the save ends after the click: expect_absent does not wait for a control to go, so wait for the list first
            {"expect": "spools.add-spool-button", "timeout_ms": 30000},
            {"expect_absent": "spools.name-box", "timeout_ms": 1000},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2 renamed", "#ff0000, 0.3 mm, 250 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Heart", "400 steps, 2 spools"],
                    ["Circle", "600 steps, 3 spools"],
                    ["Ring", "300 steps, 2 spools"],
                    ["Circle again", "500 steps, 4 spools"],
                ],
            },
            {"pick": "dependents-spool-rename-length.loomora"},
            {"invoke": "project.save-as-button", "timeout_ms": 10000},
            {"expect_file": "dependents-spool-rename-length.loomora", "check": "validate"},
            {"pick": "refgen/multi.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Several items", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-spools"},
            {"invoke": "spools.spool6-actions-button"},
            {"invoke": "spools.delete-menu-item"},
            {"expect": "dependents.results-list", "contains": "\"Cube\""},
            {"expect": "dependents.results-list", "contains": "\"Circle again\""},
            {"invoke": "dependents.cancel-button"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                    ["Spool 6", "#808080, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Heart", "400 steps, 2 spools"],
                    ["Circle", "600 steps, 3 spools"],
                    ["Ring", "300 steps, 2 spools"],
                    ["Circle again", "500 steps, 4 spools"],
                ],
            },
            {"go": "shell.nav-spools"},
            {"invoke": "spools.spool6-actions-button"},
            {"invoke": "spools.delete-menu-item"},
            {"expect": "dependents.results-list", "contains": "\"Cube\""},
            {"expect": "dependents.results-list", "contains": "\"Circle again\""},
            {"invoke": "dependents.confirm-button"},
            {"go": "shell.nav-supports"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]],
            },
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [
                    ["Portrait", "64 \u00d7 64 px"],
                    ["Landscape", "8 \u00d7 8 px"],
                    ["Color", "8 \u00d7 8 px"],
                    ["Square", "8 \u00d7 8 px"],
                ],
            },
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool 4", "#00aa00, 0.3 mm, 200 m"],
                    ["Spool 5", "#ffaa00, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-workshop"},
            {
                "expect_list": "workshop.available-list",
                "rows": [
                    ["Heart", "400 steps, 2 spools"],
                    ["Circle", "600 steps, 3 spools"],
                    ["Ring", "300 steps, 2 spools"],
                ],
            },
            {"pick": "dependents-spool-remove.loomora"},
            {"invoke": "project.save-as-button", "timeout_ms": 10000},
            {"expect_file": "dependents-spool-remove.loomora", "check": "validate"},
        ],
    ),
    (
        "disabled-features",
        "The features of Session/Unavailable.cs (research D13, FR-031 to FR-033, SC-007) are shown disabled "
        "with their reason and cannot be invoked: the Network section (its navigation item), Nail positioning "
        "(the whole Augmented reality group), Transfer (navigation item), the 3D row, the CSV file choice of "
        "the CSV coordinates shape, Workshop (Voice mode), Settings (Voice and Language). The String tab is "
        "not in that table: its Start button reads Start while no run is in progress, and Stop while one is "
        "(spec 014, FR-025). The Parameters stay editable and are saved in the project. "
        "Settings lists every feature with its reason.",
        [
            "the reason texts and the feature locations are those of "
            "ui/modern/windows-winui3/Session/Unavailable.cs, copied exactly. expect_disabled checks that the "
            "reason is in the help text, that the control is disabled and named, and that an invoke is refused "
            "(contract)",
            "fixtures written by python tools/gen_ui_scenarios.py --fixtures --refgen (not committed): "
            "refgen/basic.loomora (title Living room, one frame Square 50, one fixed nail set Circle 200 on it, "
            "one image Portrait, the String Test, three spools, one result), refgen/multi.loomora (title Several "
            "items, frames Square 50, Wide 60 and the 3D frame Cube 100) for the 3D row, path-reference.loomora "
            "(the String Test, one spool) for the last step, images/exif-orientation-6.jpg, which the Images step "
            "imports with + (the backend detects it as solid shapes, so the step sets its type to Photograph "
            "before Density, which solid shapes refuse)",
            "a radio is read back with expect and value true when it is selected (set takes value true, the "
            "convention of the other scenarios)",
            "a list is chosen with set on its id and the row name (the convention of export-profiles and "
            "roundtrip-matrix): the 3D row is named Cube 100, 3D, planned "
            "(ui/modern/windows-winui3/Prototype/Pages/SupportZones.cs, RowName)",
            "the expanders that are collapsed by default (no IsExpanded in the XAML) are opened by invoke on "
            "their section id, the convention of the Export options section, now on the Transfer page "
            "(transfer.export-options-section): settings.workshop-section, workshop.mode-and-pace-section, "
            "string.weaving-and-limits-section, string.quality-and-engine-section. The Workshop expander is "
            "inside the player, which is shown only once a result is started (workshop.result1-start-button, the "
            "one result of the basic fixture), so that step comes first. Each is invoked once per page visit, a "
            "restart or a new page visit collapses them again",
            "settings.unavailable-features-list (a List, the twelve rows of Settings > Features not available "
            "here, two cells per row: the location, then the reason, in the table order of Unavailable.cs). Used "
            "by the expect_list of the Settings part. The list is always shown on the Settings page (no "
            "expander), so no step opens a section for it",
            "Network: the Network section is disabled as a whole (shell.nav-network, Unavailable.cs id network, "
            "requirements section 2.3, changelog 2026-12-13): its page cannot be opened, so its remote controls "
            "(network.a-remote-server-radio, network.server-address-box, network.connect-button, "
            "network.disconnect-button, network.remote-tls-toggle) are not checked here",
            "Positioning: the Augmented reality group (positioning.augmented-reality-button and the panel with "
            "ar-back-button, the three millimetre boxes, Export marker sheet and Start placement session) is in a "
            "panel that is Visibility Collapsed in the current XAML (PositioningPage.xaml, ArPanel). The runner "
            "finds no collapsed control. T088 must show the group disabled, not collapsed, for these steps to "
            "pass. The planned notice positioning.planned-notice is an InfoBar, not a control: its text is not "
            "checked here",
            "Transfer: shell.nav-transfer stays visible and unselectable (T089). Go on it is not used because go "
            "fails when the item is unavailable",
            "Support CSV: the button supports.choose-csv-file-button (accessible name Choose CSV file, in "
            "FreeCsvPanel of SupportsPage.xaml) is collapsed unless the shape is CSV coordinates, so the step "
            "first sets shape.shape-combo (ShapeConfigPanel) to CSV coordinates, checks its hint and the "
            "free-shape text, checks the button disabled with the reason of Unavailable.cs (support.csv), then "
            "sets the shape back to Square, the shape of Square 50 (the ComboBoxItem names of "
            "ShapeConfigPanel.xaml). The revert is not checked in the session",
            "Support 3D: the 3D choice is not offered, the Add support button "
            "(supports.add-support-button) is reached from the list through the page title "
            "(shell.page-title-button) of the editor of the 2D row Square 50. The \"...\" button of the 3D row "
            "(supports.support3-actions-button, id 3 of Cube 100) is disabled with the reason as help text "
            "(SupportZones.cs, ActionsHelp). supports.import-mesh-button is not checked: it sits in Shape3DPanel, "
            "which SupportsPage.xaml.cs keeps collapsed (line 200) and a 3D row opens no editor, so the runner "
            "cannot reach it. The page owner must decide how the mesh action of a 3D support is shown",
            "Support 2D: the + button (supports.add-support-button) opens the shape picker "
            "(supports.shape-picker), checked as shown. The page title (shell.page-title-button) returns to the "
            "list",
            "Persistence: the title is changed so that Save writes the file. Restart, then Open on the same file "
            "(a restart does not reopen the last project). The values read back are the ones saved in the "
            "project. expect_file validate checks the saved file. The bytes of compute.json are compared by "
            "roundtrip-matrix (T096), not here. The Settings not-stored check of Voice and Language belongs to "
            "settings.json (T091)",
            "no unsaved prompt is armed before the open of path-reference: the project is not dirty at that point "
            "(nothing the scenario does after the restart edits it), so Session/ProjectCommands.cs OpenFileAsync "
            "opens the file without asking. An answer step failed with no dialog",
            "String tab: the weaving strategy (string.weaving-group, spec 006 FR-018) is shown with two or more spools, and the String Test of refgen/basic.loomora has three, "
            "so its Sequential and Interleaved radio buttons are checked enabled. The solid-shapes choice of the image type has no control in contracts/ui.md, so it is not checked here (open point, T014). "
            "Image type is set on Images > Source.",
            "String tab: string.start-button reads Start while no run is in progress, and Stop only while a run goes on (run_idle_steps). "
            "No Stop or Save control is checked here.",
            "Images: the Density method is one of the choices of Anchored nails "
            "(images.anchored-density-poisson-radio). The image is imported with +, its editor opens on Source "
            "(images.edit-name-box), its type is set to Photograph on Source (images.edit-type-combo), then "
            "Anchored nails (images.tab-anchored) is opened: Density is chosen, its options group "
            "(images.anchored-options-section) is opened, its Poisson method is chosen, and the rules and the "
            "Photograph type are kept after a save and a restart. The fixed nail sets have Outline and Interior "
            "only.",
        ],
        [
            "refgen/multi.loomora",
            "refgen/basic.loomora",
            "path-reference.loomora",
            "images/exif-orientation-6.jpg",
        ],
        [
            {"pick": "refgen/multi.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Several items", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support1-actions-button", "timeout_ms": 10000},
            {"invoke": "supports.edit-menu-item"},
            {"set": "shape.shape-combo", "value": "CSV coordinates"},
            {
                "expect": "shape.free-shape-hint-text",
                "contains": "Coordinates come from a CSV file (x, y in mm).",
            },
            {"expect": "supports.free-shape-text", "contains": "No preview for CSV coordinates"},
            {
                "expect_disabled": "supports.choose-csv-file-button",
                "reason": "CSV coordinates supports are not available in this version.",
            },
            {"set": "shape.shape-combo", "value": "Rectangle"},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {
                "expect_disabled": "supports.support3-actions-button",
                "reason": "3D supports are planned and not available in this version.",
            },
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {
                "expect_disabled": "shell.nav-network",
                "reason": "Network computation is not available in this version.",
            },
            {"go": "shell.nav-images"},
            {"pick": "images/exif-orientation-6.jpg"},
            {"invoke": "images.import-image-button", "timeout_ms": 10000},
            {"expect_enabled": "images.edit-name-box", "timeout_ms": 10000},
            {"set": "images.edit-type-combo", "value": "Photograph"},
            {"go": "images.tab-anchored", "timeout_ms": 10000},
            {"invoke": "images.anchored-add-set-button", "timeout_ms": 10000},
            {"expect_enabled": "images.anchored-fill-combo", "timeout_ms": 10000},
            {"set": "images.anchored-fill-combo", "value": "Density"},
            {"invoke": "images.anchored-options-section"},
            {"set": "images.anchored-density-poisson-radio", "value": True},
            {"expect": "images.anchored-density-poisson-radio", "value": True},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {"go": "shell.nav-string"},
            {"set": "string.string-list", "value": "Test", "timeout_ms": 10000},
            {"expect": "string.name-box", "value": "Test", "timeout_ms": 10000},
            {"go": "string.tab-run"},
            *run_idle_steps(10000),
            {"go": "string.tab-parameters"},
            {"invoke": "string.weaving-and-limits-section"},
            {"expect_enabled": "string.sequential-radio"},
            {"expect_enabled": "string.interleaved-radio"},
            {"set": "string.lines-number", "value": 400},
            {"expect": "string.lines-number", "value": 400},
            {"invoke": "string.quality-and-engine-section"},
            {"set": "string.resolution-combo", "value": "2 px, high quality"},
            {"expect": "string.resolution-combo", "value": "2 px, high quality"},
            {"set": "string.engine-combo", "value": "CPU"},
            {"expect": "string.engine-combo", "value": "CPU"},
            {"go": "shell.nav-positioning"},
            {
                "expect_disabled": "positioning.augmented-reality-button",
                "reason": "Augmented reality placement is not available in this version.",
            },
            {
                "expect_disabled": "positioning.ar-back-button",
                "reason": "Augmented reality placement is not available in this version.",
            },
            {
                "expect_disabled": "positioning.marker-side-millimetres-box",
                "reason": "Augmented reality placement is not available in this version.",
            },
            {
                "expect_disabled": "positioning.marker-sheet-margin-millimetres-box",
                "reason": "Augmented reality placement is not available in this version.",
            },
            {
                "expect_disabled": "positioning.placement-tolerance-millimetres-box",
                "reason": "Augmented reality placement is not available in this version.",
            },
            {
                "expect_disabled": "positioning.export-marker-sheet-button",
                "reason": "Augmented reality placement is not available in this version.",
            },
            {
                "expect_disabled": "positioning.start-placement-session-button",
                "reason": "Augmented reality placement is not available in this version.",
            },
            {
                "expect_disabled": "shell.nav-transfer",
                "reason": "Transfer to a phone or a machine is not available in this version.",
            },
            {"go": "shell.nav-workshop"},
            {"invoke": "workshop.result1-start-button", "timeout_ms": 10000},
            {"invoke": "workshop.mode-and-pace-section"},
            {
                "expect_disabled": "workshop.voice-mode-radio",
                "reason": "Speech recognition is not available in this version.",
            },
            {"go": "shell.nav-settings"},
            {
                "expect_disabled": "settings.language-combo",
                "reason": "Only English is available in this version.",
            },
            {"invoke": "settings.workshop-section"},
            {
                "expect_disabled": "settings.voice-toggle",
                "reason": "Spoken narration is not available in this version.",
            },
            {
                "expect_list": "settings.unavailable-features-list",
                "rows": [
                    [
                        "Network: \"A remote server\" and its controls",
                        "Remote computation is not available in this version.",
                    ],
                    [
                        "Nail positioning: Augmented reality group",
                        "Augmented reality placement is not available in this version.",
                    ],
                    ["Network section", "Network computation is not available in this version."],
                    [
                        "Transfer section",
                        "Transfer to a phone or a machine is not available in this version.",
                    ],
                    [
                        "Supports: 3D support choice and actions on a 3D frame",
                        "3D supports are planned and not available in this version.",
                    ],
                    [
                        "Supports: Choose CSV file for the CSV coordinates shape",
                        "CSV coordinates supports are not available in this version.",
                    ],
                    [
                        "Supports: Fixed nails, Nailing area: CSV coordinates",
                        "Reading a CSV file is not available in this version.",
                    ],
                    ["Workshop: Voice mode", "Speech recognition is not available in this version."],
                    ["Settings: Voice option", "Spoken narration is not available in this version."],
                    ["Settings: Language option", "Only English is available in this version."],
                    ["Home: Quick tour", "The quick tour will come in a later version."],
                    ["Home: Long tour", "The long tour will come in a later version."],
                ],
            },
            {"set": "project.title-box", "value": "Living room saved"},
            {"invoke": "project.save-button", "timeout_ms": 10000},
            {"restart": True},
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room saved", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {
                "expect_disabled": "shell.nav-network",
                "reason": "Network computation is not available in this version.",
            },
            {"go": "shell.nav-images"},
            {"invoke": "images.image2-actions-button", "timeout_ms": 10000},
            {"invoke": "images.edit-menu-item"},
            {"expect": "images.edit-type-combo", "value": "Photograph", "timeout_ms": 10000},
            {"go": "images.tab-anchored"},
            {"expect": "images.anchored-fill-combo", "value": "Density", "timeout_ms": 10000},
            {"invoke": "images.anchored-options-section"},
            {"expect": "images.anchored-density-poisson-radio", "value": True},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {"go": "shell.nav-string"},
            {"set": "string.string-list", "value": "Test", "timeout_ms": 10000},
            {"expect": "string.name-box", "value": "Test", "timeout_ms": 10000},
            {"go": "string.tab-parameters"},
            {"invoke": "string.quality-and-engine-section"},
            {"expect": "string.lines-number", "value": 400},
            {"expect": "string.resolution-combo", "value": "2 px, high quality"},
            {"expect": "string.engine-combo", "value": "CPU"},
            {"expect_file": "refgen/basic.loomora", "check": "validate"},
            {"pick": "path-reference.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-string"},
            {"set": "string.string-list", "value": "Test", "timeout_ms": 10000},
            {"expect": "string.name-box", "value": "Test", "timeout_ms": 10000},
            {"go": "string.tab-run"},
            {"expect_enabled": "string.start-button", "timeout_ms": 10000},
        ],
    ),
    (
        "shape-label",
        "The shape box of the shape panel is labelled by the page that hosts the panel: \"Shape\" on the "
        "Supports page (supports.support-shape-panel). The label is the text on the left of the box when the "
        "options column is wide, and the text above the box when the column is narrow and its accessible name "
        "(ShapeConfigPanel.ShapeHeader). The product has no Nail layouts page (spec 011, ADR 0044), and the "
        "Nails page does not use the panel. This scenario opens the editor of an existing support (Edit), "
        "whose shape box is shown, and the editor of a new support, whose shape comes from its picker tile "
        "and whose shape box is hidden. It checks that each panel names its controls, and leaves every editor "
        "without saving. The label itself cannot be read by a step yet (see the assumptions).",
        [
            "fixture refgen/basic.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not "
            "committed): one frame Square 50 (500 mm square), one layout Circle 200 on it",
            "the editor of the existing support Square 50 shows its shape box, which reads Rectangle (its outline "
            "is a rectangle of 500 by 500 mm, core/tests/basic_project.hpp). The editor of a new support takes "
            "its shape from its picker tile (the Rectangle tile here) and hides its shape box, so "
            "shape.shape-combo is absent (SupportsPage.OpenNewEditor, ShapeConfigPanel.ShowShape)",
            "expect_named checks that each control of the panel has an accessible name, not which name: the text "
            "'Shape' (label and accessible name of shape.shape-combo on the Supports page) is not checked by this "
            "scenario",
            "MISSING STEP, not added (UiTest/ScenarioRunner.cs has no step that reads a label or an exact "
            "accessible name): {\"expect_label\":\"shape.shape-combo\", \"value\": \"Shape\"} in the editor of the "
            "existing support. Once the runner has the step, this line goes after the expect steps below",
            "the project is left unchanged and not saved. Every editor is closed with its Back without saving "
            "(the Back of a new support returns to the picker, whose own Back returns to the list), so no prompt",
        ],
        [
            "refgen/basic.loomora",
        ],
        [
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support1-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"expect": "shape.shape-combo", "value": "Rectangle", "timeout_ms": 10000},
            {"expect_named": "supports.support-shape-panel"},
            {"invoke": "shell.page-title-button"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"]]},
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "shape.shape-combo", "value": "Rectangle", "timeout_ms": 10000},
            {"expect_named": "supports.support-shape-panel"},
            {"invoke": "shell.page-title-button"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"], ["Rectangle 200 mm"]]},
            {"expect_file": "refgen/basic.loomora", "check": "same-bytes"},
        ],
    ),
    (
        "subwindow-title",
        "Spec 014 sub-windows of the pages (Supports, Images, Spools, String): the page title reads Title > "
        "sub-window, with no back button under it. A click on the title returns the page to its main window, "
        "as the back button did. The project is not saved.",
        [
            "no fixture: the project is created by New project on the Home page, as support-add-saves.json does",
            "the page title is shell.page-title (its text is the page name). While a sub-window is shown, the "
            "title is a button (shell.page-title-button) and the sub-window name is shell.page-subtitle, after "
            "the decorative separator shell.page-subtitle-separator, which no step reads (it is hidden from "
            "assistive technology)",
            "Add support (supports.add-support-button) opens the shape picker: the sub-window name is Add "
            "support, and the picker has no back button",
            "a click on the title (shell.page-title-button) returns to the main window of the Supports page, the "
            "list: the sub-window name is no longer shown",
            "the colour of the title (greyed while a sub-window is shown, its own colour again on pointer enter, "
            "the hand cursor) is not checked by a scenario step: the steps read the text and the presence of the "
            "controls only",
        ],
        [],
        [
            {"invoke": "home.new-project-button", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_absent": "shell.page-subtitle", "timeout_ms": 1000},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"expect": "shell.page-subtitle", "value": "Add support", "timeout_ms": 10000},
            {"expect_enabled": "shell.page-title-button", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {"expect_absent": "supports.shape-picker", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_absent": "shell.page-subtitle", "timeout_ms": 1000},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
        ],
    ),
    (
        "images-edit",
        "The Images page adds an image with + (the detection gives its type and mode), and the editor opens "
        "on Anchored nails, where the scenario chooses Edge before it leaves the editor. A click "
        "on its row, or Edit\u2026 in the row menu (the \u2026 button), opens the editor, which replaces the list "
        "inside the page (no dialog, no window). The \u2026 button only opens the menu, and Remove in that menu "
        "deletes the image. A new project imports images/exif-orientation-6.jpg: the row shows the detected "
        "type and the size, with no dialog. The editor changes the type to Photograph (the change is stored "
        "at once), the title (Back) returns to the list, and Replace image picks another image "
        "(images/Image.jpg), stored at once, after which the type is the one detected for it. The name is "
        "renamed to Front view (an empty name shows the problem text), and Remove empties the list. The "
        "editor has no title and no mode field.",
        [
            "the Import image button (shown as +) adds the image at once: there is no step answer between the "
            "pick and the invoke, and the invoke fails if a dialog stays open waiting for an answer that is not "
            "armed",
            "the detection of images/exif-orientation-6.jpg is Solid shapes, with the gray mode (the summary the "
            "Images part of roundtrip-matrix expects for every image it imports, tools/gen_roundtrip_scenario.py "
            "part_images, shows the type and the size only). The size shown is the one after the orientation is "
            "applied, 16 \u00d7 32 px",
            "images/Image.jpg is one of the name variants of the matrix: the same image content as the EXIF one "
            "with another file name, so its detection is the same (Solid shapes, gray) and its size 16 \u00d7 32 px. "
            "The row keeps the name of the image it replaces",
            "the editor is ImagesPage.Edit.cs, a view of the page that replaces the list (it is not a dialog and "
            "not a window): images.edit-image-text shows New image: followed by the file name once a replacement "
            "is chosen, and is collapsed before, images.edit-type-combo holds the type (its items are named Solid "
            "shapes and Photograph), images.edit-name-box holds the name, images.edit-problem-text the reason a "
            "name is refused, images.edit-replace-button picks the other image (the picker answer is the pick "
            "step), each change is stored when its control commits it (there is no OK), and "
            "shell.page-title-button (Back) shows the list again. No step answer is used, there is no dialog",
            "the editor is opened in two ways: images.image1-actions-button (the \u2026 button of the row of image 1, "
            "the first image of a new project) opens the menu, and images.edit-menu-item (Edit\u2026) opens the "
            "editor. A set of the row name on images.image-list clicks the row, which opens the editor as Edit\u2026 "
            "does (the list has IsItemClickEnabled). The runner invokes the \u2026 button and cannot press at a "
            "position, so the step after that invoke checks only that the editor stays absent. The click on the "
            "button itself is checked by hand",
            "images.remove-menu-item lists the anchored nail set of the image in the dependents dialog, whose "
            "dependents.confirm-button removes the image. The list is visible again when the steps after the title button (Back) read it",
            "the type and the mode are fields of compute.json, which the scenario reads through the list summary "
            "only (the type and the size)",
            "after the choice and Back, the page title still reads Images, and shell.nav-images shows the Images "
            "tab on its list before the list is read",
        ],
        [
            "images/exif-orientation-6.jpg",
            "images/Image.jpg",
        ],
        [
            {"invoke": "project.new-project-button"},
            {"set": "project.title-box", "value": "Images"},
            {"go": "shell.nav-images"},
            {"expect_absent": "images.image1-actions-button"},
            {"pick": "images/exif-orientation-6.jpg"},
            {"invoke": "images.import-image-button", "timeout_ms": 10000},
            {"go": "images.tab-anchored", "timeout_ms": 10000},
            {"invoke": "images.anchored-add-set-button", "timeout_ms": 10000},
            {"expect_enabled": "images.anchored-fill-combo", "timeout_ms": 10000},
            {"set": "images.anchored-fill-combo", "value": "Edge"},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "Images", "timeout_ms": 10000},
            {"go": "shell.nav-images"},
            {
                "expect_list": "images.image-list",
                "rows": [["exif-orientation-6", "Solid shapes, 16 \u00d7 32 px"]],
                "timeout_ms": 10000,
            },
            {"invoke": "images.image1-actions-button"},
            {"expect_absent": "images.edit-name-box"},
            {"invoke": "images.edit-menu-item"},
            {"expect": "images.edit-name-box", "value": "exif-orientation-6", "timeout_ms": 10000},
            {"set": "images.edit-type-combo", "value": "Photograph"},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {
                "expect_list": "images.image-list",
                "rows": [["exif-orientation-6", "Photograph, 16 \u00d7 32 px"]],
                "timeout_ms": 10000,
            },
            {"set": "images.image-list", "value": "exif-orientation-6"},
            {"expect": "images.edit-name-box", "value": "exif-orientation-6", "timeout_ms": 10000},
            {"set": "images.edit-type-combo", "value": "Solid shapes"},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {
                "expect_list": "images.image-list",
                "rows": [["exif-orientation-6", "Solid shapes, 16 \u00d7 32 px"]],
            },
            {"invoke": "images.image1-actions-button"},
            {"invoke": "images.edit-menu-item"},
            {"pick": "images/Image.jpg"},
            {"invoke": "images.edit-replace-button", "timeout_ms": 10000},
            {"expect": "images.edit-image-text", "contains": "Image.jpg", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {
                "expect_list": "images.image-list",
                "rows": [["exif-orientation-6", "Solid shapes, 16 \u00d7 32 px"]],
                "timeout_ms": 10000,
            },
            {"invoke": "images.image1-actions-button"},
            {"invoke": "images.edit-menu-item"},
            {"expect": "images.edit-name-box", "value": "exif-orientation-6", "timeout_ms": 10000},
            {"set": "images.edit-name-box", "value": ""},
            {"expect": "images.edit-problem-text", "contains": "name", "timeout_ms": 10000},
            {"set": "images.edit-name-box", "value": "Front view"},
            {"expect": "images.edit-problem-text", "value": ""},
            {"go": "images.tab-customisation"},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {
                "expect_list": "images.image-list",
                "rows": [["Front view", "Solid shapes, 16 \u00d7 32 px"]],
                "timeout_ms": 10000,
            },
            {"invoke": "images.image1-actions-button"},
            {"invoke": "images.remove-menu-item"},
            {"invoke": "dependents.confirm-button", "timeout_ms": 10000},
            {"expect_list": "images.image-list", "rows": [], "timeout_ms": 10000},
        ],
    ),
    (
        "spools-add-editor",
        "The Add spool button of the list (spools.add-spool-button) keeps the accessible name \"Add spool\". "
        "Its label is \"+\". A new spool opens an editor with no title (spools.editor-title-text is empty) and "
        "the default name \"Spool\" in the name box. Its save button (spools.save-spool-button) is named \"Add "
        "spool\" and shows \"+\". The editor of an existing spool shows the name of the spool as its title, and "
        "its save button is named \"Save spool\".",
        [
            "fixture refgen/basic.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not "
            "committed): three spools Spool 1, Spool 2 and Spool 3 (identifiers 1, 2 and 3) and one result, "
            "Portrait on circle, as in spools-row-menu",
            "a button reads back as its accessible name (AutomationProperties.Name), so the scenario checks the "
            "names \"Add spool\" and \"Save spool\". The \"OK\" label and the tooltip \"Add spool\" are not read by the "
            "runner and are checked on the page",
            "the editor of a new spool opens with Add spool (spools.add-spool-button). The editor of Spool 1 "
            "opens with Edit in the menu of its row (spools.spool1-actions-button, then spools.edit-menu-item)",
            "the editor is left with the page title (shell.page-title-button), which does not ask anything. "
            "Nothing is saved, so the project is left unchanged",
        ],
        [
            "refgen/basic.loomora",
        ],
        [
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-spools"},
            {"expect": "spools.add-spool-button", "value": "Add spool", "timeout_ms": 10000},
            {"invoke": "spools.add-spool-button"},
            {"expect": "spools.editor-title-text", "value": "", "timeout_ms": 10000},
            {"expect": "spools.name-box", "value": "Spool", "timeout_ms": 10000},
            {"expect": "spools.save-spool-button", "value": "Add spool", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool", "#000000, 0.1 mm, 1000 m"],
                ],
            },
            {"invoke": "spools.spool1-actions-button"},
            {"invoke": "spools.edit-menu-item"},
            {"expect": "spools.editor-title-text", "value": "Spool 1", "timeout_ms": 10000},
            {"expect": "spools.name-box", "value": "Spool 1", "timeout_ms": 10000},
            {"expect": "spools.save-spool-button", "value": "Save spool", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                    ["Spool", "#000000, 0.1 mm, 1000 m"],
                ],
            },
        ],
    ),
    (
        "spools-row-menu",
        "A click on a row of the Spools list opens the editor of the spool, as Edit in the menu of its row "
        "(the \"...\" button) does, and the spool is deleted with Delete in the same menu. The page has no Move "
        "up, Move down, Remove spool, Palette or Weaving strategy control. The runner has no click: set on "
        "the list is the click of the row (it opens the editor), and Edit opens the editor too. Delete of a "
        "spool that a result depends on asks first, and Cancel leaves the list unchanged.",
        [
            "fixture refgen/basic.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not "
            "committed): three spools Spool 1, Spool 2 and Spool 3 (identifiers 1, 2 and 3) and one result, "
            "Portrait on circle, that uses them",
            "the \"...\" button of the row of the spool of identifier N is spools.spool<N>-actions-button. Its menu "
            "holds spools.edit-menu-item and spools.delete-menu-item",
            "set on spools.spool-list selects the row and clicks it: the list has IsItemClickEnabled, so the "
            "runner drives it through the click of the row (Peers.cs), and the click opens the editor of the "
            "spool as Edit does (SpoolsPage.xaml.cs, SpoolList_ItemClick, commit cfc58857). spools.name-box is "
            "shown afterwards",
            "Delete asks through the dependents dialog (Session/DependentsDialog.cs) because the result Portrait "
            "on circle goes with the spool, dependents.results-list names it, dependents.cancel-button leaves "
            "everything as it was",
            "the project is left unchanged and not saved. No close, so no prompt",
        ],
        [
            "refgen/basic.loomora",
        ],
        [
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                ],
                "timeout_ms": 10000,
            },
            {"set": "spools.spool-list", "value": "Spool 1"},
            {"expect": "spools.name-box", "value": "Spool 1", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                ],
            },
            {"invoke": "spools.spool1-actions-button"},
            {"invoke": "spools.edit-menu-item"},
            {"expect": "spools.name-box", "value": "Spool 1", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                ],
            },
            {"invoke": "spools.spool1-actions-button"},
            {"invoke": "spools.delete-menu-item"},
            {"expect": "dependents.results-list", "contains": "\"Portrait on circle\""},
            {"invoke": "dependents.cancel-button"},
            {
                "expect_list": "spools.spool-list",
                "rows": [
                    ["Spool 1", "#000000, 0.3 mm, 200 m"],
                    ["Spool 2", "#ff0000, 0.3 mm, 200 m"],
                    ["Spool 3", "#0000ff, 0.3 mm, 200 m"],
                ],
            },
        ],
    ),
    (
        "a11y-names",
        "Accessibility (FR-035, SC-008, T097). Part 1: on every page the runner checks that each working "
        "control shown has an automation id listed in tests/ui/automation-ids.md and a non-empty accessible "
        "name (expect_named window: the shell and the page. The expanders are opened first so that their "
        "controls are shown. The rows of the lists are named too). Part 2: the status texts and info bars "
        "that report progress, errors, saved and refused are live regions (expect_live: LiveSetting Polite or "
        "Assertive). Part 3: the changes of those texts raise a LiveRegionChanged event that the runner "
        "receives as a UI Automation client (expect_announced): workshop progress (step, repeat, bookmark), a "
        "refused open (a missing file, an invalid file) and the unsaved and saved notices of the shell. Part "
        "4: Tab follows the reading order on the Home, String (list), Spools (list) and Workshop (paths and "
        "player) pages (expect_tab_order: the Tab key is posted to the window, each stop has a listed "
        "automation id, the stops follow the rows from the top and each row from the left, every working "
        "control of the page that takes the focus is reached).",
        [
            "MISSING STEP (contract), added with this scenario: expect_named, expect_live, expect_announced and "
            "expect_tab_order (contracts/ui-test-mode.md, UiTest/ScenarioRunnerA11y.cs). The runner reads the "
            "names through the automation peers (GetName), the live setting through the property and the peer, "
            "the live-region events through a UI Automation client event handler on the main window (a screen "
            "reader's way), and the Tab order by posting the Tab key to the window of the XAML content "
            "(WM_KEYDOWN, never SendInput: the system keyboard would go to the window in front, which another "
            "application or another test run may own).",
            "WinUI raises no LiveRegionChanged event when a TextBlock or an InfoBar that has a LiveSetting "
            "changes (observed with WinAppSDK 2.6.5: the handler received the invoke events and none of that "
            "kind). Prototype/LiveRegions.cs raises it, for every element of a page or of the shell whose "
            "LiveSetting is Polite or Assertive. Without that class the expect_announced steps of Part 3 fail.",
            "expect_named does not count the parts of a control's own template (the pane button of the "
            "navigation, the toggle of an expander, the scroll bars) nor the controls inside the rows of a list "
            "(their ids are bound, automation-ids.md: Not covered). It does check that each row of a list has a "
            "name that is not the name of its class (a row without ToString() is read as its class name).",
            "refgen/basic.loomora (title Living room, one frame Square 50, one fixed nail set (nailing area) "
            "Circle 200, one image Portrait, the String Test, three spools, one result Portrait on circle) is "
            "written by python tools/gen_ui_scenarios.py --fixtures --refgen (not committed). The editor that "
            "needs a row (support) is reached with set on the list and the row name, as in the other scenarios. "
            "The Workshop player is reached by invoke on workshop.result1-start-button (automation-ids.md, added "
            "with this scenario: a row button of a data template has no id otherwise).",
            "after the Images page was visited, the row menu of support 1 opened right after the Supports page is "
            "shown was found closed in about three runs out of four (cause not found, a reload of the rows is "
            "suspected): the runner waits 1500 ms before it opens it, which gave 8 passes out of 8",
            "The Transfer page is not visited: its item is disabled in this version (disabled-features covers "
            "it).",
            "Tab: a ListView takes the focus on its first row (a list itself is not a stop), an empty list takes "
            "none, the radio buttons of a group are one stop (the arrow keys move inside), the pages are checked "
            "in the states named in the steps (Project with its report and export options open, String list, "
            "Spools list, Workshop paths, Workshop player). The String editor has no tab order check of its three "
            "sub-tabs: its first stop is the + button of the String list, which is listed in automation-ids.md.",
            "The String tab replaces the Nails and Compute path pages (spec 014): the scenario checks the String "
            "tab and the Fixed nails sub-tab in their place",
            "supports.fixed-report-text is hidden until a run reports, so a new fixed nail set is added and computed before it is "
            "checked. The set stays in memory: its project is saved as a11y-saved.loomora by Part 3",
            "a failed open (here a missing file) also opens the report popup (modal, as open-errors): it is read "
            "and closed before the next step, so the invalid file of Part 3 opens with no popup left open",
        ],
        [
            "refgen/basic.loomora",
            "corpus/invalid-entry.size.loomora",
        ],
        [
            {"expect_named": "window"},
            {"expect_tab_order": "shell.content-frame", "first": "home.new-project-button"},
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"pick": "errors/missing.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "shell.notice-bar", "contains": "was not found", "timeout_ms": 10000},
            {"expect_announced": "shell.notice-bar"},
            {"invoke": "project.close-report-button"},
            {"pick": "corpus/invalid-entry.size.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect_announced": "project.report-source-text"},
            {"expect_named": "project.report-panel"},
            {"expect_live": "shell.notice-bar", "setting": "polite"},
            {"expect_live": "project.report-source-text", "setting": "polite"},
            {"invoke": "project.close-report-button"},
            {"go": "shell.nav-images"},
            {"expect_named": "window"},
            {"go": "shell.nav-supports"},
            {"expect_named": "window"},
            {"expect_enabled": "supports.support1-actions-button", "timeout_ms": 10000},
            {"wait": 1500},
            {"invoke": "supports.support1-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"expect_named": "window"},
            {"set": "shape.width-number", "value": 0},
            {"expect_live": "supports.shape-problem-notice", "setting": "assertive"},
            {"expect_live": "supports.read-only-notice", "setting": "polite"},
            {"set": "shape.width-number", "value": 500},
            {"expect_absent": "supports.shape-problem-notice"},
            {"invoke": "shell.page-title-button"},
            {"go": "shell.nav-string"},
            {"expect_named": "window"},
            {"expect_tab_order": "shell.content-frame", "first": "string.add-button"},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support1-actions-button", "timeout_ms": 10000},
            {"invoke": "supports.edit-menu-item"},
            {"go": "supports.tab-fixed-nails"},
            {"expect_named": "window"},
            {"expect_live": "supports.fixed-refusal-text", "setting": "assertive"},
            {"invoke": "supports.fixed-add-set-button"},
            {"set": "supports.fixed-fill-combo", "value": "Outline"},
            {"invoke": "supports.fixed-nails-block"},
            {"set": "supports.fixed-count-number", "value": 12},
            {"expect_live": "supports.fixed-report-text", "setting": "polite", "timeout_ms": 60000},
            {"invoke": "shell.page-title-button"},
            {"go": "shell.nav-spools"},
            {"expect_named": "window"},
            {"expect_tab_order": "shell.content-frame", "first": "spools.add-spool-button"},
            {
                "expect_disabled": "shell.nav-network",
                "reason": "Network computation is not available in this version.",
            },
            {"expect_named": "window"},
            {"go": "shell.nav-string"},
            {"set": "string.string-list", "value": "Test", "timeout_ms": 10000},
            {"expect": "string.name-box", "value": "Test", "timeout_ms": 10000},
            {"go": "string.tab-parameters"},
            {"invoke": "string.weaving-and-limits-section"},
            {"invoke": "string.quality-and-engine-section"},
            {"expect_named": "window"},
            {"expect_live": "string.job-text", "setting": "polite"},
            {"expect_live": "string.ready-text", "setting": "polite"},
            {"expect_live": "string.run-status-text", "setting": "polite"},
            {"expect_live": "string.engine-text", "setting": "polite"},
            {"go": "shell.nav-workshop"},
            {"expect_named": "window"},
            {"expect_tab_order": "shell.content-frame", "first": "workshop.available-list"},
            {"invoke": "workshop.result1-start-button"},
            {"invoke": "workshop.mode-and-pace-section"},
            {"expect_named": "window"},
            {"expect_tab_order": "shell.content-frame", "first": "workshop.back-button"},
            {"expect_live": "workshop.step-line-text", "setting": "polite"},
            {"expect_live": "workshop.step-text", "setting": "polite"},
            {"expect_live": "workshop.repeat-text", "setting": "polite"},
            {"expect_live": "workshop.bookmark-status-text", "setting": "polite"},
            {"invoke": "workshop.next-nail-button"},
            {"expect_announced": "workshop.step-text"},
            {"expect_announced": "workshop.step-line-text"},
            {"invoke": "workshop.repeat-button"},
            {"expect_announced": "workshop.repeat-text"},
            {"invoke": "workshop.add-bookmark-button"},
            {"expect_announced": "workshop.bookmark-status-text"},
            {"go": "shell.nav-positioning"},
            {"expect_named": "window"},
            {"go": "shell.nav-path-export"},
            {"expect_named": "window"},
            {"go": "shell.nav-settings"},
            {"invoke": "settings.workshop-section"},
            {"expect_named": "window"},
            {"expect_live": "settings.register-files-text", "setting": "polite"},
            {"set": "project.title-box", "value": "Living room, renamed"},
            {"pick": "a11y-saved.loomora"},
            {"invoke": "project.save-as-button", "timeout_ms": 10000},
            {"set": "project.title-box", "value": "Living room, renamed again"},
        ],
    ),
    (
        "supports-default-name",
        "A new support is named after its shape: the description of the shape (ShapeSpec.Description), "
        "\"Rectangle 200 mm\" for the default 200 mm rectangle, \"Circle 120 mm\" once the diameter changes. A "
        "circle, a square and the other single-size shapes take one size (diameter or side), which is both the "
        "width and the height. The name follows the shape while the person has not typed one, and a name typed "
        "by the person is kept when the size changes. A name emptied by the person follows the shape again. The "
        "rules of a shape change are checked on the existing support Square 50, whose shape box is shown: a name "
        "typed by the person is kept, and a rectangle keeps the size of the square it was (Rectangle 60 mm). A "
        "change of its width gives a size with \" \u00d7 \".",
        [
            "fixture refgen/basic.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not "
            "committed): one frame Square 50, a rectangle of 500 by 500 mm whose shape box reads Rectangle "
            "(core/tests/basic_project.hpp)",
            "the Rectangle tile of the picker (supports.shape-rectangle) opens a new support on a Rectangle of 200 "
            "mm by 200 mm (SupportsPage.OpenNewEditor), whose description is \"Rectangle 200 mm\" (the size has one "
            "number when the width and the height are equal)",
            "a new support takes its shape from its tile and hides its shape box (SupportShape.ShowShape false), so "
            "the shape rules are checked on the existing support Square 50, opened with Edit: a single-size shape "
            "(Circle, Square) takes the shorter of the width and the height as its one size, in "
            "shape.diameter-number or shape.side-number, so the Circle and the Square start at 500 mm, and the width "
            "and the height are then equal, so the description has one number",
            "a size is written with at most one decimal and without trailing zeros (0.#), the unit once at the end, "
            "the two sizes separated by \" \u00d7 \"",
            "an editor stores its edits as made: leaving it with the page title keeps each new support and the new name "
            "and size of Square 50, in the order of the frames. The new outline of Square 50 removes the result "
            "Portrait on circle, so leaving it asks first (dependents dialog). The project is not saved",
        ],
        [
            "refgen/basic.loomora",
        ],
        [
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-circle"},
            {"expect": "supports.name-box", "value": "Circle 200 mm"},
            {"set": "shape.diameter-number", "value": 120},
            {"expect": "supports.name-box", "value": "Circle 120 mm"},
            {"set": "supports.name-box", "value": "My support"},
            {"set": "shape.diameter-number", "value": 100},
            {"expect": "supports.name-box", "value": "My support"},
            {"set": "supports.name-box", "value": ""},
            {"set": "shape.diameter-number", "value": 80},
            {"expect": "supports.name-box", "value": "Circle 80 mm"},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"set": "shape.width-number", "value": 120},
            {"expect": "supports.name-box", "value": "Rectangle 120 \u00d7 200 mm"},
            {"invoke": "shell.page-title-button"},
            {"expect_enabled": "supports.support1-actions-button", "timeout_ms": 10000},
            {"invoke": "supports.support1-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"expect": "supports.name-box", "value": "Square 50", "timeout_ms": 10000},
            {"set": "supports.name-box", "value": "My support"},
            {"set": "shape.shape-combo", "value": "Circle"},
            {"expect": "supports.name-box", "value": "My support"},
            {"set": "supports.name-box", "value": ""},
            {"set": "shape.shape-combo", "value": "Square"},
            {"expect": "supports.name-box", "value": "Square 500 mm"},
            {"set": "shape.side-number", "value": 60},
            {"expect": "supports.name-box", "value": "Square 60 mm"},
            {"set": "shape.shape-combo", "value": "Rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 60 mm"},
            {"set": "shape.width-number", "value": 120},
            {"expect": "supports.name-box", "value": "Rectangle 120 \u00d7 60 mm"},
            {"invoke": "shell.page-title-button"},
            {"expect": "dependents.results-list", "contains": "\"Portrait on circle\""},
            {"invoke": "dependents.confirm-button"},
            {
                "expect_list": "supports.support-list",
                "rows": [["Rectangle 120 \u00d7 60 mm"], ["Rectangle 200 mm"], ["Circle 80 mm"],
                         ["Rectangle 120 \u00d7 200 mm"]],
            },
        ],
    ),
    (
        "supports-drawings",
        "The Supports page draws the outline of a support as a solid line in the accent colour, in the list "
        "thumbnail and on the stage of the editor (the same line style everywhere). Opening the support shows "
        "its stage, named after the size of the support, and the list keeps its row. The drawn line itself "
        "(colour, thickness, dash) is not observable by UI Automation: this scenario guards the flow the drawing "
        "code runs on.",
        [
            "fixture refgen/basic.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not "
            "committed): one frame Square 50 (500 mm square), one fixed nail set Circle 200 (Fixed nails sub-tab)",
            "the support row is supports.support-list. Its menu (supports.support1-actions-button, then "
            "supports.edit-menu-item) opens its editor, which shows the stage supports.stage with the outline of the "
            "support. The stage is named after the size of the support it draws (JobStage.SupportSizeText): Square "
            "50 is a 500 mm square, and a new Rectangle is 200 by 200 mm",
            "the project is left unchanged and not saved. No close, so no prompt",
            "a new support is a Rectangle of 200 mm, created from its picker tile (supports.shape-rectangle)",
        ],
        [
            "refgen/basic.loomora",
        ],
        [
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"]]},
            {"invoke": "supports.support1-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"wait": 1000},
            {"expect": "supports.stage", "contains": "Support 500.0 \u00d7 500.0 mm", "timeout_ms": 10000},
            {"expect": "supports.name-box", "value": "Square 50", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"]]},
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.stage", "contains": "Support 200.0 \u00d7 200.0 mm", "timeout_ms": 10000},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"], ["Rectangle 200 mm"]], "timeout_ms": 10000},
        ],
    ),
    (
        "supports-field-range",
        "Each number field of the support shape holds a value the shape module takes, or it is flagged: its "
        "frame turns to the error colour and the shape problem notice names the field and the bound. A value out "
        "of range is never taken: the preview keeps the last valid shape, and leaving the Shape sub-tab is "
        "refused while a field is flagged. The corner radius is the one field whose spinner stops at its bounds, so "
        "a value out of range becomes the nearest bound. A flagged field is flagged again as soon as the value is "
        "out of range, and the notice closes when the last flagged field is corrected.",
        [
            "fixture refgen/basic.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not "
            "committed): one frame Square 50",
            "the Rectangle tile of the picker (supports.shape-rectangle) opens a new support on a Rectangle of 200 "
            "mm by 200 mm (SupportsPage.OpenNewEditor). A new support keeps the shape of its tile and hides its "
            "shape box, so each shape of this scenario is a new support of its own tile "
            "(supports.shape-regular-polygon, supports.shape-crescent-moon), reached with the page title "
            "(shell.page-title-button), which returns to the list and then Add support again",
            "the messages are those of ShapeFieldRules (Prototype/ShapeFieldRules.cs): the label of the field, then "
            "the bound, for example 'Corner radius (%): must be from 0 to 50'. The labels are the accessible names "
            "of the fields",
            "the bounds are the ones the shape module takes (core/src/shape/shape.cpp, loomora_shape.h): width and "
            "height 10 to 2000 mm, sides 3 to 12 (whole), corner radius 0 to 50 %, inner circle radius 10 to 100 %, "
            "offset 0 to 100 % with the circles crossing (inner circle radius + offset above 100)",
            "the Exclusion zones section of the editor is disabled (not implemented): its header reads Exclusion "
            "zones (not implemented) and it cannot be expanded or edited, so this scenario checks no zone position",
            "the frame colour is not read by the scenario: the error colour and its 2 px outline are checked by the "
            "reviewer, the scenario checks the value and the notice",
            "the supports added by the tiles stay in the project, which is not saved. A leave with a flagged field "
            "is refused, so the editor stays on Shape",
        ],
        [
            "refgen/basic.loomora",
        ],
        [
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"set": "shape.corner-number", "value": 60},
            {"expect": "shape.corner-number", "value": 50},
            {"expect_absent": "supports.shape-problem-notice"},
            {"set": "shape.width-number", "value": 0},
            {"expect": "shape.width-number", "value": 0},
            {"expect": "supports.shape-problem-notice", "contains": "Width (mm): must be from 10 to 2000"},
            {"go": "supports.tab-fixed-nails"},
            {"expect": "shape.width-number", "value": 0},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm"},
            {"expect": "supports.shape-problem-notice", "contains": "Width (mm): must be from 10 to 2000"},
            {"set": "shape.width-number", "value": 200},
            {"expect_absent": "supports.shape-problem-notice"},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-regular-polygon"},
            {"set": "shape.sides-number", "value": 4.5},
            {"expect": "supports.shape-problem-notice", "contains": "Sides: must be a whole number from 3 to 50"},
            {"set": "shape.sides-number", "value": 5},
            {"expect_absent": "supports.shape-problem-notice"},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-crescent-moon"},
            {"set": "shape.crescent-number", "value": 80},
            {"set": "shape.offset-number", "value": 20},
            {
                "expect": "supports.shape-problem-notice",
                "contains": "Circle offset (%): must be above 20 so that the two circles cross",
            },
            {"go": "supports.tab-fixed-nails"},
            {"expect": "supports.name-box", "value": "Crescent moon 200 mm"},
            {"set": "shape.offset-number", "value": 21},
            {"expect_absent": "supports.shape-problem-notice"},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"invoke": "shell.page-title-button"},
            {
                "expect_list": "supports.support-list",
                "rows": [
                    ["Square 50"],
                    ["Rectangle 200 mm"],
                    ["Regular polygon 200 mm"],
                    ["Crescent moon 200 mm"],
                    ["Rectangle 200 mm"],
                ],
            },
        ],
    ),
    (
        "supports-row-menu",
        "A click on a row of the Supports list opens the editor of the support, as Edit in the menu of its row "
        "(the \"...\" button) does, and the support is removed with Remove in the same menu, as the Images page "
        "does. The \"...\" button of a 3D row is disabled with the reason of support.3d as help text. The runner "
        "has no click: set on the list is the click of the row and opens the editor. Remove of a support that no "
        "result depends on takes it out at once. Remove of Square 50, which a fixed nail set, a String and a "
        "result depend on, asks through the dependents dialog, and Cancel leaves the list unchanged. The project "
        "is not saved.",
        [
            "fixture refgen/multi.loomora (title Several items: frames Square 50 (identifier 1), Wide 60 (identifier "
            "2) and the 3D frame Cube 100 (identifier 3), named Cube 100, 3D, planned in the list): its row menu "
            "button is disabled with the reason of support.3d. It is opened first, then refgen/basic.loomora, which "
            "is not modified so that no prompt appears",
            "fixture refgen/basic.loomora (title Living room: one frame Square 50 (identifier 1), the fixed nail set "
            "Circle 200 on it, the String Test and the result Portrait on circle that uses the set): Remove of "
            "Square 50 asks through the dependents dialog (Session/DependentsDialog.cs), which names Portrait on "
            "circle",
            "the \"...\" button of the row of support N is supports.support<N>-actions-button (SupportItem.ActionsId). "
            "Its menu holds supports.edit-menu-item and supports.remove-menu-item, created in code "
            "(SupportsPage.xaml.cs, ShowMenu)",
            "set on supports.support-list selects the row and clicks it: the list has IsItemClickEnabled, so the "
            "runner drives it through the click of the row (Peers.cs), and the click opens the editor of the support "
            "as Edit does (SupportsPage.xaml.cs, commit cfc58857). supports.name-box is shown afterwards",
            "Add support opens the shape picker (supports.shape-picker), and its Rectangle tile "
            "(supports.shape-rectangle) adds Rectangle 200 mm at once and opens its editor (name Rectangle 200 mm). "
            "The Fixed nails sub-tab (supports.tab-fixed-nails) opens Fixed nails of the support after Square 50, "
            "which has the next identifier, 2, whose page title (shell.page-title-button) shows the list again, so "
            "its row menu is supports.support2-actions-button",
            "the Remove of the support with identifier 2 has no dependents, so no dialog is shown. The project is "
            "left modified in memory and not saved, so the scenario ends without a prompt",
        ],
        [
            "refgen/multi.loomora",
            "refgen/basic.loomora",
        ],
        [
            {"pick": "refgen/multi.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Several items", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]]},
            {
                "expect_disabled": "supports.support3-actions-button",
                "reason": "3D supports are planned and not available in this version.",
            },
            {"expect_enabled": "supports.support2-actions-button"},
            {"set": "supports.support-list", "value": "Wide 60"},
            {"expect": "supports.name-box", "value": "Wide 60", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.support2-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"expect": "supports.name-box", "value": "Wide 60", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"], ["Wide 60"], ["Cube 100", "3D, planned"]]},
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"expect_enabled": "supports.support1-actions-button"},
            {"set": "supports.support-list", "value": "Square 50"},
            {"expect": "supports.name-box", "value": "Square 50", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.support1-actions-button"},
            {"invoke": "supports.edit-menu-item"},
            {"expect": "supports.name-box", "value": "Square 50", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"go": "supports.tab-fixed-nails", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {
                "expect_list": "supports.support-list",
                "rows": [["Square 50"], ["Rectangle 200 mm"]],
                "timeout_ms": 10000,
            },
            {"invoke": "supports.support2-actions-button"},
            {"invoke": "supports.remove-menu-item"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"]], "timeout_ms": 10000},
            {"invoke": "supports.support1-actions-button"},
            {"invoke": "supports.remove-menu-item"},
            {"expect": "dependents.results-list", "contains": "\"Portrait on circle\"", "timeout_ms": 10000},
            {"invoke": "dependents.cancel-button"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"]]},
        ],
    ),
    (
        "supports-shape-picker",
        "Add support opens the shape picker of the Supports page, which replaces the list: a grid of eleven "
        "shape tiles, each named after its shape. CSV coordinates is shown disabled, with its reason as help "
        "text. The Square tile opens the editor of a new support on a Square of 200 mm, whose shape box is "
        "hidden because the tile chose the shape. Back to the supports returns to the picker, and the back "
        "button of the picker returns to the list.",
        [
            "no fixture: the project is created by New project on the Home page and nothing is saved, so no prompt "
            "is asked",
            "the picker (supports.shape-picker) replaces the list. Its grid (supports.shape-picker-grid) holds one "
            "tile per shape, supports.shape-<slug>, with the slugs of the tiles listed in the XAML of the page "
            "(circle, ellipse, rectangle, square, regular-polygon, heart, drop, star, clover, crescent-moon, "
            "csv-coordinates), in the order of the shape box",
            "CSV coordinates is disabled, not hidden: its tile has the reason of support.csv "
            "(Session/Unavailable.cs) as help text, checked by expect_disabled, which also checks that an invoke is "
            "refused",
            "expect_named on the picker checks that every button and the grid have an id listed in "
            "tests/ui/automation-ids.md and an accessible name",
            "the Square tile opens a new support named Square 200 mm (the description of the shape, "
            "SupportsPage.OpenNewEditor): its shape box is hidden (ShapeConfigPanel.ShowShape false), so "
            "shape.shape-combo is absent, and shape.side-number reads 200",
            "a tile click raises no notice: shell.notice-bar (the notice bar of the window, closed until a notice "
            "opens it) is absent after the Square tile click, since the tiles are tagged window and are not wired to "
            "the disclaimer (Notice.WireAll)",
            "the project is left unchanged and not saved: the editor is closed by its Back, which returns to the "
            "picker, and the picker is closed by its own Back, so no prompt",
        ],
        [],
        [
            {"invoke": "home.new-project-button"},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker-grid", "timeout_ms": 10000},
            {"expect_named": "supports.shape-picker"},
            {
                "expect_disabled": "supports.shape-csv-coordinates",
                "reason": "CSV coordinates supports are not available in this version.",
            },
            {"invoke": "supports.shape-square"},
            {"expect_absent": "shell.notice-bar", "timeout_ms": 1000},
            {"expect": "supports.name-box", "value": "Square 200 mm", "timeout_ms": 10000},
            {"expect": "shape.shape-combo", "value": "Square", "timeout_ms": 10000},
            {"expect": "shape.side-number", "value": 200},
            {"invoke": "shell.page-title-button"},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
        ],
    ),
    (
        "support-colour-set",
        "The editor of a support has a colour: a button (supports.colour-button, named Colour) that opens the "
        "colour picker, and the hex text it shows (supports.colour-hex-text). A new support starts at #ffffff, "
        "and the stage of the editor fills the support with its colour (supports.support-fill). The colour "
        "picker is not driven by the runner (no step types or picks a colour, as for the spool colour), so this "
        "scenario checks the default colour and the button only. The project is left unchanged and not saved.",
        [
            "fixture refgen/basic.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not "
            "committed): one frame Square 50, as in supports-default-name.json",
            "a new support starts on the Rectangle tile of the picker (supports.shape-rectangle): a Rectangle of 200 "
            "mm by 200 mm with the colour #ffffff (SupportStore.DefaultBackground, SupportsPage.OpenNewEditor)",
            "the hex text (supports.colour-hex-text) reads the colour in lower case, #rrggbb",
            "the stage (supports.stage) draws the new support filled with its colour: its support fill "
            "(supports.support-fill) is shown",
            "the colour button is enabled in an editable project (ReadOnly.Apply, the reason of a light project is "
            "its help text)",
            "the project is left unchanged and not saved. The editor is closed by Back, which returns to the picker, "
            "and the picker is closed by its own Back, so no prompt",
        ],
        [
            "refgen/basic.loomora",
        ],
        [
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.add-support-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"expect_enabled": "supports.colour-button"},
            {"expect": "supports.colour-hex-text", "value": "#ffffff"},
            {"expect": "supports.support-fill", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button"},
            {"expect_list": "supports.support-list", "rows": [["Square 50"], ["Rectangle 200 mm"]]},
        ],
    ),
    (
        "support-fixed-nails-set-list",
        "Spec 014, the Fixed nails dropdown: it is enabled with a fixed nail set and disabled with none, and + lists and "
        "selects the new set at once. The Name field sits under the dropdown, outside the Layout, Size and position "
        "and Nails blocks. Nothing is saved: the file keeps its bytes.",
        [
            "fixture nails/nails-project.loomora (written by python tools/gen_ui_scenarios.py --fixtures, not "
            "committed): the support Square 50 (id 1) with the fixed nail sets Nailing area 1 and Nailing area 2, "
            "and the support Circle 200 (id 2) with no fixed nail set",
            "the dropdown supports.fixed-set-combo is disabled on Circle 200 (no set, + not yet pressed), and it is "
            "not editable",
            "+ (supports.fixed-add-set-button) starts a new set: the dropdown lists the set, named after its nailing area (Rectangle 200 \u00d7 150 mm), and selects "
            "it, the dropdown is enabled and editable, and its whole text, the description of the new set, is "
            "selected",
            "on Square 50 the dropdown holds the stored sets and is enabled",
        ],
        [
            "nails/nails-project.loomora",
        ],
        [
            {"pick": "nails/nails-project.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support2-actions-button", "timeout_ms": 10000},
            {"invoke": "supports.edit-menu-item"},
            {"go": "supports.tab-fixed-nails"},
            {"expect_disabled": "supports.fixed-set-combo", "timeout_ms": 10000},
            {"invoke": "supports.fixed-add-set-button"},
            {"expect": "supports.fixed-set-combo", "value": "Rectangle 200 \u00d7 150 mm", "timeout_ms": 10000},
            {"expect_enabled": "supports.fixed-set-combo"},
            {"go": "supports.tab-shape"},
            {"expect_file": "nails/nails-project.loomora", "check": "same-bytes"},
            {"go": "shell.nav-supports"},
            {"invoke": "supports.support1-actions-button", "timeout_ms": 10000},
            {"invoke": "supports.edit-menu-item"},
            {"go": "supports.tab-fixed-nails"},
            {"expect_enabled": "supports.fixed-set-combo", "timeout_ms": 10000},
            {"expect": "supports.fixed-set-combo", "value": "Nailing area 1", "timeout_ms": 10000},
            {"go": "supports.tab-shape"},
            {"expect_file": "nails/nails-project.loomora", "check": "same-bytes"},
        ],
    ),
    (
        "support-title-without-fixed-nails",
        "A new support is added at once from its picker tile, with no save button on the Shape sub-tab. The page "
        "title (shell.page-title-button) returns to the list from there: the support is kept with no fixed nail "
        "set, and the first support of the project opens the Images tab (first-run flow). The project is not "
        "saved.",
        [
            "no fixture: the project is created by New project on the Home page, as support-add-saves.json does",
            "the Rectangle tile (supports.shape-rectangle) adds the Rectangle of 200 mm at once and opens its editor "
            "on the Shape sub-tab. No Next or Finish button exists there",
            "the page title (shell.page-title-button) stores the editor, which has nothing to store, and returns to "
            "the list. The support is the first of the project, so the Images tab opens on its list (FirstRunFlow, "
            "SupportsPage.CloseEditorToList)",
            "the saved support has no fixed nail set: its editor on Fixed nails shows the dropdown disabled and "
            "empty (support-fixed-nails-set-list.json)",
        ],
        [],
        [
            {"invoke": "home.new-project-button", "timeout_ms": 10000},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-rectangle"},
            {"expect": "supports.name-box", "value": "Rectangle 200 mm", "timeout_ms": 10000},
            {"invoke": "shell.page-title-button", "timeout_ms": 10000},
            {"wait": 3000},
            {"expect_absent": "supports.fixed-add-set-button", "timeout_ms": 2000},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"go": "shell.nav-images"},
            {"expect_list": "images.image-list", "rows": [], "timeout_ms": 10000},
            {"go": "shell.nav-supports"},
            {"expect_list": "supports.support-list", "rows": [["Rectangle 200 mm"]], "timeout_ms": 10000},
            {"invoke": "supports.support1-actions-button", "timeout_ms": 10000},
            {"invoke": "supports.edit-menu-item"},
            {"go": "supports.tab-fixed-nails"},
            {"expect_disabled": "supports.fixed-set-combo", "timeout_ms": 10000},
        ],
    ),
    (
        "large-project",
        "The generated project of 100,000 nails and 5,000,000 steps (python tools/gen_large_project.py --kind "
        "large: one frame, one fixed nail set (layout) of 100,000 nails, one image, one String, one spool, one "
        "result of 5,000,000 steps) opens, is browsed page by page and is saved. The String Large string takes "
        "the fixed nail set Interior of 100000 nails, shown in the Fixed nail set dropdown of its editor with the "
        "stored nails drawn on the stage. A heartbeat timer of the UI thread fails the check when the window was "
        "blocked for more than 1 s during the whole run (SC-004). The times of the open, of the first edit (the "
        "editor reads the file once more) and of the save are measured and reported, with no limit (the 3 s "
        "limit is the one of the usual project, usual-project-timing).",
        [
            "the file is a fixture: python tools/gen_ui_scenarios.py --fixtures writes "
            "tests/ui/fixtures/large/large-project.loomora (about 14 MB, about 10 s). It is not committed",
            "the heartbeat covers the open, the browse and the save: it starts before the Open step and is checked "
            "once the save has ended. The host steps after it (expect_file) do not run in the application process of "
            "the heartbeat",
            "the fixed nail set of the generated project has the identifier 2 (the case absent of the field matrix "
            "model, tools/gen_field_matrix.py FIXED_IDS), and it is the only fixed nail set of its support. The "
            "String Large string (String 1 of compute.json, written by tools/gen_large_project.py) takes that "
            "support, that set, the image Image 1 (a photograph) and the spool of the project, so the Fixed nail set "
            "dropdown (string.fixed-set-combo) lists the set as Interior of 100000 nails and the image combo "
            "(string.image-combo) shows Image 1, Photograph",
            "the limit is 1000 ms between two ticks of the dispatcher timer of the UI thread (100 ms period), the "
            "largest gap included: the check fails on a long block, never on the work itself, which runs on a worker "
            "thread behind the progress dialog",
            "the generated project holds exactly the warning thresholds of the format (100,000 nails, 5,000,000 "
            "steps), which warn above them: the report lists no warning",
            "the run needs more than the 60 s default of tools/run_ui_tests.py: python tools/run_ui_tests.py "
            "--timeout 600 large-project",
            "same-bytes: browsing leaves the file as it was. Validate: the saved file is read back by the backend "
            "(it holds the new title and the same counts)",
        ],
        [
            "large/large-project.loomora",
        ],
        [
            {"heartbeat": "start"},
            {"timer": "open"},
            {"pick": "large/large-project.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 120000},
            {"expect": "project.title-box", "value": "Large project", "timeout_ms": 120000},
            {"expect_absent": "project.report-panel", "timeout_ms": 2000},
            {"timer_stop": "open"},
            {"expect_absent": "project.errors-list"},
            {"expect_absent": "project.warnings-list"},
            {"go": "shell.nav-images"},
            {"expect_list": "images.image-list", "rows": [["Image 1", "Photograph, 640 \u00d7 480 px"]]},
            {"go": "shell.nav-supports"},
            {"expect_list": "supports.support-list", "rows": [["Large frame"]]},
            {"go": "shell.nav-spools"},
            {
                "expect_list": "spools.spool-list",
                "rows": [["Cotton string", "#336699, 0.3 mm, 200 m"]],
                "timeout_ms": 10000,
            },
            {"go": "shell.nav-string"},
            {"expect_list": "string.string-list", "rows": [["Large string"]], "timeout_ms": 30000},
            {"set": "string.string-list", "value": "Large string", "timeout_ms": 30000},
            {"expect": "string.support-combo", "value": "Large frame", "timeout_ms": 30000},
            {"expect": "string.image-combo", "value": "Image 1, Photograph", "timeout_ms": 30000},
            {"set": "string.fixed-set-combo", "value": "Interior of 100000 nails", "timeout_ms": 30000},
            {"expect": "string.fixed-set-combo", "value": "Interior of 100000 nails", "timeout_ms": 30000},
            {"go": "shell.nav-workshop"},
            {"expect_list": "workshop.available-list", "rows": [["Result of 5000000 steps", "5000000 steps, 1 spool"]]},
            {"go": "shell.nav-path-export"},
            {
                "expect_disabled": "shell.nav-transfer",
                "reason": "Transfer to a phone or a machine is not available in this version.",
            },
            {"expect_file": "large/large-project.loomora", "check": "same-bytes"},
            {"timer": "first-edit"},
            {"set": "project.title-box", "value": "Large project saved"},
            {"expect_enabled": "project.save-button", "timeout_ms": 120000},
            {"timer_stop": "first-edit"},
            {"timer": "save"},
            {"invoke": "project.save-button", "timeout_ms": 120000},
            {"expect_enabled": "project.save-button", "help": "like Save as", "timeout_ms": 120000},
            {"timer_stop": "save"},
            {"heartbeat": "check", "max_ms": 1000},
            {"expect_file": "large/large-project.loomora", "check": "validate"},
            {"expect_no_file": "*.tmp-*"},
        ],
    ),
)


def gen_pages():
    """The scenarios of the pages (PAGE_SCENARIOS), as {file name: (file count, text)}."""
    return {name + ".json": (len(files), dumps_scenario(name, description, assumptions, files, steps))
            for name, description, assumptions, files, steps in PAGE_SCENARIOS}


def generate():
    cases = corpus_cases()
    out = {"open-valid.json": gen_open_valid(cases), "open-invalid.json": gen_open_invalid(cases),
           "roundtrip-matrix.json": gen_roundtrip_matrix()}
    out.update(gen_nails())
    out.update(gen_string())
    out.update(gen_positioning())
    out.update(gen_first_run())
    out.update(gen_pages())
    return out


# ---- commands --------------------------------------------------------------------------------------
def check_fixture_names(cases):
    """Every fixture that a committed scenario lists must still be produced or committed."""
    corpus = set("corpus/" + c.filename for c in cases)
    refgen = set("refgen/%s.loomora" % n for n in refgen_names())
    known = (corpus | refgen | set(ERROR_FIXTURES) | set(MATRIX_FIXTURES) | set(image_fixture_names())
             | set(WEBP_FIXTURES) | set(WORKSHOP_FIXTURES) | set(rel for rel, _ in PERF_FIXTURES)
             | set(NAILS_FIXTURES) | set(PATH_FIXTURES) | set(PATH_UNSAVED_FIXTURES)
             | set(WARNED_SPOOLS_FIXTURES) | set(ENGINE_FIXTURES) | set(VECTOR_FIXTURES) | {COMMITTED_FIXTURE})
    checked = 0
    for fname in sorted(os.listdir(SCENARIOS)):
        if not fname.endswith(".json"):
            continue
        with open(os.path.join(SCENARIOS, fname), encoding="utf-8") as f:
            doc = json.load(f)
        for path in doc.get("files", []):
            checked += 1
            if path not in known:
                raise Fail("%s lists the fixture %s that the corpus, refgen.cpp, ERROR_FIXTURES, MATRIX_FIXTURES, IMAGE_FIXTURES, WORKSHOP_FIXTURES, PERF_FIXTURES, NAILS_FIXTURES, PATH_FIXTURES, PATH_UNSAVED_FIXTURES, WARNED_SPOOLS_FIXTURES, ENGINE_FIXTURES and COMMITTED_FIXTURE do not produce"
                           % (fname, path))
    return checked


def check_committed_fixture():
    """The committed composition exists and is byte-identical to the input of tools/gen_string_placements.py."""
    path = os.path.join(FIXTURES, *COMMITTED_FIXTURE.split("/"))
    try:
        with open(path, "rb") as f:
            have = f.read()
        with open(COMMITTED_SOURCE, "rb") as f:
            source = f.read()
    except OSError as e:
        raise Fail("cannot read %s or %s: %s" % (path, COMMITTED_SOURCE, e))
    if have != source:
        raise Fail("%s differs from %s, the input of tools/gen_string_placements.py" % (path, COMMITTED_SOURCE))
    return len(have)


def check_report_anchor():
    """The report check goes after the title of an Open, unless the file checks the window there already (report_anchor)."""
    title = {"expect": "project.title-box", "value": "Title", "timeout_ms": OPEN_MS}
    absent = {"expect_absent": REPORT_PANEL, "timeout_ms": REPORT_ABSENT_MS}
    go = {"go": "shell.nav-images"}
    opened = [{"invoke": PROJECT_OPEN, "timeout_ms": OPEN_MS}, title]
    if with_report_checks(opened + [go]) != opened + [absent, go]:
        raise Fail("the report check is not added after the title of an Open")
    if with_report_checks(opened + [absent, go]) != opened + [absent, go]:
        raise Fail("the report check is added twice after the title of an Open")
    return 2


def do_check():
    for fname, (count, text) in sorted(generate().items()):
        path = os.path.join(SCENARIOS, fname)
        try:
            with open(path, encoding="utf-8") as f:
                have = f.read()
        except OSError:
            raise Fail("%s is missing: run python tools/gen_ui_scenarios.py" % path)
        if have != text:
            raise Fail("%s differs from the generated scenario: run python tools/gen_ui_scenarios.py" % path)
        print("ok %s: %d files, identical to the generated scenario" % (fname, count))
    print("ok %d fixture names listed by the committed scenarios exist" % check_fixture_names(corpus_cases()))
    print("ok %s is the committed copy of tests/placement/composition/heart.loomora, identical (%d bytes)"
          % (COMMITTED_FIXTURE, check_committed_fixture()))
    print("ok the EXIF image is a %d byte JPEG (%dx%d px, orientation 6, metadata, flat blocks decoded)"
          % (check_image(), STORED_W, STORED_H))
    print("ok the upright checker accepts 1 project and refuses %d kinds of bad one" % (check_checker() - 1))
    print("ok the settings checker accepts 1 project and refuses %d kinds of bad one" % (check_no_settings_checker() - 1))
    print("ok the image fields checker accepts 1 project and refuses %d kinds of bad one" % (check_image_fields_checker() - 1))
    print("ok %s holds the result %s of %d steps (zip, manifest, sequence.bin read record by record)"
          % (WORKSHOP_FIXTURES[0], LONG_RESULT, check_workshop(long_result_bytes())))
    print("ok %s holds the supports %s and %s, %d nails in the two nailing areas and the Strings of compute.json (zip, manifest, nails read back)"
          % (NAILS_FIXTURES[0], NAILS_SUPPORT_A, NAILS_SUPPORT_B, check_nails_project(nails_project_bytes())))
    print("ok %s holds the support %s, the layout %s of %d nails, the image %s and one spool, and no compute.json"
          % (PATH_UNSAVED_FIXTURES[0], PATH_SUPPORT, PATH_LAYOUT, check_path_unsaved(path_unsaved_bytes()), PATH_IMAGE))
    print("ok %s holds %d spools, above the %d items per kind of the format: valid, with the one warning warn.count"
          % (WARNED_SPOOLS_FIXTURES[0], check_warned_spools(warned_spools_bytes()), WARN_ITEMS_PER_KIND))
    print("ok %s holds the support %s, the layout %s of %d nails, a black and white image and one %g mm spool"
          % (VECTOR_FIXTURES[0], VECTOR_SUPPORT, VECTOR_LAYOUT, check_vector_project(vector_project_bytes()), VECTOR_STRING_MM))
    side = check_engine_refused(path_project_bytes(ENGINE_REFUSED_SPEC))
    print("ok %s holds the support %s, the String %s and a %g mm spool: a standard canvas of %d x %d px, above the %d px that any GPU buffer holds"
          % (ENGINE_REFUSED_FIXTURE, ENGINE_REFUSED_SPEC.support, ENGINE_REFUSED_SPEC.string_name,
             ENGINE_REFUSED_SPEC.string_mm, side, side, GPU_MAX_PIXELS))
    print("ok the time rule of the engine control gives the expected text on %d edge values" % check_engine_time())
    print("ok the report check after an Open is not added twice where the file checks the window after its title (%d cases)"
          % check_report_anchor())


def do_write():
    for fname, (count, text) in sorted(generate().items()):
        with open(os.path.join(SCENARIOS, fname), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print("wrote %s (%d files)" % (fname, count))


def do_fixtures(outdir, refgen_exe, path_exe=None):
    cases = corpus_cases()
    os.makedirs(os.path.join(outdir, "corpus"), exist_ok=True)
    os.makedirs(os.path.join(outdir, "errors"), exist_ok=True)
    wanted = [c for c in cases if c.kind in ("valid", "warning", "invalid", "hostile")]
    for c in wanted:
        with open(os.path.join(outdir, "corpus", c.filename), "wb") as f:
            f.write(c.build())
    basic = next(c for c in cases if "corpus/" + c.filename == CURRENT).build()
    for rel in ERROR_FIXTURES:
        path = os.path.join(outdir, rel)
        if os.path.exists(path):
            os.chmod(path, stat.S_IREAD | stat.S_IWRITE)
        with open(path, "wb") as f:
            f.write(basic)
    os.chmod(os.path.join(outdir, "errors", "readonly.loomora"), stat.S_IREAD)
    import gen_field_matrix as gfm
    written = [os.path.relpath(p, outdir).replace(os.sep, "/") for p in gfm.build_files(os.path.join(outdir, "matrix"))]
    for rel in MATRIX_FIXTURES:
        if rel not in written:
            raise Fail("gen_field_matrix.py --build does not write %s" % rel)
    print("wrote %d field matrix projects into %s" % (len(written), os.path.join(outdir, "matrix")))
    print("wrote %d corpus files and %d error fixtures into %s" % (len(wanted), len(ERROR_FIXTURES), outdir))
    for rel in image_fixture_names():
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(image_jpeg())
    print("wrote %d images into %s" % (len(image_fixture_names()), os.path.join(outdir, "images")))
    for rel in WEBP_FIXTURES:
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(gfm.WEBP_1X1)
    print("wrote %d WebP images into %s" % (len(WEBP_FIXTURES), os.path.join(outdir, "images")))
    for rel in WORKSHOP_FIXTURES:
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = long_result_bytes()
        check_workshop(data)
        with open(path, "wb") as f:
            f.write(data)
    print("wrote %d workshop project into %s" % (len(WORKSHOP_FIXTURES), os.path.join(outdir, "workshop")))
    for rel in NAILS_FIXTURES:
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = nails_project_bytes()
        check_nails_project(data)
        with open(path, "wb") as f:
            f.write(data)
    print("wrote %d nails project into %s" % (len(NAILS_FIXTURES), os.path.join(outdir, "nails")))
    for rel in PATH_UNSAVED_FIXTURES:
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = path_unsaved_bytes()
        check_path_unsaved(data)
        with open(path, "wb") as f:
            f.write(data)
    print("wrote %d unsaved path project into %s" % (len(PATH_UNSAVED_FIXTURES), os.path.join(outdir, "path")))
    for rel in WARNED_SPOOLS_FIXTURES:
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = warned_spools_bytes()
        check_warned_spools(data)
        with open(path, "wb") as f:
            f.write(data)
    print("wrote %d project over the spool threshold into %s" % (len(WARNED_SPOOLS_FIXTURES), os.path.join(outdir, "save")))
    for rel in VECTOR_FIXTURES:
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = vector_project_bytes()
        check_vector_project(data)
        with open(path, "wb") as f:
            f.write(data)
    print("wrote %d solid vector project into %s" % (len(VECTOR_FIXTURES), os.path.join(outdir, "path")))
    for rel in ENGINE_FIXTURES:
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = path_project_bytes(ENGINE_REFUSED_SPEC)
        check_engine_refused(data)
        with open(path, "wb") as f:
            f.write(data)
    print("wrote %d GPU refusal project into %s" % (len(ENGINE_FIXTURES), os.path.join(outdir, "path")))
    import gen_large_project as glp
    for rel, kind in PERF_FIXTURES:
        path = os.path.join(outdir, *rel.split("/"))
        glp.write_project(path, kind)
        glp.check_project(path, kind)
    print("wrote %d performance projects into %s" % (len(PERF_FIXTURES), outdir))
    if refgen_exe:
        refdir = os.path.join(outdir, "refgen")
        os.makedirs(refdir, exist_ok=True)
        rc = subprocess.call([refgen_exe, refdir], stdout=subprocess.DEVNULL)
        if rc != 0:
            raise Fail("%s exited with status %d" % (refgen_exe, rc))
        print("wrote %d refgen references into %s" % (check_refgen_dir(refdir), refdir))
        basic_path = os.path.join(refdir, "basic.loomora")
        with open(basic_path, "rb") as f:
            data = add_basic_string(f.read())
        with open(basic_path, "wb") as f:
            f.write(data)
        with open(basic_path, "rb") as f:
            check_basic_string(f.read())     # read back from the file
        print("added the String %s to %s (complete: support, layout and image of the project)"
              % (BASIC_STRING, REFGEN_BASIC))
    else:
        print("no --refgen: the refgen/ fixtures of open-valid are not written")
    if path_exe:
        rc = subprocess.call([path_exe, outdir], stdout=subprocess.DEVNULL)
        if rc != 0:
            raise Fail("%s exited with status %d" % (path_exe, rc))
        for rel in PATH_FIXTURES:
            if not os.path.isfile(os.path.join(outdir, rel)):
                raise Fail("%s does not write %s" % (path_exe, rel))
        print("wrote %d path reference project(s) into %s" % (len(PATH_FIXTURES), outdir))
    else:
        print("no --path-fixture: the path-reference fixture of the String scenarios is not written")


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_ui_scenarios.py",
        description="Generator of the scenarios of tests/ui/scenarios/ (open-valid, open-invalid, roundtrip-matrix, "
                    "string-*, support-*, images-*, positioning-*, new-project-*, first-run-*, support-add-saves) and of the fixtures "
                    "they open, from tools/gen_invalid_corpus.py and core/tests/refgen.cpp. "
                    "See the module docstring.")
    parser.add_argument("--check", action="store_true", help="fail when a committed scenario differs from the generated one")
    parser.add_argument("--fixtures", nargs="?", const=FIXTURES, metavar="DIR",
                        help="write the fixtures into DIR (default tests/ui/fixtures)")
    parser.add_argument("--refgen", metavar="EXE", help="with --fixtures: the host program loomora_refgen, run to write refgen/")
    parser.add_argument("--path-fixture", metavar="EXE",
                        help="with --fixtures: the host program loomora_path_fixture, run to write path-reference.loomora into DIR")
    parser.add_argument("--refgen-dir", metavar="DIR", help="check the expected content of the references against the outputs in DIR")
    parser.add_argument("--check-upright", metavar="FILE",
                        help="check that every image of the saved project FILE is stored upright and that no entry holds metadata")
    parser.add_argument("--check-image-fields", metavar="FILE",
                        help="check that the saved project FILE holds the image.name, image.width_px and image.height_px of --images")
    parser.add_argument("--check-no-settings", metavar="FILE",
                        help="check that no application setting (theme, winding, pace_beep, visual_pulse, recent) is written into the saved project FILE")
    parser.add_argument("--images", metavar="JSON",
                        help="with --check-image-fields: the expected images, a JSON list of {name, width_px, height_px}")
    args = parser.parse_args(argv)
    if args.check_image_fields and args.images is None:
        parser.error("--check-image-fields needs --images")
    if args.refgen and args.fixtures is None:
        parser.error("--refgen goes with --fixtures")
    if args.path_fixture and args.fixtures is None:
        parser.error("--path-fixture goes with --fixtures")
    try:
        if args.check_image_fields:
            try:
                expected = json.loads(args.images)
            except ValueError as e:
                parser.error("--images is not JSON: %s" % e)
            print("ok %s: %d image(s) hold their name and size" % (args.check_image_fields,
                                                                   check_image_fields(args.check_image_fields, expected)))
        elif args.check_no_settings:
            print("ok %s: %d entries hold no application setting" % (args.check_no_settings,
                                                                      check_no_settings(args.check_no_settings)))
        elif args.check_upright:
            print("ok %s: %d image(s) stored upright, no metadata" % (args.check_upright, check_upright(args.check_upright)))
        elif args.refgen_dir:
            print("ok %d refgen references match the table of this tool" % check_refgen_dir(args.refgen_dir))
        elif args.fixtures is not None:
            do_fixtures(args.fixtures, args.refgen, args.path_fixture)
        elif args.check:
            do_check()
        else:
            do_write()
    except Fail as e:
        print("gen_ui_scenarios.py: FAIL: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
