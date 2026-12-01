#!/usr/bin/env python
"""Nails of a composition, for every placement and parameter of the matrix (spec 005, spec 008).

Reads a project (.loomora) and its first composition, runs each case of the matrix through the core (loomora.dll,
C API: loomora_placement_run, the same call the Windows UI makes), and writes:

  tests/placement/composition/<case>.csv   the nails, as loomora_nails_export writes them (committed)
  tests/placement/composition/cases.json   the cases: parameters, report of each run (committed)
  build/composition-placements/<case>-nails.png     the nails over the picture (not committed)
  build/composition-placements/<case>-contours.png  the contours of the shape and the layout zone (not committed)

The request is built the way the UI builds it, so that the results are the ones the application gives:
  - the picture: ImageEditPipeline.LuminanceAsync and BuildTargetAsync (crop, rotation, adjustments, then the
    luminance), through loomora_image_crop_rotate and loomora_image_adjust;
  - the outline: the support outline; for the outline placement, the zone of the layout (ComputeNailsPage.RequestOf);
  - the parameters: JobsEntry.PlacementJson and PlacementBackend.WithOffset, plus picture_type when a picture is read.
Density is not in the matrix: it is greyed for solid shapes (ComputeNailsPage.GreyReason, photograph only).

Only what the matrix needs is written: a composition rotated, flipped, with a fit or an exclusion polygon raises
NotImplementedError rather than giving a result that the UI would not give.

Usage:
  python tools/gen_composition_placements.py [PROJECT] [--dll PATH] [--csv-dir DIR] [--render-dir DIR] [--no-renders]
  PROJECT defaults to tests/placement/composition/heart.loomora; the committed copy is the input of the test.
Exit status: 0 done, 1 the core refused a case, 2 usage error.
"""
import argparse
import ctypes
import io
import json
import math
import os
import sys
import zipfile
from collections import namedtuple
from ctypes import (POINTER, Structure, byref, c_char_p, c_double, c_float, c_int32, c_int64, c_size_t, c_uint8,
                    c_uint32, c_void_p)

from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
FIXTURE_DIR = os.path.join(ROOT, "tests", "placement", "composition")
DEFAULT_PROJECT = os.path.join(FIXTURE_DIR, "heart.loomora")
DEFAULT_RENDER_DIR = os.path.join(ROOT, "build", "composition-placements")
DEFAULT_DLL = os.path.join(ROOT, "build", "host-msvc", "core", "Release", "loomora.dll")

# The values of the C API used here (core/include/*.h).
EXPORT_CSV = 1                    # LOOMORA_NAILS_EXPORT_CSV (nails_io::kExportCsv)
IMAGE_FLIP_H, IMAGE_FLIP_V, IMAGE_MASK_CIRCLE = 1, 2, 4
ADJ_GRAYSCALE, ADJ_THRESHOLD, ADJ_INVERT = 1, 2, 4
PICTURE_MAX_SIDE = 4096           # the placement takes a picture up to this side (ImageEditPipeline.PlacementMaxSide)
COORD_LIMIT = 1_000_000_000       # ImageEditPipeline.ToInt clamps its rounding to this bound

# The matrix. Seeds: the 16 hexadecimal digits of compute_nails.seed. Counts: 50, and the layout's maximum (the
# count the page takes when the layout gives one: ComputeNailsPage.CurrentParametersAsync).
SEEDS = {"s1": "0000000000000001", "s2": "00000000c0ffee42"}
COUNTS = {"n50": 50, "nmax": 100000}
EDGE_SETTINGS = (("canny", 50, 150), ("canny", 100, 200), ("sobel", 50, 150))
MESH_METHODS = (("adaptive_grid", "grid"), ("delaunay_triangulation", "delaunay"))
MESH_SPACINGS = (5, 10)

Nail = namedtuple("Nail", "id kind x y")
Result = namedtuple("Result", "csv nails report")


class LoomoraNail(Structure):
    """loomora_nail, 88 bytes (loomora_project.h)."""
    _fields_ = [("id", c_uint32), ("kind", c_uint32), ("flags", c_uint32), ("side", c_uint32),
                ("x", c_double), ("y", c_double), ("z", c_double), ("diameter", c_double), ("length", c_double),
                ("axis", c_float * 3), ("face_u", c_float), ("face_v", c_float), ("face_triangle", c_uint32),
                ("reserved0", c_uint32), ("reserved1", c_uint32)]


class Point(Structure):
    """loomora_point (loomora_placement.h)."""
    _fields_ = [("x", c_double), ("y", c_double)]


