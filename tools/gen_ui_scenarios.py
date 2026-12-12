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
                                                         the basic reference), matrix/ (the field matrix
                                                         project and its variants, written by
                                                         tools/gen_field_matrix.py --build: the source of
                                                         export-profiles) and, with --refgen, refgen/
                                                         (the outputs of the host program loomora_refgen) and pictures/ (a small JPEG with
                         EXIF orientation 6, generated here: see picture_jpeg), and workshop/ (long-result.loomora,
                         see long_result_bytes), and large/ and usual/ (the performance projects of
                         tools/gen_large_project.py: large-project.json, usual-project-timing.json), and nails/
                         (circle-outline.loomora, see circle_outline_bytes; refgen/basic.loomora gets the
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
  python tools/gen_ui_scenarios.py --check-upright FILE  check the picture that the Images part of roundtrip-matrix
                                                         imported (pictures/exif-orientation-6.jpg) in a saved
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

The picture of the Images part (T051) is a 32 x 16 px grayscale JPEG, white on its left half and black on its
right half, whose EXIF orientation is 6 (rotate 90 degrees clockwise to display): shown upright it is 16 px wide
and 32 px high, white on top and black below. It also carries a camera make, a software name and a GPS latitude,
the metadata that must never reach a project file (FR-010). The JPEG is written here with the standard library
(a baseline encoder for flat 8 x 8 blocks) and checked by --check (structure, EXIF, decoded blocks), so that no
binary is committed. --check-upright is the independent checker of the saved project: standard library only.

The nails scenarios (nails-*.json, spec 011, NAILS_SCENARIOS) and the compute engine scenarios (compute-engine-*.json, spec 009) are written by the same command. engine_time_text is the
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

# The fixtures of pictures/ (roundtrip-matrix.json, Images part): written by picture_jpeg().
PICTURE_FIXTURES = ("pictures/exif-orientation-6.jpg",)
# The WebP picture of the fallbacks scenario (fallbacks.json): the bytes WEBP_1X1 of tools/gen_field_matrix.py, as they are.
WEBP_FIXTURES = ("pictures/webp-1x1.webp",)
# One more copy of that picture per name variant of the matrix: the application names an image after its file
# (tests/ui/matrix-values.json, images.pictures).
VALUES_FILE = os.path.join(ROOT, "tests", "ui", "matrix-values.json")


def picture_fixture_names():
    with open(VALUES_FILE, encoding="utf-8") as f:
        values = json.load(f)
    return PICTURE_FIXTURES + tuple(p["file"] for p in values["images"]["pictures"])

# The fixtures of workshop/ (workshop-progress.json): written by long_result_bytes(), checked by check_workshop().
WORKSHOP_FIXTURES = ("workshop/long-result.loomora",)
LONG_RESULT = "Long result"
LONG_STEPS = 1210                    # the scenario goes to step 1,204: a few steps beyond 1,200

# The fixture of nails/ (nails-zone-shared.json): written by circle_outline_bytes(), checked by check_circle_outline().
NAILS_FIXTURES = ("nails/circle-outline.loomora",)
CIRCLE_TITLE = "Circle outline"
CIRCLE_FRAME = "Circle 200"            # the name the scenario selects: a 2D frame, a circle of 400 mm diameter, no exclusion zone
CIRCLE_DIAMETER_MM = 400               # radius 200 mm: 1256.6 mm long, room for the 200 nails at 5 mm
CIRCLE_LAYOUT = "Circle 5 mm"
CIRCLE_NAILS = 12
CIRCLE_RADIUS_MM = 50                  # the nails sit on a circle of this radius, inside the frame
CIRCLE_MIN_DISTANCE_MM = 5             # the layout settings of compute.json
CIRCLE_NAIL_DIAMETER_MM = 2
CIRCLE_PICTURE = "Portrait"            # one grey picture, 32 x 32 px: a composition crops at least 16 px (jobs.cpp)
CIRCLE_PICTURE_PX = 32
CIRCLE_COMPOSITION = "Test"            # complete: its support, its layout and the picture above
CIRCLE_PICTURE_TYPE = "solid_shapes"   # saved type of the picture: edge and mesh placements need solid shapes (Nails page, GreyReason)
CIRCLE_INCOMPLETE = "Without picture"  # its picture is number 2, which the project does not hold: incomplete (ADR 0035)

# The composition of refgen/basic.loomora (scenario nails-density-recomputed).
# loomora_refgen writes no composition, so add_basic_composition adds compute.json with it: complete,
# on the support 1 (Square 50), the layout 1 (Circle 200) and the picture 1 (Portrait) of the project.
BASIC_COMPOSITION = "Test"
REFGEN_BASIC = "refgen/basic.loomora"
# The picture type of the Portrait, saved with the composition (images.1.adjustments.type, as the application saves it at
# import): a photograph, which the Images page shows before the size (ImagesPage.Summary, TypeText).
BASIC_PICTURE_TYPE = "photograph"
BASIC_PICTURE_TEXT = "Photograph"
# refgen/basic-solid.loomora (scenarios nails-refusals, nails-fill-availability and nails-compute-path-source): the composed basic project with a second
# picture and a second composition on it. The edge and mesh placements need a solid shapes picture and the density placement
# needs a photograph (Nails page, GreyReason), so the scenarios choose BASIC_COMPOSITION for density and SOLID_COMPOSITION
# for edge and mesh. The other scenarios keep refgen/basic.loomora, whose Images page lists one picture.
BASIC_SOLID_FIXTURES = ("refgen/basic-solid.loomora",)
SOLID_PICTURE = "Portrait solid"       # image 2: the pixels of the Portrait, saved as solid shapes
SOLID_PICTURE_TYPE = CIRCLE_PICTURE_TYPE
SOLID_COMPOSITION = "Test solid"       # composition 2: the support, the layout and the image 2

# The fixture of compute-path.json (spec 006 T045): written by the host program loomora_path_fixture, given with
# --path-fixture (built by CMake on the host: core/tests/path/fixtures/loomora_path_fixture.cpp), and known here so
# that a scenario that lists it passes --check.
PATH_FIXTURES = ("path-reference.loomora",)

# The fixture of compute-path-unsaved.json (Compute path page): written by path_unsaved_bytes() into path/, checked by
# check_path_unsaved(). Its compute.json holds the picture type only (ADR 0025), no composition and no compute_path: the path must read what the editor holds.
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
PATH_PICTURE = "Photo"                 # the picture the scenario selects: square, like the support
PATH_PICTURE_PX = 32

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
# composition crops at least 16 px of its picture. The other pictures of the references keep 8 x 8 px.
REFGEN_SIZE = 64
_PORTRAIT = "%d \u00d7 %d px" % (REFGEN_SIZE, REFGEN_SIZE)
_SIZE = "8 \u00d7 8 px"
_THREAD = ", 0.3 mm, 200 m"
_RGB = ["#000000" + _THREAD, "#ff0000" + _THREAD, "#0000ff" + _THREAD]
_MULTI_DETAILS = dict(image_details=[_PORTRAIT] + [_SIZE] * 3,
                      spool_details=[c + _THREAD for c in ("#000000", "#ff0000", "#0000ff", "#00aa00", "#ffaa00", "#808080")],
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
                spool_details=["#ffaa00" + _THREAD, "#808080" + _THREAD], result_facts=["240 steps, 2 spools"]),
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


# ---- the picture with an EXIF orientation (T051) -------------------------------------------------
STORED_W, STORED_H = 32, 16           # the pixels as the file stores them
UPRIGHT_W, UPRIGHT_H = 16, 32         # the picture once the orientation 6 is applied
WHITE, BLACK = 240, 16                # left half and right half of the stored picture
METADATA_MARKERS = (b"LoomoraCam", b"TestCamFW", b"Exif\x00\x00")   # none may reach a project file

# Standard luminance DC table of ITU T.81 (K.3.3.1); the AC table of the picture holds only the end of block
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


def picture_jpeg():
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
    """The pixel value of each 8 x 8 block of a picture_jpeg() file (rows of blocks), decoded from its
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


def check_picture():
    """The generated picture is the one the Images part imports: structure, EXIF, decoded blocks."""
    data = picture_jpeg()
    if jpeg_size(data) != (STORED_W, STORED_H):
        raise Fail("the picture is %dx%d px, not %dx%d" % (jpeg_size(data) + (STORED_W, STORED_H)))
    if jpeg_orientation(data) != 6:
        raise Fail("the picture has the EXIF orientation %r, not 6" % (jpeg_orientation(data),))
    for marker in METADATA_MARKERS:
        if marker not in data:
            raise Fail("the picture does not carry the metadata %r" % (marker,))
    blocks = decode_flat_blocks(data)
    want = [[WHITE if c * 8 < STORED_W // 2 else BLACK for c in range(STORED_W // 8)] for _ in range(STORED_H // 8)]
    if blocks != want:
        raise Fail("the blocks of the picture decode to %r, not %r" % (blocks, want))
    return len(data)


# ---- the independent checker of the stored picture (expect_file check "image-upright") -----------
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
    """What is wrong with one stored picture (a list of texts, empty when it is upright and clean)."""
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
    """check_upright on the bytes of a project file. Returns the number of pictures checked."""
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
    """The Images part of roundtrip-matrix imported one picture per name of the matrix: every saved image.json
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
    """The Images part of roundtrip-matrix imported pictures/exif-orientation-6.jpg into a project: every image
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
    """The checker of the stored picture accepts an upright project and refuses a sideways one, an upside-down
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
        ("a sideways picture", project(sideways, STORED_W, STORED_H)),
        ("an upside-down picture", project(upright(UPRIGHT_W, UPRIGHT_H, True), UPRIGHT_W, UPRIGHT_H)),
        ("a stored EXIF segment", project(upright(UPRIGHT_W, UPRIGHT_H), UPRIGHT_W, UPRIGHT_H, source=picture_jpeg())),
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
    layout, picture and spool of tools/gen_field_matrix.py (the rest of the matrix is left out) and one result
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


# ---- the circle project (nails-zone-shared) -----------------------------------------------------
def composition(name, frame, layout, image, fit):
    """A composition of compute.json (contracts/compute-json.md) on the support `frame` and its layout `layout`, with
    the fit `fit`, at the centre of the support, the picture `image` as it is (no rotation, no crop, the whole picture)."""
    return OrderedDict([("name", name), ("frame", frame), ("layout", layout),
                        ("offset", OrderedDict([("x", 0.0), ("y", 0.0)])), ("image", image),
                        ("geometry", OrderedDict([("rotation", 0.0), ("flip_horizontal", False), ("flip_vertical", False),
                                                  ("zoom", 100.0), ("pan", OrderedDict([("x", 0.0), ("y", 0.0)])),
                                                  ("crop", OrderedDict([("left", 0.0), ("top", 0.0), ("width", 1.0),
                                                                        ("height", 1.0)])),
                                                  ("fit", fit), ("centring", "subject")])),
                        ("adjustments", OrderedDict([("brightness", 0), ("contrast", 0), ("gamma", 1.0), ("blur", 0),
                                                     ("grayscale", True), ("invert", False), ("invert_mode", "auto")]))])


def circle_composition(name, image):
    """A composition on the support CIRCLE_FRAME and its layout 1 (see composition), fit circular."""
    return composition(name, 1, 1, image, "circular")


def add_basic_composition(data):
    """refgen/basic.loomora as loomora_refgen writes it, with compute.json added: the composition BASIC_COMPOSITION on the
    support 1, the layout 1 and the picture 1 of the project, fit rectangular, the whole picture. loomora_refgen writes
    no composition (its host program is not changed for it), so the entry is added to the archive here, and the manifest
    lists it with its size and SHA-256, as the entries of gen_field_matrix.assemble do. Returns the new bytes."""
    import gen_field_matrix as gfm
    src = zipfile.ZipFile(io.BytesIO(data))
    files = OrderedDict((info.filename, src.read(info.filename)) for info in src.infolist())
    if "compute.json" in files:
        raise Fail("%s already holds a compute.json" % REFGEN_BASIC)
    # The picture type the application saves at import (images.1.adjustments.type, ImagesPage.SetAdjustments): the singular-
    # point placement requires it (spec 008, FR-002; params.cpp).
    jobs = OrderedDict([("version", 1), ("next_composition_id", 2),
                        ("compositions", OrderedDict([("1", composition(BASIC_COMPOSITION, 1, 1, 1, "rectangular"))])),
                        ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
                            [("type", BASIC_PICTURE_TYPE)]))]))]))])
    compute = gfm.canon(jobs)
    man = json.loads(files["manifest.json"].decode("utf-8"), object_pairs_hook=OrderedDict)
    man["entries"]["compute.json"] = OrderedDict([("size", len(compute)), ("sha256", gfm.sha256(compute))])
    files["manifest.json"] = gfm.canon(man)
    files["compute.json"] = compute
    buf = io.BytesIO()
    gfm.write_loomora(buf, OrderedDict((name, gfm.spec_bytes(content)) for name, content in files.items()))
    return buf.getvalue()


