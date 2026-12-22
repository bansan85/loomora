#!/usr/bin/env python
"""Migrates the placement fixture tests/placement/composition/heart.loomora to the spec 014 format.

The spec 007 archive holds a composition: the picture of a solid shape on a 200 mm support, placed in a fixed nailing
area (a layout of the support). In the spec 014 format the picture is the image of a String, whose nails are anchored
to the image (images.<id>.anchored). This script turns the composition into the first String (its placement, the tones
and the rotation and flips move to the image), adds the anchored rules to the image, and removes the layouts of the
support: a support with fixed nails refuses an anchored String (string.nail_source_conflict). The picture, the support
and the spool stay as they are.

Every change goes through the core (loomora.dll, C API): the editor opens the archive, loomora_editor_remove_item_report
removes the layouts, loomora_jobs_validate normalises the new compute.json, loomora_editor_set_compute stores it, and
loomora_editor_save_path writes the archive. The script writes no archive byte itself.

The input must still hold a composition, so a migrated archive is refused. The spec 007 version is in git history:
git show 61d5731f:tests/placement/composition/heart.loomora

Usage:
  python tools/gen_heart_fixture.py [--from PATH] [--out PATH] [--dll PATH] [--modified-at TIME]
  --from and --out default to tests/placement/composition/heart.loomora (the file is replaced).
  --dll defaults to the LOOMORA_DLL variable, then build/host-msvc/core/Release/loomora.dll.
Exit status: 0 written, 1 the core refused a step or the input is not a spec 007 archive, 2 usage error.
"""
import argparse
import ctypes
import json
import os
import sys
import zipfile
from ctypes import POINTER, byref, c_char_p, c_int32, c_int64, c_size_t, c_uint8, c_uint32, c_void_p

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
DEFAULT_FIXTURE = os.path.join(ROOT, "tests", "placement", "composition", "heart.loomora")
DEFAULT_DLL = os.path.join(ROOT, "build", "host-msvc", "core", "Release", "loomora.dll")

KIND_LAYOUT = 2                     # LOOMORA_KIND_LAYOUT (loomora_project.h)
KIND_SPOOL = 4                      # LOOMORA_KIND_SPOOL
REPORT_TEXT_CODE, REPORT_TEXT_ENTRY, REPORT_TEXT_MESSAGE = 1, 2, 3
BUFFER_BYTES = 1 << 20              # room for the normalised compute.json and the item lists
REPORT_TEXT_BYTES = 1 << 16

# The anchored rules of the image (spec 014, data-model.md, Anchored rules). The minimum distance, the nail diameter
# and the cap of nails are the values of the spec 007 layout. The seed is fixed, so that the runs repeat.
ANCHORED = {
    "placement": "edge",
    "max_nails": 100000,
    "seed": "6f1c2a9d4b8e3051",
    "min_distance_mm": 5,
    "nail_diameter_mm": 1.2,
    "edge": {"detector": "canny", "low_threshold": 50, "high_threshold": 150},
}
# The members of a spec 007 composition that move to the image adjustments (images.<id>.adjustments).
TONE_NAMES = ("brightness", "contrast", "gamma", "blur", "grayscale", "invert", "invert_mode")
STRING_NAME = "Heart"
# The compute members the Parameters sub-tab stores with a String (the page values). line_count and max_length_m
# come from loomora_jobs_string_defaults instead.
STRING_COMPUTE = {
    "mode": "photo", "algorithm": "greedy", "fill_pattern": "none", "error_threshold_pct": 5, "start_nail": None,
    "resolution": "standard", "engine": "auto", "strategy": "sequential", "seed": 42, "compare_strategies": False,
}


class MigrationError(RuntimeError):
    """The input is not a spec 007 archive, or the core refused a step (the message names the step and the reason)."""


def dll_path():
    return os.environ.get("LOOMORA_DLL", DEFAULT_DLL)


