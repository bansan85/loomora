#!/usr/bin/env python
"""Generator of the open scenarios of tests/ui/scenarios/ and of the fixtures they open (spec 004, T035).

Usage:
  python tools/gen_ui_scenarios.py                       write open-valid.json and open-invalid.json
  python tools/gen_ui_scenarios.py --check               fail when a committed scenario differs from the
                                                         generated one, when a scenario names a fixture
                                                         that the corpus or refgen no longer produces, or
                                                         when the committed composition differs from its source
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
                         composition Test, see add_basic_composition), path/ (path-unsaved.loomora, see
                         path_unsaved_bytes, path-gpu-refused.loomora, see path_project_bytes, solid-vector.loomora, see vector_project_bytes), and with --path-fixture, the
                         path-reference.loomora of spec 006, with the composition Test (the outputs of the host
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

The Support, Images and String scenarios (spec 014, NAILS_SCENARIOS), the Positioning scenarios (positioning-*.json, spec 013, POSITIONING_SCENARIOS) and the compute engine scenarios (compute-engine-*.json, spec 009) are written by the same command. engine_time_text is the
reference of the time rule of the Compute path page (seconds with one decimal below one minute, else minutes and seconds):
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

# The fixture of nails/ (the nails-* scenarios, spec 012): written by nails_project_bytes(), checked by check_nails_project().
NAILS_FIXTURES = ("nails/nails-project.loomora",)
NAILS_PATH = NAILS_FIXTURES[0]
NAILS_TITLE = "Nails project"
NAILS_SUPPORT_A = "Square 50"           # frame 1: a 2D square of NAILS_SUPPORT_MM, with the two stored nailing areas
NAILS_SUPPORT_B = "Circle 200"          # frame 2: a 2D circle of CIRCLE_DIAMETER_MM, with no stored nailing area
NAILS_SUPPORT_MM = 50
NAILS_NAILING_AREA_RECT = "Nailing area 1"              # layout 1 of frame 1: the four corners of a 20 x 10 mm rectangle, used by 2 compositions
NAILS_NAILING_AREA_CIRCLE = "Nailing area 2"            # layout 2 of frame 1: NAILS_CIRCLE_NAILS nails on a circle, used by 1 composition
NAILS_RECT_NAILS_MM = ((-10, -5), (10, -5), (10, 5), (-10, 5))
NAILS_CIRCLE_NAILS = 6
NAILS_CIRCLE_RADIUS_MM = 12
NAILS_MIN_DISTANCE_MM = 5               # the layout settings of compute.json, the same for both nailing areas
NAILS_NAIL_DIAMETER_MM = 2
NAILS_IMAGE = "Portrait"              # image 1: a photograph
NAILS_SOLID = "Shapes"                  # image 2: solid shapes
NAILS_IMAGE_PX = 32                   # both images are grey squares of this size
NAILS_IMAGE_TYPES = {1: "photograph", 2: "solid_shapes"}
# The Strings of compute.json, as (name, frame, layout, image): layout None when the support has no fixed nail set.
NAILS_STRINGS = (("Portrait rectangle", 1, 1, 1), ("Portrait circle", 1, 2, 1), ("Shapes on circle", 2, None, 2))
# The anchored rules of the solid-shapes image 2 (contracts/compute-json.md, section 1).
NAILS_ANCHORED = OrderedDict([("placement", "edge"), ("max_nails", 300), ("seed", "0123456789abcdef"),
                              ("min_distance_mm", 5), ("nail_diameter_mm", 2),
                              ("edge", OrderedDict([("detector", "canny"), ("low_threshold", 50), ("high_threshold", 150)]))])
# The one spool of the nails project, chosen by every String.
NAILS_SPOOL = OrderedDict([("id", 1), ("name", "Spool 1"), ("color", "#336699"), ("opacity", 0.5), ("diameter_mm", 0.3),
                           ("available_length_mm", 200000)])
NAILS_IMAGE_ENTRY = "Portrait, Photograph"
NAILS_SOLID_ENTRY = "Shapes, Solid shapes"

# The support Circle 200 of the path projects (PATH_SUPPORT) and of the nails project: a circle of this diameter.
CIRCLE_DIAMETER_MM = 400               # radius 200 mm: 1256.6 mm long, room for the 200 nails at 5 mm

# The composition of refgen/basic.loomora, used by the scenarios that open that reference.
# loomora_refgen writes no composition, so add_basic_composition adds compute.json with it: complete,
# on the support 1 (Square 50), the layout 1 (Circle 200) and the image 1 (Portrait) of the project.
BASIC_COMPOSITION = "Test"
REFGEN_BASIC = "refgen/basic.loomora"
# The image type of the Portrait, saved with the composition (images.1.adjustments.type, as the application saves it at
# import): a photograph, which the Images page shows before the size (ImagesPage.Summary, TypeText).
BASIC_IMAGE_TYPE = "photograph"
BASIC_IMAGE_TEXT = "Photograph"


# The fixture of compute-path.json (spec 006 T045): written by the host program loomora_path_fixture, given with
# --path-fixture (built by CMake on the host: core/tests/path/fixtures/loomora_path_fixture.cpp), and known here so
# that a scenario that lists it passes --check.
PATH_FIXTURES = ("path-reference.loomora",)

# The fixture of compute-path-unsaved.json (Compute path page): written by path_unsaved_bytes() into path/, checked by
# check_path_unsaved(). Its compute.json holds the image type only (ADR 0025), no composition and no compute_path: the path must read what the editor holds.
PATH_UNSAVED_FIXTURES = ("path/path-unsaved.loomora",)
PATH_UNSAVED_TITLE = "Path unsaved"

# The fixture of save-warnings-notice.json: written by warned_spools_bytes() into save/, checked by check_warned_spools().
# The basic reference with SPOOLS_OVER_THRESHOLD spools: the format warns above 1,000 items per kind (requirements
# specification, mandatory validation on import), on opening and on saving, so that Save as carries one warning.
WARNED_SPOOLS_FIXTURES = ("save/spools-over-threshold.loomora",)
WARN_ITEMS_PER_KIND = 1000
SPOOLS_OVER_THRESHOLD = WARN_ITEMS_PER_KIND + 1

# The engine scenarios of spec 009 (compute-engine-*.json). The first three open ENGINE_FIXTURE (the project of
# compute-path). The fourth opens ENGINE_REFUSED_FIXTURE, a project the GPU refuses on every adapter: written by
# path_project_bytes(ENGINE_REFUSED_SPEC), checked by check_engine_refused().
ENGINE_FIXTURE = PATH_FIXTURES[0]
ENGINE_REFUSED_FIXTURE = "path/path-gpu-refused.loomora"
ENGINE_FIXTURES = (ENGINE_REFUSED_FIXTURE,)
VECTOR_FIXTURES = ("path/solid-vector.loomora",)
# Edge values of the time rule of the Compute path page: elapsed_ms, then the text the rule gives.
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
# input of tools/gen_composition_placements.py and must stay identical to it.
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
# composition crops at least 16 px of its image. The other images of the references keep 8 x 8 px.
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
                          settings=settings)]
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


# ---- compositions of compute.json (nails and path projects) -----------------------------------------------------
def composition(name, frame, layout, image):
    """A composition of compute.json (contracts/compute-json.md) on the support `frame` and its layout `layout`, at the
    centre of the support, the image passed as `image`, as it is (no rotation, no crop, the whole image)."""
    return OrderedDict([("name", name), ("frame", frame), ("layout", layout),
                        ("offset", OrderedDict([("x", 0.0), ("y", 0.0)])), ("image", image),
                        ("geometry", OrderedDict([("rotation", 0.0), ("flip_horizontal", False), ("flip_vertical", False),
                                                  ("zoom", 100.0), ("pan", OrderedDict([("x", 0.0), ("y", 0.0)])),
                                                  ("crop", OrderedDict([("left", 0.0), ("top", 0.0), ("width", 1.0),
                                                                        ("height", 1.0)]))])),
                        ("adjustments", OrderedDict([("brightness", 0), ("contrast", 0), ("gamma", 1.0), ("blur", 0),
                                                     ("grayscale", True), ("invert", False), ("invert_mode", "auto")]))])


def add_basic_composition(data):
    """refgen/basic.loomora as loomora_refgen writes it, with compute.json added: the composition BASIC_COMPOSITION on the
    support 1, the layout 1 and the image 1 of the project, the whole image. loomora_refgen writes
    no composition (its host program is not changed for it), so the entry is added to the archive here, and the manifest
    lists it with its size and SHA-256, as the entries of gen_field_matrix.assemble do. Returns the new bytes."""
    import gen_field_matrix as gfm
    src = zipfile.ZipFile(io.BytesIO(data))
    files = OrderedDict((info.filename, src.read(info.filename)) for info in src.infolist())
    if "compute.json" in files:
        raise Fail("%s already holds a compute.json" % REFGEN_BASIC)
    # The image type the application saves at import (images.1.adjustments.type, ImagesPage.SetAdjustments): the singular-
    # point placement requires it (spec 008, FR-002; params.cpp).
    jobs = OrderedDict([("version", 1), ("next_composition_id", 2),
                        ("compositions", OrderedDict([("1", composition(BASIC_COMPOSITION, 1, 1, 1))])),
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


def check_basic_composition(data):
    """refgen/basic.loomora read with zipfile and json only: the zip (CRC-32 of every entry), the manifest's entries (size
    and SHA-256 of each), and the composition BASIC_COMPOSITION of compute.json with its complete geometry. It is complete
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
                raise Fail("%s: %s is missing, so the composition would be incomplete" % (label, part))
        if j("frames/1/frame.json")["name"] != frame_name or j("frames/1/layouts/1/layout.json")["name"] != layout_name:
            raise Fail("%s: the support or the layout is not %r and %r" % (label, frame_name, layout_name))
        image = j("images/1/image.json")
        if image["name"] != image_name or image["width_px"] != REFGEN_SIZE or image["height_px"] != REFGEN_SIZE:
            raise Fail("%s: the image is %r of %r x %r px, expected %r of %d x %d px" % (
                label, image["name"], image["width_px"], image["height_px"], image_name, REFGEN_SIZE, REFGEN_SIZE))
        jobs = j("compute.json")
        if jobs.get("version") != 1 or jobs.get("next_composition_id") != 2:
            raise Fail("%s: compute.json has the version %r and next_composition_id %r" % (label, jobs.get("version"),
                                                                                       jobs.get("next_composition_id")))
        found = {k: (c["name"], c["frame"], c["layout"], c["image"]) for k, c in jobs["compositions"].items()}
        if found != {"1": (BASIC_COMPOSITION, 1, 1, 1)}:
            raise Fail("%s: the compositions are %r" % (label, found))
        want = {"name": BASIC_COMPOSITION, "frame": 1, "layout": 1, "image": 1, "offset": {"x": 0, "y": 0},
                "geometry": {"rotation": 0, "flip_horizontal": False, "flip_vertical": False, "zoom": 100,
                             "pan": {"x": 0, "y": 0}, "crop": {"left": 0, "top": 0, "width": 1, "height": 1}},
                "adjustments": {"brightness": 0, "contrast": 0, "gamma": 1, "blur": 0, "grayscale": True,
                                "invert": False, "invert_mode": "auto"}}
        if jobs["compositions"]["1"] != want:
            raise Fail("%s: the composition %s is not the default one: %r" % (label, BASIC_COMPOSITION, jobs["compositions"]["1"]))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError, TypeError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))


