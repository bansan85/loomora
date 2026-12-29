// Path computation, preview and thumbnail (spec 006, T048, FR-008; research D10, D11; contracts/c-api-path.md).
// Public C API (loomora_path.h) only, plus zlib (third_party/zlib) to inflate the thumbnail's IDAT, and the preview
// and PNG headers for the two cases that need a drawing of their own (the side of a segment, the 64 KiB fallback).
// Expected values are derived from the contract and the reference fixture, not from the implementation:
//   - the frame is a 500 mm circle; its bounding box is the canvas, the frame origin is the centre, X to the
//     right, Y up (requirements §4, research D2), so the top row of a w x h drawing is Y = +250 mm;
//   - the nails are on a 240 mm circle at angles 2 pi i / N (fixture, N = 24), 2 mm in diameter; the string between
//     consecutive steps is the tangent of their nail circles of radius 1 mm + 0.1 mm (half the 0.2 mm string), on
//     the side of each rotation (research D5), not the chord between the nail centres;
//   - the drawing starts from the support colour (white here, alpha 255 everywhere); the spool is #101010 with
//     opacity 0.6 (fixture), so one layer of string gives 255 - 0.6 * (255 - 16) = 111.6, i.e. about 112 (a
//     tolerance of 2 covers the rounding),
//     and no painted pixel is darker than the spool colour (16) or lighter than one layer;
//   - a pixel farther than 3 px from every segment is white; each segment has a painted pixel near its middle;
//   - a three-step drawing at 256 px is a nearly empty image: its PNG is far below 64 KiB, so its width is 256.
// Fails until the preview (T052) and the C API (T053) exist. The tolerances are in pixels and documented below.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <zlib.h>

#include "../../include/loomora.h"
#include "fixtures/reference_project.hpp"
#include "path/png.hpp"
#include "path/preview.hpp"

#ifndef LOOMORA_PATH_TEST_PROJECT
#define LOOMORA_PATH_TEST_PROJECT "path-preview.loomora"
#endif

namespace {

namespace fx = path_reference;

const std::uint32_t kThreeSteps = 2;   // start + two segments
const std::uint32_t kDenseLines = 3000; // the default line count: a dense drawing
const std::uint64_t kAvailableBytes = 512ull * 1024ull * 1024ull;
const double kFramePx = 500.0;         // bounding box of the frame in millimetres
const double kNearPx = 3.0;            // a pixel farther than this from every segment is white
const double kMidPx = 1.5;             // a painted pixel this close to a segment's middle shows the segment
const double kReachMm = 1.1;           // nail radius (1 mm) plus half the string diameter (0.1 mm)
const int kSpoolGrey = 16;             // #101010
const int kOneLayer = 112;             // 255 - 0.6 * (255 - 16) = 111.6, rounded; tolerance 2
const double kNailDiscMm = 1.0;        // radius of a nail of the reference layout: 2 mm in diameter (fixture)
const int kNailGrey = 128;             // a nail is an opaque grey disc (preview.hpp)

struct Pt {
    double x;
    double y;
};

struct Segment {
    Pt a;
    Pt b;
};

// Nail i of the layout in millimetres, as the fixture places it.
Pt nail_mm(std::uint32_t i, std::uint32_t count) {
    const double a = 2.0 * fx::kPi * i / count;
    Pt p;
    p.x = fx::round3(fx::kNailRadiusMm * std::cos(a));
    p.y = fx::round3(fx::kNailRadiusMm * std::sin(a));
    return p;
}

// Frame millimetres to pixels of a drawing w pixels wide (square): the bounding box fills the drawing.
Pt to_px(Pt mm, double w) {
    const double s = w / kFramePx;
    Pt p;
    p.x = (mm.x + fx::kFrameRadiusMm) * s;
    p.y = (fx::kFrameRadiusMm - mm.y) * s;
    return p;
}

// The centres of the nails of the reference layout of `count` nails, in millimetres.
std::vector<Pt> nails_mm(std::uint32_t count) {
    std::vector<Pt> nails;
    for (std::uint32_t i = 0; i < count; ++i)
        nails.push_back(nail_mm(i, count));
    return nails;
}

// True when the centre of a pixel lies within reach_px pixels of one of the nails (centres in pixels).
bool near_nail(Pt centre, const std::vector<Pt> &nails_px, double reach_px) {
    for (std::size_t k = 0; k < nails_px.size(); ++k) {
        const double dx = centre.x - nails_px[k].x;
        const double dy = centre.y - nails_px[k].y;
        if (std::sqrt(dx * dx + dy * dy) <= reach_px)
            return true;
    }
    return false;
}

double distance_to_segment(Pt p, Pt a, Pt b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0.0;
    t = std::max(0.0, std::min(1.0, t));
    const double qx = a.x + t * dx - p.x;
    const double qy = a.y + t * dy - p.y;
    return std::sqrt(qx * qx + qy * qy);
}

// The string from nail c1 (rotation rot1) to nail c2 (rotation rot2) in millimetres, both nails of radius kReachMm
// (research D5). The normal m of the tangent line at c1 satisfies m . u = s / d, with s = 0 for equal rotations
// (external tangent: the string reaches c2 at c2 + kReachMm m) and s = 2 kReachMm otherwise (internal tangent: at
// c2 - kReachMm m). The sign of h is + for a clockwise departure (rotation 0) and - for a counter-clockwise one.
Segment tangent_mm(Pt c1, unsigned rot1, Pt c2, unsigned rot2) {
    const double dx = c2.x - c1.x;
    const double dy = c2.y - c1.y;
    const double d = std::sqrt(dx * dx + dy * dy);
    const bool external = rot1 == rot2;
    const double s = external ? 0.0 : 2.0 * kReachMm;
    const double h = (rot1 == 0 ? 1.0 : -1.0) * std::sqrt(d * d - s * s) / d;
    const double ux = dx / d;
    const double uy = dy / d;
    const double k = s / d;
    const double mx = k * ux - h * uy;
    const double my = k * uy + h * ux;
    const double sign = external ? 1.0 : -1.0;
    Segment out;
    out.a.x = c1.x + kReachMm * mx;
    out.a.y = c1.y + kReachMm * my;
    out.b.x = c2.x + sign * kReachMm * mx;
    out.b.y = c2.y + sign * kReachMm * my;
    return out;
}

// The string of a sequence of steps, in millimetres: one tangent segment per pair of consecutive steps.
std::vector<Segment> segments_of(const std::vector<loomora_step> &steps, std::uint32_t nail_count) {
    std::vector<Segment> segments;
    for (std::size_t i = 1; i < steps.size(); ++i) {
        segments.push_back(tangent_mm(nail_mm(steps[i - 1].nail, nail_count), steps[i - 1].rotation,
                                      nail_mm(steps[i].nail, nail_count), steps[i].rotation));
    }
    return segments;
}

// The reference project with 24 nails, saved and opened through the C API.
loomora_project *open_reference(fx::Ids *ids) {
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, fx::kSmallNailCount, ids, "Path preview") == 0);
    const int32_t saved = fx::save_project(editor, LOOMORA_PATH_TEST_PROJECT);
    loomora_editor_close(editor);
    REQUIRE(saved == 0);

    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(LOOMORA_PATH_TEST_PROJECT, nullptr, nullptr, &project, &report);
    loomora_report_free(report);
    REQUIRE(rc == 0);
    REQUIRE(project != nullptr);
    return project;
}

