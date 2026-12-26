#!/usr/bin/env python
"""Generator of the large and the usual .loomora projects of the performance checks (spec 004, T098, T099).

Usage:
  python tools/gen_large_project.py --kind large|usual --out FILE [--nails N] [--steps S] [--images K]
  python tools/gen_large_project.py --kind large|usual --check FILE

  --kind large   the project of tests/ui/scenarios/large-project.json: one frame, one fixed nail set (layout) of 100,000
                 nails, one image, one String, one spool and one result of 5,000,000 steps (the warning thresholds of
                 the format, which warn above them, so the file opens with no warning)
  --kind usual   the project of tests/ui/scenarios/usual-project-timing.json: one frame, one fixed nail set of 200 nails,
                 three images, one String, one spool and one result of 3,000 steps
  --nails, --steps, --images   override the numbers of the kind (the check then expects the same numbers)
  --out FILE     write the project there (the bytes are the same at every run)
  --check FILE   read the project back with the standard library only (zip, CRC-32 of every entry, manifest,
                 counts, nails, sequence.bin record by record, the String of compute.json) and compare it with the
                 numbers of the kind

The nails sit on a square grid inside the frame, 1.5 mm apart (diameter 1 mm), so that no two nails overlap. The
steps weave the nails in a fixed order (nail (k * 7919) mod N for step k, 7919 being prime). The String takes the
frame, the fixed nail set, the first image and the spool of the project, placed whole (contracts/compute-json.md,
section 1.1). The project is built with the same entries as the field matrix (tools/gen_field_matrix.py) and written
with zipfile only. Nothing it writes is committed: the fixtures go into tests/ui/fixtures/ (git ignores *.loomora) or
the build directory.

Standard library only. Exit status: 0 on success, 1 on a failed check, 2 on a usage error.
"""
import argparse
import io
import json
import math
import os
import struct
import sys
import time
import zipfile
import zlib
from collections import OrderedDict

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import gen_field_matrix as gfm  # noqa: E402

KINDS = {
    "large": dict(title="Large project", string="Large string", nails=100000, steps=5000000, images=1),
    "usual": dict(title="Usual project", string="Usual string", nails=200, steps=3000, images=3),
}
# The ids of the field matrix model that the project reuses (checked in build_entries): the case absent frame and its
# layout, the typical spool. The String of compute.json takes them, and the first image.
FRAME_ID = 2
LAYOUT_ID = 2
SPOOL_ID = 1
IMAGE_ID = 1
IMAGE_TYPE = "photograph"
SETTING_MIN_DISTANCE_MM = 1     # below the pitch of the grid, so that every pair of nails is allowed
PITCH_MM = 1.5          # distance between two nails of the grid
NAIL_DIAMETER_MM = 1
STRIDE = 7919           # prime: step k weaves nail (k * STRIDE) mod N, every nail in turn for any N it does not divide
IMAGE_SIDE = (640, 480)
THUMB_SIDE = (128, 96)
SPOOL_LENGTH_MM = 1000.5


class Fail(Exception):
    pass


def grid_nails(count):
    """`count` nails on a square grid of PITCH_MM, centred on the origin: [(id, x, y)]."""
    side = int(math.ceil(math.sqrt(count)))
    half = (side - 1) * PITCH_MM / 2
    if half + NAIL_DIAMETER_MM > 240:
        raise Fail("%d nails do not fit in the 500 mm frame at a pitch of %s mm" % (count, PITCH_MM))
    return [(k, gfm.num(-half + (k % side) * PITCH_MM), gfm.num(-half + (k // side) * PITCH_MM))
            for k in range(count)]


def sequence_bytes(nails, steps):
    """The sequence.bin of a result of `steps` records on nails 0..nails-1 (format section 5.1): a start, segments
    and an end, every record on the first spool, no level. Built block by block: one cycle of the nails is
    joined once and repeated."""
    if steps < 2 or nails < 2 or math.gcd(STRIDE, nails) != 1:
        raise Fail("a sequence needs at least 2 steps and 2 nails, and nails that STRIDE does not divide")
    encoded = [gfm.varint(i) for i in range(nails)]
    order = [(k * STRIDE) % nails for k in range(nails)]
    pieces = [encoded[i] + b"\x00" for i in order]         # segment: rotation 0, type 0, spool 0
    cycle = b"".join(pieces)
    cycles, rest = divmod(steps, nails)
    body = cycle * cycles + b"".join(pieces[:rest])
    last = (((steps - 1) * STRIDE) % nails)
    first_piece, last_piece = encoded[order[0]] + b"\x02", encoded[last] + b"\x04"      # start, end
    body = first_piece + body[len(pieces[0]):len(body) - len(encoded[last]) - 1] + last_piece
    head = b"LMSQ" + struct.pack("<BB", 1, 0) + gfm.varint(steps)
    data = head + body
    return data + struct.pack("<I", zlib.crc32(data) & 0xFFFFFFFF)


def image(index, side, channels):
    """A PNG (stored deflate blocks) of a gradient that differs from one image to the next."""
    width, height = side
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        if channels == 1:
            raw += bytes(bytearray(((x * 3 + y * 5 + index * 41) & 255) for x in range(width)))
        else:
            for x in range(width):
                raw += bytes(bytearray(((x + index * 60) & 255, (y * 2 + index * 20) & 255, (x + y + index * 90) & 255)))

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0 if channels == 1 else 2, 0, 0, 0))
            + chunk(b"IDAT", gfm._stored_zlib(raw)) + chunk(b"IEND", b""))