def nails_circle_points():
    """The NAILS_CIRCLE_NAILS nails of Nailing area 2, on a circle of NAILS_CIRCLE_RADIUS_MM (mm, from the centre of the support)."""
    return [(NAILS_CIRCLE_RADIUS_MM * math.cos(2 * math.pi * k / NAILS_CIRCLE_NAILS),
             NAILS_CIRCLE_RADIUS_MM * math.sin(2 * math.pi * k / NAILS_CIRCLE_NAILS)) for k in range(NAILS_CIRCLE_NAILS)]


def nails_image(k, name):
    """Image k of the nails project: a grey square PNG of NAILS_IMAGE_PX px, with its image.json, source and thumbnail."""
    import gen_field_matrix as gfm
    side = NAILS_IMAGE_PX
    png = gfm.png_bytes(side, side, 1)
    gen = {"format": "png", "width": side, "height": side, "channels": 1}
    return dict(case="nails", id=k, source=("png", png, gen), target=None, thumb=(png, gen),
                doc=OrderedDict([("id", k), ("name", name), ("color_mode", "gray"), ("shape", "square"),
                                 ("width_px", side), ("height_px", side),
                                 ("source", OrderedDict([("entry", "images/%d/source.png" % k), ("format", "png"),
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


def string_record(name, frame, layout, image):
    """A String of compute.json (contracts/compute-json.md, section 1.1): the support `frame`, the layout `layout` (None when
    the support has no fixed nail set), the image `image` placed whole at the centre, and the spool NAILS_SPOOL."""
    rec = OrderedDict([("name", name), ("frame", frame)])
    if layout is not None:
        rec["layout"] = layout
    rec["image"] = image
    rec["placement"] = OrderedDict([("zoom", 100.0), ("pan", OrderedDict([("x", 0.0), ("y", 0.0)])),
                                    ("crop", OrderedDict([("left", 0.0), ("top", 0.0), ("width", 1.0), ("height", 1.0)]))])
    rec["spools"] = [NAILS_SPOOL["id"]]
    return rec


def nails_project_bytes():
    """nails/nails-project.loomora, the project of the scenarios of spec 014: the support NAILS_SUPPORT_A (frame 1, a square of
    NAILS_SUPPORT_MM mm) with the fixed nail sets NAILS_NAILING_AREA_RECT (layout 1, 4 nails) and NAILS_NAILING_AREA_CIRCLE
    (layout 2, NAILS_CIRCLE_NAILS nails), the support NAILS_SUPPORT_B (frame 2, a circle) with no fixed nail set, the images
    NAILS_IMAGE (a photograph) and NAILS_SOLID (solid shapes, with the anchored rules NAILS_ANCHORED), the Strings of NAILS_STRINGS
    on the spool NAILS_SPOOL, all in compute.json. No result. Built with the entries of the field matrix
    (gen_field_matrix.assemble) and written by its write_loomora (zipfile, fixed timestamps): the same bytes at every run."""
    import gen_field_matrix as gfm
    model = gfm.Model()
    model.spools = [NAILS_SPOOL]
    model.images = [nails_image(1, NAILS_IMAGE), nails_image(2, NAILS_SOLID)]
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
    setting = OrderedDict([("min_distance_mm", NAILS_MIN_DISTANCE_MM), ("nail_diameter_mm", NAILS_NAIL_DIAMETER_MM)])
    images = OrderedDict((str(k), OrderedDict([("adjustments", OrderedDict([("type", t)]))]))
                         for k, t in sorted(NAILS_IMAGE_TYPES.items()))
    images["2"]["anchored"] = NAILS_ANCHORED
    jobs = OrderedDict([("version", 1), ("network", OrderedDict([("mode", "local")])),
                        ("layouts", OrderedDict([("1", setting), ("2", setting)])), ("images", images)])
    jobs["strings"] = OrderedDict((str(k), string_record(name, frame, layout, image))
                                  for k, (name, frame, layout, image) in enumerate(NAILS_STRINGS, 1))
    jobs["next_string_id"] = len(NAILS_STRINGS) + 1   # greater than every key of strings (contracts/compute-json.md, 1.1)
    entries = gfm.assemble(model, "typical", jobs)
    entries["manifest.json"]["json"]["title"] = NAILS_TITLE
    buf = io.BytesIO()
    gfm.write_loomora(buf, entries)
    return buf.getvalue()


def check_nails_project(data):
    """nails/nails-project.loomora read with zipfile and json only: the zip (CRC-32 of every entry), the title and the counts
    of the manifest, the two supports (no fixed nail set on the second), the two images and the anchored rules of the solid one,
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
        setting = {"min_distance_mm": NAILS_MIN_DISTANCE_MM, "nail_diameter_mm": NAILS_NAIL_DIAMETER_MM}
        if jobs["layouts"] != {"1": setting, "2": setting}:
            raise Fail("%s: the layout settings of compute.json are %r" % (label, jobs["layouts"]))
        if "compositions" in jobs or "next_composition_id" in jobs:
            raise Fail("%s: compute.json still holds compositions" % label)
        found = {k: (s["name"], s["frame"], s.get("layout"), s["image"], tuple(s["spools"])) for k, s in jobs["strings"].items()}
        want_strings = {str(k): tuple(row) + ((NAILS_SPOOL["id"],),) for k, row in enumerate(NAILS_STRINGS, 1)}
        if found != want_strings or jobs["next_string_id"] != len(NAILS_STRINGS) + 1:
            raise Fail("%s: the Strings are %r, next_string_id %r" % (label, found, jobs["next_string_id"]))
        images = [j("images/%d/image.json" % k) for k in (1, 2)]
        if ([p["name"] for p in images] != [NAILS_IMAGE, NAILS_SOLID]
                or any(p["width_px"] != NAILS_IMAGE_PX or p["height_px"] != NAILS_IMAGE_PX for p in images)):
            raise Fail("%s: the images are %r" % (label, [p["name"] for p in images]))
        if jobs["images"]["2"].get("anchored") != NAILS_ANCHORED or "anchored" in jobs["images"]["1"]:
            raise Fail("%s: the anchored rules of the images are %r" % (label, jobs["images"]))
        types = {k: v["adjustments"]["type"] for k, v in jobs["images"].items()}
        if types != {str(k): t for k, t in NAILS_IMAGE_TYPES.items()}:
            raise Fail("%s: the image types are %r" % (label, types))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError, TypeError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    return len(expected[1]) + len(expected[2])


# ---- the path projects (compute-path-unsaved, compute-engine-forced-gpu-refused) -----------------
# A GPU buffer holds at most 2048 MB (max_buffer_mb, data-model.md) and a canvas pixel takes 4 bytes, so no usable
# adapter takes more than GPU_MAX_PIXELS canvas pixels: a standard canvas above it is refused on every GPU (engine_choice.cpp).
GPU_MAX_PIXELS = 2048 * 1024 * 1024 // 4
# A project of this family: its title, its support (name, diameter in mm), the radius in mm of the ring of nails, the
# string diameter in mm (None: the typical spool of tools/gen_field_matrix.py, 0.3 mm), and the name of the composition
# that compute.json holds (None: its compute.json holds the image type only, no composition).
PathSpec = namedtuple("PathSpec", "title support support_mm ring_mm string_mm composition")
PathSpec.__new__.__defaults__ = (None,)
PATH_MIN_DISTANCE_MM = 1               # the layout settings of compute.json of a path project with a composition
PATH_UNSAVED_SPEC = PathSpec(PATH_UNSAVED_TITLE, PATH_SUPPORT, CIRCLE_DIAMETER_MM, RING_RADIUS_MM, None)
# 2320 mm at 0.1 mm per pixel: 23,200 px per side, 538,240,000 px, above GPU_MAX_PIXELS.
# The composition makes Start computation enabled.
ENGINE_REFUSED_SPEC = PathSpec("Path GPU refused", "Circle 2320", 2320, 1000, 0.1, "Test")


def path_project_bytes(spec):
    """The project of spec: one 2D circle support of spec.support_mm, one nail layout PATH_LAYOUT of RING_NAILS interior
    nails on a circle of spec.ring_mm, numbered from 1, one image PATH_IMAGE (a square grey PNG of PATH_IMAGE_PX px:
    its source, its target and its thumbnail) and one spool (the typical spool of tools/gen_field_matrix.py, with the
    diameter spec.string_mm when it is set). Without spec.composition the compute.json holds the image type only (ADR 0025).
    With it, a compute.json holds that composition (support 1, layout 1, image 1), the settings of the
    layout and the image type, as add_basic_composition does. Built with the entries of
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
    """The compute.json document of a path project of spec: the composition on the support 1, the layout 1 and the
    image 1, the settings of the layout and the type of the image. Without spec.composition only the type of the image."""
    if spec.composition is None:
        return OrderedDict([("version", 1), ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
            [("type", BASIC_IMAGE_TYPE)]))]))]))])
    return OrderedDict([("version", 1), ("next_composition_id", 2),
                        ("layouts", OrderedDict([("1", OrderedDict([("min_distance_mm", PATH_MIN_DISTANCE_MM),
                                                                   ("nail_diameter_mm", RING_NAIL_DIAMETER_MM)]))])),
                        ("compositions", OrderedDict([("1", composition(spec.composition, 1, 1, 1))])),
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
            raise Fail("%s: compute.json is not the one of path_compute (the composition %s)" % (label, spec.composition))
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
    """path/path-unsaved.loomora, the project of the compute-path-unsaved scenario (see path_project_bytes)."""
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


# ---- the solid vector project (compute-path-vector) ---------------------------------------------
# A square support of 100 mm with a solid shapes image of 64 x 64 px, black in its centred square of 50 mm (32 px) and
# white around it, the nail layout VECTOR_LAYOUT of 4 interior nails, 2 mm wide, the composition VECTOR_COMPOSITION and one
# spool of 0.2 mm. Written by vector_project_bytes(), checked by check_vector_project().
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
VECTOR_COMPOSITION = "Test"
VECTOR_IMAGE_TYPE = "solid_shapes"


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


def vector_compute():
    """The compute.json of the solid vector project: the layout settings, the composition on the support 1, the layout 1
    and the image 1, and the image type solid shapes."""
    return OrderedDict([("version", 1), ("next_composition_id", 2),
                        ("layouts", OrderedDict([("1", OrderedDict([("min_distance_mm", VECTOR_MIN_DISTANCE_MM),
                                                                   ("nail_diameter_mm", VECTOR_NAIL_MM)]))])),
                        ("compositions", OrderedDict([("1", composition(VECTOR_COMPOSITION, 1, 1, 1))])),
                        ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
                            [("type", VECTOR_IMAGE_TYPE)]))]))]))])