class PlacementInput(Structure):
    """loomora_placement_input (loomora_placement.h)."""
    _fields_ = [("params_json", c_char_p), ("width_mm", c_double), ("height_mm", c_double),
                ("outline", POINTER(Point)), ("outline_count", c_size_t),
                ("exclusions", POINTER(Point)), ("exclusion_counts", POINTER(c_size_t)), ("exclusion_total", c_size_t),
                ("gray", POINTER(c_uint8)), ("gray_width", c_uint32), ("gray_height", c_uint32)]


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
        lib = ctypes.CDLL(path)
        self.lib = lib
        sig = {
            "loomora_editor_open_path": ([c_char_p, c_void_p, c_void_p, POINTER(c_void_p), POINTER(c_void_p)], c_int32),
            "loomora_editor_close": ([c_void_p], None),
            "loomora_report_free": ([c_void_p], None),
            "loomora_shape_resolve": ([c_char_p, POINTER(c_double), c_size_t, POINTER(c_size_t)], c_int32),
            "loomora_image_crop_rotate": ([POINTER(c_uint8), c_int32, c_int32, c_uint32, c_double, c_int32, c_int32,
                                           c_int32, c_int32, POINTER(c_int32), POINTER(c_int32), POINTER(c_uint8),
                                           c_size_t], c_int64),
            "loomora_image_adjust": ([POINTER(c_uint8), c_int32, c_int32, c_double, c_double, c_double, c_double,
                                      c_int32, c_uint32, POINTER(c_uint8), c_size_t, POINTER(c_uint8), c_size_t],
                                     c_int64),
            "loomora_placement_default_threshold": ([POINTER(c_uint8), c_int32, c_int32], c_uint32),
            "loomora_placement_run": ([c_void_p, POINTER(PlacementInput), c_void_p, c_void_p, POINTER(c_void_p),
                                       c_char_p, c_size_t], c_int32),
            "loomora_placement_count": ([c_void_p], c_int64),
            "loomora_placement_read": ([c_void_p, POINTER(LoomoraNail), c_size_t], c_int64),
            "loomora_placement_report": ([c_void_p, c_char_p, c_size_t], c_int64),
            "loomora_placement_free": ([c_void_p], None),
            "loomora_nails_export": ([c_int32, POINTER(LoomoraNail), c_void_p, c_size_t, c_double, c_char_p,
                                      c_size_t], c_int64),
        }
        for name, (args, res) in sig.items():
            fn = getattr(lib, name)
            fn.argtypes = args
            fn.restype = res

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

    def default_threshold(self, rgba, width, height):
        buf = (c_uint8 * len(rgba)).from_buffer_copy(rgba)
        return self.lib.loomora_placement_default_threshold(buf, width, height)

    def shape_resolve(self, shape):
        text = json.dumps(shape).encode("utf-8")
        count = c_size_t(0)
        code = self.lib.loomora_shape_resolve(text, None, 0, byref(count))
        if code != 0 and count.value == 0:
            raise RuntimeError("loomora_shape_resolve refused %s (%d)" % (shape, code))
        points = (c_double * (2 * count.value))()
        code = self.lib.loomora_shape_resolve(text, points, count.value, byref(count))
        if code != 0:
            raise RuntimeError("loomora_shape_resolve refused %s (%d)" % (shape, code))
        return [(points[2 * i], points[2 * i + 1]) for i in range(count.value)]

    def open_editor(self, path):
        editor, report = c_void_p(), c_void_p()
        code = self.lib.loomora_editor_open_path(path.encode("utf-8"), None, None, byref(editor), byref(report))
        if report.value:
            self.lib.loomora_report_free(report)
        if code != 0 or not editor.value:
            raise RuntimeError("loomora_editor_open_path refused %s (%d)" % (path, code))
        return editor


def read_entries(project_path):
    with zipfile.ZipFile(project_path) as archive:
        return {name: archive.read(name) for name in archive.namelist()}


def json_of(entries, name):
    return json.loads(entries[name].decode("utf-8"))


