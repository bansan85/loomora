// The image operations of the functional UI (spec 004, T049): loomora_image_adjust (brightness,
// contrast, gamma, blur, grayscale, threshold, inversion), _crop_rotate (crop, rotation, flips),
// _thumbnail and _detect, on RGBA8 buffers through the public C API. The expected pixels come from
// tools/gen_image_vectors.py (image_vectors.hpp), an independent model of the definitions of
// core/include/loomora_image.h. The picture with EXIF orientation 6 of T049 belongs to the decoding
// of the UI (T058): the backend receives decoded, upright buffers and never reads metadata, so it
// is not tested here.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "image_vectors.hpp"

namespace {

typedef std::vector<std::uint8_t> Bytes;

struct Pic {
    int width;
    int height;
    Bytes px;
    Pic() : width(0), height(0) {}
};

int hex_value(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }

Pic picture(const char *name) {
    const std::size_t count = sizeof(image_vectors::kPictures) / sizeof(image_vectors::kPictures[0]);
    for (std::size_t i = 0; i < count; ++i) {
        const image_vectors::Picture &p = image_vectors::kPictures[i];
        if (std::strcmp(p.name, name) != 0)
            continue;
        Pic pic;
        pic.width = p.width;
        pic.height = p.height;
        const std::size_t n = std::strlen(p.hex) / 2;
        REQUIRE(n == static_cast<std::size_t>(p.width) * static_cast<std::size_t>(p.height) * 4);
        pic.px.resize(n);
        for (std::size_t k = 0; k < n; ++k)
            pic.px[k] = static_cast<std::uint8_t>(hex_value(p.hex[2 * k]) * 16 + hex_value(p.hex[2 * k + 1]));
        return pic;
    }
    FAIL("no picture named " << name);
    return Pic();
}

// Compares two pictures: the size, alpha exactly and the colour channels within `tolerance` levels.
void check_same(const Pic &got, const Pic &want, int tolerance, const char *what) {
    INFO(what);
    REQUIRE(got.width == want.width);
    REQUIRE(got.height == want.height);
    REQUIRE(got.px.size() == want.px.size());
    for (std::size_t k = 0; k < want.px.size(); ++k) {
        const int diff = std::abs(static_cast<int>(got.px[k]) - static_cast<int>(want.px[k]));
        const int allowed = (k % 4 == 3) ? 0 : tolerance;
        if (diff > allowed) {
            INFO("pixel " << k / 4 << " channel " << k % 4 << ": got " << static_cast<int>(got.px[k]) << ", expected "
                          << static_cast<int>(want.px[k]));
            REQUIRE(diff <= allowed);
        }
    }
}

std::size_t byte_count(int w, int h) { return static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4; }

Pic run_adjust(const Pic &in, double brightness, double contrast, double gamma, double blur, int threshold,
               unsigned flags) {
    Pic out;
    out.width = in.width;
    out.height = in.height;
    out.px.assign(in.px.size(), 0xAA);
    Bytes scratch(in.px.size(), 0x55);
    const int64_t n = loomora_image_adjust(&in.px[0], in.width, in.height, brightness, contrast, gamma, blur,
                                           threshold, flags, &out.px[0], out.px.size(), &scratch[0], scratch.size());
    REQUIRE(n == static_cast<int64_t>(in.px.size()));
    return out;
}

Pic run_crop(const Pic &in, unsigned flags, double rotation, int x, int y, int w, int h) {
    int ow = -1;
    int oh = -1;
    const int64_t need = loomora_image_crop_rotate(&in.px[0], in.width, in.height, flags, rotation, x, y, w, h, &ow,
                                                   &oh, nullptr, 0);
    REQUIRE(need > 0);
    REQUIRE(need == static_cast<int64_t>(byte_count(ow, oh)));
    Pic out;
    out.width = ow;
    out.height = oh;
    out.px.assign(static_cast<std::size_t>(need), 0xAA);
    int ow2 = -1;
    int oh2 = -1;
    REQUIRE(loomora_image_crop_rotate(&in.px[0], in.width, in.height, flags, rotation, x, y, w, h, &ow2, &oh2,
                                      &out.px[0], out.px.size()) == need);
    REQUIRE(ow2 == ow);
    REQUIRE(oh2 == oh);
    return out;
}

Pic run_thumbnail(const Pic &in, int max_side) {
    int ow = -1;
    int oh = -1;
    const int64_t need = loomora_image_thumbnail(&in.px[0], in.width, in.height, max_side, &ow, &oh, nullptr, 0);
    REQUIRE(need > 0);
    REQUIRE(need == static_cast<int64_t>(byte_count(ow, oh)));
    Pic out;
    out.width = ow;
    out.height = oh;
    out.px.assign(static_cast<std::size_t>(need), 0xAA);
    REQUIRE(loomora_image_thumbnail(&in.px[0], in.width, in.height, max_side, nullptr, nullptr, &out.px[0],
                                    out.px.size()) == need);
    return out;
}

bool starts_with(const char *s, const char *prefix) { return std::strncmp(s, prefix, std::strlen(prefix)) == 0; }

// The reference cases of an adjustment whose name starts with one of the prefixes (a NULL-terminated list).
int run_adjust_vectors(const char *const *prefixes) {
    int ran = 0;
    const std::size_t count = sizeof(image_vectors::kAdjustCases) / sizeof(image_vectors::kAdjustCases[0]);
    for (std::size_t i = 0; i < count; ++i) {
        const image_vectors::AdjustCase &c = image_vectors::kAdjustCases[i];
        bool wanted = false;
        for (const char *const *p = prefixes; *p != nullptr; ++p)
            wanted = wanted || starts_with(c.name, *p);
        if (!wanted)
            continue;
        const Pic in = picture(c.input);
        const Pic got = run_adjust(in, c.brightness, c.contrast, c.gamma, c.blur, c.threshold, c.flags);
        check_same(got, picture(c.expected), c.tolerance, c.name);
        ++ran;
    }
    return ran;
}

int run_crop_vectors(const char *const *prefixes) {
    int ran = 0;
    const std::size_t count = sizeof(image_vectors::kCropCases) / sizeof(image_vectors::kCropCases[0]);
    for (std::size_t i = 0; i < count; ++i) {
        const image_vectors::CropCase &c = image_vectors::kCropCases[i];
        bool wanted = false;
        for (const char *const *p = prefixes; *p != nullptr; ++p)
            wanted = wanted || starts_with(c.name, *p);
        if (!wanted)
            continue;
        const Pic got = run_crop(picture(c.input), static_cast<unsigned>(c.flags), c.rotation, c.crop_x, c.crop_y,
                                 c.crop_width, c.crop_height);
        check_same(got, picture(c.expected), 0, c.name);
        ++ran;
    }
    return ran;
}

// A picture filled by a function of the pixel.
Pic solid(int w, int h, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    Pic pic;
    pic.width = w;
    pic.height = h;
    pic.px.resize(byte_count(w, h));
    for (std::size_t k = 0; k < pic.px.size(); k += 4) {
        pic.px[k] = r;
        pic.px[k + 1] = g;
        pic.px[k + 2] = b;
        pic.px[k + 3] = a;
    }
    return pic;
}

} // namespace