def vector_project_bytes():
    """path/solid-vector.loomora, the project of compute-path-vector (see the block above). Built with the entries of the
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
    square and white around it), one spool of VECTOR_STRING_MM and the composition of compute.json. Returns the number of nails."""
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
def dumps_scenario(name, description, assumptions, files, steps, gpu_report=None, double_env=None):
    """The scenario text. gpu_report "unusable" adds the key that makes the UI test runner install an unusable GPU report.
    double_env (a dict of environment variables) adds the key that runs the scenario on the test-double build with them.
    """
    lines = ["{", '  "name": %s,' % json.dumps(name), '  "description": %s,' % json.dumps(description)]
    if gpu_report is not None:
        lines.append('  "gpu_report": %s,' % json.dumps(gpu_report))
    if double_env is not None:
        lines.append('  "double_env": %s,' % json.dumps(double_env))
    lines.append('  "assumptions": [')
    lines.append(",\n".join("    " + json.dumps(a) for a in assumptions))
    lines.append("  ],")
    if files:
        lines.append('  "files": [')
        lines.append(",\n".join("    " + json.dumps(f) for f in files))
        lines.append("  ],")
    else:
        lines.append('  "files": [],')
    lines.append('  "steps": [')
    lines.append(",\n".join("    " + json.dumps(s, ensure_ascii=False) for s in steps))
    lines.append("  ]")
    lines.append("}")
    return "\n".join(lines) + "\n"