def build_target(core, rgba, width, height, geometry, adjustments):
    """ImageEditPipeline.BuildTargetAsync: flip, rotation, crop, mask, then the adjustments."""
    if geometry["rotation"] != 0 or geometry["fit"] not in ("rectangular", "circular"):
        raise NotImplementedError("only a rectangular or circular fit with no rotation is handled")
    if geometry["flip_horizontal"] or geometry["flip_vertical"]:
        raise NotImplementedError("the flips are not handled")
    flags = (IMAGE_FLIP_H if geometry["flip_horizontal"] else 0) | (IMAGE_FLIP_V if geometry["flip_vertical"] else 0)
    mask = IMAGE_MASK_CIRCLE if geometry["fit"] == "circular" else 0
    crop = geometry["crop"]
    # The frame is taken as it is stored: it may reach beyond the picture, and the uncovered part is transparent in
    # the target (spec 007, data-model geometry.crop; loomora_image_crop_rotate). ImageEditPipeline.BuildTargetAsync
    # clamps the frame to the picture, which drops that part: this script does not follow it.
    x = to_int(crop["left"] * width)
    y = to_int(crop["top"] * height)
    w = max(1, to_int(crop["width"] * width))
    h = max(1, to_int(crop["height"] * height))
    cropped, cw, ch = core.crop_rotate(rgba, width, height, flags | mask, 0, x, y, w, h)
    adjust = (ADJ_GRAYSCALE if adjustments["grayscale"] else 0) | (ADJ_INVERT if adjustments["invert"] else 0)
    threshold = adjustments.get("threshold")
    if threshold is not None:
        adjust |= ADJ_THRESHOLD
    target = core.adjust(cropped, cw, ch, adjustments["brightness"], adjustments["contrast"], adjustments["gamma"],
                         adjustments["blur"], 128 if threshold is None else threshold, adjust)
    # Where the picture itself lies in the target: its top left corner is at minus the frame origin.
    return target, cw, ch, (-x, -y, width, height)


def luminance_of(core, target, width, height):
    """ImageEditPipeline.LuminanceAsync: the grey of the target, white where it is transparent."""
    if max(width, height) > PICTURE_MAX_SIDE:
        raise NotImplementedError("a picture over %d px is scaled down by the UI first" % PICTURE_MAX_SIDE)
    luma = core.adjust(target, width, height, 0, 0, 1, 0, 0, ADJ_GRAYSCALE)
    gray = bytes(255 if luma[4 * i + 3] == 0 else luma[4 * i] for i in range(width * height))
    if all(luma[4 * i + 3] == 0 for i in range(width * height)):
        raise RuntimeError("the picture has no opaque pixel: the UI refuses the placements that read it")
    return gray