def add_solid_picture(data):
    """refgen/basic-solid.loomora: the composed basic project (add_basic_composition) with the picture SOLID_PICTURE as
    image 2 (the entries of the Portrait copied under images/2, its type SOLID_PICTURE_TYPE saved in compute.json) and the
    composition SOLID_COMPOSITION on it (composition 2, the support and the layout of the composition BASIC_COMPOSITION).
    The photograph entries are not changed. The manifest counts, next id, order and entries follow. Returns the new bytes."""
    import gen_field_matrix as gfm
    src = zipfile.ZipFile(io.BytesIO(data))
    old = OrderedDict((info.filename, src.read(info.filename)) for info in src.infolist())
    files = OrderedDict()
    for name, content in old.items():
        files[name] = content
        if name == "images/1/thumb.png":
            picture = json.loads(old["images/1/image.json"].decode("utf-8"), object_pairs_hook=OrderedDict)
            picture["id"] = 2
            picture["name"] = SOLID_PICTURE
            for key in ("source", "target", "thumbnail"):
                picture[key]["entry"] = picture[key]["entry"].replace("images/1/", "images/2/")
            files["images/2/image.json"] = gfm.canon(picture)
            for part in ("source.png", "target.png", "thumb.png"):
                files["images/2/" + part] = old["images/1/" + part]
    if "images/2/image.json" not in files:
        raise Fail("%s has no images/1/thumb.png to copy" % REFGEN_BASIC)
    jobs = json.loads(old["compute.json"].decode("utf-8"), object_pairs_hook=OrderedDict)
    jobs["compositions"]["2"] = composition(SOLID_COMPOSITION, 1, 1, 2, "rectangular")
    jobs["next_composition_id"] = 3
    jobs["images"]["2"] = OrderedDict([("adjustments", OrderedDict([("type", SOLID_PICTURE_TYPE)]))])
    files["compute.json"] = gfm.canon(jobs)
    man = json.loads(old["manifest.json"].decode("utf-8"), object_pairs_hook=OrderedDict)
    man["counts"]["images"] = 2
    man["next_id"]["image"] = 3
    man["order"]["images"] = [1, 2]
    entries = OrderedDict()
    for name in man["entries"]:
        entries[name] = man["entries"][name]
        if name == "images/1/thumb.png":
            for part in ("images/2/image.json", "images/2/source.png", "images/2/target.png", "images/2/thumb.png"):
                entries[part] = None
    for name in entries:
        entries[name] = OrderedDict([("size", len(files[name])), ("sha256", gfm.sha256(files[name]))])
    man["entries"] = entries
    files["manifest.json"] = gfm.canon(man)
    buf = io.BytesIO()
    gfm.write_loomora(buf, OrderedDict((name, gfm.spec_bytes(content)) for name, content in files.items()))
    return buf.getvalue()


def check_solid_picture(data):
    """refgen/basic-solid.loomora read with zipfile and json only: the checks of check_basic_composition (the photograph
    composition and its entries), then the picture SOLID_PICTURE (image 2, its entries, the manifest counts) and the
    composition SOLID_COMPOSITION of compute.json, with the picture types of the two pictures."""
    label = BASIC_SOLID_FIXTURES[0]
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
        if z.testzip() is not None:
            raise Fail("%s: an entry fails its CRC-32" % label)

        def j(name):
            return json.loads(z.read(name).decode("utf-8"))
        man = j("manifest.json")
        names = set(z.namelist())
        if set(man["entries"]) != names - {"mimetype", "manifest.json"}:
            raise Fail("%s: the manifest lists %s, the archive holds %s" % (label, sorted(man["entries"]), sorted(names)))
        for name, entry in man["entries"].items():
            content = z.read(name)
            if entry["size"] != len(content) or entry["sha256"] != hashlib.sha256(content).hexdigest():
                raise Fail("%s: the manifest size or SHA-256 of %s does not match the entry" % (label, name))
        if man["counts"]["images"] != 2 or man["order"]["images"] != [1, 2] or man["next_id"]["image"] != 3:
            raise Fail("%s: the manifest holds %r images, order %r, next id %r" % (
                label, man["counts"]["images"], man["order"]["images"], man["next_id"]["image"]))
        first, second = j("images/1/image.json"), j("images/2/image.json")
        if first["name"] != REFGEN["basic"]["images"][0] or second["name"] != SOLID_PICTURE or second["id"] != 2:
            raise Fail("%s: the pictures are %r and %r" % (label, first["name"], second["name"]))
        for part in ("source", "target", "thumbnail"):
            if second[part]["entry"] not in names:
                raise Fail("%s: the picture 2 names the missing entry %s" % (label, second[part]["entry"]))
        jobs = j("compute.json")
        found = {k: (c["name"], c["frame"], c["layout"], c["image"]) for k, c in jobs["compositions"].items()}
        if found != {"1": (BASIC_COMPOSITION, 1, 1, 1), "2": (SOLID_COMPOSITION, 1, 1, 2)} or jobs["next_composition_id"] != 3:
            raise Fail("%s: the compositions are %r, next_composition_id %r" % (label, found, jobs["next_composition_id"]))
        types = {k: v["adjustments"]["type"] for k, v in jobs["images"].items()}
        if types != {"1": BASIC_PICTURE_TYPE, "2": SOLID_PICTURE_TYPE}:
            raise Fail("%s: the picture types are %r" % (label, types))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError, TypeError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))


def check_basic_composition(data):
    """refgen/basic.loomora read with zipfile and json only: the zip (CRC-32 of every entry), the manifest's entries (size
    and SHA-256 of each), and the composition BASIC_COMPOSITION of compute.json with its complete geometry. It is complete
    when its support, its layout and its picture are in the project (frames/1, frames/1/layouts/1, images/1)."""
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
        picture = j("images/1/image.json")
        if picture["name"] != image_name or picture["width_px"] != REFGEN_SIZE or picture["height_px"] != REFGEN_SIZE:
            raise Fail("%s: the picture is %r of %r x %r px, expected %r of %d x %d px" % (
                label, picture["name"], picture["width_px"], picture["height_px"], image_name, REFGEN_SIZE, REFGEN_SIZE))
        jobs = j("compute.json")
        if jobs.get("version") != 1 or jobs.get("next_composition_id") != 2:
            raise Fail("%s: compute.json has the version %r and next_composition_id %r" % (label, jobs.get("version"),
                                                                                       jobs.get("next_composition_id")))
        found = {k: (c["name"], c["frame"], c["layout"], c["image"]) for k, c in jobs["compositions"].items()}
        if found != {"1": (BASIC_COMPOSITION, 1, 1, 1)}:
            raise Fail("%s: the compositions are %r" % (label, found))
        want = {"name": BASIC_COMPOSITION, "frame": 1, "layout": 1, "image": 1, "offset": {"x": 0, "y": 0},
                "geometry": {"rotation": 0, "flip_horizontal": False, "flip_vertical": False, "zoom": 100,
                             "pan": {"x": 0, "y": 0}, "crop": {"left": 0, "top": 0, "width": 1, "height": 1},
                             "fit": "rectangular", "centring": "subject"},
                "adjustments": {"brightness": 0, "contrast": 0, "gamma": 1, "blur": 0, "grayscale": True,
                                "invert": False, "invert_mode": "auto"}}
        if jobs["compositions"]["1"] != want:
            raise Fail("%s: the composition %s is not the default one: %r" % (label, BASIC_COMPOSITION, jobs["compositions"]["1"]))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError, TypeError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))