TEST_CASE("image_ops.brightness", "[image_ops]") {
    const char *const prefixes[] = {"brightness", "identity", nullptr};
    CHECK(run_adjust_vectors(prefixes) == 4);
}

TEST_CASE("image_ops.contrast", "[image_ops]") {
    const char *const prefixes[] = {"contrast", nullptr};
    CHECK(run_adjust_vectors(prefixes) == 4);
}

TEST_CASE("image_ops.gamma", "[image_ops]") {
    const char *const prefixes[] = {"gamma", nullptr};
    CHECK(run_adjust_vectors(prefixes) == 2);
}

TEST_CASE("image_ops.blur", "[image_ops]") {
    const char *const prefixes[] = {"blur", nullptr};
    CHECK(run_adjust_vectors(prefixes) == 4);
}

TEST_CASE("image_ops.blur_impulse_spreads_to_its_box", "[image_ops]") {
    // Blur 1 has the box radii 0, 0 and 1: one 3 x 3 box over the impulse, each pixel of it (255 + 1) / 3 = 85 after the
    // horizontal pass, then (85 + 1) / 3 = 28 after the vertical pass. Everything else stays 0.
    Pic in;
    in.width = 5;
    in.height = 5;
    in.px.assign(5 * 5 * 4, 0);
    for (std::size_t i = 0; i < in.px.size(); i += 4)
        in.px[i + 3] = 255;
    in.px[(2 * 5 + 2) * 4] = 255;
    const Pic got = run_adjust(in, 0, 0, 1, 1.0, 128, 0);
    for (int y = 0; y < 5; ++y) {
        for (int x = 0; x < 5; ++x) {
            const bool box = x >= 1 && x <= 3 && y >= 1 && y <= 3;
            CHECK(got.px[(y * 5 + x) * 4] == (box ? 28 : 0));
        }
    }
}

