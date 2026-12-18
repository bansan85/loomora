#!/usr/bin/env python
"""Independent generator of the image operation reference vectors (spec 004, T049).

It models the pixel operations of the backend module core/src/image_ops/ (loomora_image_adjust,
_crop_rotate, _thumbnail, _detect) in plain Python, from the written definitions of
core/include/loomora_image.h, without sharing any code with the C++ side, and writes the fixed
pictures with their expected results as a C++ header, core/tests/image_ops/image_vectors.hpp, that
core/tests/image_ops/test_image_ops.cpp includes. Pictures are RGBA8, row by row, top to bottom.
Python 3.8+, standard library only.

Usage: python tools/gen_image_vectors.py [--check] [-o FILE]

  (no option)  write core/tests/image_ops/image_vectors.hpp
  --check      do not write; exit 1 when the committed file differs from what the generator makes
  -o FILE      write FILE instead of the default

Exit status: 0 on success, 1 when --check finds a difference, 2 on a usage error.
"""
import argparse
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_OUT = os.path.join(HERE, "..", "core", "tests", "image_ops", "image_vectors.hpp")

ADJ_GRAYSCALE, ADJ_THRESHOLD, ADJ_INVERT = 1, 2, 4
FLIP_H, FLIP_V, MASK_CIRCLE = 1, 2, 4
TYPE_SOLID, TYPE_PHOTO = 1, 2
MODE_GRAY, MODE_COLOR = 1, 2


# ---- the fixed pictures --------------------------------------------------------------------------------

def picture(w, h, fn):
    """A picture is (w, h, [(r, g, b, a), ...]) row by row."""
    return (w, h, [fn(x, y) for y in range(h) for x in range(w)])


def pic_a():
    # 4 x 3: varied colours, three levels of alpha (alpha must never be touched by an adjustment).
    def fn(x, y):
        i = y * 4 + x
        return ((37 * i + 20) % 256, (91 * i + 5) % 256, (53 * i + 200) % 256, (255, 200, 90)[i % 3])
    return picture(4, 3, fn)


def pic_noise(w, h, seed):
    state = [seed]

    def nxt():
        state[0] = (state[0] * 1103515245 + 12345) % 2147483648
        return (state[0] >> 16) & 255
    return picture(w, h, lambda x, y: (nxt(), nxt(), nxt(), 255))