def image_entry(ident, index):
    """One image of the project: a colour source, a grey target and a thumbnail, as the field matrix writes them."""
    width, height = IMAGE_SIDE
    source, target = image(index, IMAGE_SIDE, 3), image(index, IMAGE_SIDE, 1)
    thumb = image(index, THUMB_SIDE, 1)
    doc = OrderedDict([
        ("id", ident), ("name", u"Image %d" % (index + 1)), ("color_mode", "color"), ("shape", "landscape"),
        ("width_px", width), ("height_px", height),
        ("source", OrderedDict([("entry", "images/%d/source.png" % ident), ("format", "png"), ("size", len(source))])),
        ("target", OrderedDict([("entry", "images/%d/target.png" % ident), ("format", "png"), ("size", len(target))])),
        ("thumbnail", OrderedDict([("entry", "images/%d/thumb.png" % ident), ("format", "png"), ("size", len(thumb))]))])
    return dict(case="image%d" % index, id=ident, doc=doc, source=("png", source, None),
                target=(target, None), thumb=(thumb, None))


def string_record(name):
    """The String of compute.json (contracts/compute-json.md, section 1.1): the frame, the fixed nail set, the first image
    and the spool of the project, the image placed whole at the centre."""
    return OrderedDict([("name", name), ("frame", FRAME_ID), ("layout", LAYOUT_ID), ("image", IMAGE_ID),
                        ("placement", OrderedDict([("zoom", 100.0), ("pan", OrderedDict([("x", 0.0), ("y", 0.0)])),
                                                   ("crop", OrderedDict([("left", 0.0), ("top", 0.0), ("width", 1.0),
                                                                         ("height", 1.0)]))])),
                        ("spools", [SPOOL_ID])])


def compute_jobs(string_name, images):
    """compute.json of the project: the settings of the fixed nail set, the type of each image, and one String named
    `string_name` (next_string_id 2, so the key 1 is the only String)."""
    setting = OrderedDict([("min_distance_mm", SETTING_MIN_DISTANCE_MM), ("nail_diameter_mm", NAIL_DIAMETER_MM)])
    image_docs = OrderedDict((str(k), OrderedDict([("adjustments", OrderedDict([("type", IMAGE_TYPE)]))]))
                             for k in range(1, images + 1))
    return OrderedDict([("version", 1), ("network", OrderedDict([("mode", "local")])),
                        ("layouts", OrderedDict([(str(LAYOUT_ID), setting)])), ("images", image_docs),
                        ("next_string_id", 2), ("strings", OrderedDict([("1", string_record(string_name))]))])