def circle_outline_bytes():
    """nails/circle-outline.loomora, the project of nails-zone-shared: one 2D frame CIRCLE_FRAME, one nail
    layout CIRCLE_LAYOUT of CIRCLE_NAILS interior nails on a circle of CIRCLE_RADIUS_MM, its minimum distance and nail
    diameter in compute.json, one picture CIRCLE_PICTURE (CIRCLE_PICTURE_PX square, a grey PNG), and two compositions in
    compute.json: CIRCLE_COMPOSITION, complete, and CIRCLE_INCOMPLETE, whose picture (number 2) is not in the project.
    No spool and no result. Built with the entries of the field matrix (gen_field_matrix.assemble) and written by its
    write_loomora (zipfile, fixed timestamps): the same bytes at every run."""
    import gen_field_matrix as gfm
    model = gfm.Model()
    side = CIRCLE_PICTURE_PX
    picture_png = gfm.png_bytes(side, side, 1)
    picture_gen = {"format": "png", "width": side, "height": side, "channels": 1}
    model.images = [dict(case="circle", id=1, source=("png", picture_png, picture_gen), target=None,
                         thumb=(picture_png, picture_gen),
                         doc=OrderedDict([("id", 1), ("name", CIRCLE_PICTURE), ("color_mode", "gray"), ("shape", "circle"),
                                          ("width_px", side), ("height_px", side),
                                          ("source", OrderedDict([("entry", "images/1/source.png"), ("format", "png"),
                                                                  ("size", len(picture_png))])),
                                          ("thumbnail", OrderedDict([("entry", "images/1/thumb.png"), ("format", "png"),
                                                                     ("size", len(picture_png))]))]))]
    nails = [OrderedDict([("id", k),
                          ("x", gfm.num(CIRCLE_RADIUS_MM * math.cos(2 * math.pi * k / CIRCLE_NAILS))),
                          ("y", gfm.num(CIRCLE_RADIUS_MM * math.sin(2 * math.pi * k / CIRCLE_NAILS))),
                          ("diameter", CIRCLE_NAIL_DIAMETER_MM), ("kind", "interior")])
             for k in range(CIRCLE_NAILS)]
    layout = dict(case="circle", id=1, nails=OrderedDict([("nails", nails)]),
                  doc=OrderedDict([("id", 1), ("name", CIRCLE_LAYOUT), ("frame", 1), ("nail_count", CIRCLE_NAILS)]))
    model.frames = [dict(case="circle", id=1, mesh=None, mesh_light=None, mesh_src=None, layouts=[layout],
                         doc=OrderedDict([("id", 1), ("name", CIRCLE_FRAME), ("kind", "2d"),
                                          ("dimensions", OrderedDict([("width_mm", CIRCLE_DIAMETER_MM),
                                                                      ("height_mm", CIRCLE_DIAMETER_MM)])),
                                          ("background", "#ffffff"),
                                          ("outline", gfm.shape("circle", CIRCLE_DIAMETER_MM, CIRCLE_DIAMETER_MM)),
                                          ("exclusions", []), ("surface", "plane")]))]
    jobs = OrderedDict([("version", 1), ("network", OrderedDict([("mode", "local")])),
                        ("layouts", OrderedDict([("1", OrderedDict([("min_distance_mm", CIRCLE_MIN_DISTANCE_MM),
                                                                   ("nail_diameter_mm", CIRCLE_NAIL_DIAMETER_MM)]))]))])
    jobs["compositions"] = OrderedDict([("1", circle_composition(CIRCLE_COMPOSITION, 1)),
                                        ("2", circle_composition(CIRCLE_INCOMPLETE, 2))])
    jobs["next_composition_id"] = 3   # greater than every key of compositions (data-model.md, rule 2)
    jobs["images"] = OrderedDict([("1", OrderedDict([("adjustments", OrderedDict([("type", CIRCLE_PICTURE_TYPE)]))]))])
    entries = gfm.assemble(model, "typical", jobs)
    entries["manifest.json"]["json"]["title"] = CIRCLE_TITLE
    buf = io.BytesIO()
    gfm.write_loomora(buf, entries)
    return buf.getvalue()


def check_circle_outline(data):
    """nails/circle-outline.loomora read with zipfile and json only: the zip (CRC-32 of every entry), the title and the
    counts of the manifest, the frame, the layout and its nails (on the circle, at least the minimum distance apart) and
    the layout settings of compute.json. Returns the number of nails."""
    label = NAILS_FIXTURES[0]
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
        if z.testzip() is not None:
            raise Fail("%s: an entry fails its CRC-32" % label)

        def j(name):
            return json.loads(z.read(name).decode("utf-8"))
        man = j("manifest.json")
        want = {"frames": 1, "layouts": 1, "images": 1, "spools": 0, "results": 0}
        if man["title"] != CIRCLE_TITLE or dict(man["counts"]) != want:
            raise Fail("%s: the title is %r and the counts are %r" % (label, man["title"], man["counts"]))
        picture = j("images/1/image.json")
        if picture["name"] != CIRCLE_PICTURE or picture["width_px"] != CIRCLE_PICTURE_PX or picture["height_px"] != CIRCLE_PICTURE_PX:
            raise Fail("%s: the picture is %r, expected %r of %d px" % (label, picture["name"], CIRCLE_PICTURE, CIRCLE_PICTURE_PX))
        frame = j("frames/1/frame.json")
        if frame["name"] != CIRCLE_FRAME or frame["kind"] != "2d" or frame["exclusions"] != []:
            raise Fail("%s: the frame is %r, expected %r with no exclusion zone" % (label, frame["name"], CIRCLE_FRAME))
        if frame["dimensions"] != {"width_mm": CIRCLE_DIAMETER_MM, "height_mm": CIRCLE_DIAMETER_MM}:
            raise Fail("%s: the frame is %r, expected a circle of %d mm" % (label, frame["dimensions"], CIRCLE_DIAMETER_MM))
        layout = j("frames/1/layouts/1/layout.json")
        if layout["name"] != CIRCLE_LAYOUT or layout["nail_count"] != CIRCLE_NAILS:
            raise Fail("%s: the layout is %r with %r nails" % (label, layout["name"], layout["nail_count"]))
        pts = [(n["x"], n["y"]) for n in j("frames/1/layouts/1/nails.json")["nails"]]
        if len(pts) != CIRCLE_NAILS or any(abs(math.hypot(x, y) - CIRCLE_RADIUS_MM) > 0.01 for x, y in pts):
            raise Fail("%s: the layout does not hold %d nails on the circle of %d mm" % (label, CIRCLE_NAILS, CIRCLE_RADIUS_MM))
        if min(math.hypot(a[0] - b[0], a[1] - b[1]) for i, a in enumerate(pts) for b in pts[i + 1:]) < CIRCLE_MIN_DISTANCE_MM:
            raise Fail("%s: two nails are closer than %d mm" % (label, CIRCLE_MIN_DISTANCE_MM))
        compute = j("compute.json")["layouts"]["1"]
        if compute != {"min_distance_mm": CIRCLE_MIN_DISTANCE_MM, "nail_diameter_mm": CIRCLE_NAIL_DIAMETER_MM}:
            raise Fail("%s: the layout settings of compute.json are %r" % (label, compute))
        jobs = j("compute.json")
        found = {k: (c["name"], c["frame"], c["layout"], c["image"]) for k, c in jobs["compositions"].items()}
        want_compositions = {"1": (CIRCLE_COMPOSITION, 1, 1, 1), "2": (CIRCLE_INCOMPLETE, 1, 1, 2)}
        if found != want_compositions or jobs["next_composition_id"] != 3:
            raise Fail("%s: the compositions are %r, next_composition_id %r" % (label, found, jobs["next_composition_id"]))
        if jobs["images"] != {"1": {"adjustments": {"type": CIRCLE_PICTURE_TYPE}}}:
            raise Fail("%s: the picture types are %r" % (label, jobs["images"]))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError, TypeError) as e:
        raise Fail("%s is not a readable project: %s" % (label, e))
    return len(pts)


# ---- the path projects (compute-path-unsaved, compute-engine-forced-gpu-refused) -----------------
# A GPU buffer holds at most 2048 MB (max_buffer_mb, data-model.md) and a canvas pixel takes 4 bytes, so no usable
# adapter takes more than GPU_MAX_PIXELS canvas pixels: a standard canvas above it is refused on every GPU (engine_choice.cpp).
GPU_MAX_PIXELS = 2048 * 1024 * 1024 // 4
# A project of this family: its title, its support (name, diameter in mm), the radius in mm of the ring of nails, the
# string diameter in mm (None: the typical spool of tools/gen_field_matrix.py, 0.3 mm), and the name of the composition
# that compute.json holds (None: its compute.json holds the picture type only, no composition).
PathSpec = namedtuple("PathSpec", "title support support_mm ring_mm string_mm composition")
PathSpec.__new__.__defaults__ = (None,)
PATH_MIN_DISTANCE_MM = 1               # the layout settings of compute.json of a path project with a composition
PATH_UNSAVED_SPEC = PathSpec(PATH_UNSAVED_TITLE, PATH_SUPPORT, CIRCLE_DIAMETER_MM, RING_RADIUS_MM, None)
# 2320 mm at 0.1 mm per pixel: 23,200 px per side, 538,240,000 px, above GPU_MAX_PIXELS.
# The composition makes Start computation enabled.
ENGINE_REFUSED_SPEC = PathSpec("Path GPU refused", "Circle 2320", 2320, 1000, 0.1, "Test")