def open_steps(path):
    return [{"pick": path},
            {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS}]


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
    if close_report:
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
        if name == "basic":  # the composed file (add_basic_composition) holds the image type of its Portrait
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
        if c.kind == "warning":
            steps.append({"expect": "project.warnings-list", "contains": meta["code"]})
            steps.append({"invoke": "project.close-report-button"})
        count += 1
    assumptions = [
        "the files are fixtures: python tools/gen_ui_scenarios.py --fixtures [--refgen <loomora_refgen>] writes them into tests/ui/fixtures/ (refgen/ for the outputs of loomora_refgen, corpus/ for tools/gen_invalid_corpus.py); they are not committed",
        "every file is opened with Open in the title bar; a file that was not edited is not unsaved, so no prompt appears between two files",
        "the report popup is shown only for a file with an error, a warning or a light profile: a clean full file (refgen basic, the valid full corpus files) shows no report (project.report-panel is absent), and project.errors-list is absent when the file has no error; a warning-only file lists its code in project.warnings-list",
        "a row of expect_list is the list of the cells the page shows for one item: the name, then its detail when it has one (Images: the size, Spools: colour, diameter and length, Workshop: steps and spools, 3D frames: '3D, planned'), each read from the file itself by tools/gen_ui_scenarios.py",
        "the report popup is read when it opens and closed before the next step (it is modal)",
        "the Supports list shows every item, a 3D one read-only; the Workshop available list shows only the results of 2D frames (a result of a 3D frame is not offered to the workshop, FR-013)",
        "same-bytes: opening a file leaves its bytes and modification time unchanged (FR-004)",
        "expected content of a corpus file is read from the file itself by tools/gen_ui_scenarios.py; the one of a refgen reference is its REFGEN table, checked against the real outputs by --refgen-dir",
    ]
    desc = ("Every loomora_refgen reference (%s), every valid-* and every warning-* file of the corpus opens and each page lists the "
            "expected items. %d files." % (", ".join(names), count))
    return count, dumps_scenario("open-valid", desc, assumptions, files, steps)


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
        "the current project is " + CURRENT + " (title " + CURRENT_TITLE + ", not edited, so no unsaved-changes prompt); after each refused file the title is read back unchanged",
        "the code expected for a file is the code of the corpus index (tools/gen_invalid_corpus.py) when the contract names it (contract_code); otherwise only its family prefix is expected (for example schema.), because the sub-codes of the zip, manifest, schema, seq and mesh families are written in the report as the backend names them (the rule of tools/check_cli_validate.py)",
        "contains on a list id compares a part of the rows' texts joined by line breaks (the contract states it for an InfoBar message: the same step is read on the report lists, whose rows are texts that carry the issue code)",
        "close-report clears the report so that a code left by the previous file cannot satisfy the next check",
        "same-bytes: a refused file is left as it was (bytes and modification time)",
        "no temporary file is left in the work directory by a refusal",
    ]
    desc = ("Every invalid-* and hostile-* file of the corpus is refused with the expected issue code in the report; the open project "
            "stays the same. %d files." % count)
    return count, dumps_scenario("open-invalid", desc, assumptions, files, steps)