def build_entries(spec, nails, steps, images):
    """The entries of the project (name -> spec, as gfm.assemble returns them)."""
    model = gfm.build_model()
    frame = next(f for f in model.frames if f["case"] == "absent")            # 500 x 500 rectangle, no exclusion
    spool = model.spools[model.spool_cases.index("typical")]
    layout = frame["layouts"][0]
    if frame["id"] != FRAME_ID or layout["id"] != LAYOUT_ID or spool["id"] != SPOOL_ID:
        raise Fail("the field matrix ids changed: frame %r, layout %r, spool %r" % (frame["id"], layout["id"], spool["id"]))
    frame["doc"]["name"] = u"Large frame"
    layout["doc"]["name"] = u"Interior of %d nails" % nails
    layout["doc"]["nail_count"] = nails
    layout["nails"] = OrderedDict([("nails", [
        OrderedDict([("id", i), ("x", x), ("y", y), ("diameter", NAIL_DIAMETER_MM), ("kind", "interior")])
        for i, x, y in grid_nails(nails)])])
    model.frames = [frame]
    model.spools, model.spool_cases = [spool], ["typical"]
    model.images = [image_entry(i + 1, i) for i in range(images)]
    rid = 1
    tdata = gfm.png_bytes(32, 32, 1)
    settings = OrderedDict([("algorithm", "greedy"), ("seed", 42), ("resolution", "standard"),
                            ("preprocessing", OrderedDict([("gamma", 1)])),
                            ("engine_versions", OrderedDict([("loomora", "0.1.0")]))])
    doc = OrderedDict([("id", rid), ("name", u"Result of %d steps" % steps), ("created_at", "2026-11-17T09:30:00Z"),
                       ("frame", frame["id"]), ("layout", layout["id"]),
                       ("images", [OrderedDict([("image", model.images[0]["id"])])]),
                       ("spools", [OrderedDict([("spool", spool["id"]), ("length_mm", SPOOL_LENGTH_MM)])]),
                       ("steps", steps), ("levels", False)])
    doc["thumbnail"] = OrderedDict([("entry", "results/%d/thumb.png" % rid), ("format", "png"), ("size", len(tdata))])
    doc["settings"] = OrderedDict([("entry", "results/%d/settings.json" % rid), ("size", len(gfm.canon(settings)))])
    model.results = [dict(case="generated", id=rid, doc=doc, seq=sequence_bytes(nails, steps),
                          thumb=(tdata, {"format": "png", "width": 32, "height": 32, "channels": 1}),
                          settings=settings, nails=None)]
    model.unknown = OrderedDict()
    entries = gfm.assemble(model, "typical", compute_jobs(spec["string"], images))
    entries["manifest.json"]["json"]["title"] = spec["title"]
    return entries


def write_project(path, kind, nails=None, steps=None, images=None):
    spec = KINDS[kind]
    entries = build_entries(spec, nails or spec["nails"], steps or spec["steps"], images or spec["images"])
    folder = os.path.dirname(os.path.abspath(path))
    if not os.path.isdir(folder):
        os.makedirs(folder)
    gfm.write_loomora(path, entries)
    return os.path.getsize(path)


# ---- the independent check ---------------------------------------------------------------------------
def varint_at(data, pos):
    value, shift = 0, 0
    while True:
        byte = data[pos]
        pos += 1
        value |= (byte & 0x7F) << shift
        shift += 7
        if not byte & 0x80:
            return value, pos


def check_sequence(seq, steps, nails):
    """sequence.bin read record by record: header, count, records (nail, flags), CRC-32. Returns the number of records."""
    if seq[:4] != b"LMSQ" or seq[4:6] != b"\x01\x00":
        raise Fail("sequence.bin: not a version 1 sequence without levels")
    count, pos = varint_at(seq, 6)
    if count != steps:
        raise Fail("sequence.bin says %d steps, expected %d" % (count, steps))
    for k in range(count):
        nail, pos = varint_at(seq, pos)
        flags = seq[pos]
        pos += 1
        if nail >= nails:
            raise Fail("step %d uses the nail %d, the layout has %d" % (k, nail, nails))
        kind = 1 if k == 0 else 2 if k == count - 1 else 0
        if flags != kind << 1:
            raise Fail("step %d has the flags %d, expected %d" % (k, flags, kind << 1))
    if pos != len(seq) - 4:
        raise Fail("sequence.bin: the records end at byte %d, the CRC-32 is at byte %d" % (pos, len(seq) - 4))
    if struct.unpack("<I", seq[pos:])[0] != zlib.crc32(seq[:pos]) & 0xFFFFFFFF:
        raise Fail("sequence.bin: the CRC-32 does not match")
    return count