TEST_CASE("image_ops.blur_maximum_flat", "[image_ops]") {
    // A blur of 100 (box radii near 100) keeps a flat picture as it is.
    const Pic in = solid(5, 4, 200, 100, 50, 255);
    const Pic got = run_adjust(in, 0, 0, 1, 100, 128, 0);
    CHECK(got.px == in.px);
}

TEST_CASE("image_ops.blur_maximum_narrow", "[image_ops]") {
    // The box radii exceed the picture: edge pixels repeat, so a flat picture stays flat.
    const Pic in = solid(3, 2, 200, 100, 50, 255);
    const Pic got = run_adjust(in, 0, 0, 1, 100, 128, 0);
    CHECK(got.px == in.px);
}

TEST_CASE("image_ops.blur_above_maximum_refused", "[image_ops]") {
    const Pic in = solid(5, 4, 200, 100, 50, 255);
    Bytes out(in.px.size(), 0x5A);
    Bytes scratch(in.px.size(), 0x55);
    CHECK(loomora_image_adjust(&in.px[0], in.width, in.height, 0, 0, 1, 100.5, 128, 0, &out[0], out.size(),
                               &scratch[0], scratch.size()) == LOOMORA_ERR_INVALID);
}

TEST_CASE("image_ops.grayscale", "[image_ops]") {
    const char *const prefixes[] = {"grayscale", nullptr};
    CHECK(run_adjust_vectors(prefixes) == 1);
}

TEST_CASE("image_ops.threshold", "[image_ops]") {
    const char *const prefixes[] = {"threshold", nullptr};
    CHECK(run_adjust_vectors(prefixes) == 3);
}

TEST_CASE("image_ops.inversion", "[image_ops]") {
    const char *const prefixes[] = {"inversion", nullptr};
    CHECK(run_adjust_vectors(prefixes) == 1);
}

TEST_CASE("image_ops.adjust_combined", "[image_ops]") {
    // The order of the steps: blur, grayscale, brightness / contrast / gamma, threshold, inversion.
    const char *const prefixes[] = {"all ", nullptr};
    CHECK(run_adjust_vectors(prefixes) == 2);
}

TEST_CASE("image_ops.crop_rectangular", "[image_ops]") {
    const char *const prefixes[] = {"rectangular crop", "crop beyond", "whole picture", nullptr};
    CHECK(run_crop_vectors(prefixes) == 4);
}