class Session:
    """The composition of a project, its picture, outline and zone, and the editor the core checks names with."""

    def __init__(self, core, project_path, composition_id=None):
        self.core = core
        self.entries = read_entries(project_path)
        compute = json_of(self.entries, "compute.json")
        compositions = compute["compositions"]
        if composition_id is None:
            composition_id = min(int(key) for key in compositions)
        self.composition_id = composition_id
        comp = compositions[str(composition_id)]
        self.offset = (float(comp["offset"]["x"]), float(comp["offset"]["y"]))
        self.frame_id, self.layout_id, self.image_id = comp["frame"], comp["layout"], comp["image"]

        frame = json_of(self.entries, "frames/%d/frame.json" % self.frame_id)
        if frame["exclusions"]:
            raise NotImplementedError("a frame with exclusion polygons is not handled")
        self.frame_w = frame["dimensions"]["width_mm"]
        self.frame_h = frame["dimensions"]["height_mm"]
        self.outline = [(float(x), float(y)) for x, y in frame["outline"]["polyline"]]

        layout = compute["layouts"][str(self.layout_id)]
        self.min_distance_mm = layout["min_distance_mm"]
        self.nail_diameter_mm = layout["nail_diameter_mm"]
        self.max_nails = layout.get("max_nails", 0)
        self.shape = layout["shape"]
        # The zone belongs to the layout and moves with the composition: it is given at its place on the support
        # (ComputeNailsPage.RequestOf), so its radius is taken from the centre of the support, once moved.
        zone = core.shape_resolve(self.shape)
        self.zone = [(x + self.offset[0], y + self.offset[1]) for x, y in zone]
        self.zone_radius_mm = max(math.hypot(x, y) for x, y in self.zone)

        image = json_of(self.entries, "images/%d/image.json" % self.image_id)
        self.picture_type = compute["images"][str(self.image_id)]["adjustments"]["type"]
        source = Image.open(io.BytesIO(self.entries[image["source"]["entry"]])).convert("RGBA")
        width, height = source.size
        rgba = source.tobytes()
        target, tw, th, box = build_target(core, rgba, width, height, comp["geometry"], comp["adjustments"])
        self.gray = luminance_of(core, target, tw, th)
        self.picture_size = (tw, th)
        self.target = target
        self.zoom_percent = float(comp["geometry"]["zoom"])
        self.picture_extent_mm, self.picture_centre_mm = self._picture_box(box, tw, th)
        self.black_white_threshold = core.default_threshold(target, tw, th)
        self.editor = core.open_editor(project_path)

    def _picture_box(self, box, width, height):
        """The picture on the support, in millimetres: its size and the position of its centre (box is its place
        in the target, in pixels: left, top, width, height)."""
        left, top, picture_w, picture_h = box
        scale_x, scale_y = self.frame_w / width, self.frame_h / height
        extent = (picture_w * scale_x, picture_h * scale_y)
        centre = ((left + picture_w / 2 - width / 2) * scale_x, (height / 2 - (top + picture_h / 2)) * scale_y)
        return extent, centre

    def close(self):
        self.core.lib.loomora_editor_close(self.editor)

    def params(self, variant, name):
        """The compute_nails block of the case, as PlacementJson and WithOffset write it for the run."""
        params = {
            "frame": self.frame_id, "layout": self.layout_id, "image": self.image_id,
            "placement": variant["placement"], "computed_name": name, "count": variant["count"],
            "seed": variant["seed"], "min_distance_mm": self.min_distance_mm,
            "nail_diameter_mm": self.nail_diameter_mm, "shape": self.shape,
            "composition_offset_mm": [self.offset[0], self.offset[1]],
        }
        if self.max_nails > 0:
            params["max_nails"] = self.max_nails
        if variant["placement"] == "edge":
            params["edge"] = dict(variant["edge"], black_white_threshold=self.black_white_threshold)
        if variant["placement"] == "mesh":
            params["mesh"] = variant["mesh"]
        if variant["placement"] != "outline":
            params["picture_type"] = self.picture_type
        return params

    def compute(self, name, variant):
        """Runs one case (loomora_placement_run, the call of ComputeNailsPage.GenerateAsync) and exports its nails."""
        core, lib = self.core, self.core.lib
        text = json.dumps(self.params(variant, "Computed nails")).encode("utf-8") + b"\0"
        if variant["placement"] == "outline":
            # The outline placement runs on the zone of the layout, with no picture (RequestOf).
            outline = self.zone
            xs = [x for x, _ in outline]
            ys = [y for _, y in outline]
            width, height = max(xs) - min(xs), max(ys) - min(ys)
            gray, gray_w, gray_h = None, 0, 0
        else:
            outline, width, height = self.outline, self.frame_w, self.frame_h
            gray = (c_uint8 * len(self.gray)).from_buffer_copy(self.gray)
            gray_w, gray_h = self.picture_size
        points = (Point * len(outline))(*[Point(x, y) for x, y in outline])
        inp = PlacementInput(text, width, height, points, len(outline), None, None, 0, gray, gray_w, gray_h)
        handle = c_void_p()
        field = ctypes.create_string_buffer(256)
        code = lib.loomora_placement_run(self.editor, byref(inp), None, None, byref(handle), field, 256)
        if code != 0:
            raise RuntimeError("%s: the core refused the run (%d): %s" % (name, code, field.value.decode("utf-8")))
        try:
            count = lib.loomora_placement_count(handle)
            if count < 0:
                raise RuntimeError("%s: loomora_placement_count returned %d" % (name, count))
            report = json.loads(core.sized(lib.loomora_placement_report, handle).decode("utf-8"))
            csv, nails = b"", []
            if count > 0:
                records = (LoomoraNail * count)()
                if lib.loomora_placement_read(handle, records, count) != count:
                    raise RuntimeError("%s: loomora_placement_read wrote less than %d nails" % (name, count))
                nails = [Nail(records[i].id, records[i].kind, records[i].x, records[i].y) for i in range(count)]
                csv = core.sized(lambda *a: lib.loomora_nails_export(EXPORT_CSV, records, None, count, 0.0, *a))
        finally:
            lib.loomora_placement_free(handle)
        return Result(csv, nails, report)

    def render(self, name, result, render_dir):
        """Two PNG files per case: the nails over the picture, and the contours. Not committed."""
        os.makedirs(render_dir, exist_ok=True)
        scale = 4  # pixels per millimetre: the frame of 200 mm is 800 px

        def to_px(point):
            return ((point[0] + self.frame_w / 2) * scale, (self.frame_h / 2 - point[1]) * scale)

        size = (int(self.frame_w * scale), int(self.frame_h * scale))
        outline_px = [to_px(p) for p in self.outline]
        zone_px = [to_px(p) for p in self.zone]
        tw, th = self.picture_size
        picture = Image.frombytes("L", (tw, th), self.gray)

        # The picture on the support: its square (magenta). Outside it is the uncovered part of the frame, which gives
        # no nail (spec 007, data-model geometry.crop); a nail there is drawn orange.
        cx, cy = self.picture_centre_mm
        half_w, half_h = self.picture_extent_mm[0] / 2, self.picture_extent_mm[1] / 2
        picture_px = [to_px((cx - half_w, cy + half_h)), to_px((cx + half_w, cy - half_h))]

        def uncovered(n):
            return abs(n.x - cx) > half_w + 0.01 or abs(n.y - cy) > half_h + 0.01

        nails = picture.resize(size, Image.Resampling.BILINEAR).convert("RGB")
        draw = ImageDraw.Draw(nails)
        draw.polygon(outline_px, outline=(0, 0, 255))
        draw.polygon(zone_px, outline=(0, 150, 0))
        draw.rectangle(picture_px, outline=(255, 0, 255), width=2)
        # A nail is a 4 px dot (1.2 mm at this scale); a nail outside the picture is orange.
        outside = 0
        for n in result.nails:
            x, y = to_px((n.x, n.y))
            is_outside = uncovered(n)
            outside += is_outside
            colour = (255, 140, 0) if is_outside else (255, 0, 0)
            draw.ellipse([x - 2, y - 2, x + 2, y + 2], fill=colour)
        draw.text((6, 6), "magenta: the picture; orange: %d nails outside it" % outside, fill=(0, 0, 0))
        nails.save(os.path.join(render_dir, name + "-nails.png"))

        # The shape is the region that is not the colour of the picture corner (spec 008 FR-002b); its contour is
        # the ring of background pixels next to it. Drawn from the picture itself, not from the core.
        bg = picture.getpixel((0, 0))
        shape = picture.point(lambda v: 255 if abs(v - bg) > 127 else 0)
        ring = ImageChops.subtract(shape.filter(ImageFilter.MaxFilter(3)), shape)
        contours = Image.new("RGB", size, (255, 255, 255))
        whole = (0, 0) + size
        contours.paste((225, 225, 225), whole, mask=shape.resize(size, Image.Resampling.NEAREST))
        contours.paste((0, 0, 0), whole, mask=ring.resize(size, Image.Resampling.NEAREST))
        draw = ImageDraw.Draw(contours)
        draw.polygon(outline_px, outline=(0, 0, 255))
        draw.polygon(zone_px, outline=(0, 150, 0))
        draw.rectangle(picture_px, outline=(255, 0, 255), width=2)
        contours.save(os.path.join(render_dir, name + "-contours.png"))


