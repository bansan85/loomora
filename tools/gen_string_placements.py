#!/usr/bin/env python
"""Nails of the first String of a project, for every placement and count of the matrix (spec 005, spec 008, spec 014).

Reads a project (.loomora) and its first String, whose nails are anchored: the rules come from the anchored set the
String names (anchored.<set>, ADR 0048, data-model.md). The nails of each case come from the path job of the String
(spec 014, research R1). For each case the harness saves a copy of the project whose set holds the case, since
the job reads its fill from the project and not from its request. It creates the job on {"string": <id>} with the target
of the image, advances it to the end, and reads the placed nails in the result (loomora_path_job_result_json). The calls
are those of the core (loomora.dll, C API), the calls the Windows UI makes. The script writes:

  tests/placement/composition/<case>.csv   the nails, as loomora_nails_export writes them (committed)
  tests/placement/composition/cases.json   the cases: parameters, report of each run (committed)
  build/string-placements/<case>-nails.png     the nails over the image (not committed)
  build/string-placements/<case>-contours.png  the contours of the shape (not committed)

The job numbers its nails from 0 (the id of nails.json is any u32, data-model.md). The matrix numbers them from 1, as the
placement of the core did, so each id gets 1 added. The report holds the count of each kind of nail and the count
requested. The job's result has no reason of a short run, so the report has none.

The request and the target are built the way the UI builds them:
  - the target: ImageEditPipeline.BuildTargetAsync, the flip and the crop of the String (loomora_image_crop_rotate),
    without the adjustments. The job applies them itself (research D2).
  - the count: max_nails of the case, in the rules of the image.
The matrix holds the placements that the image type allows (data-model.md, ADR 0044 point 4): edge on both types,
density on a photograph, and mesh on solid shapes. An anchored mesh follows the contours. Motif is not in the matrix:
its run reports no placed count.

Usage:
  python tools/gen_string_placements.py [PROJECT] [--dll PATH] [--csv-dir DIR] [--render-dir DIR] [--no-renders]
  PROJECT defaults to tests/placement/composition/heart.loomora, the committed copy that the test reads.
Exit status: 0 done, 1 the core refused a case (listed under "refused" in cases.json, the other cases are written),
2 usage error.
"""
import argparse
import copy
import ctypes
import io
import json
import os
import shutil
import sys
import tempfile
import time
import zipfile
from collections import Counter, namedtuple
from ctypes import (POINTER, Structure, byref, c_char_p, c_double, c_float, c_int32, c_int64, c_size_t, c_uint8,
                    c_uint32, c_uint64, c_void_p)

from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
FIXTURE_DIR = os.path.join(ROOT, "tests", "placement", "composition")
DEFAULT_PROJECT = os.path.join(FIXTURE_DIR, "heart.loomora")
DEFAULT_RENDER_DIR = os.path.join(ROOT, "build", "string-placements")
DEFAULT_DLL = os.path.join(ROOT, "build", "host-msvc", "core", "Release", "loomora.dll")

# The values of the C API used here (core/include/*.h).
EXPORT_CSV = 1                  # LOOMORA_NAILS_EXPORT_CSV (nails_io::kExportCsv)
PATH_PHASE_FINISHED = 2         # loomora_path_progress.phase: 2 finished (loomora_path.h)
IMAGE_FLIP_H, IMAGE_FLIP_V = 1, 2
ADJ_GRAYSCALE, ADJ_THRESHOLD, ADJ_INVERT = 1, 2, 4
IMAGE_MAX_SIDE = 4096           # the renders take an image up to this side (ImageEditPipeline.PlacementMaxSide)
COORD_LIMIT = 1_000_000_000     # ImageEditPipeline.ToInt clamps its rounding to this bound
ADVANCE_LINES = 100000          # lines per loomora_path_job_advance call (as the anchored core test)
MAX_ADVANCES = 100000           # bound of the advance loop of one job
AVAILABLE_BYTES = 1 << 30       # memory offered to a job (as the anchored core test)
RESULT_NAME = "Placement harness"
CREATED_AT = "2026-12-23T00:00:00Z"   # created_at of the result
MODIFIED_AT = "2026-12-23T00:00:00Z"  # modified_at of the saved copies of the project
MESSAGE_CAP = 512
# loomora_nail.kind of each kind name of nails.json (placement::NailKind).
NAIL_KIND = {"boundary": 1, "exclusion_boundary": 2, "interior": 3}