TEST_CASE("image_ops.crop_rotate refuses flag 4, which is not a known flag", "[image_ops]") {
    // Flag value 4 is refused, and nothing is written.
    const Pic a = picture("a 4x3");
    Bytes out(48, 0x5A);
    int ow = 0;
    int oh = 0;
    CHECK(loomora_image_crop_rotate(&a.px[0], 4, 3, 4, 0, 0, 0, 0, 0, &ow, &oh, nullptr, 0) ==
          LOOMORA_ERR_INVALID);
    CHECK(loomora_image_crop_rotate(&a.px[0], 4, 3, 4, 0, 0, 0, 0, 0, &ow, &oh, &out[0],
                                    out.size()) == LOOMORA_ERR_INVALID);
    CHECK(out == Bytes(48, 0x5A));
}

TEST_CASE("image_ops.rotate", "[image_ops]") {
    const char *const prefixes[] = {"rotate", "flip then rotate", nullptr};
    CHECK(run_crop_vectors(prefixes) == 9);
}

TEST_CASE("image_ops.flip", "[image_ops]") {
    const char *const prefixes[] = {"flip h", "flip v", "flip b", nullptr};
    CHECK(run_crop_vectors(prefixes) == 3);
}

TEST_CASE("image_ops.rotate_geometry", "[image_ops]") {
    // The canvas of a rotation, and a quarter turn of a known 2 x 1 picture: [A B] turns clockwise into [A / B].
    Pic p;
    p.width = 2;
    p.height = 1;
    const std::uint8_t px[8] = {10, 0, 0, 255, 20, 0, 0, 255};
    p.px.assign(px, px + 8);
    const Pic q = run_crop(p, 0, 90, 0, 0, 0, 0);
    REQUIRE(q.width == 1);
    REQUIRE(q.height == 2);
    CHECK(q.px[0] == 10);
    CHECK(q.px[4] == 20);
    const Pic r = run_crop(solid(6, 6, 1, 2, 3, 255), 0, 30, 0, 0, 0, 0);
    CHECK(r.width == 9);
    CHECK(r.height == 9);
    const Pic s = run_crop(solid(4, 4, 1, 2, 3, 255), 0, 360, 0, 0, 0, 0);
    CHECK(s.width == 4);
    CHECK(s.height == 4);
}

// The EXIF orientation of a picture is applied by the UI before the backend sees the pixels (the backend decodes no
// JPEG or PNG). A file marked orientation 6 stores its pixels sideways: the displayed picture is the stored one turned
// a quarter turn clockwise. The stored picture is generated (tools/gen_image_vectors.py), 32 x 16: a white top half, a
// black bottom half and a red marker at the top-left corner; the upright pictures are the reference vectors written
// from the definition of each tag value.
TEST_CASE("image_ops.exif_orientation_6", "[image_ops]") {
    const Pic stored = picture("exif stored 32x16");
    REQUIRE(stored.width == 32);
    REQUIRE(stored.height == 16);
    // The stored pixels, before the correction: the top half is white, the bottom half black.
    CHECK(stored.px[(8 * 32 + 20) * 4] == 0);
    CHECK(stored.px[(7 * 32 + 20) * 4] == 255);

    const Pic upright = run_crop(stored, 0, 90, 0, 0, 0, 0);
    REQUIRE(upright.width == 16);
    REQUIRE(upright.height == 32);
    // Turned clockwise, the top half becomes the right half: the left half is black, the right half white.
    CHECK(upright.px[(20 * 16 + 3) * 4] == 0);
    CHECK(upright.px[(20 * 16 + 12) * 4] == 255);
    check_same(upright, picture("expected exif 6"), 0, "orientation 6");
}

