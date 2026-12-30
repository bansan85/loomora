// Reference project of spec 006 (T045, SC-001, SC-003): the fixture the path computation is checked
// against.
//
// Contents: a 500 mm circular frame with two square exclusions (60 mm), a layout of 250 boundary
// nails on a circle of 240 mm (24 nails for the small variant), one image (a 512 x 512 RGBA8
// gradient, stored as PNG: source and target are the same gradient), one spool of 0.2 mm, and
// compute.json (ADR 0029, spec 014) with the String "Test" (with_string): its fixed nail set, its
// image at rest and its page parameters of spec 006 (line count 3000, maximum length 300 m, error
// threshold 1 %, contrast 0, resolution standard, engine auto, strategy sequential, algorithm
// greedy) with exactly one spool.
//
// Built through the PUBLIC C API only (loomora.h): the editor (loomora_editor_*) and
// loomora_jobs_validate, then loomora_editor_set_compute with the normalized text (ADR 0029).
// Header only, plain C++11, no framework. Deterministic: fixed project identifier, times,
// coordinates (rounded to 0.001 mm) and pixels, so the archive has the same decompressed content on
// every host.
#ifndef LOOMORA_TESTS_PATH_FIXTURES_REFERENCE_PROJECT_HPP
#define LOOMORA_TESTS_PATH_FIXTURES_REFERENCE_PROJECT_HPP

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../../../include/loomora.h"