# The matrix: the settings of each placement. The counts are 50 and the max_nails of the image.
EDGE_SETTINGS = (("canny", 50, 150), ("canny", 100, 200), ("sobel", 50, 150))
DENSITY = {"method": "blue_noise", "percent": 20}
MESH_METHODS = (("adaptive_grid", "grid"), ("delaunay_triangulation", "delaunay"))
MESH_SPACINGS = (5, 10)

Nail = namedtuple("Nail", "id kind x y diameter")
Result = namedtuple("Result", "csv nails report")


class LoomoraNail(Structure):
    """loomora_nail, 88 bytes (loomora_project.h)."""
    _fields_ = [("id", c_uint32), ("kind", c_uint32), ("flags", c_uint32), ("side", c_uint32),
                ("x", c_double), ("y", c_double), ("z", c_double), ("diameter", c_double), ("length", c_double),
                ("axis", c_float * 3), ("face_u", c_float), ("face_v", c_float), ("face_triangle", c_uint32),
                ("reserved0", c_uint32), ("reserved1", c_uint32)]


class PathProgress(Structure):
    """loomora_path_progress, 48 bytes (loomora_path.h)."""
    _fields_ = [("phase", c_uint32), ("stop_reason", c_uint32), ("lines", c_uint64), ("length_mm", c_double),
                ("error_percent", c_double), ("level", c_uint32), ("canvas_w", c_uint32), ("canvas_h", c_uint32),
                ("reserved", c_uint32)]


def dll_path():
    return os.environ.get("LOOMORA_DLL", DEFAULT_DLL)


def to_int(value):
    """ImageEditPipeline.ToInt: round half to even, clamped."""
    return int(max(-COORD_LIMIT, min(COORD_LIMIT, round(value))))