class Core:
    """The functions of loomora.dll the migration calls, with their C signatures."""

    def __init__(self, path):
        if not os.path.isfile(path):
            raise FileNotFoundError("loomora.dll not found: %s (build the host-msvc preset, or set LOOMORA_DLL)" % path)
        self.lib = ctypes.CDLL(path)
        report_ptr = POINTER(c_void_p)
        sig = {
            "loomora_editor_open_path": ([c_char_p, c_void_p, c_void_p, POINTER(c_void_p), report_ptr], c_int32),
            "loomora_editor_close": ([c_void_p], None),
            "loomora_editor_items_json": ([c_void_p, c_int32, POINTER(c_uint8), c_size_t], c_int64),
            "loomora_jobs_string_defaults": ([c_char_p, c_void_p, POINTER(c_uint8), c_size_t], c_int64),
            "loomora_editor_remove_item_report": ([c_void_p, c_int32, c_uint32, c_int32, report_ptr], c_int32),
            "loomora_jobs_validate": ([c_char_p, c_void_p, POINTER(c_uint8), c_size_t, report_ptr], c_int64),
            "loomora_editor_set_compute": ([c_void_p, POINTER(c_uint8), c_size_t], c_int32),
            "loomora_editor_save_path": ([c_void_p, c_char_p, c_char_p, c_uint32, c_void_p, c_void_p, report_ptr],
                                         c_int32),
            "loomora_report_count": ([c_void_p], c_int64),
            "loomora_report_issue": ([c_void_p, c_size_t, POINTER(c_int32), POINTER(c_int32), POINTER(c_uint32)],
                                     c_int32),
            "loomora_report_text": ([c_void_p, c_size_t, c_int32, POINTER(c_uint8), c_size_t], c_int64),
            "loomora_report_free": ([c_void_p], None),
        }
        for name, (args, res) in sig.items():
            fn = getattr(self.lib, name)
            fn.argtypes = args
            fn.restype = res


def report_lines(core, report):
    """The issues of a report, one line each (severity, code, entry, message). The report is freed."""
    lib = core.lib
    lines = []
    if not report.value:
        return lines
    try:
        for index in range(lib.loomora_report_count(report)):
            severity, kind, item = c_int32(), c_int32(), c_uint32()
            lib.loomora_report_issue(report, index, byref(severity), byref(kind), byref(item))
            fields = []
            for field in (REPORT_TEXT_CODE, REPORT_TEXT_ENTRY, REPORT_TEXT_MESSAGE):
                buf = (c_uint8 * REPORT_TEXT_BYTES)()
                size = lib.loomora_report_text(report, index, field, buf, REPORT_TEXT_BYTES)
                if size < 0:
                    raise MigrationError("the core could not give a report text (%d)" % size)
                fields.append(bytes(buf[:size]).decode("utf-8"))
            label = "warning" if severity.value == 1 else "error"
            lines.append("%s %s %s: %s" % (label, fields[0], fields[1], fields[2]))
    finally:
        lib.loomora_report_free(report)
    return lines


class Editor:
    """The archive opened for edit. Every method is one call of the editor, and raises MigrationError when the core
    refuses it, with the report lines of the core."""

    def __init__(self, core, path):
        self.core = core
        self.lib = core.lib
        self.handle = c_void_p()
        report = c_void_p()
        code = self.lib.loomora_editor_open_path(path.encode("utf-8"), None, None, byref(self.handle), byref(report))
        self._check("open %s" % path, code, report)

    def close(self):
        self.lib.loomora_editor_close(self.handle)

    def _check(self, step, code, report):
        lines = report_lines(self.core, report)
        if code != 0:
            raise MigrationError("%s refused (%d): %s" % (step, code, " / ".join(lines) or "no report"))
        for line in lines:
            print(line, file=sys.stderr)

    def items(self, kind):
        size = self.lib.loomora_editor_items_json(self.handle, kind, None, 0)
        if size < 0:
            raise MigrationError("list of kind %d refused (%d)" % (kind, size))
        buf = (c_uint8 * size)()
        if self.lib.loomora_editor_items_json(self.handle, kind, buf, size) != size:
            raise MigrationError("list of kind %d changed while it was read" % kind)
        return json.loads(bytes(buf).decode("utf-8"))

    def string_defaults(self, string):
        """The default line count and length of a String (loomora_jobs_string_defaults), from its frame and spools."""
        buf = (c_uint8 * BUFFER_BYTES)()
        size = self.lib.loomora_jobs_string_defaults(json.dumps(string).encode("utf-8"), self.handle, buf,
                                                     BUFFER_BYTES)
        if size < 0:
            raise MigrationError("the default lengths of the String refused (%d)" % size)
        return json.loads(bytes(buf[:size]).decode("utf-8"))

    def remove(self, kind, item_id):
        report = c_void_p()
        code = self.lib.loomora_editor_remove_item_report(self.handle, kind, item_id, 0, byref(report))
        self._check("remove kind %d id %d" % (kind, item_id), code, report)

    def normalise(self, compute_text):
        buf = (c_uint8 * BUFFER_BYTES)()
        report = c_void_p()
        size = self.lib.loomora_jobs_validate(compute_text.encode("utf-8"), self.handle, buf, BUFFER_BYTES,
                                              byref(report))
        lines = report_lines(self.core, report)
        if size < 0:
            raise MigrationError("compute.json refused (%d): %s" % (size, " / ".join(lines) or "no report"))
        for line in lines:
            print(line, file=sys.stderr)
        return bytes(buf[:size])

    def set_compute(self, data):
        raw = (c_uint8 * len(data)).from_buffer_copy(data)
        code = self.lib.loomora_editor_set_compute(self.handle, raw, len(data))
        if code != 0:
            raise MigrationError("set compute.json refused (%d)" % code)

    def save(self, path, modified_at):
        report = c_void_p()
        code = self.lib.loomora_editor_save_path(self.handle, path.encode("utf-8"), modified_at.encode("utf-8"), 0,
                                                 None, None, byref(report))
        self._check("save %s" % path, code, report)