def build_variants():
    """The matrix: (name, variant). The variant holds what differs between the runs of one placement."""
    cases = []
    for count_label, count in COUNTS.items():
        for seed_label, seed in SEEDS.items():
            cases.append(("outline-%s-%s" % (count_label, seed_label),
                          {"placement": "outline", "count": count, "seed": seed}))
    for count_label, count in COUNTS.items():
        for detector, low, high in EDGE_SETTINGS:
            cases.append(("edge-%s-%d-%d-%s-s1" % (detector, low, high, count_label),
                          {"placement": "edge", "count": count, "seed": SEEDS["s1"],
                           "edge": {"detector": detector, "low_threshold": low, "high_threshold": high}}))
    for count_label, count in COUNTS.items():
        for method, method_label in MESH_METHODS:
            for spacing in MESH_SPACINGS:
                for contours in (True, False):
                    cases.append(("mesh-%s-%dmm-%s-%s-s1" % (method_label, spacing,
                                                              "contours" if contours else "nocontours", count_label),
                                  {"placement": "mesh", "count": count, "seed": SEEDS["s1"],
                                   "mesh": {"method": method, "grid_spacing_mm": spacing, "contours": contours}}))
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
    session = None
    try:
        session = Session(Core(args.dll), args.project)
        os.makedirs(args.csv_dir, exist_ok=True)
        for name, variant in build_variants():
            result = session.compute(name, variant)
            csv_name = name + ".csv"
            with open(os.path.join(args.csv_dir, csv_name), "wb") as handle:
                handle.write(result.csv)
            if not args.no_renders:
                session.render(name, result, args.render_dir)
            cases.append({"name": name, "csv": csv_name, "params": variant, "report": result.report})
            print("%-34s placed %5d  %s" % (name, result.report["placed"], result.report["reason"]))
    except (RuntimeError, OSError, NotImplementedError) as error:
        print("error: %s" % error, file=sys.stderr)
        return 1
    finally:
        if session is not None:
            session.close()

    manifest = {
        "project": os.path.basename(args.project),
        "composition": session.composition_id,
        "not_generated": {"density": "greyed for solid shapes: ComputeNailsPage.GreyReason (photograph only)"},
        "cases": cases,
    }
    with open(os.path.join(args.csv_dir, "cases.json"), "w", encoding="utf-8", newline="\n") as handle:
        json.dump(manifest, handle, indent=2, sort_keys=True)
        handle.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