class Core:
    """The functions of loomora.dll the matrix calls, with their C signatures."""

    def __init__(self, path):
        if not os.path.isfile(path):
            raise FileNotFoundError("loomora.dll not found: %s (build the host-msvc preset, or set LOOMORA_DLL)" % path)
        if ctypes.sizeof(LoomoraNail) != 88:
            raise RuntimeError("loomora_nail must be 88 bytes")
        if ctypes.sizeof(PathProgress) != 48:
            raise RuntimeError("loomora_path_progress must be 48 bytes")
        lib = ctypes.CDLL(path)
        self.lib = lib
        sig = {
            "loomora_project_open_path": ([c_char_p, c_void_p, c_void_p, POINTER(c_void_p), POINTER(c_void_p)], c_int32),
            "loomora_project_close": ([c_void_p], None),
            "loomora_editor_open_path": ([c_char_p, c_void_p, c_void_p, POINTER(c_void_p), POINTER(c_void_p)], c_int32),
            "loomora_editor_close": ([c_void_p], None),
            "loomora_editor_set_compute": ([c_void_p, POINTER(c_uint8), c_size_t], c_int32),
            "loomora_editor_save_path": ([c_void_p, c_char_p, c_char_p, c_uint32, c_void_p, c_void_p,
                                          POINTER(c_void_p)], c_int32),
            "loomora_jobs_validate": ([c_char_p, c_void_p, c_void_p, c_size_t, POINTER(c_void_p)], c_int64),
            "loomora_report_free": ([c_void_p], None),
            "loomora_image_crop_rotate": ([POINTER(c_uint8), c_int32, c_int32, c_uint32, c_double, c_int32, c_int32,
                                           c_int32, c_int32, POINTER(c_int32), POINTER(c_int32), POINTER(c_uint8),
                                           c_size_t], c_int64),
            "loomora_image_adjust": ([POINTER(c_uint8), c_int32, c_int32, c_double, c_double, c_double, c_double,
                                      c_int32, c_uint32, POINTER(c_uint8), c_size_t, POINTER(c_uint8), c_size_t],
                                     c_int64),
            "loomora_path_job_create": ([c_void_p, c_char_p, POINTER(c_uint8), c_uint32, c_uint32, c_uint64,
                                         POINTER(c_void_p)], c_int32),
            "loomora_path_job_advance": ([c_void_p, c_uint32, c_void_p, c_void_p], c_int32),
            "loomora_path_job_progress": ([c_void_p, POINTER(PathProgress)], c_int32),
            "loomora_path_job_nail_count": ([c_void_p], c_int64),
            "loomora_path_job_result_json": ([c_void_p, c_char_p, c_char_p, c_void_p, c_size_t, c_void_p, c_size_t],
                                             c_int64),
            "loomora_path_job_free": ([c_void_p], None),
            "loomora_nails_export": ([c_int32, POINTER(LoomoraNail), c_void_p, c_size_t, c_double, c_char_p,
                                      c_size_t], c_int64),
        }
        for name, (args, res) in sig.items():
            fn = getattr(lib, name)
            fn.argtypes = args
            fn.restype = res

    def free_report(self, report):
        if report.value:
            self.lib.loomora_report_free(report)

    def sized(self, fn, *args):
        """A variable-size call: the length first (no buffer), then the bytes."""
        length = fn(*args, None, 0)
        if length < 0:
            raise RuntimeError("%s returned %d" % (fn.__name__, length))
        buf = ctypes.create_string_buffer(max(length, 1))
        written = fn(*args, buf, length)
        if written != length:
            raise RuntimeError("%s wrote %d of %d bytes" % (fn.__name__, written, length))
        return buf.raw[:length]

    def crop_rotate(self, rgba, width, height, flags, rotation, x, y, w, h):
        out_w, out_h = c_int32(), c_int32()
        src = (c_uint8 * len(rgba)).from_buffer_copy(rgba)
        length = self.lib.loomora_image_crop_rotate(src, width, height, flags, rotation, x, y, w, h,
                                                    byref(out_w), byref(out_h), None, 0)
        if length < 0:
            raise RuntimeError("loomora_image_crop_rotate returned %d" % length)
        out = (c_uint8 * length)()
        if self.lib.loomora_image_crop_rotate(src, width, height, flags, rotation, x, y, w, h,
                                              byref(out_w), byref(out_h), out, length) != length:
            raise RuntimeError("loomora_image_crop_rotate: short write")
        return bytes(out), out_w.value, out_h.value

    def adjust(self, rgba, width, height, brightness, contrast, gamma, blur, threshold, flags):
        src = (c_uint8 * len(rgba)).from_buffer_copy(rgba)
        out = (c_uint8 * len(rgba))()
        written = self.lib.loomora_image_adjust(src, width, height, brightness, contrast, gamma, blur, threshold,
                                                flags, out, len(rgba), None, 0)
        if written != len(rgba):
            raise RuntimeError("loomora_image_adjust returned %d" % written)
        return bytes(out)

    def open_editor(self, path):
        editor, report = c_void_p(), c_void_p()
        code = self.lib.loomora_editor_open_path(path.encode("utf-8"), None, None, byref(editor), byref(report))
        self.free_report(report)
        if code != 0 or not editor.value:
            raise RuntimeError("loomora_editor_open_path refused %s (%d)" % (path, code))
        return editor

    def validate(self, text, editor):
        """loomora_jobs_validate: the normalised compute.json text, or a RuntimeError when the core refuses it."""
        report = c_void_p()
        size = self.lib.loomora_jobs_validate(text, editor, None, 0, byref(report))
        self.free_report(report)
        if size < 0:
            raise RuntimeError("loomora_jobs_validate refused the compute parameters of a case (%d)" % size)
        out = (c_uint8 * size)()
        report = c_void_p()
        written = self.lib.loomora_jobs_validate(text, editor, out, size, byref(report))
        self.free_report(report)
        if written != size:
            raise RuntimeError("loomora_jobs_validate wrote %d of %d bytes" % (written, size))
        return out


def read_entries(project_path):
    with zipfile.ZipFile(project_path) as archive:
        return {name: archive.read(name) for name in archive.namelist()}


def json_of(entries, name):
    return json.loads(entries[name].decode("utf-8"))