def read_compute(path):
    """The compute.json of the archive at `path`, as a dict."""
    try:
        with zipfile.ZipFile(path) as archive:
            return json.loads(archive.read("compute.json").decode("utf-8"))
    except (OSError, KeyError, ValueError, zipfile.BadZipFile) as error:
        raise MigrationError("cannot read compute.json of %s: %s" % (path, error))


def composition_of(compute):
    """The one composition of a spec 007 archive, as (key, composition)."""
    compositions = compute.get("compositions") or {}
    if len(compositions) != 1:
        raise MigrationError("expected one composition, found %d: the archive is not in the spec 007 format"
                             % len(compositions))
    return next(iter(compositions.items()))


def spec014_compute(compute, spool_ids, lengths):
    """The spec 014 compute.json of the spec 007 `compute`: its composition becomes the first String. `lengths` holds
    the default max_length_m and line_count of that String (Editor.string_defaults)."""
    if lengths["max_length_m"] is None or lengths["line_count"] is None:
        raise MigrationError("no default length or line count for the String: its spool or its support has no size")
    _, composition = composition_of(compute)
    image_key = str(composition["image"])
    image = compute["images"][image_key]
    geometry = composition["geometry"]
    adjustments = dict(image["adjustments"])
    adjustments.update({name: composition["adjustments"][name] for name in TONE_NAMES})
    return {
        "version": 1,
        "network": compute["network"],
        "images": {
            image_key: {
                "adjustments": adjustments,
                "geometry": {name: geometry[name] for name in ("rotation", "flip_horizontal", "flip_vertical")},
                "anchored": ANCHORED,
            },
        },
        "next_string_id": 2,
        "strings": {
            "1": {
                "name": STRING_NAME,
                "frame": composition["frame"],
                "image": composition["image"],
                "placement": {name: geometry[name] for name in ("zoom", "pan", "crop")},
                "spools": spool_ids,
                "compute": dict(STRING_COMPUTE, line_count=lengths["line_count"],
                                max_length_m=lengths["max_length_m"]),
            },
        },
    }


def migrate(source, out, modified_at, dll):
    """Writes the spec 014 archive `out` from the spec 007 archive `source`."""
    compute = read_compute(source)
    composition_of(compute)
    editor = Editor(Core(dll), source)
    try:
        spool_ids = [spool["id"] for spool in editor.items(KIND_SPOOL)[:1]]
        # A String with anchored nails is refused on a support that has a layout (spec 014, data-model.md, Nail
        # source), so every layout goes.
        for layout in editor.items(KIND_LAYOUT):
            editor.remove(KIND_LAYOUT, layout["id"])
            print("removed layout %d of support %d" % (layout["id"], layout["frame"]))
        _, composition = composition_of(compute)
        lengths = editor.string_defaults({"frame": composition["frame"], "spools": spool_ids})
        text = json.dumps(spec014_compute(compute, spool_ids, lengths), indent=2, sort_keys=True)
        normalised = editor.normalise(text)
        editor.set_compute(normalised)
        editor.save(out, modified_at)
    finally:
        editor.close()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--from", dest="source", default=DEFAULT_FIXTURE, help="the spec 007 archive to read")
    parser.add_argument("--out", default=DEFAULT_FIXTURE, help="the spec 014 archive to write")
    parser.add_argument("--dll", default=dll_path())
    parser.add_argument("--modified-at", default="2026-12-23T12:00:00Z", help="modified_at of the save, UTC")
    args = parser.parse_args(argv)
    try:
        migrate(args.source, args.out, args.modified_at, args.dll)
    except (MigrationError, OSError) as error:
        print("error: %s" % error, file=sys.stderr)
        return 1
    print("wrote %s" % args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