// The eight values of the tag as a flip then a quarter-turn multiple, the two operations of
// loomora_image_crop_rotate (the flip is applied first). Each result is compared with the independent reference.
TEST_CASE("image_ops.exif_orientation_all", "[image_ops]") {
    struct Orientation {
        const char *expected;
        unsigned flags;
        double rotation;
    };
    const Orientation table[] = {
        {"expected exif 1", 0, 0},
        {"expected exif 2", LOOMORA_IMAGE_FLIP_H, 0},
        {"expected exif 3", 0, 180},
        {"expected exif 4", LOOMORA_IMAGE_FLIP_V, 0},
        {"expected exif 5", LOOMORA_IMAGE_FLIP_V, 90},
        {"expected exif 6", 0, 90},
        {"expected exif 7", LOOMORA_IMAGE_FLIP_H, 90},
        {"expected exif 8", 0, 270},
    };
    const Pic stored = picture("exif stored 32x16");
    for (std::size_t i = 0; i < sizeof(table) / sizeof(table[0]); ++i) {
        const Pic got = run_crop(stored, table[i].flags, table[i].rotation, 0, 0, 0, 0);
        const bool turned = i >= 4; // the values 5 to 8 swap the width and the height
        CHECK(got.width == (turned ? 16 : 32));
        CHECK(got.height == (turned ? 32 : 16));
        check_same(got, picture(table[i].expected), 0, table[i].expected);
    }
}

TEST_CASE("image_ops.thumbnail_vectors", "[image_ops]") {
    const std::size_t count = sizeof(image_vectors::kThumbnailCases) / sizeof(image_vectors::kThumbnailCases[0]);
    REQUIRE(count == 7);
    for (std::size_t i = 0; i < count; ++i) {
        const image_vectors::ThumbnailCase &c = image_vectors::kThumbnailCases[i];
        check_same(run_thumbnail(picture(c.input), c.max_side), picture(c.expected), 0, c.name);
    }
}

TEST_CASE("image_ops.thumbnail_within_256", "[image_ops]") {
    // Within 256 x 256, the longest side exactly 256, the aspect ratio kept to half a pixel, a uniform picture
    // stays uniform, and a picture that already fits is not enlarged.
    const int sizes[][2] = {{600, 300}, {300, 1000}, {257, 256}, {256, 256}, {2000, 1500}, {1000, 3}, {3, 1000},
                            {1, 1}, {255, 100}, {100, 255}, {4096, 4096}};
    for (std::size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        const int w = sizes[i][0];
        const int h = sizes[i][1];
        INFO(w << " x " << h);
        const Pic in = solid(w, h, 200, 100, 50, 255);
        const Pic t = run_thumbnail(in, 256);
        CHECK(t.width <= 256);
        CHECK(t.height <= 256);
        CHECK(t.width >= 1);
        CHECK(t.height >= 1);
        const int longest = w > h ? w : h;
        if (longest <= 256) {
            CHECK(t.width == w);
            CHECK(t.height == h);
        } else {
            CHECK((t.width == 256 || t.height == 256));
            const long long cross = static_cast<long long>(t.width) * h - static_cast<long long>(t.height) * w;
            const bool clamped = t.width == 1 || t.height == 1;
            if (!clamped)
                CHECK(2 * (cross < 0 ? -cross : cross) <= longest);
        }
        for (std::size_t k = 0; k < t.px.size(); k += 4) {
            REQUIRE(t.px[k] == 200);
            REQUIRE(t.px[k + 1] == 100);
            REQUIRE(t.px[k + 2] == 50);
            REQUIRE(t.px[k + 3] == 255);
        }
    }
}

TEST_CASE("image_ops.detect", "[image_ops]") {
    // Type (solid shapes or photograph) and suggested mode (gray or colour) on the fixed pictures.
    const std::size_t count = sizeof(image_vectors::kDetectCases) / sizeof(image_vectors::kDetectCases[0]);
    REQUIRE(count == 15);
    for (std::size_t i = 0; i < count; ++i) {
        const image_vectors::DetectCase &c = image_vectors::kDetectCases[i];
        INFO(c.name);
        const Pic in = picture(c.input);
        int32_t type = -1;
        int32_t mode = -1;
        REQUIRE(loomora_image_detect(&in.px[0], in.width, in.height, &type, &mode) == 0);
        CHECK(type == c.type);
        CHECK(mode == c.mode);
    }
    CHECK(LOOMORA_IMAGE_TYPE_SOLID_SHAPES == 1);
    CHECK(LOOMORA_IMAGE_TYPE_PHOTOGRAPH == 2);
    CHECK(LOOMORA_IMAGE_MODE_GRAY == 1);
    CHECK(LOOMORA_IMAGE_MODE_COLOR == 2);
    const Pic in = picture("detect checker");
    CHECK(loomora_image_detect(&in.px[0], in.width, in.height, nullptr, nullptr) == 0);
}