def build_target(core, rgba, width, height, geometry, crop):
    """ImageEditPipeline.BuildTargetAsync: flip, then crop. `geometry` is images.<id>.geometry and `crop` the crop of
    the String placement. The adjustments are not applied here: the path job applies them (research D2). Returns the
    target, its size, and the place of the image in it (left, top, width, height, in pixels)."""
    if geometry["rotation"] != 0:
        raise NotImplementedError("only an image with no rotation is handled")
    flags = (IMAGE_FLIP_H if geometry["flip_horizontal"] else 0) | (IMAGE_FLIP_V if geometry["flip_vertical"] else 0)
    # The frame is taken as it is stored: it may reach beyond the image, and the uncovered part is transparent in
    # the target (spec 007, data-model geometry.crop; loomora_image_crop_rotate). ImageEditPipeline.BuildTargetAsync
    # clamps the frame to the image, which drops that part: this script does not follow it.
    x = to_int(crop["left"] * width)
    y = to_int(crop["top"] * height)
    w = max(1, to_int(crop["width"] * width))
    h = max(1, to_int(crop["height"] * height))
    cropped, cw, ch = core.crop_rotate(rgba, width, height, flags, 0, x, y, w, h)
    return cropped, cw, ch, (-x, -y, width, height)


def adjusted_target(core, target, width, height, adjustments):
    """The target after the image adjustments of images.<id>.adjustments (the renders read it)."""
    adjust = (ADJ_GRAYSCALE if adjustments["grayscale"] else 0) | (ADJ_INVERT if adjustments["invert"] else 0)
    threshold = adjustments.get("threshold")
    if threshold is not None:
        adjust |= ADJ_THRESHOLD
    return core.adjust(target, width, height, adjustments["brightness"], adjustments["contrast"],
                       adjustments["gamma"], adjustments["blur"], 128 if threshold is None else threshold, adjust)


def luminance_of(core, target, width, height):
    """The grey of the target, white where it is transparent: the luminance the placement reads."""
    if max(width, height) > IMAGE_MAX_SIDE:
        raise NotImplementedError("an image over %d px is scaled down by the UI first" % IMAGE_MAX_SIDE)
    luma = core.adjust(target, width, height, 0, 0, 1, 0, 0, ADJ_GRAYSCALE)
    gray = bytes(255 if luma[4 * i + 3] == 0 else luma[4 * i] for i in range(width * height))
    if all(luma[4 * i + 3] == 0 for i in range(width * height)):
        raise RuntimeError("the image has no opaque pixel: the UI refuses the placements that read it")
    return gray