std::string request_json(const fx::Ids &ids, std::uint32_t lines) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) + "]," +
           "\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\",\"engine\":\"auto\"," +
           "\"line_count\":" + fx::uint_text(lines) + ",\"max_length_m\":300,\"error_threshold_pct\":0," +
           "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\"," +
           "\"start_nail\":null}";
}

// 64 x 64 opaque grey gradient, dark at the top left (the same as test_job_chunks).
std::vector<std::uint8_t> gradient_pixels() {
    const std::uint32_t side = 64;
    std::vector<std::uint8_t> rgba(side * side * 4);
    for (std::uint32_t y = 0; y < side; ++y) {
        for (std::uint32_t x = 0; x < side; ++x) {
            const std::uint8_t v = static_cast<std::uint8_t>((x + y) * 255 / (2 * (side - 1)));
            std::uint8_t *p = &rgba[(y * side + x) * 4];
            p[0] = v;
            p[1] = v;
            p[2] = v;
            p[3] = 255;
        }
    }
    return rgba;
}

// 64 x 64 opaque pseudo-random grey (a fixed linear congruential sequence): a dense drawing.
std::vector<std::uint8_t> noise_pixels() {
    const std::uint32_t side = 64;
    std::vector<std::uint8_t> rgba(side * side * 4);
    std::uint32_t s = 12345u;
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        s = s * 1103515245u + 12345u;
        const std::uint8_t v = static_cast<std::uint8_t>((s >> 16) & 255u);
        rgba[i] = v;
        rgba[i + 1] = v;
        rgba[i + 2] = v;
        rgba[i + 3] = 255;
    }
    return rgba;
}

loomora_path_job *create_job(const loomora_project *project, const fx::Ids &ids, std::uint32_t lines,
                             const std::vector<std::uint8_t> &target) {
    const std::string json = request_json(ids, lines);
    loomora_path_job *job = nullptr;
    const int32_t rc = loomora_path_job_create(project, json.c_str(), &target[0], 64, 64, kAvailableBytes, &job);
    REQUIRE(rc == 0);
    REQUIRE(job != nullptr);
    return job;
}

std::vector<loomora_step> steps_of(const loomora_path_job *job) {
    const int64_t count = loomora_path_job_step_count(job);
    REQUIRE(count >= 0);
    std::vector<loomora_step> out(static_cast<std::size_t>(count));
    if (count > 0)
        REQUIRE(loomora_path_job_read_steps(job, 0, out.size(), &out[0]) == count);
    return out;
}

// The preview: the size query (NULL buffer), then the drawing into a buffer of the size needed.
std::vector<std::uint8_t> preview_of(const loomora_path_job *job, std::uint32_t max_side, uint32_t *w, uint32_t *h) {
    const int64_t needed = loomora_path_job_preview(job, max_side, nullptr, 0, w, h);
    REQUIRE(needed > 0);
    REQUIRE(needed == static_cast<int64_t>(*w) * static_cast<int64_t>(*h) * 4);
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(needed));
    uint32_t w2 = 0;
    uint32_t h2 = 0;
    REQUIRE(loomora_path_job_preview(job, max_side, &rgba[0], rgba.size(), &w2, &h2) == needed);
    REQUIRE(w2 == *w);
    REQUIRE(h2 == *h);
    return rgba;
}

// True when a painted pixel (not white) has its centre within radius of the point.
bool painted_near(const std::vector<std::uint8_t> &rgba, uint32_t w, uint32_t h, Pt at, double radius) {
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const std::uint8_t *p = &rgba[(static_cast<std::size_t>(y) * w + x) * 4];
            if (p[0] == 255 && p[1] == 255 && p[2] == 255)
                continue;
            const double dx = x + 0.5 - at.x;
            const double dy = y + 0.5 - at.y;
            if (std::sqrt(dx * dx + dy * dy) <= radius)
                return true;
        }
    }
    return false;
}

// Checks an RGBA8 drawing of the segments and the nails (millimetres) of size w x h: on white, the strings in the spool
// colour, over the nails in grey. A painted pixel near a string has its brightest channel at most `lightest` (one layer of
// string at full resolution, white for an averaged drawing), or any value up to white at a nail. A pixel far from every
// string is white, or grey at a nail. Returns true when a painted pixel is one layer of string (kOneLayer).
bool check_drawing(const std::vector<std::uint8_t> &rgba, uint32_t w, uint32_t h,
                   const std::vector<Segment> &segments, int lightest, const std::vector<Pt> &nails) {
    REQUIRE(rgba.size() == static_cast<std::size_t>(w) * h * 4);
    std::vector<Segment> px(segments.size());
    for (std::size_t k = 0; k < segments.size(); ++k) {
        px[k].a = to_px(segments[k].a, w);
        px[k].b = to_px(segments[k].b, w);
    }
    std::vector<Pt> nails_px(nails.size());
    for (std::size_t k = 0; k < nails.size(); ++k)
        nails_px[k] = to_px(nails[k], w);
    // A pixel whose centre is within one pixel of a nail disc may hold the nail, averaged or not.
    const double nail_reach_px = kNailDiscMm * w / kFramePx + 1.0;
    std::size_t painted = 0;
    std::size_t far_violations = 0;
    std::size_t alpha_violations = 0;
    std::size_t colour_violations = 0;
    bool one_layer = false;
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const std::uint8_t *p = &rgba[(static_cast<std::size_t>(y) * w + x) * 4];
            Pt centre;
            centre.x = x + 0.5;
            centre.y = y + 0.5;
            double d = 1e9;
            for (std::size_t k = 0; k < px.size(); ++k)
                d = std::min(d, distance_to_segment(centre, px[k].a, px[k].b));
            if (p[3] != 255)
                ++alpha_violations;
            const bool white = p[0] == 255 && p[1] == 255 && p[2] == 255;
            const bool grey = p[0] == p[1] && p[1] == p[2];
            const bool at_nail = near_nail(centre, nails_px, nail_reach_px);
            if (d > kNearPx) {
                // Far from the strings: white, or the grey of a nail (no darker than the nail colour).
                if (!white && !(at_nail && grey && p[0] >= kNailGrey - 1))
                    ++far_violations;
                continue;
            }
            if (white)
                continue;
            ++painted;
            if (p[0] != p[1] || p[1] != p[2])
                ++colour_violations; // the spool and the nail are grey
            const int brightest = at_nail ? 255 : lightest;
            if (p[0] < kSpoolGrey - 1 || p[0] > brightest)
                ++colour_violations;
            if (p[0] >= kOneLayer - 2 && p[0] <= kOneLayer + 2)
                one_layer = true;
        }
    }
    CHECK(alpha_violations == 0);
    CHECK(far_violations == 0);
    CHECK(colour_violations == 0);
    REQUIRE(painted > 0);
    // Every segment is drawn: a painted pixel lies at its middle.
    for (std::size_t k = 0; k < px.size(); ++k) {
        Pt mid;
        mid.x = (px[k].a.x + px[k].b.x) / 2.0;
        mid.y = (px[k].a.y + px[k].b.y) / 2.0;
        INFO("segment " << k);
        REQUIRE(painted_near(rgba, w, h, mid, kMidPx));
    }
    return one_layer;
}