TEST_CASE("image_ops.deterministic", "[image_ops]") {
    // Twice the same input gives the same bytes, whatever the output and scratch buffers held before.
    const Pic noise = picture("noise 16x16");
    const Pic a1 = run_adjust(noise, 10, 20, 1.5, 1.7, 100, LOOMORA_IMAGE_ADJ_GRAYSCALE | LOOMORA_IMAGE_ADJ_INVERT);
    Bytes input = noise.px;
    Bytes out(noise.px.size(), 0x00);
    Bytes scratch(noise.px.size(), 0xFF);
    REQUIRE(loomora_image_adjust(&input[0], 16, 16, 10, 20, 1.5, 1.7, 100,
                                 LOOMORA_IMAGE_ADJ_GRAYSCALE | LOOMORA_IMAGE_ADJ_INVERT, &out[0], out.size(),
                                 &scratch[0], scratch.size()) == static_cast<int64_t>(out.size()));
    CHECK(out == a1.px);
    CHECK(input == noise.px); // the input is never written

    const Pic c1 = run_crop(noise, LOOMORA_IMAGE_FLIP_H, 37.5, -2, 3, 20, 14);
    const Pic c2 = run_crop(noise, LOOMORA_IMAGE_FLIP_H, 37.5, -2, 3, 20, 14);
    CHECK(c1.px == c2.px);

    const Pic t1 = run_thumbnail(noise, 5);
    const Pic t2 = run_thumbnail(noise, 5);
    CHECK(t1.px == t2.px);
}