def path_project_bytes(spec):
    """The project of spec: one 2D circle support of spec.support_mm, one nail layout PATH_LAYOUT of RING_NAILS interior
    nails on a circle of spec.ring_mm, numbered from 1, one picture PATH_PICTURE (a square grey PNG of PATH_PICTURE_PX px:
    its source, its target and its thumbnail) and one spool (the typical spool of tools/gen_field_matrix.py, with the
    diameter spec.string_mm when it is set). Without spec.composition the compute.json holds the picture type only (ADR 0025).
    With it, a compute.json holds that composition (support 1, layout 1, picture 1, fit circular), the settings of the
    layout and the picture type, as add_basic_composition does. Built with the entries of
    the field matrix (gen_field_matrix.assemble) and written by its write_loomora (zipfile, fixed timestamps): the same
    bytes at every run."""
    import gen_field_matrix as gfm
    model = gfm.Model()
    side = PATH_PICTURE_PX
    picture_png = gfm.png_bytes(side, side, 1)
    picture_gen = {"format": "png", "width": side, "height": side, "channels": 1}
    picture = OrderedDict([("id", 1), ("name", PATH_PICTURE), ("color_mode", "gray"), ("shape", "square"),
                           ("width_px", side), ("height_px", side),
                           ("source", OrderedDict([("entry", "images/1/source.png"), ("format", "png"),
                                                   ("size", len(picture_png))])),
                           ("target", OrderedDict([("entry", "images/1/target.png"), ("format", "png"),
                                                   ("size", len(picture_png))])),
                           ("thumbnail", OrderedDict([("entry", "images/1/thumb.png"), ("format", "png"),
                                                      ("size", len(picture_png))]))])
    model.images = [dict(case="path", id=1, source=("png", picture_png, picture_gen),
                         target=(picture_png, picture_gen), thumb=(picture_png, picture_gen), doc=picture)]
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
    picture 1, the settings of the layout and the type of the picture. Without spec.composition only the type of the picture."""
    if spec.composition is None:
        return OrderedDict([("version", 1), ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
            [("type", BASIC_PICTURE_TYPE)]))]))]))])
    return OrderedDict([("version", 1), ("next_composition_id", 2),
                        ("layouts", OrderedDict([("1", OrderedDict([("min_distance_mm", PATH_MIN_DISTANCE_MM),
                                                                   ("nail_diameter_mm", RING_NAIL_DIAMETER_MM)]))])),
                        ("compositions", OrderedDict([("1", circle_composition(spec.composition, 1))])),
                        ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
                            [("type", BASIC_PICTURE_TYPE)]))]))]))])


def check_path_project(data, label, spec):
    """A project of path_project_bytes read with zipfile and json only: the zip (CRC-32 of every entry), the manifest (title,
    counts, and the size and SHA-256 of every entry it lists), the compute.json of path_compute, the support of spec, the layout and its nails
    on the circle of spec.ring_mm, the picture (square, with a square PNG target: the support's aspect ratio) and the one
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
        picture = j("images/1/image.json")
        if picture["name"] != PATH_PICTURE or picture["width_px"] != PATH_PICTURE_PX or picture["height_px"] != PATH_PICTURE_PX:
            raise Fail("%s: the picture is %r, expected %r of %d px" % (label, picture["name"], PATH_PICTURE, PATH_PICTURE_PX))
        for part in ("images/1/source.png", "images/1/target.png", "images/1/thumb.png"):
            if part not in names:
                raise Fail("%s: %s is missing" % (label, part))
        target = z.read("images/1/target.png")
        width, height = struct.unpack(">II", target[16:24])
        if target[:8] != b"\x89PNG\r\n\x1a\n" or target[12:16] != b"IHDR" or width != height or width != PATH_PICTURE_PX:
            raise Fail("%s: the target of the picture is not a square PNG of %d px" % (label, PATH_PICTURE_PX))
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
# A square support of 100 mm with a solid shapes picture of 64 x 64 px, black in its centred square of 50 mm (32 px) and
# white around it, the nail layout VECTOR_LAYOUT of 4 interior nails, 2 mm wide, the composition VECTOR_COMPOSITION and one
# spool of 0.2 mm. Written by vector_project_bytes(), checked by check_vector_project().
VECTOR_TITLE = "Solid vector"
VECTOR_SUPPORT = "Square 100"
VECTOR_SIDE_MM = 100
VECTOR_PICTURE = "Solid"
VECTOR_PX = 64
VECTOR_BLACK_PX = VECTOR_PX // 2       # 32 px, the 50 mm square of the 100 mm support
VECTOR_LAYOUT = "Vector layout"
VECTOR_NAILS_MM = ((-25, 0), (25, 0), (0, -25), (0, 25))
VECTOR_NAIL_MM = 2
VECTOR_MIN_DISTANCE_MM = 2
VECTOR_STRING_MM = 0.2
VECTOR_COMPOSITION = "Test"
VECTOR_PICTURE_TYPE = "solid_shapes"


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
    and the picture 1 (fit rectangular), and the picture type solid shapes."""
    return OrderedDict([("version", 1), ("next_composition_id", 2),
                        ("layouts", OrderedDict([("1", OrderedDict([("min_distance_mm", VECTOR_MIN_DISTANCE_MM),
                                                                   ("nail_diameter_mm", VECTOR_NAIL_MM)]))])),
                        ("compositions", OrderedDict([("1", composition(VECTOR_COMPOSITION, 1, 1, 1, "rectangular"))])),
                        ("images", OrderedDict([("1", OrderedDict([("adjustments", OrderedDict(
                            [("type", VECTOR_PICTURE_TYPE)]))]))]))])


def vector_project_bytes():
    """path/solid-vector.loomora, the project of compute-path-vector (see the block above). Built with the entries of the
    field matrix (gen_field_matrix.assemble) and written by its write_loomora: the same bytes at every run."""
    import gen_field_matrix as gfm
    model = gfm.Model()
    png = vector_png(VECTOR_PX, VECTOR_BLACK_PX)
    gen = {"format": "png", "width": VECTOR_PX, "height": VECTOR_PX, "channels": 1}
    picture = OrderedDict([("id", 1), ("name", VECTOR_PICTURE), ("color_mode", "gray"), ("shape", "square"),
                           ("width_px", VECTOR_PX), ("height_px", VECTOR_PX)] +
                          [(part, OrderedDict([("entry", "images/1/%s.png" % file), ("format", "png"), ("size", len(png))]))
                           for part, file in (("source", "source"), ("target", "target"), ("thumbnail", "thumb"))])
    model.images = [dict(case="vector", id=1, source=("png", png, gen), target=(png, gen), thumb=(png, gen), doc=picture)]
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
    (inside the support, at least the minimum distance apart), the picture (VECTOR_PX px, its target holds the black centre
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
        picture = j("images/1/image.json")
        if picture["name"] != VECTOR_PICTURE or picture["width_px"] != VECTOR_PX or picture["height_px"] != VECTOR_PX:
            raise Fail("%s: the picture is %r, expected %r of %d px" % (label, picture["name"], VECTOR_PICTURE, VECTOR_PX))
        for part in ("images/1/source.png", "images/1/target.png", "images/1/thumb.png"):
            if part not in names:
                raise Fail("%s: %s is missing" % (label, part))
        if not vector_centre_black(z.read("images/1/target.png"), VECTOR_PX, VECTOR_BLACK_PX):
            raise Fail("%s: the target of the picture is not black in its centred square of %d px" % (label, VECTOR_BLACK_PX))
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
        raise Fail("the target of the picture is not an 8-bit grey PNG")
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
    double_env (a dict of environment variables) adds the key that runs the scenario on the test-double build with them."""
    lines = ["{", '  "name": %s,' % json.dumps(name), '  "description": %s,' % json.dumps(description)]
    if gpu_report is not None:
        lines.append('  "gpu_report": %s,' % json.dumps(gpu_report))
    if double_env is not None:
        lines.append('  "double_env": %s,' % json.dumps(double_env))
    lines.append('  "assumptions": [')
    lines.append(",\n".join("    " + json.dumps(a) for a in assumptions))
    lines.append("  ],")
    lines.append('  "files": [')
    lines.append(",\n".join("    " + json.dumps(f) for f in files))
    lines.append("  ],")
    lines.append('  "steps": [')
    lines.append(",\n".join("    " + json.dumps(s, ensure_ascii=False) for s in steps))
    lines.append("  ]")
    lines.append("}")
    return "\n".join(lines) + "\n"


def open_steps(path):
    return [{"pick": path},
            {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS}]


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
        if name == "basic":  # the composed file (add_basic_composition) holds the picture type of its Portrait
            exp = dict(exp, image_details=[BASIC_PICTURE_TEXT + ", " + d for d in exp["image_details"]])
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
        "the fixture saves no compute_path, so the page opens with no composition and Start computation is disabled. The "
        "composition Test is chosen with compute.composition-combo, as compute-path-unsaved does, and the step that "
        "follows waits for Start computation to be enabled (the page validates its inputs 200 ms after a change).",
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


# ---- the Nails page scenarios (spec 011, US1 to US5) ----------------------------------------
# name, description, assumptions, files and steps of each scenario: dumps_scenario writes them.
NAILS_SCENARIOS = (
    (
        "nails-zone-shared",
        "US1 of spec 011, acceptance 1 and 2: a grid fill on the stored zone of its support stores its nails in that zone, and a second composition on the same support uses the same zone. A stored zone is read only on the Nails page.",
        [
            "fixture nails/circle-outline.loomora (written by python tools/gen_ui_scenarios.py --fixtures, not committed): frame Circle 200 (400 mm diameter), layout 1 Circle 5 mm with 12 nails, composition Test (solid shapes) and composition Without picture",
            "the support is Circle 200 (nails.support-combo), the only support of the project, and Circle 5 mm is its only stored zone (nails.zone-option-1): step 2 lists New zone first, checked by default, then the stored zone, which the scenario chooses",
            "acceptance 1: the grid fill is zone only, so Generate nails stores its nails in the zone, which replaces its 12 nails. The storage note of step 5 says the nails are stored in the zone (contracts/nails-page.md, section 4)",
            "acceptance 1: expect_file validates the saved project with the backend, which refuses a nails member on a picture-dependent fill (contracts/nails-format.md, section 1). The zone and the composition are the ones the page writes",
            "acceptance 2: the second composition, with no picture, chooses the same stored zone (nails.zone-option-1), and no zone is created. Its grid nails are stored in that zone again, and the project validates",
            "the stored zone is read only: its note (nails.zone-note-text) gives its use, 2 compositions before the first save, and the scenario sets none of its shape, size or offset",
            "acceptance 3 of US1 (a zone used by two compositions cannot be deleted) is in nails-refusals, with nails.zone-delete-button"
        ],
        [
            "nails/circle-outline.loomora",
        ],
        [
            {"pick": "nails/circle-outline.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Circle outline", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"invoke": "nails.add-button", "timeout_ms": 10000},
            {"set": "nails.support-combo", "value": "Circle 200"},
            {"set": "nails.image-combo", "value": "No image"},
            {"invoke": "nails.step-2"},
            {"set": "nails.zone-option-1", "value": True},
            {"expect": "nails.zone-option-1", "value": True, "timeout_ms": 10000},
            {"expect": "nails.zone-note-text", "contains": "A stored zone, used by 2 compositions. Its shape and size are read only.", "timeout_ms": 10000},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-grid", "value": True},
            {"expect": "nails.fill-option-grid", "value": True},
            {"invoke": "nails.step-5"},
            {"expect": "nails.storage-text", "contains": "stored in the zone", "timeout_ms": 10000},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "timeout_ms": 60000},
            {"expect_enabled": "nails.save-button", "timeout_ms": 60000},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"expect_file": "nails/circle-outline.loomora", "check": "validate"},
            {"invoke": "nails.add-button", "timeout_ms": 10000},
            {"set": "nails.support-combo", "value": "Circle 200"},
            {"invoke": "nails.step-2"},
            {"set": "nails.zone-option-1", "value": True},
            {"expect": "nails.zone-option-1", "value": True, "timeout_ms": 10000},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-grid", "value": True},
            {"invoke": "nails.step-5"},
            {"expect": "nails.storage-text", "contains": "stored in the zone", "timeout_ms": 10000},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"expect_file": "nails/circle-outline.loomora", "check": "validate"},
        ],
    ),
    (
        "nails-density-recomputed",
        "US2 of spec 011, acceptance 1 and 3: a density composition on a photograph is recomputed on use, so the storage note says nothing is stored, and the brightness changes the run. The saved file validates with the fill settings and no nail list.",
        [
            "fixture refgen/basic.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): title Living room, frame Square 50, layout 1 Circle 200 and image Portrait (a photograph)",
            "the composition is new: nails.add-button, support A (nails.support-combo, Square 50), image Portrait (nails.image-combo, a photograph), the stored zone Circle 200 (nails.zone-option-1, chosen on step 2 in place of New zone), fill density",
            "acceptance 1: the brightness is set in step 2 (nails.brightness-slider) before the run and changed before a second run. No id gives the nails, so the scenario checks that each run reports its result and the core tests check that the nails change",
            "acceptance 1: the density fill is dependent, so nothing is stored and the zone keeps its nails. The storage note of step 5 says nothing is stored (contracts/nails-page.md, section 4)",
            "acceptance 3: expect_file validates the saved project, and the backend refuses a nails member on a density composition (contracts/nails-format.md, section 1): a valid file holds the fill settings and no nail list",
            "the reference projects are not changed: only the new composition is saved in the work directory copy",
        ],
        [
            "refgen/basic.loomora",
        ],
        [
            {"pick": "refgen/basic.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"invoke": "nails.add-button", "timeout_ms": 10000},
            {"set": "nails.support-combo", "value": "Square 50"},
            {"invoke": "nails.step-1"},
            {"set": "nails.image-combo", "value": "Portrait"},
            {"expect": "nails.image-combo", "value": "Portrait"},
            {"invoke": "nails.step-2"},
            {"set": "nails.zone-option-1", "value": True},
            {"expect": "nails.zone-option-1", "value": True},
            {"set": "nails.brightness-slider", "value": 40},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-density", "value": True},
            {"expect": "nails.fill-option-density", "value": True},
            {"invoke": "nails.step-5"},
            {"expect": "nails.storage-text", "contains": "Nothing is stored", "timeout_ms": 10000},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "timeout_ms": 60000},
            {"invoke": "nails.step-2"},
            {"set": "nails.brightness-slider", "value": 80},
            {"expect": "nails.brightness-slider", "value": 80},
            {"invoke": "nails.step-5"},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "timeout_ms": 60000},
            {"expect_enabled": "nails.save-button", "timeout_ms": 60000},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"expect_file": "refgen/basic.loomora", "check": "validate"},
        ],
    ),
    (
        "nails-fill-availability",
        "US3 of spec 011, the four acceptance scenarios: the Fill step offers only the fills that the picture type allows, each disabled fill gives its reason, and a motif fill goes back to outline when the picture becomes a photograph.",
        [
            "fixture refgen/basic-solid.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): title Living room, frame Square 50, layout 1 Circle 200, image 1 Portrait (a photograph), image 2 Portrait solid (solid shapes), compositions Test (photograph) and Test solid (solid shapes)",
            "a set on nails.composition-list chooses the composition by its name and opens it in the wizard at step 1, since section D has no other id to open a row",
            "the reasons are the texts the core gives (contracts/nails-format.md, section 2): the picture is not solid shapes, for motif and mesh on a photograph (US3, acceptance 1), and a fill needs a picture, for every picture dependent fill with no picture. spec.md (US3, acceptance 1) words the first one as Solid shapes only: a photograph is refused, and the scenario follows the core text",
            "the motif fill is enabled for solid shapes: the scenario includes the motif steps because T001 reported motif: present (core/src/c_api_placement.cpp)",
            "acceptance 4: the page shows the change of fill in its notice (nails.refusal-text), which ends with 'The fill is outline.', and step 5 shows the storage note of the outline fill. The wording of that notice is the page's (T008)",
            "acceptance 3 uses a new composition with no picture, it is not saved, and the next choice in the list discards it",
        ],
        [
            "refgen/basic-solid.loomora",
        ],
        [
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"set": "nails.composition-list", "value": "Test"},
            {"invoke": "nails.step-1"},
            {"expect": "nails.image-combo", "value": "Portrait", "timeout_ms": 10000},
            {"invoke": "nails.step-3"},
            {"expect_enabled": "nails.fill-option-outline"},
            {"expect_enabled": "nails.fill-option-grid"},
            {"expect_enabled": "nails.fill-option-edge"},
            {"expect_enabled": "nails.fill-option-density"},
            {"expect_disabled": "nails.fill-option-motif", "reason": "the picture is not solid shapes"},
            {"expect_disabled": "nails.fill-option-mesh", "reason": "the picture is not solid shapes"},
            {"invoke": "nails.step-1"},
            {"invoke": "nails.back-to-the-nails-button"},
            {"set": "nails.composition-list", "value": "Test solid"},
            {"invoke": "nails.step-1"},
            {"expect": "nails.image-combo", "value": "Portrait solid", "timeout_ms": 10000},
            {"invoke": "nails.step-3"},
            {"expect_enabled": "nails.fill-option-outline"},
            {"expect_enabled": "nails.fill-option-grid"},
            {"expect_enabled": "nails.fill-option-edge"},
            {"expect_enabled": "nails.fill-option-density"},
            {"expect_enabled": "nails.fill-option-motif"},
            {"expect_enabled": "nails.fill-option-mesh"},
            {"invoke": "nails.step-1"},
            {"invoke": "nails.back-to-the-nails-button"},
            {"invoke": "nails.add-button", "timeout_ms": 10000},
            {"set": "nails.support-combo", "value": "Square 50"},
            {"invoke": "nails.step-1"},
            {"set": "nails.image-combo", "value": "No image"},
            {"invoke": "nails.step-3"},
            {"expect_enabled": "nails.fill-option-outline"},
            {"expect_enabled": "nails.fill-option-grid"},
            {"expect_disabled": "nails.fill-option-edge", "reason": "a fill needs a picture"},
            {"expect_disabled": "nails.fill-option-density", "reason": "a fill needs a picture"},
            {"expect_disabled": "nails.fill-option-motif", "reason": "a fill needs a picture"},
            {"expect_disabled": "nails.fill-option-mesh", "reason": "a fill needs a picture"},
            {"invoke": "nails.step-1"},
            {"invoke": "nails.back-to-the-nails-button"},
            {"set": "nails.composition-list", "value": "Test solid"},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-motif", "value": True},
            {"expect": "nails.fill-option-motif", "value": True},
            {"invoke": "nails.step-1"},
            {"set": "nails.image-combo", "value": "Portrait"},
            {"expect": "nails.image-combo", "value": "Portrait"},
            {"expect": "nails.refusal-text", "contains": "The fill is outline.", "timeout_ms": 10000},
            {"invoke": "nails.step-3"},
            {"expect": "nails.fill-option-outline", "value": True, "timeout_ms": 10000},
            {"invoke": "nails.step-5"},
            {"expect": "nails.storage-text", "contains": "stored in the zone", "timeout_ms": 10000},
        ],
    ),
    (
        "nails-refusals",
        "US1 of spec 011, acceptance 3, and US4 of spec 011, acceptance 1 to 4: the Nails page refuses a zone that a composition uses, and a value that cannot be computed, before the run or the save, and shows the reason beside the button.",
        [
            "fixture refgen/basic-solid.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): title Living room, frame Square 50, layout 1 Circle 200, image 1 Portrait (a photograph), image 2 Portrait solid (solid shapes), compositions Test (photograph) and Test solid (solid shapes)",
            "acceptance 3 of US1: Test and Test solid both use the zone Circle 200 (layout 1). The zone is selected in the list (nails.zone-list), so the button needs no open wizard, and the page shows the reason of the core (loomora_editor_remove_item_report, code jobs.zone_in_use), which names the compositions in ascending id order: Test (id 1) and Test solid (id 2)",
            "Test holds no fill in the fixture, so the outline fill is chosen on step 3 before its numbers are set: a run or a save with no fill is refused by the page",
            "acceptance 1: a count of 4 nails is refused at Generate nails with the range of the core, 5 to 100000 (nails.count-number, section D; the core writes the bound without a separator). The refusal comes before the run, so no nail is replaced and no dependents dialog is asked",
            "acceptance 2: a minimum distance of 0 mm is refused by Save. The count is first set to 100 so that only the distance is refused. The spec does not fix the wording of this reason, so the step only checks that the refusal is shown",
            "acceptance 4: a new composition with no picture, the outline fill and a circle zone of 1 mm diameter, 20 nails with a minimum distance of 5 mm: Generate nails refuses the zone, because the core allows a zone width of 10 to 2000 mm, and shows its reason (width_mm: must be from 10 to 2000). The reason of the spec (no nail of the layout lies in the shape) is not reached: see the report of T012",
            "acceptance 3 of US4: the motif step of Test solid is 150 mm, out of the range of spec 010 (1 to 100 mm), set with nails.motif-step-number on step 3. Generate nails refuses it with the reason of the core, which says the value is outside the range, before any computation",
            "a refused run or save stores nothing, so the project stays unsaved and no step reads the file"
        ],
        [
            "refgen/basic-solid.loomora",
        ],
        [
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"set": "nails.zone-list", "value": "Circle 200"},
            {"invoke": "nails.zone-delete-button", "timeout_ms": 10000},
            {"expect": "nails.refusal-text", "contains": "jobs.zone_in_use", "timeout_ms": 10000},
            {"expect": "nails.refusal-text", "contains": "\"Test\" (id 1), \"Test solid\" (id 2)", "timeout_ms": 10000},
            {"set": "nails.composition-list", "value": "Test"},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-outline", "value": True},
            {"expect": "nails.fill-option-outline", "value": True, "timeout_ms": 10000},
            {"invoke": "nails.step-4"},
            {"set": "nails.count-number", "value": 4},
            {"invoke": "nails.step-5"},
            {"invoke": "nails.generate-button", "timeout_ms": 10000},
            {"expect": "nails.refusal-text", "contains": "5 to 100000", "timeout_ms": 10000},
            {"invoke": "nails.step-4"},
            {"set": "nails.count-number", "value": 100},
            {"set": "nails.min-distance-number", "value": 0},
            {"invoke": "nails.step-5"},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"expect": "nails.refusal-text", "timeout_ms": 10000},
            {"invoke": "nails.back-to-the-nails-button"},
            {"set": "nails.composition-list", "value": "Test solid"},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-motif", "value": True},
            {"set": "nails.motif-step-number", "value": 150},
            {"expect": "nails.motif-step-number", "value": 150},
            {"invoke": "nails.step-5"},
            {"invoke": "nails.generate-button", "timeout_ms": 10000},
            {"expect": "nails.refusal-text", "contains": "is outside the range", "timeout_ms": 10000},
            {"invoke": "nails.back-to-the-nails-button"},
            {"invoke": "nails.add-button", "timeout_ms": 10000},
            {"set": "nails.support-combo", "value": "Square 50"},
            {"set": "nails.image-combo", "value": "No image"},
            {"invoke": "nails.step-2"},
            {"set": "nails.zone-option-new", "value": True},
            {"set": "nails.shape-option-circle", "value": True},
            {"set": "nails.zone-width-number", "value": 1},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-outline", "value": True},
            {"invoke": "nails.step-4"},
            {"set": "nails.count-number", "value": 20},
            {"set": "nails.min-distance-number", "value": 5},
            {"invoke": "nails.step-5"},
            {"invoke": "nails.generate-button", "timeout_ms": 10000},
            {"expect": "nails.refusal-text", "contains": "width_mm: must be from 10 to 2000", "timeout_ms": 10000},
        ],
    ),
    (
        "nails-compute-path-source",
        "US5 of spec 011, acceptance 1 and 2: Compute path runs on a density composition, whose nails are computed from the composition, and on a grid composition on the stored zone of its support, and each run finishes.",
        [
            "fixture refgen/basic-solid.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): title Living room, frame Square 50, layout 1 Circle 200, image 1 Portrait (a photograph), image 2 Portrait solid, compositions Test (photograph) and Test solid (solid shapes)",
            "acceptance 1: Test gets the density fill, which is dependent and stored nowhere. Generate nails runs and Compute path on Test runs to Finished. The equality of the nails of Compute path with the nails of Generate nails is a core test: no id gives the nails",
            "acceptance 2: Test solid is on the stored zone Circle 200 (nails.zone-option-1, checked when the composition opens). Its grid fill is zone only, so its grid nails replace the nails stored in that zone. Test computes its density nails from the composition and does not read the stored nails, so its run does not depend on them. Compute path on Test solid runs to Finished with the grid nails",
            "a set on nails.composition-list opens the composition in the wizard at step 1 (section D has no other id to open a row)",
            "compute.composition-combo, compute.start-computation-button, compute.progress-phase and shell.nav-compute are the ids of the Compute path page (tests/ui/automation-ids.md), outside section D: the scenario reads only the end of the run on that page",
        ],
        [
            "refgen/basic-solid.loomora",
        ],
        [
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"set": "nails.composition-list", "value": "Test"},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-density", "value": True},
            {"expect": "nails.fill-option-density", "value": True},
            {"invoke": "nails.step-5"},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "timeout_ms": 60000},
            {"expect_enabled": "nails.save-button", "timeout_ms": 60000},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"go": "shell.nav-compute"},
            {"set": "compute.composition-combo", "value": "Test"},
            {"set": "compute.spool-list", "value": "Spool 1"},
            {"expect_enabled": "compute.start-computation-button", "timeout_ms": 10000},
            {"invoke": "compute.start-computation-button", "timeout_ms": 10000},
            {"expect": "compute.progress-phase", "value": "Finished", "timeout_ms": 180000},
            {"go": "shell.nav-nails"},
            {"set": "nails.composition-list", "value": "Test solid"},
            {"invoke": "nails.step-2"},
            {"expect": "nails.zone-option-1", "value": True, "timeout_ms": 10000},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-grid", "value": True},
            {"expect": "nails.fill-option-grid", "value": True},
            {"invoke": "nails.step-5"},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "timeout_ms": 60000},
            {"expect_enabled": "nails.save-button", "timeout_ms": 60000},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"go": "shell.nav-compute"},
            {"set": "compute.composition-combo", "value": "Test solid"},
            {"set": "compute.spool-list", "value": "Spool 1"},
            {"expect_enabled": "compute.start-computation-button", "timeout_ms": 10000},
            {"invoke": "compute.start-computation-button", "timeout_ms": 10000},
            {"expect": "compute.progress-phase", "value": "Finished", "timeout_ms": 180000},
        ],
    ),
    (
        "nails-wizard-steps",
        "FR-001 to FR-003 of spec 011: the Nail layouts, Composition and Compute nails pages are not in the navigation, the wizard has five steps that the step buttons reach, Next and Back move one step, and the support box of step 1 names the support of the composition. Nothing is saved: the file stays as it is.",
        [
            "fixture refgen/basic-solid.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): title Living room, frame Square 50 (support A), layout 1 Circle 200 (zone 1), the picture Portrait and the solid picture Portrait solid, the compositions Test and Test solid",
            "FR-001: the three removed pages have no navigation item (shell.nav-layouts, shell.nav-composition, shell.nav-compute-nails): expect_absent with a short timeout, a missing item is not found",
            "FR-002: nails.next-button and nails.back-button move one step, and step 2 shows the zone choices of the support, New zone (nails.zone-option-new, checked by default) and the stored zone Circle 200 (nails.zone-option-1), with the note of the zone (nails.zone-note-text), and step 3 shows the fill radio buttons (nails.fill-option-outline), so the expect and expect_enabled steps read the step that is shown",
            "FR-003: the support box of step 1 (nails.support-combo) names the support, Square 50. The stage is shared by the five steps and has no check of its own",
            "the image is No image in step 1 (nails.image-combo) and kept when the wizard moves",
            "the file is not saved: expect_file same-bytes checks that opening and moving through the wizard leaves the bytes of the project as they were"
        ],
        ["refgen/basic-solid.loomora"],
        [
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"expect_absent": "shell.nav-layouts", "timeout_ms": 1000},
            {"expect_absent": "shell.nav-composition", "timeout_ms": 1000},
            {"expect_absent": "shell.nav-compute-nails", "timeout_ms": 1000},
            {"go": "shell.nav-nails"},
            {"invoke": "nails.add-button", "timeout_ms": 10000},
            {"set": "nails.support-combo", "value": "Square 50"},
            {"set": "nails.image-combo", "value": "No image"},
            {"invoke": "nails.next-button"},
            {"expect": "nails.zone-option-new", "value": True, "timeout_ms": 10000},
            {"expect_enabled": "nails.zone-option-1", "timeout_ms": 10000},
            {"expect": "nails.zone-note-text", "contains": "A new zone is saved with the first Generate or Save.", "timeout_ms": 10000},
            {"invoke": "nails.next-button"},
            {"expect_enabled": "nails.fill-option-outline", "timeout_ms": 10000},
            {"invoke": "nails.back-button"},
            {"expect": "nails.zone-option-new", "value": True, "timeout_ms": 10000},
            {"invoke": "nails.back-button"},
            {"expect": "nails.support-combo", "value": "Square 50", "timeout_ms": 10000},
            {"expect": "nails.image-combo", "value": "No image"},
            {"invoke": "nails.step-5"},
            {"expect": "nails.storage-text", "contains": "stored in the zone", "timeout_ms": 10000},
            {"expect_file": "refgen/basic-solid.loomora", "check": "same-bytes"}
        ]
    ),
    (
        "nails-zone-geometry",
        "FR-005 of spec 011: a new zone has a shape, a size, an offset x and y in millimetres and a minimum distance between nails. A circle zone of 60 mm with the offset (5 mm, -3 mm) and a minimum distance of 4 mm is filled with a grid: its nails are stored in the zone and the saved project validates.",
        [
            "fixture nails/circle-outline.loomora (written by python tools/gen_ui_scenarios.py --fixtures, not committed): frame Circle 200 (400 mm diameter), zone 1 Circle 5 mm with 12 nails, composition Test (solid shapes) and composition Without picture",
            "the support is Circle 200 (nails.support-combo), the only support of the project. The new zone is the New zone choice of step 2 (nails.zone-option-new), checked by default, and the note of step 2 says it is saved with the first Generate or Save (nails.zone-note-text)",
            "nails.zone-width-number is the diameter of a circle (its header reads Diameter (mm) for a circle), and nails.zone-offset-y-number is the y offset of the zone in millimetres (ADR 0038)",
            "the minimum distance is set in step 4 (nails.min-distance-number, Options), with a count of 100: the grid of a 60 mm circle at 4 mm holds 110 nails, so the run is complete at 100 (at the default count of 500 the report says 110 of 500 nails created). The grid fill of step 3 is zone only, so its storage note says the nails are stored in the zone (nails.storage-text)",
            "nails.report-text names a complete run as 'N nails created in' the zone (PlacementRun.Text). expect_file validates the saved project"
        ],
        [
            "nails/circle-outline.loomora",
        ],
        [
            {"pick": "nails/circle-outline.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Circle outline", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"invoke": "nails.add-button", "timeout_ms": 10000},
            {"set": "nails.support-combo", "value": "Circle 200"},
            {"set": "nails.image-combo", "value": "No image"},
            {"invoke": "nails.step-2"},
            {"set": "nails.zone-option-new", "value": True},
            {"expect": "nails.zone-note-text", "contains": "A new zone is saved with the first Generate or Save.", "timeout_ms": 10000},
            {"set": "nails.shape-option-circle", "value": True},
            {"set": "nails.zone-width-number", "value": 60},
            {"set": "nails.zone-offset-x-number", "value": 5},
            {"set": "nails.zone-offset-y-number", "value": -3},
            {"expect": "nails.zone-offset-y-number", "value": -3, "timeout_ms": 10000},
            {"invoke": "nails.step-4"},
            {"set": "nails.min-distance-number", "value": 4},
            {"expect": "nails.min-distance-number", "value": 4, "timeout_ms": 10000},
            {"set": "nails.count-number", "value": 100},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-grid", "value": True},
            {"invoke": "nails.step-5"},
            {"expect": "nails.storage-text", "contains": "stored in the zone", "timeout_ms": 10000},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "contains": "nails created in", "timeout_ms": 60000},
            {"expect_enabled": "nails.save-button", "timeout_ms": 60000},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"expect_file": "nails/circle-outline.loomora", "check": "validate"}
        ],
    ),
    (
        "nails-fill-run",
        "FR-006 and FR-014 of spec 011: the edge, mesh and motif fills of a solid shapes composition run and report the nails they place. Each fill depends on the picture, so nothing is stored, and the saved project validates.",
        [
            "fixture refgen/basic-solid.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): composition Test solid on support Square 50, zone 1 and the solid shapes picture Portrait solid, so edge, mesh and motif are enabled (nails-fill-availability)",
            "a set on nails.composition-list chooses the composition and opens the wizard at step 1 (section D has no other id to open a row); nails.step-3 then shows the fills",
            "the motif is hatching (nails.motif-option-hatching), with the motif step left at its default of the page",
            "each run reports its nails in nails.report-text as 'N nails created in' the zone, for a complete run (PlacementRun.Text); the storage note of a picture-dependent fill is the recomputed note, which says Nothing is stored (nails.storage-text)",
            "expect_file validates the saved project: the backend refuses a nails member on a picture-dependent fill (contracts/nails-format.md, section 1), so the saved file holds the fill settings only"
        ],
        ["refgen/basic-solid.loomora"],
        [
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"set": "nails.composition-list", "value": "Test solid"},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-edge", "value": True},
            {"expect": "nails.fill-option-edge", "value": True},
            {"invoke": "nails.step-5"},
            {"expect": "nails.storage-text", "contains": "Nothing is stored", "timeout_ms": 10000},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "contains": "nails created", "timeout_ms": 60000},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-mesh", "value": True},
            {"expect": "nails.fill-option-mesh", "value": True},
            {"invoke": "nails.step-5"},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "contains": "nails created", "timeout_ms": 60000},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-motif", "value": True},
            {"set": "nails.motif-option-hatching", "value": True},
            {"expect": "nails.motif-option-hatching", "value": True},
            {"invoke": "nails.step-5"},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "contains": "nails created", "timeout_ms": 60000},
            {"expect_enabled": "nails.save-button", "timeout_ms": 60000},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"expect_file": "refgen/basic-solid.loomora", "check": "validate"}
        ]
    ),
    (
        "nails-report-missing",
        "FR-013 of spec 011: when a run places fewer nails than asked, the report gives the number placed, the number asked and the reason. The outline fill of the stored zone, with 50 nails at a minimum distance of 100 mm, has room for fewer nails.",
        [
            "fixture refgen/basic-solid.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): support A is Square 50, and its only stored zone is Circle 200 (nails.zone-option-1)",
            "a new composition with no picture (nails.image-combo, No image) on the stored zone Circle 200 (nails.zone-option-1, chosen on step 2 in place of New zone), the outline fill (zone only), the count 50 (nails.count-number, Options) and the minimum distance 100 mm (nails.min-distance-number): at that distance the zone holds far fewer than 50 nails",
            "the report of a run that places fewer nails is 'N of 50 nails created: reason.' (PlacementRun.Text): the expect contains the text 'of 50 nails created'",
            "nothing is saved: expect_file same-bytes checks that the report leaves the project as it was"
        ],
        ["refgen/basic-solid.loomora"],
        [
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"invoke": "nails.add-button", "timeout_ms": 10000},
            {"set": "nails.support-combo", "value": "Square 50"},
            {"set": "nails.image-combo", "value": "No image"},
            {"invoke": "nails.step-2"},
            {"set": "nails.zone-option-1", "value": True},
            {"expect": "nails.zone-option-1", "value": True, "timeout_ms": 10000},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-outline", "value": True},
            {"expect": "nails.fill-option-outline", "value": True},
            {"invoke": "nails.step-4"},
            {"set": "nails.count-number", "value": 50},
            {"set": "nails.min-distance-number", "value": 100},
            {"invoke": "nails.step-5"},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 60000},
            {"invoke": "nails.generate-button", "timeout_ms": 60000},
            {"expect": "nails.report-text", "contains": "of 50 nails created", "timeout_ms": 60000},
            {"expect_file": "refgen/basic-solid.loomora", "check": "same-bytes"}
        ]
    ),

    (
        "nails-edit-saved",
        "Q42 of spec 011 (FR-014): the count and the brightness of a composition are loaded when it is opened, so a composition saved again keeps them. The count is set on Options and the brightness on step 2 of the composition Test, saved, and read back when Test is opened again.",
        [
            "fixture refgen/basic-solid.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): composition Test (photograph) on support Square 50 and zone 1, with its stored count and brightness",
            "the brightness is nails.brightness-slider (step 2) and the count is nails.count-number (step 4, Options); both are part of the composition and of its fill settings, which nails.save-button stores in the project as it stands",
            "a set on nails.composition-list chooses the composition and opens it in the wizard at step 1 (section D has no other id to open a row)",
            "Test holds no fill in the fixture, so the page refuses Save until a fill is chosen: the outline fill is chosen on step 3 and Save is enabled on step 5",
            "the values are read on the page when Test is opened again: a page that resets them to its defaults (OpenComposition, ShowNumbers) would fail the expect steps, and saving the composition would store the defaults",
            "no file is written: the values are checked in the project as it stands, after the page reopens the composition"
        ],
        ["refgen/basic-solid.loomora"],
        [
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"set": "nails.composition-list", "value": "Test"},
            {"invoke": "nails.step-2"},
            {"set": "nails.brightness-slider", "value": 40},
            {"expect": "nails.brightness-slider", "value": 40, "timeout_ms": 10000},
            {"invoke": "nails.step-4"},
            {"set": "nails.count-number", "value": 37},
            {"expect": "nails.count-number", "value": 37, "timeout_ms": 10000},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-outline", "value": True},
            {"expect": "nails.fill-option-outline", "value": True, "timeout_ms": 10000},
            {"invoke": "nails.step-5"},
            {"expect_enabled": "nails.save-button", "timeout_ms": 10000},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"set": "nails.composition-list", "value": "Test"},
            {"invoke": "nails.step-2"},
            {"expect": "nails.brightness-slider", "value": 40, "timeout_ms": 10000},
            {"invoke": "nails.step-4"},
            {"expect": "nails.count-number", "value": 37, "timeout_ms": 10000}
        ]
    ),
    (
        "nails-no-fill",
        "A composition that holds no fill cannot be run or saved until a fill is chosen: Generate nails and Save are disabled with the reason as help text, and the page does not crash (the native fill check refuses an empty fill name).",
        [
            "fixture refgen/basic-solid.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): composition Test (photograph) holds no fill",
            "a set on nails.composition-list opens Test in the wizard at step 1 with no fill chosen: the page sends no fill to the core, so nails.generate-button and nails.save-button are disabled, and the reason (Choose a fill) is their help text",
            "choosing the outline fill on step 3 enables both buttons"
        ],
        ["refgen/basic-solid.loomora"],
        [
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"set": "nails.composition-list", "value": "Test"},
            {"invoke": "nails.step-5"},
            {"expect_disabled": "nails.generate-button", "reason": "Choose a fill"},
            {"expect_disabled": "nails.save-button", "reason": "Choose a fill"},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-outline", "value": True},
            {"expect": "nails.fill-option-outline", "value": True, "timeout_ms": 10000},
            {"invoke": "nails.step-5"},
            {"expect_enabled": "nails.generate-button", "timeout_ms": 10000},
            {"expect_enabled": "nails.save-button", "timeout_ms": 10000}
        ]
    ),
    (
        "nails-restart-compute",
        "Q36 of spec 011 and ADR 0044 point 3: a dependent composition is recomputed on use. Its density fill is saved, the application is restarted, and Compute path runs the saved composition with no nails held in memory from an earlier run.",
        [
            "fixture refgen/basic-solid.loomora (written by python tools/gen_ui_scenarios.py --fixtures --refgen, not committed): composition Test (photograph) on support Square 50 and zone 1",
            "the fill of Test is set to density on step 3 and stored with nails.save-button; the project is saved with its title changed, so that the file holds the composition (as disabled-features does), and the file validates",
            "after the restart the project is reopened from the file and Compute path chooses Test (compute.composition-combo): Start computation is enabled and the run finishes, so the run recomputes the density nails from the saved fill",
            "before the change of Q36 the run was refused after the restart, because the nails of the last run were held in memory only"
        ],
        ["refgen/basic-solid.loomora"],
        [
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": 10000},
            {"go": "shell.nav-nails"},
            {"set": "nails.composition-list", "value": "Test"},
            {"invoke": "nails.step-3"},
            {"set": "nails.fill-option-density", "value": True},
            {"expect": "nails.fill-option-density", "value": True, "timeout_ms": 10000},
            {"invoke": "nails.step-5"},
            {"invoke": "nails.save-button", "timeout_ms": 10000},
            {"set": "project.title-box", "value": "Living room saved"},
            {"invoke": "project.save-button", "timeout_ms": 10000},
            {"expect_file": "refgen/basic-solid.loomora", "check": "validate"},
            {"restart": True},
            {"pick": "refgen/basic-solid.loomora"},
            {"invoke": "project.open-project-button", "timeout_ms": 10000},
            {"expect": "project.title-box", "value": "Living room saved", "timeout_ms": 10000},
            {"go": "shell.nav-compute"},
            {"set": "compute.composition-combo", "value": "Test"},
            {"set": "compute.spool-list", "value": "Spool 1"},
            {"expect_enabled": "compute.start-computation-button", "timeout_ms": 10000},
            {"invoke": "compute.start-computation-button", "timeout_ms": 10000},
            {"expect": "compute.progress-phase", "value": "Finished", "timeout_ms": 180000}
        ]
    ),

)