def gen_roundtrip_matrix():
    """roundtrip-matrix.json, from the values file tests/ui/matrix-values.json (tools/gen_roundtrip_scenario.py)."""
    import gen_roundtrip_scenario as grs
    description, assumptions, files, steps = grs.build()
    return len(files), dumps_scenario("roundtrip-matrix", description, assumptions, files, steps)


# ---- the compute engine scenarios (spec 009, contracts/ui-compute-path-engine.md) ---------------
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


def engine_open_steps(path):
    """The steps that open the project and show the engine control of the Compute path page."""
    return [{"pick": path}, {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS},
            {"go": "shell.nav-compute"}, {"invoke": "compute.quality-and-engine-section"}]


def engine_gpu_usable():
    description = ("Compute path engine control with a usable GPU (spec 009, US2): Auto chooses the GPU, the text before "
                   "the run names it, GPU can be chosen, and the text after the run names the GPU and the time.")
    assumptions = [
        "the test machine has a hardware Direct3D 12 adapter that loomora_path_gpu_info reports usable, so the GPU item "
        "is enabled. On another machine the first expect fails: the wrong state is reported, never skipped.",
        "the page opens on Auto, so the text before the run is Engine: GPU (<adapter>). The adapter name is not known to "
        "this tool: each expect checks the fixed part of the text with contains.",
        "the first expect waits for the capability answer: Checking the graphics card... shows until it comes. The 10 s "
        "timeout covers the shader compile (0.1 to 1 s).",
        "contract ui-compute-path-engine.md adds no automation id for the items. The GPU item is checked by setting it: "
        "the set must succeed and the text must then name the GPU.",
        "after the run the text is Engine: GPU (<adapter>), <time>. The time is not known to this tool: the time rule "
        "is checked by engine_time_text, not by this scenario.",
        "Engine requested and Engine used in the parameters of the saved result are not checked: the parameters view has "
        "no automation id yet (open point), so no step names it.",
    ]
    steps = engine_open_steps(ENGINE_FIXTURE) + [
        {"expect": "compute.engine-text", "contains": "Engine: GPU (", "timeout_ms": 10000},
        {"expect": "compute.engine-combo", "value": "Auto"},
        {"set": "compute.engine-combo", "value": "GPU"},
        {"expect": "compute.engine-combo", "value": "GPU"},
        {"expect": "compute.engine-text", "contains": "Engine: GPU (", "timeout_ms": 10000},
        {"expect_enabled": "compute.start-computation-button"},
        {"invoke": "compute.start-computation-button", "timeout_ms": 10000},
        {"expect": "compute.progress-phase", "value": "Finished", "timeout_ms": 60000},
        {"expect": "compute.engine-text", "contains": "Engine: GPU (", "timeout_ms": 10000},
        {"expect": "compute.engine-text", "contains": "), ", "timeout_ms": 10000},
    ]
    return "compute-engine-gpu-usable", description, assumptions, [ENGINE_FIXTURE], steps


def engine_gpu_unusable():
    description = ("Compute path engine control with no usable GPU (spec 009, US2): Auto falls back to the CPU and the text "
                   "gives the reason, CPU can be chosen with its exact text, and the run goes on the CPU.")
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
    ]
    steps = engine_open_steps(ENGINE_FIXTURE) + [
        {"expect": "compute.engine-combo", "value": "Auto"},
        {"expect": "compute.engine-text", "contains": "Engine: CPU. ", "timeout_ms": 10000},
        {"expect_enabled": "compute.start-computation-button"},
        {"set": "compute.engine-combo", "value": "CPU"},
        {"expect": "compute.engine-combo", "value": "CPU"},
        {"expect": "compute.engine-text", "value": "Engine: CPU."},
        {"invoke": "compute.start-computation-button", "timeout_ms": 10000},
        {"expect": "compute.progress-phase", "value": "Finished", "timeout_ms": 60000},
        {"expect": "compute.engine-text", "contains": "Engine: CPU, ", "timeout_ms": 10000},
    ]
    return "compute-engine-gpu-unusable", description, assumptions, [ENGINE_FIXTURE], steps