class Session:
    """The first String of a project with anchored nails: its image on the support, the anchored set it names,
    and the editor that saves a copy of the project for each case. Removes its copies on close."""

    def __init__(self, core, project_path):
        self.core = core
        self.entries = read_entries(project_path)
        self.compute_doc = json_of(self.entries, "compute.json")
        self.string_id = min(int(key) for key in self.compute_doc["strings"])
        string = self.compute_doc["strings"][str(self.string_id)]
        self.frame_id, self.image_id = string["frame"], string["image"]
        self.layout_id = string.get("layout")
        self.anchored_id = string.get("anchored")
        if self.anchored_id is None:
            raise NotImplementedError("the first String is not anchored: it names no anchored set")
        self.anchored = self.compute_doc["anchored"][str(self.anchored_id)]
        image = self.compute_doc["images"][str(self.image_id)]
        self.image_type = image["adjustments"]["type"]
        self.max_nails = self.anchored["max_nails"]
        self.zoom_percent = float(string["placement"]["zoom"])

        frame = json_of(self.entries, "frames/%d/frame.json" % self.frame_id)
        if frame["exclusions"]:
            raise NotImplementedError("a frame with exclusion polygons is not handled")
        self.frame_w = frame["dimensions"]["width_mm"]
        self.frame_h = frame["dimensions"]["height_mm"]
        self.outline = [(float(x), float(y)) for x, y in frame["outline"]["polyline"]]

        image_doc = json_of(self.entries, "images/%d/image.json" % self.image_id)
        source = Image.open(io.BytesIO(self.entries[image_doc["source"]["entry"]])).convert("RGBA")
        width, height = source.size
        target, tw, th, box = build_target(core, source.tobytes(), width, height, image["geometry"],
                                           string["placement"]["crop"])
        self.target, self.target_size = target, (tw, th)
        self.gray = luminance_of(core, adjusted_target(core, target, tw, th, image["adjustments"]), tw, th)
        self.image_size = (tw, th)
        self.image_extent_mm, self.image_centre_mm = self._image_box(box, tw, th)
        self.editor = core.open_editor(project_path)
        self.work_dir = tempfile.mkdtemp(prefix="string-placements-")

    def _image_box(self, box, width, height):
        """The image on the support, in millimetres: its size and the position of its centre (box is its place
        in the target, in pixels: left, top, width, height)."""
        left, top, image_w, image_h = box
        scale_x, scale_y = self.frame_w / width, self.frame_h / height
        extent = (image_w * scale_x, image_h * scale_y)
        centre = ((left + image_w / 2 - width / 2) * scale_x, (height / 2 - (top + image_h / 2)) * scale_y)
        return extent, centre

    def close(self):
        self.core.lib.loomora_editor_close(self.editor)
        shutil.rmtree(self.work_dir)

    def write_project(self, path, variant):
        """Saves a copy of the project whose anchored set holds the case: its placement, its parameters and its count
        as max_nails. The path job reads the fill from the project (spec 014, data-model.md, Anchored rules)."""
        compute = copy.deepcopy(self.compute_doc)
        rules = compute["anchored"][str(self.anchored_id)]
        for fill in ("edge", "density", "mesh", "motif"):
            rules.pop(fill, None)
        rules["placement"] = variant["placement"]
        rules["max_nails"] = variant["count"]
        if variant["placement"] == "edge":
            rules["edge"] = dict(variant["edge"])
        elif variant["placement"] == "density":
            rules["density"] = dict(variant["density"])
        elif variant["placement"] == "mesh":
            rules["mesh"] = dict(variant["mesh"])
        text = self.core.validate(json.dumps(compute, sort_keys=True).encode("utf-8"), self.editor)
        lib = self.core.lib
        if lib.loomora_editor_set_compute(self.editor, text, len(text)) != 0:
            raise RuntimeError("loomora_editor_set_compute refused the compute parameters of a case")
        report = c_void_p()
        code = lib.loomora_editor_save_path(self.editor, path.encode("utf-8"), MODIFIED_AT.encode("utf-8"), 0,
                                            None, None, byref(report))
        self.core.free_report(report)
        if code != 0:
            raise RuntimeError("loomora_editor_save_path refused the copy of a case (%d)" % code)

    def create_job(self, name, project):
        """loomora_path_job_create on the String, with the target of the image (flip and crop)."""
        target = (c_uint8 * len(self.target)).from_buffer_copy(self.target)
        width, height = self.target_size
        job = c_void_p()
        request = json.dumps({"string": self.string_id}).encode("utf-8")
        code = self.core.lib.loomora_path_job_create(project, request, target, width, height, AVAILABLE_BYTES,
                                                     byref(job))
        if code != 0 or not job.value:
            raise RuntimeError("%s: loomora_path_job_create refused the String (%d)" % (name, code))
        return job

    def run_job(self, name, job):
        """Advances the job to its end. A refusal of the run is raised with the core's code."""
        lib = self.core.lib
        progress = PathProgress()
        for _ in range(MAX_ADVANCES):
            code = lib.loomora_path_job_advance(job, ADVANCE_LINES, None, None)
            if code != 0:
                raise RuntimeError("%s: the path job refused (%d): %s" % (name, code, self.refusal_of(job)))
            if lib.loomora_path_job_progress(job, byref(progress)) != 0:
                raise RuntimeError("%s: loomora_path_job_progress failed" % name)
            if progress.phase >= PATH_PHASE_FINISHED:
                break
        else:
            raise RuntimeError("%s: the path job did not finish in %d advances" % (name, MAX_ADVANCES))
        if progress.phase != PATH_PHASE_FINISHED:
            raise RuntimeError("%s: the path job stopped in phase %d" % (name, progress.phase))

    def refusal_of(self, job):
        """The message of a job without a result (loomora_path_job_result_json), or an empty text."""
        msg = ctypes.create_string_buffer(MESSAGE_CAP)
        self.core.lib.loomora_path_job_result_json(job, RESULT_NAME.encode("utf-8"), CREATED_AT.encode("utf-8"),
                                                   None, 0, msg, MESSAGE_CAP)
        return msg.value.decode("utf-8")

    def result_text(self, name, job):
        """The result object of the job, as text. A job with no result is raised with the core's message."""
        lib = self.core.lib
        fn = lib.loomora_path_job_result_json
        size = fn(job, RESULT_NAME.encode("utf-8"), CREATED_AT.encode("utf-8"), None, 0, None, 0)
        if size < 0:
            raise RuntimeError("%s: no result (%d): %s" % (name, size, self.refusal_of(job)))
        buf = ctypes.create_string_buffer(size + 1)
        if fn(job, RESULT_NAME.encode("utf-8"), CREATED_AT.encode("utf-8"), buf, size + 1, None, 0) != size:
            raise RuntimeError("%s: loomora_path_job_result_json wrote another length" % name)
        return buf.raw[:size].decode("utf-8")

    def job_nails(self, name, job):
        """The nails of the job's result, numbered as the matrix (id + 1), and the kinds of nails placed."""
        placed = json.loads(self.result_text(name, job))["nails"]
        count = self.core.lib.loomora_path_job_nail_count(job)
        if count != len(placed):
            raise RuntimeError("%s: the job counts %d nails, its result holds %d" % (name, count, len(placed)))
        nails = []
        for item in placed:
            if item["kind"] not in NAIL_KIND:
                raise RuntimeError("%s: unknown nail kind %r" % (name, item["kind"]))
            nails.append(Nail(item["id"] + 1, NAIL_KIND[item["kind"]], item["x"], item["y"], item["diameter"]))
        return nails, Counter(item["kind"] for item in placed)

    def csv_of(self, nails):
        """The nails as loomora_nails_export writes them."""
        lib = self.core.lib
        records = (LoomoraNail * len(nails))()
        for i, nail in enumerate(nails):
            records[i].id = nail.id
            records[i].kind = nail.kind
            records[i].x = nail.x
            records[i].y = nail.y
            records[i].diameter = nail.diameter
        count = len(nails)
        return self.core.sized(lambda *a: lib.loomora_nails_export(EXPORT_CSV, records, None, count, 0.0, *a))

    def compute(self, name, variant):
        """Runs one case: the copy of the project with the case's rules, its path job, and the nails of the result."""
        lib = self.core.lib
        path = os.path.join(self.work_dir, name + ".loomora")
        self.write_project(path, variant)
        project, report = c_void_p(), c_void_p()
        code = lib.loomora_project_open_path(path.encode("utf-8"), None, None, byref(project), byref(report))
        self.core.free_report(report)
        if code != 0 or not project.value:
            raise RuntimeError("%s: the copy of the project is refused (%d)" % (name, code))
        try:
            job = self.create_job(name, project)
            try:
                self.run_job(name, job)
                nails, kinds = self.job_nails(name, job)
            finally:
                lib.loomora_path_job_free(job)
        finally:
            lib.loomora_project_close(project)
        report = {"kinds": dict(sorted(kinds.items())), "placed": len(nails), "requested": variant["count"]}
        return Result(self.csv_of(nails), nails, report)

    def render(self, name, result, render_dir):
        """Two PNG files per case: the nails over the image, and the contours. Not committed."""
        os.makedirs(render_dir, exist_ok=True)
        scale = 4  # pixels per millimetre: the frame of 200 mm is 800 px

        def to_px(point):
            return ((point[0] + self.frame_w / 2) * scale, (self.frame_h / 2 - point[1]) * scale)

        size = (int(self.frame_w * scale), int(self.frame_h * scale))
        outline_px = [to_px(p) for p in self.outline]
        tw, th = self.image_size
        image = Image.frombytes("L", (tw, th), self.gray)

        # The image on the support: its square (magenta). Outside it is the uncovered part of the frame, which gives
        # no nail (spec 007, data-model geometry.crop); a nail there is drawn orange.
        cx, cy = self.image_centre_mm
        half_w, half_h = self.image_extent_mm[0] / 2, self.image_extent_mm[1] / 2
        image_px = [to_px((cx - half_w, cy + half_h)), to_px((cx + half_w, cy - half_h))]

        def uncovered(n):
            return abs(n.x - cx) > half_w + 0.01 or abs(n.y - cy) > half_h + 0.01

        nails = image.resize(size, Image.Resampling.BILINEAR).convert("RGB")
        draw = ImageDraw.Draw(nails)
        draw.polygon(outline_px, outline=(0, 0, 255))
        draw.rectangle(image_px, outline=(255, 0, 255), width=2)
        # A nail is a 4 px dot (1.2 mm at this scale); a nail outside the image is orange.
        outside = 0
        for n in result.nails:
            x, y = to_px((n.x, n.y))
            is_outside = uncovered(n)
            outside += is_outside
            colour = (255, 140, 0) if is_outside else (255, 0, 0)
            draw.ellipse([x - 2, y - 2, x + 2, y + 2], fill=colour)
        draw.text((6, 6), "magenta: the image; orange: %d nails outside it" % outside, fill=(0, 0, 0))
        nails.save(os.path.join(render_dir, name + "-nails.png"))

        # The shape is the region that is not the colour of the image corner (spec 008 FR-002b); its contour is
        # the ring of background pixels next to it. Drawn from the image itself, not from the core.
        bg = image.getpixel((0, 0))
        shape = image.point(lambda v: 255 if abs(v - bg) > 127 else 0)
        ring = ImageChops.subtract(shape.filter(ImageFilter.MaxFilter(3)), shape)
        contours = Image.new("RGB", size, (255, 255, 255))
        whole = (0, 0) + size
        contours.paste((225, 225, 225), whole, mask=shape.resize(size, Image.Resampling.NEAREST))
        contours.paste((0, 0, 0), whole, mask=ring.resize(size, Image.Resampling.NEAREST))
        draw = ImageDraw.Draw(contours)
        draw.polygon(outline_px, outline=(0, 0, 255))
        draw.rectangle(image_px, outline=(255, 0, 255), width=2)
        contours.save(os.path.join(render_dir, name + "-contours.png"))