def pic_gradient(w, h):
    return picture(w, h, lambda x, y: ((x * 255) // max(1, w - 1), (y * 255) // max(1, h - 1),
                                       ((x + y) * 255) // max(1, w + h - 2), 255))


def pic_translucent(w, h):
    return picture(w, h, lambda x, y: (200 - 20 * x, 30 * y + 10, 120, 0 if (x + y) % 3 == 0 else 100 + 15 * x))


def pic_exif_stored():
    # 32 x 16, as stored in a file whose EXIF orientation is 6: a white top half, a black bottom half and a red
    # 6 x 4 marker at the top-left corner, so that the eight orientations all give a different picture.
    white, black, red = (255, 255, 255, 255), (0, 0, 0, 255), (255, 0, 0, 255)

    def fn(x, y):
        if x < 6 and y < 4:
            return red
        return white if y < 8 else black
    return picture(32, 16, fn)


def exif_upright(pic, orientation):
    """The picture as displayed for an EXIF orientation 1 to 8, by the definition of the tag: where each stored
    pixel (x, y) lands, written down directly (not through crop_rotate, so the two models stay independent)."""
    w, h, px = pic
    where = {
        1: lambda x, y: (x, y),                  # upright
        2: lambda x, y: (w - 1 - x, y),          # mirrored left to right
        3: lambda x, y: (w - 1 - x, h - 1 - y),  # turned by 180 degrees
        4: lambda x, y: (x, h - 1 - y),          # mirrored top to bottom
        5: lambda x, y: (y, x),                  # transposed (mirrored about the main diagonal)
        6: lambda x, y: (h - 1 - y, x),          # to turn 90 degrees clockwise
        7: lambda x, y: (h - 1 - y, w - 1 - x),  # transversed (mirrored about the anti-diagonal)
        8: lambda x, y: (y, w - 1 - x),          # to turn 90 degrees counterclockwise
    }[orientation]
    ow, oh = (h, w) if orientation >= 5 else (w, h)
    out = [None] * (ow * oh)
    for y in range(h):
        for x in range(w):
            dx, dy = where(x, y)
            out[dy * ow + dx] = px[y * w + x]
    assert None not in out
    return (ow, oh, out)


def detect_picture(name):
    black, white, mid = (0, 0, 0, 255), (255, 255, 255, 255), (128, 128, 128, 255)
    if name == "checker":
        return picture(8, 8, lambda x, y: black if (x + y) % 2 == 0 else white)
    if name == "gray ramp":
        return picture(8, 8, lambda x, y: (x * 36, x * 36, x * 36, 255))
    if name == "colour ramp":
        return picture(8, 8, lambda x, y: (x * 36, y * 36, 128, 255))
    if name == "disc on transparent":
        return picture(8, 8, lambda x, y: black if 2 <= x < 6 and 2 <= y < 6 else (255, 255, 255, 0))
    if name == "one red pixel":
        return picture(8, 8, lambda x, y: (255, 0, 0, 255) if (x, y) == (3, 3) else white)
    if name == "eight red pixels":
        return picture(8, 8, lambda x, y: (255, 0, 0, 255) if y == 3 else white)
    if name == "jpeg-like black and white":
        return picture(8, 8, lambda x, y: (10, 12, 9, 255) if x < 4 else (245, 250, 243, 255))
    if name == "fully transparent":
        return picture(8, 8, lambda x, y: (10, 200, 30, 0))
    if name == "61 flat of 64":
        return picture(8, 8, lambda x, y: mid if y * 8 + x < 3 else (white if x % 2 else black))
    if name == "60 flat of 64":
        return picture(8, 8, lambda x, y: mid if y * 8 + x < 4 else (white if x % 2 else black))
    if name == "anthracite block on white":
        return picture(8, 8, lambda x, y: (35, 31, 32, 255) if 2 <= x < 6 and 2 <= y < 6 else white)
    if name == "red block on white":
        return picture(8, 8, lambda x, y: (255, 0, 0, 255) if 2 <= x < 6 and 2 <= y < 6 else white)
    if name == "nine grey levels":
        return picture(9, 8, lambda x, y: (x * 31, x * 31, x * 31, 255))
    if name == "95 of 100 in eight colours":
        # five single pixels of other greys first, so that the first colours seen are not the most frequent
        return runs_picture([(1, 1), (2, 1), (3, 1), (4, 1), (5, 1), (0, 12), (32, 12), (64, 12), (96, 12),
                             (128, 12), (160, 12), (192, 12), (224, 11)])
    if name == "94 of 100 in eight colours":
        return runs_picture([(1, 1), (2, 1), (3, 1), (4, 1), (5, 1), (6, 1), (0, 12), (32, 12), (64, 12),
                             (96, 12), (128, 12), (160, 12), (192, 11), (224, 11)])
    raise KeyError(name)


def runs_picture(runs):
    """A 10 x 10 grey picture whose pixels come in runs of (grey level, count), in pixel order."""
    px = [(g, g, g, 255) for g, count in runs for _ in range(count)]
    assert len(px) == 100
    return picture(10, 10, lambda x, y: px[y * 10 + x])


# ---- the model of loomora_image_adjust -----------------------------------------------------------------

def clamp255(v):
    return 0 if v < 0 else 255 if v > 255 else v


def rnd(v):
    return int(math.floor(v + 0.5))


def level_table(brightness, contrast, gamma):
    table = []
    c255 = contrast * 2.55
    factor = 259.0 * (c255 + 255.0) / (255.0 * (259.0 - c255))
    for i in range(256):
        v = float(i) + brightness * 2.55
        v = min(255.0, max(0.0, v))
        v = factor * (v - 128.0) + 128.0
        v = min(255.0, max(0.0, v))
        v = 255.0 * math.pow(v / 255.0, 1.0 / gamma)
        table.append(clamp255(rnd(v)))
    return table


def box_radii(sigma):
    """The radii of the three box blurs of the blur, which approximate a Gaussian of sigma: the box widths are
    wl (odd) or wl + 2, the first m of them wl, with the widths chosen so that the variances add up to sigma^2."""
    n = 3
    wl = int(math.floor(math.sqrt(12.0 * sigma * sigma / n + 1.0)))
    if wl % 2 == 0:
        wl -= 1
    wu = wl + 2
    m = int(math.floor((12.0 * sigma * sigma - n * wl * wl - 4.0 * n * wl - 3.0 * n) / (-4.0 * wl - 4.0) + 0.5))
    m = min(n, max(0, m))
    return [((wl if i < m else wu) - 1) // 2 for i in range(n)]


def box_pass(px, w, h, radius, horizontal):
    """One box blur of width 2 * radius + 1 along the rows or the columns: the mean of the window rounded half up,
    edge pixels repeated, alpha copied. Integer arithmetic only."""
    d = 2 * radius + 1
    out = [None] * (w * h)
    lines = h if horizontal else w
    length = w if horizontal else h

    def at(line, k):
        return line * w + k if horizontal else k * w + line

    for line in range(lines):
        sums = [0, 0, 0]
        for j in range(-radius, radius + 1):
            p = px[at(line, min(length - 1, max(0, j)))]
            for c in range(3):
                sums[c] += p[c]
        for k in range(length):
            i = at(line, k)
            out[i] = tuple((s + radius) // d for s in sums) + (px[i][3],)
            add = px[at(line, min(length - 1, k + radius + 1))]
            sub = px[at(line, max(0, k - radius))]
            for c in range(3):
                sums[c] += add[c] - sub[c]
    return out


def blur_pass(px, w, h, sigma):
    """The blur of a picture: three passes, each a horizontal then a vertical box blur (the radii of box_radii)."""
    for radius in box_radii(sigma):
        px = box_pass(box_pass(px, w, h, radius, True), w, h, radius, False)
    return px


def luma(r, g, b):
    return (2126 * r + 7152 * g + 722 * b + 5000) // 10000


def adjust(pic, brightness=0.0, contrast=0.0, gamma=1.0, blur=0.0, threshold=128, flags=0):
    w, h, px = pic
    if blur >= 0.01:
        px = blur_pass(px, w, h, blur)
    table = level_table(brightness, contrast, gamma)
    levels = brightness != 0.0 or contrast != 0.0 or gamma != 1.0
    out = []
    for (r, g, b, a) in px:
        if flags & ADJ_GRAYSCALE:
            r = g = b = luma(r, g, b)
        if levels:
            r, g, b = table[r], table[g], table[b]
        if flags & ADJ_THRESHOLD:
            r = g = b = 255 if luma(r, g, b) >= threshold else 0
        if flags & ADJ_INVERT:
            r, g, b = 255 - r, 255 - g, 255 - b
        out.append((r, g, b, a))
    return (w, h, out)


# ---- the model of loomora_image_crop_rotate ------------------------------------------------------------

def crop_rotate(pic, flags=0, rotation=0.0, crop=None):
    w, h, px = pic
    deg = math.fmod(rotation, 360.0)
    if deg < 0.0:
        deg += 360.0
    if deg >= 360.0:
        deg -= 360.0
    exact = {0.0: (1.0, 0.0), 90.0: (0.0, 1.0), 180.0: (-1.0, 0.0), 270.0: (0.0, -1.0)}
    if deg in exact:
        cos_t, sin_t = exact[deg]
    else:
        cos_t, sin_t = math.cos(deg * math.pi / 180.0), math.sin(deg * math.pi / 180.0)
    if deg in (0.0, 180.0):
        cw, ch = w, h
    elif deg in (90.0, 270.0):
        cw, ch = h, w
    else:
        cw = int(math.ceil(w * abs(cos_t) + h * abs(sin_t) - 1e-9))
        ch = int(math.ceil(w * abs(sin_t) + h * abs(cos_t) - 1e-9))
    cx, cy, ow, oh = (0, 0, cw, ch) if crop is None else crop
    out = []
    for j in range(oh):
        for i in range(ow):
            if flags & MASK_CIRCLE:
                u, v = 2 * i + 1 - ow, 2 * j + 1 - oh
                if u * u * oh * oh + v * v * ow * ow > ow * ow * oh * oh:
                    out.append((0, 0, 0, 0))
                    continue
            dx = (cx + i + 0.5) - cw / 2.0
            dy = (cy + j + 0.5) - ch / 2.0
            sx = (dx * cos_t + dy * sin_t) + w / 2.0
            sy = (-dx * sin_t + dy * cos_t) + h / 2.0
            if flags & FLIP_H:
                sx = w - sx
            if flags & FLIP_V:
                sy = h - sy
            ix, iy = int(math.floor(sx)), int(math.floor(sy))
            out.append(px[iy * w + ix] if 0 <= ix < w and 0 <= iy < h else (0, 0, 0, 0))
    return (ow, oh, out)


# ---- the model of loomora_image_thumbnail --------------------------------------------------------------

def thumbnail(pic, max_side):
    w, h, px = pic
    longest = max(w, h)
    if longest <= max_side:
        return pic
    ow = max(1, (w * max_side + longest // 2) // longest)
    oh = max(1, (h * max_side + longest // 2) // longest)
    out = []
    for y in range(oh):
        y0, y1 = (y * h) // oh, min(h, -(-((y + 1) * h) // oh))
        for x in range(ow):
            x0, x1 = (x * w) // ow, min(w, -(-((x + 1) * w) // ow))
            n = (x1 - x0) * (y1 - y0)
            sa = sr = sg = sb = 0
            for yy in range(y0, y1):
                for xx in range(x0, x1):
                    r, g, b, a = px[yy * w + xx]
                    sa += a
                    sr += r * a
                    sg += g * a
                    sb += b * a
            if sa == 0:
                out.append((0, 0, 0, 0))
            else:
                out.append(((sr + sa // 2) // sa, (sg + sa // 2) // sa, (sb + sa // 2) // sa, (sa + n // 2) // n))
    return (ow, oh, out)


# ---- the model of loomora_image_detect -----------------------------------------------------------------

def detect(pic):
    _, _, px = pic
    opaque = colourful = 0
    count = {}  # 24-bit colour -> number of counted pixels
    for (r, g, b, a) in px:
        if a < 128:
            continue
        opaque += 1
        count[(r, g, b)] = count.get((r, g, b), 0) + 1
        if max(r, g, b) - min(r, g, b) > 32:
            colourful += 1
    if opaque == 0:
        return (TYPE_SOLID, MODE_GRAY)
    top = sum(sorted(count.values(), reverse=True)[:8])  # the 8 most frequent colours
    kind = TYPE_SOLID if top * 100 >= 95 * opaque else TYPE_PHOTO
    mode = MODE_COLOR if colourful * 100 > 5 * opaque else MODE_GRAY
    return (kind, mode)


# ---- the cases -----------------------------------------------------------------------------------------

def build():
    pictures = {}  # name -> picture, in the order of insertion

    def add(name, pic):
        pictures[name] = pic
        return name

    a = add("a 4x3", pic_a())
    noise = add("noise 16x16", pic_noise(16, 16, 20260101))
    grad6 = add("gradient 6x6", pic_gradient(6, 6))
    grad16x8 = add("gradient 16x8", pic_gradient(16, 8))
    grad10x7 = add("gradient 10x7", pic_gradient(10, 7))
    trans = add("translucent 10x7", pic_translucent(10, 7))
    tall = add("gradient 8x16", pic_gradient(8, 16))

    adjust_cases = []  # name, input, brightness, contrast, gamma, blur, threshold, flags, expected, tolerance

    def adj(name, src, tolerance=0, **kw):
        res = adjust(pictures[src], **kw)
        exp = add("expected adjust " + name, res)
        adjust_cases.append((name, src, kw.get("brightness", 0.0), kw.get("contrast", 0.0), kw.get("gamma", 1.0),
                             kw.get("blur", 0.0), kw.get("threshold", 128), kw.get("flags", 0), exp, tolerance))

    adj("identity", a)
    adj("brightness +30", a, brightness=30.0)
    adj("brightness -45.5", a, brightness=-45.5)
    adj("brightness +100", a, brightness=100.0)
    adj("contrast +50", a, contrast=50.0)
    adj("contrast -50", a, contrast=-50.0)
    adj("contrast +100", a, contrast=100.0)
    adj("contrast -100", a, contrast=-100.0)
    adj("gamma 2", a, tolerance=1, gamma=2.0)
    adj("gamma 0.5", a, tolerance=1, gamma=0.5)
    adj("blur 1", noise, blur=1.0)
    adj("blur 2.5", noise, blur=2.5)
    adj("blur on 4x3 (edges clamp)", a, blur=1.5)
    adj("blur 100 (radius past the picture)", noise, blur=100.0)
    adj("grayscale", a, flags=ADJ_GRAYSCALE)
    adj("threshold 128", a, flags=ADJ_THRESHOLD, threshold=128)
    adj("threshold 200", noise, flags=ADJ_THRESHOLD, threshold=200)
    adj("threshold 0", a, flags=ADJ_THRESHOLD, threshold=0)
    adj("inversion", a, flags=ADJ_INVERT)
    adj("all at once", noise, tolerance=1, brightness=10.0, contrast=20.0, gamma=1.5, blur=0.8,
        flags=ADJ_GRAYSCALE | ADJ_INVERT)
    adj("all with threshold", noise, tolerance=1, brightness=-10.0, contrast=30.0, gamma=0.7, blur=1.2,
        threshold=100, flags=ADJ_GRAYSCALE | ADJ_THRESHOLD | ADJ_INVERT)

    crop_cases = []  # name, input, flags, rotation, cx, cy, cw, ch, expected

    def crp(name, src, flags=0, rotation=0.0, crop=None):
        res = crop_rotate(pictures[src], flags=flags, rotation=rotation, crop=crop)
        exp = add("expected crop " + name, res)
        c = crop if crop is not None else (0, 0, 0, 0)
        crop_cases.append((name, src, flags, rotation, c[0], c[1], c[2], c[3], exp))

    crp("whole picture", a)
    crp("rotate 90", a, rotation=90.0)
    crp("rotate 180", a, rotation=180.0)
    crp("rotate 270", a, rotation=270.0)
    crp("rotate -90", a, rotation=-90.0)
    crp("rotate 450", a, rotation=450.0)
    crp("flip horizontal", a, flags=FLIP_H)
    crp("flip vertical", a, flags=FLIP_V)
    crp("flip both", a, flags=FLIP_H | FLIP_V)
    crp("flip then rotate 90", a, flags=FLIP_H, rotation=90.0)
    crp("rectangular crop", a, crop=(1, 1, 2, 2))
    crp("rectangular crop of the rotated picture", a, rotation=90.0, crop=(1, 0, 2, 3))
    crp("crop beyond the picture", a, crop=(-1, -1, 4, 3))
    crp("circular mask, whole picture", noise, flags=MASK_CIRCLE)
    crp("circular mask on a rectangular crop", noise, flags=MASK_CIRCLE, crop=(2, 4, 12, 8))
    crp("circular mask on a 5x5 crop", noise, flags=MASK_CIRCLE, crop=(3, 3, 5, 5))
    crp("rotate 30", grad6, rotation=30.0)
    crp("rotate 45 and crop", grad6, rotation=45.0, crop=(1, 1, 6, 6))
    crp("rotate -30 with flip and circular mask", grad6, flags=FLIP_V | MASK_CIRCLE, rotation=-30.0)

    thumb_cases = []  # name, input, max_side, expected

    def thb(name, src, max_side):
        exp = add("expected thumbnail " + name, thumbnail(pictures[src], max_side))
        thumb_cases.append((name, src, max_side, exp))

    thb("square 16 to 4", noise, 4)
    thb("wide 16x8 to 8", grad16x8, 8)
    thb("tall 8x16 to 8", tall, 8)
    thb("10x7 to 4 (overlapping boxes)", grad10x7, 4)
    thb("translucent 10x7 to 3", trans, 3)
    thb("already small", a, 256)
    thb("16x8 to 1", grad16x8, 1)

    # The eight EXIF orientations of a stored 32 x 16 picture: the test applies the flip and the quarter turn
    # that loomora_image_crop_rotate offers and compares with the upright picture of the tag's definition.
    stored = add("exif stored 32x16", pic_exif_stored())
    seen = set()
    for orientation in range(1, 9):
        res = exif_upright(pictures[stored], orientation)
        assert tuple(res[2]) not in seen
        seen.add(tuple(res[2]))
        add("expected exif %d" % orientation, res)

    detect_cases = []  # name, input, type, mode
    for name in ("checker", "gray ramp", "colour ramp", "disc on transparent", "one red pixel",
                 "eight red pixels", "jpeg-like black and white", "fully transparent", "61 flat of 64",
                 "60 flat of 64", "anthracite block on white", "red block on white", "nine grey levels",
                 "95 of 100 in eight colours", "94 of 100 in eight colours"):
        src = add("detect " + name, detect_picture(name))
        kind, mode = detect(pictures[src])
        detect_cases.append((name, src, kind, mode))
    return pictures, adjust_cases, crop_cases, thumb_cases, detect_cases


# ---- the output ----------------------------------------------------------------------------------------

def cxx_string(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def cxx_double(v):
    return repr(float(v))


def emit():
    pictures, adjust_cases, crop_cases, thumb_cases, detect_cases = build()
    o = []
    o.append("// Generated by tools/gen_image_vectors.py (spec 004, T049): do not edit by hand. The fixed pictures and the")
    o.append("// expected results of the image operations, computed by an independent model of the definitions of")
    o.append("// core/include/loomora_image.h. A picture is RGBA8, row by row, top to bottom, as hexadecimal text.")
    o.append("#ifndef LOOMORA_TESTS_IMAGE_VECTORS_HPP")
    o.append("#define LOOMORA_TESTS_IMAGE_VECTORS_HPP")
    o.append("")
    o.append("namespace image_vectors {")
    o.append("")
    o.append("struct Picture {")
    o.append("    const char *name;")
    o.append("    int width;")
    o.append("    int height;")
    o.append("    const char *hex;")
    o.append("};")
    o.append("")
    o.append("// brightness, contrast, gamma, blur, threshold and flags are the arguments of loomora_image_adjust;")
    o.append("// tolerance is the largest accepted difference of one channel (0: exact; 1: floating-point steps).")
    o.append("struct AdjustCase {")
    o.append("    const char *name;")
    o.append("    const char *input;")
    o.append("    double brightness, contrast, gamma, blur;")
    o.append("    int threshold;")
    o.append("    unsigned flags;")
    o.append("    const char *expected;")
    o.append("    int tolerance;")
    o.append("};")
    o.append("")
    o.append("struct CropCase {")
    o.append("    const char *name;")
    o.append("    const char *input;")
    o.append("    int flags;")
    o.append("    double rotation;")
    o.append("    int crop_x, crop_y, crop_width, crop_height;")
    o.append("    const char *expected;")
    o.append("};")
    o.append("")
    o.append("struct ThumbnailCase {")
    o.append("    const char *name;")
    o.append("    const char *input;")
    o.append("    int max_side;")
    o.append("    const char *expected;")
    o.append("};")
    o.append("")
    o.append("struct DetectCase {")
    o.append("    const char *name;")
    o.append("    const char *input;")
    o.append("    int type;")
    o.append("    int mode;")
    o.append("};")
    o.append("")
    o.append("static const Picture kPictures[] = {")
    for name, (w, h, px) in pictures.items():
        hexa = "".join("%02x%02x%02x%02x" % p for p in px)
        o.append("    {%s, %d, %d," % (cxx_string(name), w, h))
        for i in range(0, len(hexa), 96):
            o.append("     %s" % cxx_string(hexa[i:i + 96]))
        o.append("    },")
    o.append("};")
    o.append("")
    o.append("static const AdjustCase kAdjustCases[] = {")
    for (name, src, b, c, g, bl, th, fl, exp, tol) in adjust_cases:
        o.append("    {%s, %s, %s, %s, %s, %s, %d, %du, %s, %d}," % (
            cxx_string(name), cxx_string(src), cxx_double(b), cxx_double(c), cxx_double(g), cxx_double(bl),
            th, fl, cxx_string(exp), tol))
    o.append("};")
    o.append("")
    o.append("static const CropCase kCropCases[] = {")
    for (name, src, fl, rot, cx, cy, cw, ch, exp) in crop_cases:
        o.append("    {%s, %s, %d, %s, %d, %d, %d, %d, %s}," % (
            cxx_string(name), cxx_string(src), fl, cxx_double(rot), cx, cy, cw, ch, cxx_string(exp)))
    o.append("};")
    o.append("")
    o.append("static const ThumbnailCase kThumbnailCases[] = {")
    for (name, src, ms, exp) in thumb_cases:
        o.append("    {%s, %s, %d, %s}," % (cxx_string(name), cxx_string(src), ms, cxx_string(exp)))
    o.append("};")
    o.append("")
    o.append("static const DetectCase kDetectCases[] = {")
    for (name, src, kind, mode) in detect_cases:
        o.append("    {%s, %s, %d, %d}," % (cxx_string(name), cxx_string(src), kind, mode))
    o.append("};")
    o.append("")
    o.append("} // namespace image_vectors")
    o.append("")
    o.append("#endif")
    return "\n".join(o) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_image_vectors.py",
        description="Independent generator of the image operation reference vectors: writes "
                    "core/tests/image_ops/image_vectors.hpp.")
    parser.add_argument("--check", action="store_true",
                        help="write nothing; exit 1 when the file is not what the generator makes")
    parser.add_argument("-o", metavar="FILE", default=DEFAULT_OUT, help="output file (default: the committed one)")
    args = parser.parse_args(argv)
    text = emit()
    path = os.path.normpath(args.o)
    if args.check:
        try:
            with open(path, "r", encoding="utf-8", newline="") as f:
                current = f.read()
        except OSError as e:
            print("gen_image_vectors.py: cannot read %s: %s" % (path, e), file=sys.stderr)
            return 1
        if current.replace("\r\n", "\n") != text:
            print("gen_image_vectors.py: %s is not what the generator writes" % path, file=sys.stderr)
            return 1
        print("gen_image_vectors.py: %s is up to date" % path)
        return 0
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("gen_image_vectors.py: wrote %s" % path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