TEST_CASE("image_ops.buffer_convention", "[image_ops]") {
    const Pic a = picture("a 4x3");
    const int64_t n = 48;
    Bytes out(64, 0x5A);
    Bytes scratch(48, 0);

    // adjust: a length query, a buffer that is too small (nothing written), the exact size, a NULL out
    // with a cap that would hold the result.
    CHECK(loomora_image_adjust(&a.px[0], 4, 3, 0, 0, 1, 0, 128, 0, nullptr, 0, nullptr, 0) == n);
    CHECK(loomora_image_adjust(&a.px[0], 4, 3, 0, 0, 1, 2.0, 128, 0, nullptr, 0, nullptr, 0) == n);
    CHECK(loomora_image_adjust(&a.px[0], 4, 3, 0, 0, 1, 0, 128, 0, &out[0], 47, nullptr, 0) == n);
    CHECK(out == Bytes(64, 0x5A));
    CHECK(loomora_image_adjust(&a.px[0], 4, 3, 0, 0, 1, 0, 128, 0, &out[0], 48, nullptr, 0) == n);
    CHECK(std::memcmp(&out[0], &a.px[0], 48) == 0);
    CHECK(out[48] == 0x5A);
    CHECK(loomora_image_adjust(&a.px[0], 4, 3, 0, 0, 1, 0, 128, 0, nullptr, 48, nullptr, 0) == LOOMORA_ERR_INVALID);

    // The scratch buffer of the blur: required when writing, not for a query, never written when blur is 0.
    out.assign(64, 0x5A);
    CHECK(loomora_image_adjust(&a.px[0], 4, 3, 0, 0, 1, 1.0, 128, 0, &out[0], 48, nullptr, 0) == LOOMORA_ERR_CAPACITY);
    CHECK(loomora_image_adjust(&a.px[0], 4, 3, 0, 0, 1, 1.0, 128, 0, &out[0], 48, &scratch[0], 47) ==
          LOOMORA_ERR_CAPACITY);
    CHECK(out == Bytes(64, 0x5A));
    CHECK(loomora_image_adjust(&a.px[0], 4, 3, 0, 0, 1, 1.0, 128, 0, &out[0], 48, &scratch[0], 48) == n);

    // Invalid arguments are refused, never a crash.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const uint8_t *p = &a.px[0];
    uint8_t *o = &out[0];
    CHECK(loomora_image_adjust(nullptr, 4, 3, 0, 0, 1, 0, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 0, 3, 0, 0, 1, 0, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, -1, 0, 0, 1, 0, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 32769, 1, 0, 0, 1, 0, 128, 0, nullptr, 0, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 32768, 32768, 0, 0, 1, 0, 128, 0, nullptr, 0, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 100.5, 0, 1, 0, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, -100.5, 1, 0, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, 0, 0.05, 0, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, 0, 3.5, 0, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, 0, 1, -1, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, 0, 1, 100.5, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, 0, 1, 0, 256, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, 0, 1, 0, -1, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, 0, 1, 0, 128, 8, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, nan, 0, 1, 0, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, 0, nan, 0, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_adjust(p, 4, 3, 0, 0, 1, inf, 128, 0, o, 64, nullptr, 0) == LOOMORA_ERR_INVALID);

    // crop_rotate: the size is reported on a query, a small buffer is untouched, the arguments are checked.
    int ow = 0;
    int oh = 0;
    out.assign(64, 0x5A);
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, 90, 0, 0, 0, 0, &ow, &oh, nullptr, 0) == n);
    CHECK(ow == 3);
    CHECK(oh == 4);
    ow = oh = 0;
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, 0, 1, 1, 2, 2, &ow, &oh, o, 15) == 16);
    CHECK(ow == 2);
    CHECK(oh == 2);
    CHECK(out == Bytes(64, 0x5A));
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, 0, 1, 1, 2, 2, nullptr, nullptr, o, 16) == 16);
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, 0, 1, 1, 2, 2, nullptr, nullptr, nullptr, 16) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_crop_rotate(nullptr, 4, 3, 0, 0, 0, 0, 0, 0, nullptr, nullptr, nullptr, 0) ==
          LOOMORA_ERR_INVALID);
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, 0, 0, 0, 0, 5, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, 0, 0, 0, 5, 0, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, 0, 0, 0, -2, 2, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, 0, 0, 0, 32768, 32768, nullptr, nullptr, nullptr, 0) ==
          LOOMORA_ERR_INVALID);
    CHECK(loomora_image_crop_rotate(p, 4, 3, 8, 0, 0, 0, 0, 0, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, nan, 0, 0, 0, 0, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_crop_rotate(p, 4, 3, 0, inf, 0, 0, 0, 0, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);

    // thumbnail.
    ow = oh = 0;
    CHECK(loomora_image_thumbnail(p, 4, 3, 2, &ow, &oh, nullptr, 0) == 16);
    CHECK(ow == 2);
    CHECK(oh == 2);
    CHECK(loomora_image_thumbnail(p, 4, 3, 2, nullptr, nullptr, o, 15) == 16);
    CHECK(loomora_image_thumbnail(nullptr, 4, 3, 2, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_thumbnail(p, 4, 3, 0, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_thumbnail(p, 4, 3, 4097, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_thumbnail(p, 0, 3, 2, nullptr, nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);

    // detect.
    int32_t type = 0;
    int32_t mode = 0;
    CHECK(loomora_image_detect(nullptr, 4, 3, &type, &mode) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_detect(p, 4, 0, &type, &mode) == LOOMORA_ERR_INVALID);
    CHECK(loomora_image_detect(p, 40000, 3, &type, &mode) == LOOMORA_ERR_INVALID);
}