def check_jobs(jobs, string_name, images):
    """compute.json read back: no composition, one String named `string_name` on the frame, the fixed nail set, the image and
    the spool of the project, the settings of the fixed nail set, and one type per image."""
    if "compositions" in jobs or "next_composition_id" in jobs:
        raise Fail("compute.json still holds compositions")
    if jobs.get("next_string_id") != 2 or list(jobs.get("strings", {})) != ["1"]:
        raise Fail("compute.json holds the Strings %r, expected the String 1 only" % sorted(jobs.get("strings", {})))
    got = jobs["strings"]["1"]
    want = dict(name=string_name, frame=FRAME_ID, layout=LAYOUT_ID, image=IMAGE_ID, spools=[SPOOL_ID])
    if any(got.get(k) != v for k, v in want.items()):
        raise Fail("compute.json: the String 1 is %r, expected %r" % (got, want))
    setting = {"min_distance_mm": SETTING_MIN_DISTANCE_MM, "nail_diameter_mm": NAIL_DIAMETER_MM}
    if jobs["layouts"] != {str(LAYOUT_ID): setting}:
        raise Fail("compute.json: the settings of the fixed nail set are %r" % (jobs["layouts"],))
    types = {k: v["adjustments"]["type"] for k, v in jobs["images"].items()}
    if types != {str(k): IMAGE_TYPE for k in range(1, images + 1)}:
        raise Fail("compute.json: the image types are %r, expected %d %s images" % (types, images, IMAGE_TYPE))


def check_project(path, kind, nails=None, steps=None, images=None):
    spec = KINDS[kind]
    nails, steps, images = nails or spec["nails"], steps or spec["steps"], images or spec["images"]
    try:
        z = zipfile.ZipFile(path)
        bad = z.testzip()
        if bad is not None:
            raise Fail("the entry %s fails its CRC-32" % bad)
        man = json.loads(z.read("manifest.json").decode("utf-8"))
        if man["title"] != spec["title"]:
            raise Fail("the title is %r, expected %r" % (man["title"], spec["title"]))
        want = {"frames": 1, "layouts": 1, "images": images, "spools": 1, "results": 1}
        if dict(man["counts"]) != want:
            raise Fail("the counts are %r, expected %r" % (man["counts"], want))
        layout_name = [n for n in z.namelist() if n.endswith("/nails.json")]
        if len(layout_name) != 1:
            raise Fail("expected one nails.json, read %d" % len(layout_name))
        table = json.loads(z.read(layout_name[0]).decode("utf-8"))["nails"]
        if len(table) != nails or sorted(n["id"] for n in table) != list(range(nails)):
            raise Fail("the layout has %d nails, expected %d with the identifiers 0..%d" % (len(table), nails, nails - 1))
        for n in z.namelist():
            if n.endswith("/layout.json") and json.loads(z.read(n).decode("utf-8"))["nail_count"] != nails:
                raise Fail("layout.json nail_count differs from %d" % nails)
        check_jobs(json.loads(z.read("compute.json").decode("utf-8")), spec["string"], images)
        done = check_sequence(z.read("results/1/sequence.bin"), steps, nails)
        result = json.loads(z.read("results/1/result.json").decode("utf-8"))
        if result["steps"] != done:
            raise Fail("result.json says %d steps, the sequence holds %d" % (result["steps"], done))
        for name, info in man["entries"].items():
            if info["size"] != z.getinfo(name).file_size:
                raise Fail("%s: the manifest says %d bytes, the entry holds %d" % (name, info["size"], z.getinfo(name).file_size))
    except (zipfile.BadZipfile, OSError, ValueError, KeyError, IndexError) as e:
        raise Fail("%s is not a readable project: %s" % (path, e))
    return nails, steps, images


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_large_project.py",
        description="Generator of the large (100,000 nails, 5,000,000 steps) and the usual (200 nails, 3,000 steps, "
                    "3 images) .loomora projects of the performance checks. See the module docstring.")
    parser.add_argument("--kind", choices=sorted(KINDS), required=True)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--out", metavar="FILE", help="write the project there")
    group.add_argument("--check", metavar="FILE", help="read the project back and compare it with the kind")
    parser.add_argument("--nails", type=int, metavar="N")
    parser.add_argument("--steps", type=int, metavar="S")
    parser.add_argument("--images", type=int, metavar="K")
    args = parser.parse_args(argv)
    for name in ("nails", "steps", "images"):
        value = getattr(args, name)
        if value is not None and value < 1:
            parser.error("--%s must be positive" % name)
    try:
        started = time.time()
        if args.out:
            size = write_project(args.out, args.kind, args.nails, args.steps, args.images)
            print("wrote %s (%d bytes, %.1f s)" % (args.out, size, time.time() - started))
        else:
            n, s, i = check_project(args.check, args.kind, args.nails, args.steps, args.images)
            print("ok %s: %d nails, %d steps, %d images (%.1f s)" % (args.check, n, s, i, time.time() - started))
    except Fail as e:
        print("gen_large_project.py: FAIL: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