// The PNG of the thumbnail, decoded: the chunks, the IDAT inflated with zlib, the filters undone, RGBA8 output.
struct Png {
    uint32_t width;
    uint32_t height;
    int colour;
    std::vector<std::uint8_t> rgba;
};

uint32_t be32(const std::uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

int paeth(int a, int b, int c) {
    const int p = a + b - c;
    const int pa = std::abs(p - a);
    const int pb = std::abs(p - b);
    const int pc = std::abs(p - c);
    if (pa <= pb && pa <= pc)
        return a;
    return pb <= pc ? b : c;
}

Png decode_png(const std::vector<std::uint8_t> &png) {
    static const std::uint8_t signature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    REQUIRE(png.size() > 8 + 12);
    REQUIRE(std::memcmp(&png[0], signature, 8) == 0);

    Png out;
    out.width = 0;
    out.height = 0;
    out.colour = 0;
    bool seen_header = false;
    bool seen_end = false;
    std::vector<std::uint8_t> idat;
    std::size_t pos = 8;
    while (!seen_end && pos + 12 <= png.size()) {
        const uint32_t length = be32(&png[pos]);
        const char *type = reinterpret_cast<const char *>(&png[pos + 4]);
        REQUIRE(pos + 12 + static_cast<std::size_t>(length) <= png.size());
        const std::uint8_t *data = &png[pos + 8];
        if (std::memcmp(type, "IHDR", 4) == 0) {
            REQUIRE(length == 13);
            out.width = be32(data);
            out.height = be32(data + 4);
            REQUIRE(data[8] == 8); // bit depth
            REQUIRE((data[9] == 6 || data[9] == 2)); // RGBA or RGB
            out.colour = data[9];
            seen_header = true;
        } else if (std::memcmp(type, "IDAT", 4) == 0) {
            idat.insert(idat.end(), data, data + length);
        } else if (std::memcmp(type, "IEND", 4) == 0) {
            seen_end = true;
        }
        pos += 12 + static_cast<std::size_t>(length);
    }
    REQUIRE(seen_header);
    REQUIRE(seen_end);
    REQUIRE(pos == png.size());
    REQUIRE(!idat.empty());

    // Inflate: each row is a filter byte and the pixels.
    const int bpp = out.colour == 6 ? 4 : 3;
    const std::size_t stride = static_cast<std::size_t>(out.width) * bpp;
    const std::size_t expected = static_cast<std::size_t>(out.height) * (stride + 1);
    std::vector<std::uint8_t> raw(expected);
    z_stream zs;
    std::memset(&zs, 0, sizeof zs);
    REQUIRE(inflateInit(&zs) == Z_OK);
    zs.next_in = &idat[0];
    zs.avail_in = static_cast<uInt>(idat.size());
    zs.next_out = &raw[0];
    zs.avail_out = static_cast<uInt>(raw.size());
    const int rc = inflate(&zs, Z_FINISH);
    const uLong produced = zs.total_out;
    inflateEnd(&zs);
    REQUIRE(rc == Z_STREAM_END);
    REQUIRE(produced == expected);

    // Undo the filters (PNG spec, section 9).
    std::vector<std::uint8_t> pix(stride * out.height);
    for (std::size_t y = 0; y < out.height; ++y) {
        const std::size_t row = y * (stride + 1);
        const int type = raw[row];
        REQUIRE(type <= 4);
        for (std::size_t i = 0; i < stride; ++i) {
            const int x = raw[row + 1 + i];
            const int a = i >= static_cast<std::size_t>(bpp) ? pix[y * stride + i - bpp] : 0;
            const int b = y > 0 ? pix[(y - 1) * stride + i] : 0;
            const int c = (y > 0 && i >= static_cast<std::size_t>(bpp)) ? pix[(y - 1) * stride + i - bpp] : 0;
            int predictor = 0;
            if (type == 1)
                predictor = a;
            else if (type == 2)
                predictor = b;
            else if (type == 3)
                predictor = (a + b) / 2;
            else if (type == 4)
                predictor = paeth(a, b, c);
            pix[y * stride + i] = static_cast<std::uint8_t>((x + predictor) & 255);
        }
    }

    out.rgba.resize(static_cast<std::size_t>(out.width) * out.height * 4);
    for (std::size_t i = 0; i < static_cast<std::size_t>(out.width) * out.height; ++i) {
        out.rgba[i * 4] = pix[i * bpp];
        out.rgba[i * 4 + 1] = pix[i * bpp + 1];
        out.rgba[i * 4 + 2] = pix[i * bpp + 2];
        out.rgba[i * 4 + 3] = bpp == 4 ? pix[i * bpp + 3] : 255;
    }
    return out;
}

// The thumbnail: the size query, the PNG, and a second call that gives the same bytes.
std::vector<std::uint8_t> thumbnail_of(const loomora_path_job *job) {
    const int64_t needed = loomora_path_job_thumbnail_png(job, nullptr, 0);
    REQUIRE(needed > 0);
    REQUIRE(needed <= 65536);
    std::vector<std::uint8_t> png(static_cast<std::size_t>(needed));
    REQUIRE(loomora_path_job_thumbnail_png(job, &png[0], png.size()) == needed);
    std::vector<std::uint8_t> again(static_cast<std::size_t>(needed));
    REQUIRE(loomora_path_job_thumbnail_png(job, &again[0], again.size()) == needed);
    REQUIRE(again == png);
    return png;
}

} // namespace