namespace path_reference {

typedef std::vector<std::uint8_t> Bytes;

static const char kCreatedAt[] = "2026-11-25T09:00:00Z";
static const char kModifiedAt[] = "2026-11-25T09:30:00Z";
static const double kPi = 3.14159265358979323846;
static const std::uint32_t kReferenceNailCount = 250;
static const std::uint32_t kSmallNailCount = 24;
static const double kFrameRadiusMm = 250.0;
static const double kNailRadiusMm = 240.0;
static const std::uint32_t kImageSide = 512;
static const std::uint32_t kThumbSide = 64;
static const std::uint32_t kOutlinePoints = 360;

// The identifiers of the items the compute parameters refer to, and the nail count of the layout.
struct Ids {
    std::uint32_t frame;
    std::uint32_t layout;
    std::uint32_t image;
    std::uint32_t spool;
    std::uint32_t nails;
};

inline const std::uint8_t *project_random() {
    static const std::uint8_t r[16] = {0x5a, 0x1c, 0x7e, 0x20, 0x06, 0xb3, 0x4e, 0xd1,
                                       0x8f, 0x23, 0x9c, 0x44, 0x0e, 0x6b, 0xa7, 0x51};
    return r;
}

inline double round3(double v) { return std::floor(v * 1000.0 + 0.5) / 1000.0; }

inline std::string num_text(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.3f", v);
    return buf;
}

inline std::string uint_text(unsigned long v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%lu", v);
    return buf;
}

// ---- PNG (stored deflate blocks, no compression: the archive compresses the entries) ----

inline std::uint32_t crc32_of(const std::uint8_t *d, std::size_t n) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i) {
        crc ^= d[i];
        for (int k = 0; k < 8; ++k)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

inline void put_be32(Bytes &b, std::uint32_t v) {
    for (int s = 24; s >= 0; s -= 8)
        b.push_back(static_cast<std::uint8_t>(v >> s));
}

inline void png_chunk(Bytes &png, const char *type, const Bytes &data) {
    put_be32(png, static_cast<std::uint32_t>(data.size()));
    Bytes body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    png.insert(png.end(), body.begin(), body.end());
    put_be32(png, crc32_of(&body[0], body.size()));
}

// An RGBA8 PNG (color type 6) of w x h pixels, w and h at least 2: red grows from left to right, green from
// top to bottom, blue is 128, alpha is 255.
inline Bytes make_gradient_png(std::uint32_t w, std::uint32_t h) {
    Bytes raw;
    raw.reserve(static_cast<std::size_t>(h) * (1u + 4u * static_cast<std::size_t>(w)));
    for (std::uint32_t y = 0; y < h; ++y) {
        raw.push_back(0); // filter: none
        for (std::uint32_t x = 0; x < w; ++x) {
            raw.push_back(static_cast<std::uint8_t>(x * 255u / (w - 1)));
            raw.push_back(static_cast<std::uint8_t>(y * 255u / (h - 1)));
            raw.push_back(128);
            raw.push_back(255);
        }
    }
    Bytes z;
    z.push_back(0x78);
    z.push_back(0x01);
    std::size_t pos = 0;
    do {
        const std::size_t left = raw.size() - pos;
        const std::size_t n = left > 65535 ? 65535 : left;
        z.push_back(pos + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<std::uint8_t>(n & 0xFF));
        z.push_back(static_cast<std::uint8_t>(n >> 8));
        z.push_back(static_cast<std::uint8_t>(~n & 0xFF));
        z.push_back(static_cast<std::uint8_t>((~n >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos),
                 raw.begin() + static_cast<std::ptrdiff_t>(pos + n));
        pos += n;
    } while (pos < raw.size());
    std::uint32_t a = 1, b = 0;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        a = (a + raw[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    put_be32(z, (b << 16) | a);

    Bytes png;
    static const std::uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    png.insert(png.end(), sig, sig + 8);
    Bytes ihdr;
    put_be32(ihdr, w);
    put_be32(ihdr, h);
    ihdr.push_back(8); // bit depth
    ihdr.push_back(6); // RGBA
    ihdr.push_back(0); // compression
    ihdr.push_back(0); // filter
    ihdr.push_back(0); // interlace
    png_chunk(png, "IHDR", ihdr);
    png_chunk(png, "IDAT", z);
    png_chunk(png, "IEND", Bytes());
    return png;
}

// ---- JSON texts of the items (the editor allocates the identifiers) ----

// A circle of `radius` mm as a polyline of `points` vertices, counter-clockwise from (radius, 0).
inline std::string circle_polyline(double radius, std::uint32_t points) {
    std::string s = "[";
    for (std::uint32_t i = 0; i < points; ++i) {
        const double a = 2.0 * kPi * i / points;
        s += std::string(i ? "," : "") + "[" + num_text(round3(radius * std::cos(a))) + "," +
             num_text(round3(radius * std::sin(a))) + "]";
    }
    return s + "]";
}

// A square of side 2 * half centered on (cx, cy), counter-clockwise from its lower left corner.
inline std::string square_polyline(double cx, double cy, double half) {
    return "[[" + num_text(cx - half) + "," + num_text(cy - half) + "],[" + num_text(cx + half) + "," +
           num_text(cy - half) + "],[" + num_text(cx + half) + "," + num_text(cy + half) + "],[" +
           num_text(cx - half) + "," + num_text(cy + half) + "]]";
}

// The frame of `side_mm` (default: the 500 mm of the reference project): the square support and its inscribed circle.
// A black disk of 30 % of the side on white, RGBA8, top row first: its edge gives the Edge placement its nails.
inline std::vector<std::uint8_t> disk_rgba(std::uint32_t side) {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(side) * side * 4u, 255);
    const double half = side / 2.0;
    const double radius = 0.3 * side;
    for (std::uint32_t y = 0; y < side; ++y)
        for (std::uint32_t x = 0; x < side; ++x) {
            const double dx = x + 0.5 - half;
            const double dy = y + 0.5 - half;
            if (dx * dx + dy * dy < radius * radius) {
                const std::size_t i = (static_cast<std::size_t>(y) * side + x) * 4u;
                px[i] = 0;
                px[i + 1] = 0;
                px[i + 2] = 0;
            }
        }
    return px;
}

inline std::string frame_json(double side_mm = 2.0 * kFrameRadiusMm) {
    const std::string square_a = square_polyline(-110.0, 60.0, 30.0);
    const std::string square_b = square_polyline(110.0, -60.0, 30.0);
    char side[32];
    std::snprintf(side, sizeof side, "%g", side_mm);
    return "{\"name\":\"Circle 500\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":" + std::string(side) +
           ",\"height_mm\":" + side + "},"
           "\"background\":\"#ffffff\",\"outline\":{\"type\":\"circle\",\"params\":{\"diameter_mm\":" + side +
           "},\"polyline\":" + circle_polyline(side_mm / 2.0, kOutlinePoints) + "},"
           "\"exclusions\":[{\"type\":\"rectangle\",\"params\":{\"width_mm\":60,\"height_mm\":60},\"polyline\":" +
           square_a + "},{\"type\":\"rectangle\",\"params\":{\"width_mm\":60,\"height_mm\":60},\"polyline\":" +
           square_b + "}],\"surface\":\"plane\"}";
}

inline std::string layout_json(std::uint32_t nails) {
    return "{\"name\":\"Circle " + uint_text(nails) + "\"}";
}

inline std::string image_json() {
    return "{\"name\":\"Gradient\",\"color_mode\":\"color\",\"shape\":\"square\",\"width_px\":" +
           uint_text(kImageSide) + ",\"height_px\":" + uint_text(kImageSide) + "}";
}

inline std::string spool_json() {
    return "{\"name\":\"Black 0.2 mm\",\"color\":\"#101010\",\"opacity\":0.6,\"diameter_mm\":0.2}";
}

// The String "Test" (strings.1, spec 014, contracts/compute-json.md section 1): the support, the
// fixed nail set and the image of the project, the whole image (zoom 100 %) centered on the support,
// the spool of the project, and the page parameters of spec 006. Its crop is the whole image.
inline std::string string_json(const Ids &ids, const char *name = "Test") {
    return std::string("{\"name\":\"") + name + "\",\"frame\":" + uint_text(ids.frame) +
           ",\"layout\":" + uint_text(ids.layout) + ",\"image\":" + uint_text(ids.image) +
           ",\"placement\":{\"zoom\":100,\"pan\":{\"x\":0,\"y\":0},"
           "\"crop\":{\"left\":0,\"top\":0,\"width\":1,\"height\":1}},"
           "\"spools\":[" +
           uint_text(ids.spool) +
           "],"
           "\"compute\":{\"mode\":\"photo\",\"fill_pattern\":\"none\",\"line_count\":3000,"
           "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\","
           "\"engine\":\"auto\",\"strategy\":\"sequential\",\"algorithm\":\"greedy\",\"max_length_"
           "m\":300,"
           "\"error_threshold_pct\":1,\"start_nail\":null,\"seed\":42,\"compare_strategies\":false,"
           "\"result_name\":\"Reference path\"}}";
}

// compute.json (ADR 0029; spec 014, contracts/compute-json.md section 1): the layout and the image,
// with the image geometry at rest. With `with_string`, the String "Test" (strings.1) is added: a
// project without one holds no compute parameter.
inline std::string compute_json(const Ids &ids, bool with_string = false) {
    const std::string layout = uint_text(ids.layout);
    const std::string image = uint_text(ids.image);
    const std::string strings =
        with_string ? "\"next_string_id\":2,\"strings\":{\"1\":" + string_json(ids) + "},"
                    : std::string();
    return "{\"version\":1," + strings + "\"layouts\":{\"" + layout +
           "\":{\"min_distance_mm\":1,\"nail_diameter_mm\":2}},"
           "\"images\":{\"" +
           image +
           "\":{\"adjustments\":{\"brightness\":0,\"contrast\":0,\"gamma\":1,"
           "\"blur\":0,\"threshold\":128,\"grayscale\":false,\"invert\":false,\"invert_mode\":"
           "\"auto\","
           "\"type\":\"photograph\",\"mode\":\"color\"},"
           "\"geometry\":{\"rotation\":0,\"flip_horizontal\":false,\"flip_vertical\":false}}}}";
}

// ---- report texts ----

// Prints the issues of a report to stderr ("error" or "warning", then the message).
inline void print_report(const loomora_report *report) {
    if (report == nullptr)
        return;
    const int64_t count = loomora_report_count(report);
    for (int64_t i = 0; i < count; ++i) {
        int32_t severity = 0;
        int32_t item_kind = 0;
        uint32_t item_id = 0;
        if (loomora_report_issue(report, static_cast<std::size_t>(i), &severity, &item_kind, &item_id) != 0)
            continue;
        const int64_t n = loomora_report_text(report, static_cast<std::size_t>(i), 3, nullptr, 0);
        std::string message;
        if (n > 0) {
            Bytes text(static_cast<std::size_t>(n));
            if (loomora_report_text(report, static_cast<std::size_t>(i), 3, &text[0], text.size()) == n)
                message.assign(text.begin(), text.end());
        }
        std::fprintf(stderr, "%s: %s\n", severity == 2 ? "error" : "warning", message.c_str());
    }
}

// ---- items ----

inline int32_t add_items(loomora_editor *e, std::uint32_t nail_count, Ids *ids,
                         double frame_side_mm = 2.0 * kFrameRadiusMm) {
    int32_t rc = loomora_editor_add_frame(e, frame_json(frame_side_mm).c_str(), &ids->frame);
    if (rc != 0)
        return rc;

    std::vector<loomora_nail> nails(nail_count);
    for (std::uint32_t i = 0; i < nail_count; ++i) {
        const double a = 2.0 * kPi * i / nail_count;
        loomora_nail n = loomora_nail();
        n.id = i;
        n.kind = 1; // boundary
        n.x = round3(kNailRadiusMm * std::cos(a));
        n.y = round3(kNailRadiusMm * std::sin(a));
        n.diameter = 2.0;
        nails[i] = n;
    }
    rc = loomora_editor_add_layout(e, ids->frame, layout_json(nail_count).c_str(), &nails[0], nails.size(),
                                   &ids->layout);
    if (rc != 0)
        return rc;
    ids->nails = nail_count;

    // The source and the target are the same RGBA8 gradient; the thumbnail is a smaller gradient (PNG, at most
    // 256 px and 64 KiB).
    const Bytes image = make_gradient_png(kImageSide, kImageSide);
    const Bytes thumb = make_gradient_png(kThumbSide, kThumbSide);
    rc = loomora_editor_add_image(e, image_json().c_str(), &image[0], image.size(), &image[0], image.size(),
                                  &thumb[0], thumb.size(), &ids->image);
    if (rc != 0)
        return rc;

    return loomora_editor_add_spool(e, spool_json().c_str(), &ids->spool);
}

// Validates the compute.json text `json` against the items of `e` (loomora_jobs_validate: the text is refused or
// normalized and the dangling identifiers pruned) and stores the normalized text
// (loomora_editor_set_compute, ADR 0029).
inline int32_t set_compute_text(loomora_editor *e, const std::string &json) {
    loomora_report *report = nullptr;
    // First call: the length of the normalized text (nothing is written: cap 0).
    int64_t n = loomora_jobs_validate(json.c_str(), e, nullptr, 0, &report);
    loomora_report_free(report);
    if (n < 0)
        return static_cast<int32_t>(n);
    // Second call: the text itself, and the report of the validation.
    Bytes normalized(static_cast<std::size_t>(n));
    n = loomora_jobs_validate(json.c_str(), e, &normalized[0], normalized.size(), &report);
    print_report(report);
    loomora_report_free(report);
    if (n < 0)
        return static_cast<int32_t>(n);
    return loomora_editor_set_compute(e, &normalized[0], normalized.size());
}

// set_compute_text of compute_json(ids, with_string).
inline int32_t set_compute(loomora_editor *e, const Ids &ids, bool with_string = false) {
    return set_compute_text(e, compute_json(ids, with_string));
}

// Builds the reference project with `nail_count` nails (kReferenceNailCount or kSmallNailCount, any
// count of at least 2 works) and its compute.json. On success *editor is a handle to free with
// loomora_editor_close and *ids holds the identifiers of the items; on failure *editor is NULL.
// `with_string` adds the String "Test" (loomora_path_fixture writes it into
// path-reference.loomora). `frame_side_mm` is the side of the support.
inline int32_t build_reference_project(loomora_editor **editor, std::uint32_t nail_count, Ids *ids,
                                       const char *title = "Path reference",
                                       bool with_string = false,
                                       double frame_side_mm = 2.0 * kFrameRadiusMm) {
    *editor = nullptr;
    int32_t rc = loomora_editor_create(project_random(), title, kCreatedAt, editor);
    if (rc != 0)
        return rc;
    rc = add_items(*editor, nail_count, ids, frame_side_mm);
    if (rc == 0)
        rc = set_compute(*editor, *ids, with_string);
    if (rc != 0) {
        loomora_editor_close(*editor);
        *editor = nullptr;
    }
    return rc;
}

// Writes the project to `path` (loomora_editor_save_path, atomic); the warnings of the save go to stderr.
inline int32_t save_project(loomora_editor *editor, const char *path) {
    loomora_report *report = nullptr;
    const int32_t rc = loomora_editor_save_path(editor, path, kModifiedAt, 0, nullptr, nullptr, &report);
    print_report(report);
    loomora_report_free(report);
    return rc;
}

} // namespace path_reference

#endif