def engine_auto_cpu():
    description = ("Compute path engine control on Auto with no usable GPU (spec 009, US2, Auto on the CPU): the text before "
                   "the run is Engine: CPU. with the reason, and the text after the run is Engine: CPU, with the time and "
                   "the reason.")
    assumptions = [
        "the scenario key gpu_report is unusable, as in compute-engine-gpu-unusable: the test runner replaces the report "
        "that the page reads by an unusable one before the first step (test-only seam), whatever the machine has.",
        "the key double_env sets LOOMORA_TEST_GPU_REPORT to unusable on the test-double build (tools/run_ui_tests.py): the "
        "library finds no Direct3D 12 (path/gpu/gpu_runtime.cpp, test double only), so its Auto choice is the CPU with the "
        "reason of its report, whatever the machine has. The page and the library see the same state.",
        "the reason is the report's reason and is not known to this tool: each expect reads the fixed "
        "part of the text with contains.",
        "after the run the reason follows the time (Engine: CPU, <time>. <reason>): the fixed part Engine: CPU, is checked, "
        "the time by engine_time_text, the reason is not checked.",
    ]
    steps = engine_open_steps(ENGINE_FIXTURE) + [
        {"expect": "compute.engine-combo", "value": "Auto"},
        {"expect": "compute.engine-text", "contains": "Engine: CPU. ", "timeout_ms": 10000},
        {"invoke": "compute.start-computation-button", "timeout_ms": 10000},
        {"expect": "compute.progress-phase", "value": "Finished", "timeout_ms": 60000},
        {"expect": "compute.engine-text", "contains": "Engine: CPU, ", "timeout_ms": 10000},
    ]
    return "compute-engine-auto-cpu", description, assumptions, [ENGINE_FIXTURE], steps


def engine_forced_gpu_refused():
    description = ("Compute path engine control with GPU forced on a project that the GPU does not fit (spec 009, "
                   "contracts/ui-compute-path-engine.md, Failure at Start): the refusal shows under the engine control, "
                   "Start stays enabled, and CPU runs.")
    assumptions = [
        "the GPU is usable on the test machine (first expect), so the refusal is the fit of the project (single buffer "
        "limit, data-model.md) and not the capability.",
        "the key double_env sets LOOMORA_TEST_GPU_MEMORY_BYTES to 9500000000 on the test-double build: a GPU request is "
        "checked and created with that memory (PathComputationSession.AvailableFor), so the job takes the standard level "
        "whatever the host has. The standard level of this project needs 9,150,254,848 bytes (Job::estimate_bytes), so "
        "9.5 GB is above it. Without the key the host's free memory decides the level: with less than 9.15 GB, the job runs "
        "at a lower level that the GPU fits. The CPU run keeps the memory of the host.",
        "tests/ui/fixtures/path/path-gpu-refused.loomora is written by --fixtures (path_project_bytes of ENGINE_REFUSED_SPEC): "
        "a 2320 mm support with a 0.1 mm string and the composition Test gives a standard canvas of 23,200 px per side (538,240,000 px), above the "
        "536,870,912 px that the largest GPU buffer holds (2048 MB at 4 bytes per pixel), so every usable adapter refuses it.",
        "the fixture saves no compute_path, so the page opens with the composition Test chosen by default (the only one). The "
        "step that chooses Test again with compute.composition-combo changes nothing, and the step that follows waits for "
        "Start computation to be enabled (the page validates its inputs 200 ms after a change).",
        "the refusal is LOOMORA_ERR_INVALID_ITEM or LOOMORA_ERR_NO_MEMORY with a message that starts with engine: , shown "
        "in compute.engine-text, the live region under the control.",
    ]
    steps = engine_open_steps(ENGINE_REFUSED_FIXTURE) + [
        {"expect": "compute.engine-text", "contains": "Engine: GPU (", "timeout_ms": 10000},
        {"set": "compute.composition-combo", "value": "Test"},
        {"expect_enabled": "compute.start-computation-button", "timeout_ms": 10000},
        {"set": "compute.engine-combo", "value": "GPU"},
        {"invoke": "compute.start-computation-button", "timeout_ms": 10000},
        {"expect": "compute.engine-text", "contains": "engine: ", "timeout_ms": 10000},
        {"expect_enabled": "compute.start-computation-button"},
        {"set": "compute.engine-combo", "value": "CPU"},
        {"invoke": "compute.start-computation-button", "timeout_ms": 10000},
        {"expect": "compute.progress-phase", "value": "Finished", "timeout_ms": 180000},
    ]
    return "compute-engine-forced-gpu-refused", description, assumptions, [ENGINE_REFUSED_FIXTURE], steps


# The engine scenarios that run with the unusable GPU report installed by the test runner (UiTest/GpuReportSeam.cs).
UNUSABLE_GPU_SCENARIOS = ("compute-engine-gpu-unusable", "compute-engine-auto-cpu")
# The environment of the test-double build for the engine scenarios whose library side needs a fixed state.
ENGINE_DOUBLE_ENV = {"compute-engine-auto-cpu": {"LOOMORA_TEST_GPU_REPORT": "unusable"},
                     "compute-engine-forced-gpu-refused": {"LOOMORA_TEST_GPU_MEMORY_BYTES": "9500000000"}}


def gen_compute_engine():
    """The four engine scenarios of spec 009, as {file name: (file count, text)}."""
    out = {}
    for name, description, assumptions, files, steps in (engine_gpu_usable(), engine_gpu_unusable(),
                                                         engine_auto_cpu(), engine_forced_gpu_refused()):
        gpu_report = "unusable" if name in UNUSABLE_GPU_SCENARIOS else None
        out[name + ".json"] = (len(files), dumps_scenario(name, description, assumptions, files, steps, gpu_report,
                                                          ENGINE_DOUBLE_ENV.get(name)))
    return out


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
    """Goes to the Images list and imports NAILS_IMAGE_FILE with "+": the editor opens on Anchored nails."""
    return [{"go": "shell.nav-images"}, {"pick": NAILS_IMAGE_FILE},
            {"invoke": "images.import-image-button", "timeout_ms": 10000},
            {"expect_enabled": "images.anchored-fill-combo", "timeout_ms": 10000}]