TEST_CASE("path preview: a three-step sequence is drawn on white in the spool colour, within max_side", "[path]") {
    fx::Ids ids = fx::Ids();
    loomora_project *project = open_reference(&ids);
    loomora_path_job *job = create_job(project, ids, kThreeSteps, gradient_pixels());
    REQUIRE(loomora_path_job_advance(job, kThreeSteps, nullptr, nullptr) == 0);

    // Three steps: the start, then one segment per following step.
    const std::vector<loomora_step> steps = steps_of(job);
    REQUIRE(steps.size() == 3);
    REQUIRE(steps[0].type == 1);
    REQUIRE(steps[1].type == 0);
    REQUIRE(steps[2].type == 0);
    const std::vector<Segment> segments = segments_of(steps, ids.nails);

    uint32_t w = 0;
    uint32_t h = 0;
    const std::vector<std::uint8_t> rgba = preview_of(job, 256, &w, &h);
    REQUIRE(w > 0);
    REQUIRE(h > 0);
    REQUIRE(std::max(w, h) <= 256);
    REQUIRE(w == h); // the frame bounding box is square
    check_drawing(rgba, w, h, segments, 255, nails_mm(ids.nails)); // averaged over the canvas: lighter than one layer

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path preview: the size query, the capacity and the determinism", "[path]") {
    fx::Ids ids = fx::Ids();
    loomora_project *project = open_reference(&ids);
    loomora_path_job *job = create_job(project, ids, kThreeSteps, gradient_pixels());
    REQUIRE(loomora_path_job_advance(job, kThreeSteps, nullptr, nullptr) == 0);

    // A smaller maximum side gives a drawing whose longer side is at most that maximum.
    uint32_t w = 0;
    uint32_t h = 0;
    const std::vector<std::uint8_t> small = preview_of(job, 100, &w, &h);
    REQUIRE(std::max(w, h) <= 100);
    REQUIRE(small.size() == static_cast<std::size_t>(w) * h * 4);

    // A buffer one byte short returns LOOMORA_ERR_CAPACITY; the size query gave the count needed.
    std::vector<std::uint8_t> short_buffer(small.size() - 1);
    uint32_t w2 = 0;
    uint32_t h2 = 0;
    REQUIRE(loomora_path_job_preview(job, 100, &short_buffer[0], short_buffer.size(), &w2, &h2) == LOOMORA_ERR_CAPACITY);

    // Two calls with the same job give the same pixels.
    uint32_t w3 = 0;
    uint32_t h3 = 0;
    const std::vector<std::uint8_t> again = preview_of(job, 100, &w3, &h3);
    REQUIRE(w3 == w);
    REQUIRE(h3 == h);
    REQUIRE(again == small);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path thumbnail: a PNG of at most 64 KiB whose IDAT inflates to the drawing", "[path]") {
    fx::Ids ids = fx::Ids();
    loomora_project *project = open_reference(&ids);
    loomora_path_job *job = create_job(project, ids, kThreeSteps, gradient_pixels());
    REQUIRE(loomora_path_job_advance(job, kThreeSteps, nullptr, nullptr) == 0);

    const std::vector<std::uint8_t> png = thumbnail_of(job);
    REQUIRE(png.size() <= 65536);

    // A buffer one byte short returns LOOMORA_ERR_CAPACITY.
    std::vector<std::uint8_t> short_buffer(png.size() - 1);
    REQUIRE(loomora_path_job_thumbnail_png(job, &short_buffer[0], short_buffer.size()) == LOOMORA_ERR_CAPACITY);

    // Three steps: the 256 px drawing is far below 64 KiB, so it is the one kept (no fallback).
    const Png decoded = decode_png(png);
    REQUIRE(decoded.width == decoded.height);
    REQUIRE(decoded.width == 256);
    const std::vector<loomora_step> steps = steps_of(job);
    REQUIRE(steps.size() == 3);
    check_drawing(decoded.rgba, decoded.width, decoded.height, segments_of(steps, ids.nails), 255, nails_mm(ids.nails));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path thumbnail: a dense job drawing stays within 64 KiB at 256, 128 or 64 px", "[path]") {
    fx::Ids ids = fx::Ids();
    loomora_project *project = open_reference(&ids);
    loomora_path_job *job = create_job(project, ids, kDenseLines, noise_pixels());
    REQUIRE(loomora_path_job_advance(job, kDenseLines, nullptr, nullptr) == 0);

    // The fallback rule: 256 px, then 128 px, then 64 px while the PNG is larger than 64 KiB. Whichever size is kept,
    // the PNG is at most 64 KiB and its drawing has the width of its IHDR.
    const std::vector<std::uint8_t> png = thumbnail_of(job);
    REQUIRE(png.size() <= 65536);
    const Png decoded = decode_png(png);
    INFO("thumbnail width " << decoded.width);
    REQUIRE(decoded.width == decoded.height);
    REQUIRE((decoded.width == 256 || decoded.width == 128 || decoded.width == 64));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

namespace {

// Two nails at (-50, 0) and (50, 0) mm, radius 1 mm, joined by one string segment with the given rotations (0 CW,
// 1 CCW), drawn at 1000 px: 2 px per millimetre, the top row is Y = +250 mm. The support colour is the grey `grey`
// on every channel (white by default).
loomora::path::PreviewImage two_nail_drawing(unsigned rot1, unsigned rot2, std::uint8_t grey = 255) {
    loomora::path::PreviewVisit a;
    a.nail = loomora::path::PreviewPoint{-50.0, 0.0, 1.0};
    a.rotation = static_cast<loomora::path::Rotation>(rot1);
    loomora::path::PreviewVisit b;
    b.nail = loomora::path::PreviewPoint{50.0, 0.0, 1.0};
    b.rotation = static_cast<loomora::path::Rotation>(rot2);
    loomora::path::PreviewInput in;
    in.visits.push_back(a);
    in.visits.push_back(b);
    in.string_diameter_mm = 0.2;
    in.half_width_mm = 250.0;
    in.half_height_mm = 250.0;
    in.spool_rgb[0] = in.spool_rgb[1] = in.spool_rgb[2] = 16;
    in.background_rgb[0] = in.background_rgb[1] = in.background_rgb[2] = grey;
    in.alpha = 0.6;
    return loomora::path::make_preview(in, 1000);
}

bool painted_at(const loomora::path::PreviewImage &img, std::uint32_t x, std::uint32_t y) {
    const std::uint8_t *p = &img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4];
    return !(p[0] == 255 && p[1] == 255 && p[2] == 255);
}

} // namespace

TEST_CASE("path preview: the string is the tangent of the nail circles, on the side of each rotation", "[path]") {
    // The tangent leaves a clockwise nail on its top side (Y = +1.1 mm, row 497) when it goes to the right, and a
    // counter-clockwise one on the bottom side (row 502). The chord between the centres (row 500) is not drawn. A
    // clockwise then counter-clockwise pair gives an internal tangent that crosses the middle (rows 499 or 500).
    const loomora::path::PreviewImage cw = two_nail_drawing(0, 0);
    REQUIRE(painted_at(cw, 500, 497));
    REQUIRE_FALSE(painted_at(cw, 500, 500));
    REQUIRE_FALSE(painted_at(cw, 500, 502));

    const loomora::path::PreviewImage ccw = two_nail_drawing(1, 1);
    REQUIRE(painted_at(ccw, 500, 502));
    REQUIRE_FALSE(painted_at(ccw, 500, 500));
    REQUIRE_FALSE(painted_at(ccw, 500, 497));

    const loomora::path::PreviewImage internal = two_nail_drawing(0, 1);
    REQUIRE((painted_at(internal, 500, 499) || painted_at(internal, 500, 500)));
    REQUIRE_FALSE(painted_at(internal, 500, 497));
}