def build_variants(image_type, max_nails):
    """The matrix: (name, variant). The placements are those that an anchored image of `image_type` allows, and the
    counts are 50 and `max_nails`."""
    cases = []
    for count_label, count in (("n50", 50), ("nmax", max_nails)):
        for detector, low, high in EDGE_SETTINGS:
            cases.append(("edge-%s-%d-%d-%s" % (detector, low, high, count_label),
                          {"placement": "edge", "count": count,
                           "edge": {"detector": detector, "low_threshold": low, "high_threshold": high}}))
        if image_type == "photograph":
            cases.append(("density-blue-noise-20-%s" % count_label,
                          {"placement": "density", "count": count, "density": DENSITY}))
        else:
            for method, label in MESH_METHODS:
                for spacing in MESH_SPACINGS:
                    cases.append(("mesh-%s-%dmm-%s" % (label, spacing, count_label),
                                  {"placement": "mesh", "count": count,
                                   "mesh": {"method": method, "grid_spacing_mm": spacing}}))
    return cases


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("project", nargs="?", default=DEFAULT_PROJECT)
    parser.add_argument("--dll", default=dll_path())
    parser.add_argument("--csv-dir", default=FIXTURE_DIR)
    parser.add_argument("--render-dir", default=DEFAULT_RENDER_DIR)
    parser.add_argument("--no-renders", action="store_true")
    args = parser.parse_args(argv)

    cases = []
    refused = {}
    session = None
    try:
        session = Session(Core(args.dll), args.project)
        os.makedirs(args.csv_dir, exist_ok=True)
        for name, variant in build_variants(session.image_type, session.max_nails):
            started = time.perf_counter()
            try:
                result = session.compute(name, variant)
            except RuntimeError as error:
                # A refused case gets no CSV. Its message is kept in the manifest, and the other cases still run.
                refused[name] = str(error)
                print("%-34s refused: %s" % (name, error))
                continue
            elapsed = time.perf_counter() - started
            csv_name = name + ".csv"
            with open(os.path.join(args.csv_dir, csv_name), "wb") as handle:
                handle.write(result.csv)
            if not args.no_renders:
                session.render(name, result, args.render_dir)
            cases.append({"name": name, "csv": csv_name, "params": variant, "report": result.report})
            print("%-34s placed %5d  %7.2f s  %s" % (name, result.report["placed"], elapsed,
                                                     json.dumps(result.report["kinds"], sort_keys=True)))
    except (RuntimeError, OSError, NotImplementedError) as error:
        print("error: %s" % error, file=sys.stderr)
        return 1
    finally:
        if session is not None:
            session.close()

    manifest = {
        "project": os.path.basename(args.project),
        "string": session.string_id,
        "not_generated": {"motif": "its run reports no placed count (the motif method of loomora_placement_run)"},
        "refused": refused,
        "cases": cases,
    }
    with open(os.path.join(args.csv_dir, "cases.json"), "w", encoding="utf-8", newline="\n") as handle:
        json.dump(manifest, handle, indent=2, sort_keys=True)
        handle.write("\n")
    return 1 if refused else 0


if __name__ == "__main__":
    sys.exit(main())