NAILS_SCENARIOS = (
    (
        "support-fixed-nails-tabs",
        "US1 of spec 014, FR-003, FR-004 and FR-008: the support editor opens on Shape, the Fixed nails sub-tab lists the fixed nail "
        "sets of the support, and a stored set is read only. Nothing is saved: the file keeps its bytes.",
        [
            NAILS_SETUP_ASSUMPTION,
            "FR-003: the sub-tabs are supports.tab-shape and supports.tab-fixed-nails, in this order, and Shape holds the name box "
            "(supports.name-box)",
            "FR-008: a stored fixed nail set is read only: its nailing area combo (supports.fixed-area-combo) is disabled, and Rename "
            "and Delete stay available",
            "expect_file same-bytes: no value is changed and nothing is saved",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [{"go": "shell.nav-supports"}] + edit_support(1) + [
            {"expect_enabled": "supports.tab-shape", "timeout_ms": 10000},
            {"expect_enabled": "supports.tab-fixed-nails"},
            {"expect_enabled": "supports.name-box"},
            {"go": "supports.tab-fixed-nails"},
            {"expect_enabled": "supports.fixed-set-list"},
            {"set": "supports.fixed-set-list", "value": NAILS_NAILING_AREA_RECT},
            {"expect": "supports.fixed-set-name-box", "value": NAILS_NAILING_AREA_RECT},
            {"expect_disabled": "supports.fixed-area-combo"},
            {"expect_enabled": "supports.fixed-rename-button"},
            {"expect_enabled": "supports.fixed-delete-button"},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "images-plus-import",
        "US2 of spec 014, FR-010: the + button imports an image and opens its editor on Anchored nails with no fill chosen. Leaving that editor "
        "is refused while no choice is made, and Remove image on Source removes the new image and closes the editor.",
        [
            NAILS_SETUP_ASSUMPTION,
            "fixture images/exif-orientation-6.jpg (written by --fixtures) is the file that the picker returns",
            "the new image takes the id %d" % NAILS_IMPORTED_IMAGE,
            "FR-010: the editor opens with images.anchored-fill-combo enabled and no fill chosen. Back (images.back-to-the-images-button) "
            "is refused, so the editor stays open on Anchored nails",
            "FR-010: Remove image on Source (images.remove-image-button) removes the new image and shows the list again, which has no "
            "row %d" % NAILS_IMPORTED_IMAGE,
            "expect_file same-bytes: the import and the removal save nothing",
        ],
        [NAILS_PATH, NAILS_IMAGE_FILE],
        open_steps(NAILS_PATH) + import_image_steps() + [
            {"invoke": "images.back-to-the-images-button"},
            {"expect_enabled": "images.anchored-fill-combo"},
            {"go": "images.tab-source"},
            {"invoke": "images.remove-image-button"},
            {"expect_enabled": "images.import-image-button", "timeout_ms": 10000},
            {"expect_absent": "images.image%d-actions-button" % NAILS_IMPORTED_IMAGE},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
    (
        "images-anchored-rules",
        "US2 of spec 014, FR-013 to FR-015: an Edge fill chosen on a new image fills its maximum with the default 500, an empty maximum "
        "keeps the editor open, and a valid maximum is kept with the image on Back. No nail is placed on this sub-tab.",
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
            {"expect": "images.anchored-max-number", "value": 500},
            {"set": "images.anchored-max-number", "value": ""},
            {"invoke": "images.back-to-the-images-button"},
            {"expect_enabled": "images.anchored-max-number"},
            {"set": "images.anchored-max-number", "value": 300},
            {"invoke": "images.back-to-the-images-button"},
            {"expect_enabled": "images.import-image-button", "timeout_ms": 10000},
        ] + edit_image(NAILS_IMPORTED_IMAGE) + [
            {"go": "images.tab-anchored"},
            {"expect": "images.anchored-fill-combo", "value": "Edge"},
            {"expect": "images.anchored-max-number", "value": 300},
            {"invoke": "images.back-to-the-images-button"},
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
            "expect_file same-bytes: no edit is saved",
        ],
        [NAILS_PATH],
        open_steps(NAILS_PATH) + [{"go": "shell.nav-images"}] + edit_image(2) + [
            {"go": "images.tab-customisation"},
            {"expect_enabled": "images.orientation-section", "timeout_ms": 10000},
            {"invoke": "images.rotate-left-button"},
            {"expect": "images.rotation-slider", "value": -90},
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
            "FR-020: on Shapes on circle the Fixed nail set dropdown (string.fixed-set-combo) is disabled and empty, because Circle 200 "
            "has no fixed nail set",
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
        "without a save, and the import shows no notice. Its choice made, the editor closes and the image is listed. Nothing is "
        "saved: the file keeps its bytes.",
        [
            NAILS_SETUP_ASSUMPTION,
            "fixture images/exif-orientation-6.jpg (written by --fixtures) is the file that the picker returns, and the new image takes "
            "the id %d" % NAILS_IMPORTED_IMAGE,
            "shell.notice-bar is hidden before the import and after it: the Images list is the feedback",
            "FR-010: No anchored nails (images.anchored-fill-combo) is the choice that lets Back close the editor",
            "expect_file same-bytes: the import and the choice save nothing, so the project keeps its bytes",
        ],
        [NAILS_PATH, NAILS_IMAGE_FILE],
        open_steps(NAILS_PATH) + [{"expect_absent": "shell.notice-bar"}] + import_image_steps() + [
            {"expect_absent": "shell.notice-bar"},
            {"set": "images.anchored-fill-combo", "value": "No anchored nails"},
            {"invoke": "images.back-to-the-images-button"},
            {"expect_enabled": "images.image%d-actions-button" % NAILS_IMPORTED_IMAGE, "timeout_ms": 10000},
            {"expect_file": NAILS_PATH, "check": "same-bytes"},
        ],
    ),
)


def gen_nails():
    """The Support, Images and String scenarios (spec 014), as {file name: (file count, text)}."""
    out = {}
    for name, description, assumptions, files, steps in NAILS_SCENARIOS:
        out[name + ".json"] = (len(files), dumps_scenario(name, description, assumptions, files, steps))
    return out


# ---- the Positioning page (spec 013, T015) ----------------------------------------------------------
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
# image the Spools tab on its list, and the first spool the Nails page on its list. The flow starts no add action: the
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
            "Back to the supports in the editor of a new support returns to the picker, and the back button of the picker "
            "(supports.shape-picker-back-button) returns to the list, where supports.add-support-button is enabled again",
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
            {"invoke": "supports.back-to-the-supports-button"},
            {"expect": "supports.shape-picker", "timeout_ms": 10000},
            {"invoke": "supports.shape-picker-back-button"},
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
        "Adding a 2D support and clicking OK (supports.save-support-button) keeps the application running. The first support of "
        "the project opens the Images tab on its list, with no file picker, and the Supports page is still there when it is shown "
        "again. The first row of the list must not end the application: its thumbnail Clip is a RectangleGeometry of its own, "
        "never shared. The project is not saved.",
        [
            "no fixture: the project is created by New project on the Home page, as new-project-opens-supports-page.json does: the "
            "Supports page is shown on its list, with supports.add-support-button enabled",
            "the Add support button (supports.add-support-button) opens the shape picker, and the Clover tile (supports.shape-clover) "
            "opens the editor of a new support of 200 mm, and OK adds it (SupportsPage.SaveAsync, Session.EditAsync)",
            "the support is the first of the project, so OK opens the Images tab on its list (FirstRunFlow). No file picker opens: "
            "a picker that opens with no pick step armed fails the scenario (PickerHook), so the scenario has no pick step",
            "after the Images tab, the Supports tab is shown again (shell.nav-supports): the application stayed alive, and the page holds its Add support button, enabled",
        ],
        [],
        [
            {"invoke": "home.new-project-button", "timeout_ms": 10000},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
            {"invoke": "supports.add-support-button", "timeout_ms": 10000},
            {"expect": "supports.shape-picker-grid", "timeout_ms": 10000},
            {"invoke": "supports.shape-clover", "timeout_ms": 10000},
            {"expect": "supports.save-support-button", "timeout_ms": 10000},
            {"invoke": "supports.save-support-button", "timeout_ms": 10000},
            {"wait": 3000},
            {"expect": "shell.page-title", "value": "Images", "timeout_ms": 10000},
            {"expect_list": "images.image-list", "rows": [], "timeout_ms": 10000},
            {"go": "shell.nav-supports"},
            {"expect": "shell.page-title", "value": "Supports", "timeout_ms": 10000},
            {"expect_enabled": "supports.add-support-button", "timeout_ms": 10000},
        ],
    ),
    (
        "first-run-flow",
        "The first-run flow of a new project, step by step. New project opens the Supports page on its list. OK on the first "
        "support opens the Images tab on its list. The + of the Images tab imports the image, its editor opens on Anchored nails, "
        "No anchored nails is chosen and Back closes it, and the first image opens the "
        "Spools tab on its list. The + of the Spools tab starts the spool, and OK on the first spool opens the String tab on its "
        "list, with no String started. The flow starts no add action itself, and nothing is saved.",
        [
            "no fixture: the project is created by New project on the Home page and nothing is saved, so no prompt is asked",
            "images/exif-orientation-6.jpg (python tools/gen_ui_scenarios.py --fixtures writes it, not committed) answers the file "
            "picker that the + of the Images tab opens (pick)",
            "the Rectangle of 200 mm is saved with no zone by supports.save-support-button, and the spool is saved with its default name Spool (spools.save-spool-button)",
            "the Spools tab is shown on its list: spools.name-box is absent (the image opens no spool editor) and the list is empty",
            "the String tab opens on its list: string.string-list is empty (no String is created), string.add-button is enabled, and "
            "no editor is opened, so string.support-combo is absent",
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
            {"invoke": "supports.save-support-button", "timeout_ms": 10000},
            {"expect": "shell.page-title", "value": "Images", "timeout_ms": 10000},
            {"expect_list": "images.image-list", "rows": [], "timeout_ms": 10000},
            {"pick": "images/exif-orientation-6.jpg"},
            {"invoke": "images.import-image-button", "timeout_ms": 10000},
            {"expect_enabled": "images.anchored-fill-combo", "timeout_ms": 10000},
            {"set": "images.anchored-fill-combo", "value": "No anchored nails"},
            {"invoke": "images.back-to-the-images-button"},
            {"expect": "shell.page-title", "value": "Spools", "timeout_ms": 10000},
            {"expect_absent": "spools.name-box", "timeout_ms": 1000},
            {"expect_list": "spools.spool-list", "rows": [], "timeout_ms": 10000},
            {"invoke": "spools.add-spool-button", "timeout_ms": 10000},
            {"expect": "spools.name-box", "value": "Spool", "timeout_ms": 10000},
            {"invoke": "spools.save-spool-button", "timeout_ms": 10000},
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
            "the Clover tile of the picker (supports.shape-clover) saves a second support with OK, and the Supports page stays shown with its Add support button enabled",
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
            {"expect": "supports.save-support-button", "timeout_ms": 10000},
            {"invoke": "supports.save-support-button", "timeout_ms": 10000},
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


def generate():
    cases = corpus_cases()
    out = {"open-valid.json": gen_open_valid(cases), "open-invalid.json": gen_open_invalid(cases),
           "roundtrip-matrix.json": gen_roundtrip_matrix()}
    out.update(gen_compute_engine())
    out.update(gen_nails())
    out.update(gen_positioning())
    out.update(gen_first_run())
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
    """The committed composition exists and is byte-identical to the input of tools/gen_composition_placements.py."""
    path = os.path.join(FIXTURES, *COMMITTED_FIXTURE.split("/"))
    try:
        with open(path, "rb") as f:
            have = f.read()
        with open(COMMITTED_SOURCE, "rb") as f:
            source = f.read()
    except OSError as e:
        raise Fail("cannot read %s or %s: %s" % (path, COMMITTED_SOURCE, e))
    if have != source:
        raise Fail("%s differs from %s, the input of tools/gen_composition_placements.py" % (path, COMMITTED_SOURCE))
    return len(have)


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
    print("ok %s holds the support %s, the composition %s and a %g mm spool: a standard canvas of %d x %d px, above the %d px that any GPU buffer holds"
          % (ENGINE_REFUSED_FIXTURE, ENGINE_REFUSED_SPEC.support, ENGINE_REFUSED_SPEC.composition,
             ENGINE_REFUSED_SPEC.string_mm, side, side, GPU_MAX_PIXELS))
    print("ok the time rule of the engine control gives the expected text on %d edge values" % check_engine_time())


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
            data = add_basic_composition(f.read())
        with open(basic_path, "wb") as f:
            f.write(data)
        with open(basic_path, "rb") as f:
            check_basic_composition(f.read())     # read back from the file
        print("added the composition %s to %s (complete: support, layout and image of the project)"
              % (BASIC_COMPOSITION, REFGEN_BASIC))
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
        print("no --path-fixture: the path-reference fixture of compute-path is not written")


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_ui_scenarios.py",
        description="Generator of the scenarios of tests/ui/scenarios/ (open-valid, open-invalid, roundtrip-matrix, "
                    "compute-engine-*, nails-*, positioning-*, new-project-*, first-run-*, support-add-saves) and of the fixtures "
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