TEST_CASE("path preview: the drawing starts from the support colour, not from white", "[path]") {
    // No string: every pixel is the support colour (32, 64, 96), opaque.
    loomora::path::PreviewInput blank;
    blank.string_diameter_mm = 0.2;
    blank.half_width_mm = 250.0;
    blank.half_height_mm = 250.0;
    blank.spool_rgb[0] = blank.spool_rgb[1] = blank.spool_rgb[2] = 16;
    blank.background_rgb[0] = 32;
    blank.background_rgb[1] = 64;
    blank.background_rgb[2] = 96;
    blank.alpha = 0.6;
    const loomora::path::PreviewImage image = loomora::path::make_preview(blank, 4);
    REQUIRE(image.rgba.size() == static_cast<std::size_t>(image.width) * image.height * 4u);
    std::size_t wrong = 0;
    for (std::size_t p = 0; p < image.rgba.size(); p += 4)
        if (image.rgba[p] != 32 || image.rgba[p + 1] != 64 || image.rgba[p + 2] != 96 || image.rgba[p + 3] != 255)
            ++wrong;
    CHECK(wrong == 0);

    // The same string on a grey support of 32: one layer keeps tau = 1 - 0.6 (1 - 16/255) = 0.43765 of each channel,
    // so the crossed pixel is 32 * 0.43765 = 14.0, rounded to 14, and an uncrossed one stays the support colour.
    const loomora::path::PreviewImage grey = two_nail_drawing(0, 0, 32);
    CHECK(grey.rgba[(497 * grey.width + 500) * 4] == 14);
    CHECK(grey.rgba[(500 * grey.width + 500) * 4] == 32);
}

namespace {

// 80000 pseudo-random segments on the frame (a fixed linear congruential sequence, random rotations), with a low
// alpha so that the layer counts stay distinct: the 256 px drawing gives a PNG of about 69.6 KB, above 64 KiB.
loomora::path::PreviewInput noisy_input() {
    loomora::path::PreviewInput in;
    std::uint32_t s = 777u;
    for (std::uint32_t i = 0; i < 80000u; ++i) {
        s = s * 1103515245u + 12345u;
        const double x = static_cast<double>((s >> 8) % 50001u) / 100.0 - 250.0;
        s = s * 1103515245u + 12345u;
        const double y = static_cast<double>((s >> 8) % 50001u) / 100.0 - 250.0;
        s = s * 1103515245u + 12345u;
        loomora::path::PreviewVisit v;
        v.nail = loomora::path::PreviewPoint{x, y, 1.0};
        v.rotation = static_cast<loomora::path::Rotation>((s >> 16) & 1u);
        in.visits.push_back(v);
    }
    in.string_diameter_mm = 0.2;
    in.half_width_mm = 250.0;
    in.half_height_mm = 250.0;
    in.spool_rgb[0] = in.spool_rgb[1] = in.spool_rgb[2] = 16;
    in.background_rgb[0] = in.background_rgb[1] = in.background_rgb[2] = 255;
    in.alpha = 0.005;
    return in;
}

} // namespace

TEST_CASE("path thumbnail: a drawing whose 256 px PNG exceeds 64 KiB falls back to 128 px or 64 px", "[path]") {
    const loomora::path::PreviewInput in = noisy_input();

    // The precondition: the 256 px PNG is above 64 KiB, so the thumbnail takes the fallback.
    const std::vector<std::uint8_t> full = loomora::path::encode_png_rgba(loomora::path::make_preview(in, 256));
    REQUIRE(full.size() > 65536);

    const std::vector<std::uint8_t> png = loomora::path::thumbnail_png(in);
    REQUIRE(png.size() <= 65536);
    // The IHDR chunk follows the 8-byte signature: its length, then the type "IHDR", then width and height.
    REQUIRE(png.size() >= 33);
    REQUIRE(std::memcmp(&png[12], "IHDR", 4) == 0);
    const std::uint32_t width = be32(&png[16]);
    const std::uint32_t height = be32(&png[20]);
    INFO("thumbnail width " << width);
    REQUIRE(width == height);
    REQUIRE((width == 128 || width == 64));
}

namespace {

// The request of create_job with the resolution level given by its name ("standard", "high_quality", "low_memory").
std::string request_json_at(const fx::Ids &ids, std::uint32_t lines, const std::string &resolution) {
    const std::string standard = "\"resolution\":\"standard\"";
    std::string json = request_json(ids, lines);
    const std::size_t at = json.find(standard);
    REQUIRE(at != std::string::npos);
    json.replace(at, standard.size(), "\"resolution\":\"" + resolution + "\"");
    return json;
}

loomora_path_job *create_job_at(const loomora_project *project, const fx::Ids &ids, std::uint32_t lines,
                                const std::string &resolution, const std::vector<std::uint8_t> &target) {
    const std::string json = request_json_at(ids, lines, resolution);
    loomora_path_job *job = nullptr;
    const int32_t rc = loomora_path_job_create(project, json.c_str(), &target[0], 64, 64, kAvailableBytes, &job);
    REQUIRE(rc == 0);
    REQUIRE(job != nullptr);
    return job;
}

// The real-size PNG: the size query (NULL buffer), then the PNG into a buffer of the size needed. A second call gives
// the same bytes.
std::vector<std::uint8_t> real_size_of(const loomora_path_job *job) {
    const int64_t needed = loomora_path_job_canvas_png(job, nullptr, 0);
    REQUIRE(needed > 0);
    std::vector<std::uint8_t> png(static_cast<std::size_t>(needed));
    REQUIRE(loomora_path_job_canvas_png(job, &png[0], png.size()) == needed);
    std::vector<std::uint8_t> again(static_cast<std::size_t>(needed));
    REQUIRE(loomora_path_job_canvas_png(job, &again[0], again.size()) == needed);
    REQUIRE(again == png);
    return png;
}

loomora_path_progress progress_of(const loomora_path_job *job) {
    loomora_path_progress p;
    std::memset(&p, 0, sizeof p);
    REQUIRE(loomora_path_job_progress(job, &p) == 0);
    return p;
}

} // namespace