def gen_nails():
    """The Nails page scenarios, as {file name: (file count, text)}."""
    out = {}
    for name, description, assumptions, files, steps in NAILS_SCENARIOS:
        out[name + ".json"] = (len(files), dumps_scenario(name, description, assumptions, files, steps))
    return out


def generate():
    cases = corpus_cases()
    out = {"open-valid.json": gen_open_valid(cases), "open-invalid.json": gen_open_invalid(cases),
           "roundtrip-matrix.json": gen_roundtrip_matrix()}
    out.update(gen_compute_engine())
    out.update(gen_nails())
    return out


# ---- commands --------------------------------------------------------------------------------------
def check_fixture_names(cases):
    """Every fixture that a committed scenario lists must still be produced or committed."""
    corpus = set("corpus/" + c.filename for c in cases)
    refgen = set("refgen/%s.loomora" % n for n in refgen_names())
    known = (corpus | refgen | set(ERROR_FIXTURES) | set(MATRIX_FIXTURES) | set(picture_fixture_names())
             | set(WEBP_FIXTURES) | set(WORKSHOP_FIXTURES) | set(rel for rel, _ in PERF_FIXTURES)
             | set(NAILS_FIXTURES) | set(BASIC_SOLID_FIXTURES) | set(PATH_FIXTURES) | set(PATH_UNSAVED_FIXTURES)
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
                raise Fail("%s lists the fixture %s that the corpus, refgen.cpp, ERROR_FIXTURES, MATRIX_FIXTURES, PICTURE_FIXTURES, WORKSHOP_FIXTURES, PERF_FIXTURES, NAILS_FIXTURES, PATH_FIXTURES, PATH_UNSAVED_FIXTURES, WARNED_SPOOLS_FIXTURES, ENGINE_FIXTURES and COMMITTED_FIXTURE do not produce"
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
    print("ok the EXIF picture is a %d byte JPEG (%dx%d px, orientation 6, metadata, flat blocks decoded)"
          % (check_picture(), STORED_W, STORED_H))
    print("ok the upright checker accepts 1 project and refuses %d kinds of bad one" % (check_checker() - 1))
    print("ok the settings checker accepts 1 project and refuses %d kinds of bad one" % (check_no_settings_checker() - 1))
    print("ok the image fields checker accepts 1 project and refuses %d kinds of bad one" % (check_image_fields_checker() - 1))
    print("ok %s holds the result %s of %d steps (zip, manifest, sequence.bin read record by record)"
          % (WORKSHOP_FIXTURES[0], LONG_RESULT, check_workshop(long_result_bytes())))
    print("ok %s holds the frame %s and the layout %s of %d nails (zip, manifest, nails, compute.json read back)"
          % (NAILS_FIXTURES[0], CIRCLE_FRAME, CIRCLE_LAYOUT, check_circle_outline(circle_outline_bytes())))
    print("ok %s holds the support %s, the layout %s of %d nails, the picture %s and one spool, and no compute.json"
          % (PATH_UNSAVED_FIXTURES[0], PATH_SUPPORT, PATH_LAYOUT, check_path_unsaved(path_unsaved_bytes()), PATH_PICTURE))
    print("ok %s holds %d spools, above the %d items per kind of the format: valid, with the one warning warn.count"
          % (WARNED_SPOOLS_FIXTURES[0], check_warned_spools(warned_spools_bytes()), WARN_ITEMS_PER_KIND))
    print("ok %s holds the support %s, the layout %s of %d nails, a black and white picture and one %g mm spool"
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
    for rel in picture_fixture_names():
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(picture_jpeg())
    print("wrote %d pictures into %s" % (len(picture_fixture_names()), os.path.join(outdir, "pictures")))
    for rel in WEBP_FIXTURES:
        path = os.path.join(outdir, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(gfm.WEBP_1X1)
    print("wrote %d WebP pictures into %s" % (len(WEBP_FIXTURES), os.path.join(outdir, "pictures")))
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
        data = circle_outline_bytes()
        check_circle_outline(data)
        with open(path, "wb") as f:
            f.write(data)
    print("wrote %d outline project into %s" % (len(NAILS_FIXTURES), os.path.join(outdir, "nails")))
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
        print("added the composition %s to %s (complete: support, layout and picture of the project)"
              % (BASIC_COMPOSITION, REFGEN_BASIC))
        solid_path = os.path.join(outdir, *BASIC_SOLID_FIXTURES[0].split("/"))
        data = add_solid_picture(data)
        check_solid_picture(data)
        with open(solid_path, "wb") as f:
            f.write(data)
        print("wrote %s: %s with the picture %s and the composition %s"
              % (BASIC_SOLID_FIXTURES[0], REFGEN_BASIC, SOLID_PICTURE, SOLID_COMPOSITION))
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
                    "compute-engine-*, nails-*) and of the fixtures they open, from tools/gen_invalid_corpus.py and core/tests/refgen.cpp. "
                    "See the module docstring.")
    parser.add_argument("--check", action="store_true", help="fail when a committed scenario differs from the generated one")
    parser.add_argument("--fixtures", nargs="?", const=FIXTURES, metavar="DIR",
                        help="write the fixtures into DIR (default tests/ui/fixtures)")
    parser.add_argument("--refgen", metavar="EXE", help="with --fixtures: the host program loomora_refgen, run to write refgen/")
    parser.add_argument("--path-fixture", metavar="EXE",
                        help="with --fixtures: the host program loomora_path_fixture, run to write path-reference.loomora into DIR")
    parser.add_argument("--refgen-dir", metavar="DIR", help="check the expected content of the references against the outputs in DIR")
    parser.add_argument("--check-upright", metavar="FILE",
                        help="check that every picture of the saved project FILE is stored upright and that no entry holds metadata")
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
            print("ok %s: %d picture(s) stored upright, no metadata" % (args.check_upright, check_upright(args.check_upright)))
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