TEST_CASE("real size PNG: a NULL job is refused", "[path]") {
    CHECK(loomora_path_job_canvas_png(nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
}

TEST_CASE("real size PNG: the size query, the capacity and the determinism", "[path]") {
    fx::Ids ids = fx::Ids();
    loomora_project *project = open_reference(&ids);
    loomora_path_job *job = create_job_at(project, ids, kThreeSteps, "standard", gradient_pixels());
    REQUIRE(loomora_path_job_advance(job, kThreeSteps, nullptr, nullptr) == 0);

    const std::vector<std::uint8_t> png = real_size_of(job);

    // A buffer one byte short returns LOOMORA_ERR_CAPACITY.
    std::vector<std::uint8_t> short_buffer(png.size() - 1);
    REQUIRE(loomora_path_job_canvas_png(job, &short_buffer[0], short_buffer.size()) == LOOMORA_ERR_CAPACITY);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("real size PNG: the canvas of the job at each level, 1, 2 and 0.5 px per string", "[path]") {
    struct Case {
        const char *resolution;
        uint32_t level;
        uint32_t side;
    };
    // The reference frame is a 500 mm circle and its strings are 0.2 mm: 2500 px at 1 px per string (requirements
    // §6.1), 5000 px at 2 px per string and 1250 px at 0.5 px per string.
    const Case cases[] = {{"standard", 0, 2500}, {"high_quality", 1, 5000}, {"low_memory", 2, 1250}};
    for (const Case &c : cases) {
        INFO("resolution " << c.resolution);
        fx::Ids ids = fx::Ids();
        loomora_project *project = open_reference(&ids);
        loomora_path_job *job = create_job_at(project, ids, kThreeSteps, c.resolution, gradient_pixels());
        REQUIRE(loomora_path_job_advance(job, kThreeSteps, nullptr, nullptr) == 0);

        const loomora_path_progress p = progress_of(job);
        REQUIRE(p.level == c.level);
        REQUIRE(p.canvas_w == c.side);
        REQUIRE(p.canvas_h == c.side);

        // The IHDR chunk: the width and the height are the canvas of the job, big-endian after the chunk header.
        const std::vector<std::uint8_t> png = real_size_of(job);
        REQUIRE(png.size() >= 24);
        REQUIRE(be32(&png[16]) == c.side);
        REQUIRE(be32(&png[20]) == c.side);

        loomora_path_job_free(job);
        loomora_project_close(project);
    }
}

TEST_CASE("real size PNG: the strings drawn on the canvas of the job, on white in the spool colour", "[path]") {
    fx::Ids ids = fx::Ids();
    loomora_project *project = open_reference(&ids);
    loomora_path_job *job = create_job(project, ids, kThreeSteps, gradient_pixels());
    REQUIRE(loomora_path_job_advance(job, kThreeSteps, nullptr, nullptr) == 0);

    const Png decoded = decode_png(real_size_of(job));
    REQUIRE(decoded.width == 2500);
    REQUIRE(decoded.height == 2500);
    const std::vector<loomora_step> steps = steps_of(job);
    REQUIRE(steps.size() == 3);
    // At full resolution a string is one layer: the brightest painted pixel is kOneLayer.
    REQUIRE(check_drawing(decoded.rgba, decoded.width, decoded.height, segments_of(steps, ids.nails), kOneLayer + 2,
                          nails_mm(ids.nails)));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

namespace {

// Two nails at (-50, 0) and (50, 0) mm, both clockwise, joined by one string (alpha 0.6, white support, 500 mm frame).
loomora::path::PreviewInput two_nail_input() {
    loomora::path::PreviewVisit a;
    a.nail = loomora::path::PreviewPoint{-50.0, 0.0, 1.0};
    a.rotation = loomora::path::kClockwise;
    loomora::path::PreviewVisit b = a;
    b.nail = loomora::path::PreviewPoint{50.0, 0.0, 1.0};
    loomora::path::PreviewInput in;
    in.visits.push_back(a);
    in.visits.push_back(b);
    in.string_diameter_mm = 0.2;
    in.half_width_mm = 250.0;
    in.half_height_mm = 250.0;
    in.spool_rgb[0] = in.spool_rgb[1] = in.spool_rgb[2] = 16;
    in.background_rgb[0] = in.background_rgb[1] = in.background_rgb[2] = 255;
    in.alpha = 0.6;
    return in;
}

// The mean of one channel over the side x side block of pixels whose top left corner is (x0, y0).
double block_mean(const loomora::path::PreviewImage &img, std::uint32_t x0, std::uint32_t y0, std::uint32_t side,
                  std::uint32_t channel) {
    double sum = 0.0;
    for (std::uint32_t y = y0; y < y0 + side; ++y)
        for (std::uint32_t x = x0; x < x0 + side; ++x)
            sum += img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4 + channel];
    return sum / (static_cast<double>(side) * side);
}

} // namespace

TEST_CASE("preview: a thumbnail is the mean of the drawing on its canvas, block by block", "[path]") {
    loomora::path::PreviewInput in = two_nail_input();
    in.canvas_width = 512;
    in.canvas_height = 512;
    const loomora::path::PreviewImage full = loomora::path::make_preview_at(in, 512, 512);
    const loomora::path::PreviewImage thumb = loomora::path::make_preview(in, 128);
    REQUIRE(thumb.width == 128);
    REQUIRE(thumb.height == 128);
    // A thumbnail pixel covers a 4 by 4 block of the canvas. The colour is linear in the transmittance, so the mean of the
    // canvas colours is the colour of the thumbnail, up to the rounding of each pixel (at most one level).
    for (std::uint32_t y = 0; y < 128; ++y) {
        for (std::uint32_t x = 0; x < 128; ++x) {
            for (std::uint32_t c = 0; c < 3; ++c) {
                INFO("pixel " << x << ", " << y << ", channel " << c);
                const double mean = block_mean(full, 4 * x, 4 * y, 4, c);
                CHECK(std::abs(static_cast<double>(thumb.rgba[(static_cast<std::size_t>(y) * 128 + x) * 4 + c]) - mean) <= 1.0);
            }
        }
    }
}

TEST_CASE("preview: a dense thumbnail keeps the mean of its drawing, not the stacked layers", "[path]") {
    loomora::path::PreviewInput in = noisy_input();
    in.canvas_width = 512;
    in.canvas_height = 512;
    const loomora::path::PreviewImage full = loomora::path::make_preview_at(in, 512, 512);
    const loomora::path::PreviewImage thumb = loomora::path::make_preview(in, 64);
    REQUIRE(thumb.width == 64);
    REQUIRE(thumb.height == 64);
    // The mean over the colour channels (alpha excluded): the 8 by 8 blocks cover the whole canvas, so the means are equal.
    double full_sum = 0.0;
    double thumb_sum = 0.0;
    for (std::size_t i = 0; i < full.rgba.size(); ++i)
        if (i % 4 != 3)
            full_sum += full.rgba[i];
    for (std::size_t i = 0; i < thumb.rgba.size(); ++i)
        if (i % 4 != 3)
            thumb_sum += thumb.rgba[i];
    const double full_mean = full_sum / (512.0 * 512.0 * 3.0);
    const double thumb_mean = thumb_sum / (64.0 * 64.0 * 3.0);
    INFO("full mean " << full_mean << ", thumbnail mean " << thumb_mean);
    CHECK(std::abs(full_mean - thumb_mean) <= 1.0);
}

TEST_CASE("preview: a drawing at its own canvas size, or with no canvas, is not averaged", "[path]") {
    loomora::path::PreviewInput in = two_nail_input();
    const loomora::path::PreviewImage at = loomora::path::make_preview_at(in, 256, 256);
    // No canvas given (zero): the drawing is made at its own size.
    CHECK(loomora::path::make_preview(in, 256).rgba == at.rgba);
    in.canvas_width = 256;
    in.canvas_height = 256;
    CHECK(loomora::path::make_preview(in, 256).rgba == at.rgba);
}

namespace {

// A square frame of half_mm half-sides on white, the spool #101010 at alpha 0.6, with no string and no nail.
loomora::path::PreviewInput frame_input(double half_mm) {
    loomora::path::PreviewInput in;
    in.string_diameter_mm = 0.2;
    in.half_width_mm = half_mm;
    in.half_height_mm = half_mm;
    in.spool_rgb[0] = in.spool_rgb[1] = in.spool_rgb[2] = 16;
    in.background_rgb[0] = in.background_rgb[1] = in.background_rgb[2] = 255;
    in.alpha = 0.6;
    return in;
}

// Channel c of pixel (x, y) of a drawing.
std::uint8_t channel_at(const loomora::path::PreviewImage &img, std::uint32_t x, std::uint32_t y, std::uint32_t c) {
    return img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4 + c];
}

} // namespace

TEST_CASE("preview: a nail is an opaque grey disc of its radius, the support colour elsewhere", "[path]") {
    // A 21 mm frame at 21 px: one pixel per millimetre, so the centre pixel (10, 10) has its centre at the origin.
    loomora::path::PreviewInput in = frame_input(10.5);
    in.nails.push_back(loomora::path::PreviewPoint{0.0, 0.0, 3.0});
    const loomora::path::PreviewImage image = loomora::path::make_preview_at(in, 21, 21);
    REQUIRE(image.width == 21);
    REQUIRE(image.height == 21);
    for (std::uint32_t c = 0; c < 3; ++c) {
        CHECK(channel_at(image, 10, 10, c) == 128);
        CHECK(channel_at(image, 0, 0, c) == 255);
    }
    CHECK(channel_at(image, 10, 10, 3) == 255);
}

TEST_CASE("preview: a string over a nail lets one layer of the nail through", "[path]") {
    // A string along y = 0 mm from x = -10 mm to x = 10 mm, on clockwise nails of radius 0 mm at y = -0.1 mm: the
    // effective radius is 0.1 mm, so the string runs along the row 10 of the drawing and crosses the nail at the origin.
    loomora::path::PreviewInput in = frame_input(10.5);
    loomora::path::PreviewVisit a;
    a.nail = loomora::path::PreviewPoint{-10.0, -0.1, 0.0};
    a.rotation = loomora::path::kClockwise;
    loomora::path::PreviewVisit b = a;
    b.nail = loomora::path::PreviewPoint{10.0, -0.1, 0.0};
    in.visits.push_back(a);
    in.visits.push_back(b);
    in.nails.push_back(loomora::path::PreviewPoint{0.0, 0.0, 3.0});
    const loomora::path::PreviewImage image = loomora::path::make_preview_at(in, 21, 21);
    for (std::uint32_t c = 0; c < 3; ++c) {
        // One layer of #101010 at alpha 0.6 keeps tau = 0.43765 of each channel. On the nail: 128 * tau = 56.02,
        // rounded to 56. Off the nail at x = 4 mm: 255 * tau = 111.6, rounded to 112, one layer on the support.
        CHECK(channel_at(image, 10, 10, c) == 56);
        CHECK(channel_at(image, 14, 10, c) == 112);
    }
}

TEST_CASE("preview: an averaged pixel mixes the nail and the strings of the canvas pixels it covers", "[path]") {
    // A 2 by 2 canvas over a 2 mm frame (1 px per mm), drawn as one pixel. The nail of radius 0.5 mm covers the canvas
    // pixel (1, 0) only.
    loomora::path::PreviewInput in = frame_input(1.0);
    in.canvas_width = 2;
    in.canvas_height = 2;
    in.nails.push_back(loomora::path::PreviewPoint{0.5, 0.5, 0.5});

    // No string: (128 + 3 * 255) / 4 = 223.25, rounded to 223.
    const loomora::path::PreviewImage bare = loomora::path::make_preview(in, 1);
    REQUIRE(bare.width == 1);
    REQUIRE(bare.height == 1);
    for (std::uint32_t c = 0; c < 3; ++c)
        CHECK(channel_at(bare, 0, 0, c) == 223);

    // A clockwise string along the top row of the canvas, at y = 0.5 mm from x = -1 mm to x = 1 mm: it crosses the
    // canvas pixels (0, 0) and (1, 0), whose transmittance is tau = 0.43765 per channel. The mean of what lies under
    // each pixel times its transmittance is (255 tau + 128 tau + 255 + 255) / 4 = (111.6 + 56.02 + 510) / 4 = 169.40,
    // rounded to 169.
    loomora::path::PreviewVisit a;
    a.nail = loomora::path::PreviewPoint{-1.0, 0.4, 0.0};
    a.rotation = loomora::path::kClockwise;
    loomora::path::PreviewVisit b = a;
    b.nail = loomora::path::PreviewPoint{1.0, 0.4, 0.0};
    in.visits.push_back(a);
    in.visits.push_back(b);
    const loomora::path::PreviewImage lined = loomora::path::make_preview(in, 1);
    for (std::uint32_t c = 0; c < 3; ++c)
        CHECK(channel_at(lined, 0, 0, c) == 169);
}

namespace {

// Two nails of radius 1.5 mm at (0, 0) and (x2, 0) mm, with the rotations given, joined by a 0.2 mm string.
loomora::path::PreviewInput nail_pair(double x2, loomora::path::Rotation rot1, loomora::path::Rotation rot2) {
    loomora::path::PreviewInput in;
    loomora::path::PreviewVisit a;
    a.nail = loomora::path::PreviewPoint{0.0, 0.0, 1.5};
    a.rotation = rot1;
    loomora::path::PreviewVisit b;
    b.nail = loomora::path::PreviewPoint{x2, 0.0, 1.5};
    b.rotation = rot2;
    in.visits.push_back(a);
    in.visits.push_back(b);
    in.string_diameter_mm = 0.2;
    return in;
}

} // namespace

TEST_CASE("preview: the string between two clockwise nails is the external tangent above them", "[path]") {
    // Both effective circles have radius 1.6 mm (1.5 mm nail, 0.1 mm half string). The string leaves on the side of the
    // clockwise rotation, so it runs above the nails at y = +1.6 mm.
    const std::vector<loomora::path::PreviewSegment> segments = loomora::path::string_segments(
        nail_pair(10.0, loomora::path::kClockwise, loomora::path::kClockwise));
    REQUIRE(segments.size() == 1);
    CHECK(std::fabs(segments[0].ax - 0.0) <= 0.001);
    CHECK(std::fabs(segments[0].ay - 1.6) <= 0.001);
    CHECK(std::fabs(segments[0].bx - 10.0) <= 0.001);
    CHECK(std::fabs(segments[0].by - 1.6) <= 0.001);
}

TEST_CASE("preview: the string between opposite rotations leaves each nail at its effective radius", "[path]") {
    // An internal tangent crosses the line of the centres. Each end lies 1.6 mm from the centre of its own nail.
    const std::vector<loomora::path::PreviewSegment> segments = loomora::path::string_segments(
        nail_pair(10.0, loomora::path::kClockwise, loomora::path::kCounterClockwise));
    REQUIRE(segments.size() == 1);
    const loomora::path::PreviewSegment &s = segments[0];
    CHECK(std::fabs(std::sqrt(s.ax * s.ax + s.ay * s.ay) - 1.6) <= 0.001);
    CHECK(std::fabs(std::sqrt((s.bx - 10.0) * (s.bx - 10.0) + s.by * s.by) - 1.6) <= 0.001);
}

TEST_CASE("preview: nails closer than an internal tangent needs are joined by their centres", "[path]") {
    // An internal tangent needs the centres farther apart than the sum of the radii, 3.2 mm. At 2 mm there is none, so
    // the segment is the one between the two centres.
    const std::vector<loomora::path::PreviewSegment> segments = loomora::path::string_segments(
        nail_pair(2.0, loomora::path::kClockwise, loomora::path::kCounterClockwise));
    REQUIRE(segments.size() == 1);
    CHECK(std::fabs(segments[0].ax - 0.0) <= 0.001);
    CHECK(std::fabs(segments[0].ay - 0.0) <= 0.001);
    CHECK(std::fabs(segments[0].bx - 2.0) <= 0.001);
    CHECK(std::fabs(segments[0].by - 0.0) <= 0.001);
}

TEST_CASE("preview: a drawing with fewer than two steps has no string segment", "[path]") {
    loomora::path::PreviewInput none;
    none.string_diameter_mm = 0.2;
    CHECK(loomora::path::string_segments(none).empty());

    loomora::path::PreviewInput one = nail_pair(10.0, loomora::path::kClockwise, loomora::path::kClockwise);
    one.visits.pop_back();
    CHECK(loomora::path::string_segments(one).empty());
}

TEST_CASE("path preview: two inks mix per channel, (102, 102, 41) under both layers and (255, 102, 102) under red",
          "[path][colour]") {
    // A 3 by 3 grid over a 3 mm box, 1 mm pixels, on white. Both strings run along the middle row, y = 0: spool 0 from
    // x = -1.5 to 1.5 (red ink), spool 1 from x = -1.5 to -0.5 (green ink). Nails are points and the string diameter is
    // 0, so each segment is the line between its two nails. Alpha 0.6: a layer lets 0.4 through where it absorbs, so a
    // red layer keeps 0.4 in green and blue and 1 in red, and a green layer keeps 0.4 in red and blue, and 1 in green.
    // The left two pixels of the row are under both layers: T = (0.4, 0.4, 0.16), so 255 T = (102, 102, 40.8) -> 41.
    // The right pixel is under the red layer only: T = (1, 0.4, 0.4), so (255, 102, 102). The other rows are white.
    using loomora::path::PreviewInk;
    using loomora::path::PreviewInput;
    using loomora::path::PreviewPoint;
    using loomora::path::PreviewVisit;
    PreviewInput in;
    // A step at x on the middle row, drawn by spool `spool`, clockwise.
    const auto step_at = [](double x, std::size_t spool) -> PreviewVisit {
        PreviewPoint nail = PreviewPoint();
        nail.x = x;
        nail.y = 0.0;
        nail.radius = 0.0;
        PreviewVisit visit;
        visit.nail = nail;
        visit.rotation = loomora::path::kClockwise;
        visit.spool = spool;
        return visit;
    };
    in.visits.push_back(step_at(-1.5, 0));
    in.visits.push_back(step_at(1.5, 0));
    in.visits.push_back(step_at(-1.5, 1));
    in.visits.push_back(step_at(-0.5, 1));
    in.string_diameter_mm = 0.0;
    in.half_width_mm = 1.5;
    in.half_height_mm = 1.5;
    PreviewInk red = PreviewInk();
    red.rgb[0] = 255;
    PreviewInk green = PreviewInk();
    green.rgb[1] = 255;
    in.inks.push_back(red);
    in.inks.push_back(green);
    in.spool_rgb[0] = in.spool_rgb[1] = in.spool_rgb[2] = 0;
    in.background_rgb[0] = in.background_rgb[1] = in.background_rgb[2] = 255;
    in.alpha = 0.6;

    const loomora::path::PreviewImage image = loomora::path::make_preview_at(in, 3, 3);
    REQUIRE(image.width == 3u);
    REQUIRE(image.height == 3u);
    const std::size_t middle_row = 1 * 3 * 4;
    CHECK(image.rgba[middle_row + 0] == 102);
    CHECK(image.rgba[middle_row + 1] == 102);
    CHECK(image.rgba[middle_row + 2] == 41);
    CHECK(image.rgba[middle_row + 4] == 102);
    CHECK(image.rgba[middle_row + 5] == 102);
    CHECK(image.rgba[middle_row + 6] == 41);
    CHECK(image.rgba[middle_row + 8] == 255);
    CHECK(image.rgba[middle_row + 9] == 102);
    CHECK(image.rgba[middle_row + 10] == 102);
    CHECK(image.rgba[0] == 255);
    CHECK(image.rgba[2 * 3 * 4 + 0] == 255);
}

TEST_CASE("preview: one ink drawn twice keeps tau squared of what lies below, as the model does", "[path][colour]") {
    // The string of the nail test, with a third step back to the first nail: the spool crosses the middle row twice.
    // Each channel keeps tau^2 with tau = 1 - 0.6 (1 - 16/255) = 0.43765, so 255 tau^2 = 48.84, rounded to 49. The
    // alpha blend of two layers gives 54 instead.
    loomora::path::PreviewInput in = frame_input(10.5);
    loomora::path::PreviewVisit a;
    a.nail = loomora::path::PreviewPoint{-10.0, -0.1, 0.0};
    a.rotation = loomora::path::kClockwise;
    loomora::path::PreviewVisit b = a;
    b.nail = loomora::path::PreviewPoint{10.0, -0.1, 0.0};
    in.visits.push_back(a);
    in.visits.push_back(b);
    in.visits.push_back(a);
    const loomora::path::PreviewImage image = loomora::path::make_preview_at(in, 21, 21);
    for (std::uint32_t c = 0; c < 3; ++c)
        CHECK(channel_at(image, 14, 10, c) == 49);
}
