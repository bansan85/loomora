// Greedy path search (spec 006, FR-005, FR-014, SC-005, ADR 0039) against core/tests/vectors-006.json
// (tools/gen_path_vectors.py), through the internal run_greedy. The admissibility table and the mask come from the
// module. The target of each pixel is the box mean of the luma of the pattern (the vectors' conventions), and its
// layer count is luma_layers_q8 of the spool's opacity (canvas.hpp). Exact, in integers: the start error, the
// sum of the target layers over the mask, the steps, the stop reason, the lines, the length, the final error and the
// error after each line. The errors are Q32 percent (greedy.hpp): the double error_percent times 2^32 is exact.
//
// Contract of the vectors, as tools/gen_path_vectors.py writes them (its header lists the renames of ADR 0039):
// expected.canvas (nx, ny, pixel_um, mask_pixels), expected.background_luma, expected.transparency_q32 (the
// transparency a in Q32, layer_transparency_q32), expected.target_layers_sum_q8 (sum over the mask of the target layer
// counts, Q8), expected.initial_error_q32 (error with no layer placed, Q32 percent), expected.steps,
// expected.stop_reason, expected.lines, expected.length_um, expected.final_error_q32 and expected.error_q32_after_line
// (Q32 percent). core/tests/vectors-006.json is written by tools/gen_path_vectors.py: regenerate it with the generator
// when the model changes.
// CMake defines LOOMORA_PATH_VECTORS_JSON.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "format/json/json_in.hpp"
#include "path/admissibility.hpp"
#include "path/canvas.hpp"
#include "path/greedy.hpp"

#ifndef LOOMORA_PATH_VECTORS_JSON
#define LOOMORA_PATH_VECTORS_JSON "core/tests/vectors-006.json"
#endif

namespace {

namespace json = loomora::format::json;
namespace path = loomora::path;
typedef json::Value Value;
typedef json::Fields Fields;

const char *const kEntry = "vectors-006.json";

const Value &at(const Value &list, std::size_t i) { return json::array_item(list, i, kEntry, ""); }
std::size_t size_of(const Value &list) { return json::array_size(list, kEntry, ""); }
double num(const Value &v) { return json::as_number(v, kEntry, ""); }

// A whole number; half away from zero (research D3).
std::int64_t whole(double v) {
    REQUIRE(v == std::floor(v));
    return static_cast<std::int64_t>(v);
}
std::int64_t whole_of(const Fields &f, const char *name) { return whole(f.number(name)); }
std::int64_t round_half(double v) {
    return static_cast<std::int64_t>(v < 0 ? -std::floor(-v + 0.5) : std::floor(v + 0.5));
}
std::int64_t um(double mm) { return round_half(mm * 1000.0); }

// A Q32 percent of the error: the double error_percent times 2^32, exact (the value is an integer below 2^53).
std::int64_t q32_percent(double percent) { return static_cast<std::int64_t>(percent * 4294967296.0); }

std::vector<path::Point> polygon_of(const Value &list) {
    std::vector<path::Point> out;
    for (std::size_t i = 0; i < size_of(list); ++i) {
        const path::Point p = {um(num(at(at(list, i), 0))), um(num(at(at(list, i), 1)))};
        out.push_back(p);
    }
    return out;
}

// The target pattern. Colours: 0 inside, 1 outside (disc), 2 first, 3 second (bars).
struct Pattern {
    std::string kind;
    std::int64_t cx, cy, r, block;
    bool axis_x;
    std::int64_t colour[4][3];
};

Pattern pattern_of(const Fields &f) {
    Pattern p = Pattern();
    p.kind = f.string("kind", 16);
    REQUIRE((p.kind == "disc" || p.kind == "ramp" || p.kind == "bars"));
    if (f.has("cx")) {
        p.cx = whole_of(f, "cx");
        p.cy = whole_of(f, "cy");
        p.r = whole_of(f, "r");
    }
    if (f.has("block"))
        p.block = whole_of(f, "block");
    if (f.has("axis"))
        p.axis_x = f.string("axis", 4) == "x";
    const char *const names[4] = {"inside", "outside", "first", "second"};
    for (std::size_t k = 0; k < 4; ++k) {
        if (!f.has(names[k]))
            continue;
        for (std::size_t c = 0; c < 3; ++c)
            p.colour[k][c] = whole(num(at(f.get(names[k]), c)));
    }
    return p;
}

// Luma of an RGB colour: (2126 R + 7152 G + 722 B + 5000) // 10000, the grayscale weights of the image operations
// (the same rule as canvas.cpp luma_of). All terms are non-negative, so the division is a floor.
std::int64_t luma_rgb(const std::int64_t *c) {
    return (2126 * c[0] + 7152 * c[1] + 722 * c[2] + 5000) / 10000;
}

// Luma of the raster pixel (x, y), row 0 at the top, of a raster of w by h pixels.
std::int64_t raster_luma(const Pattern &p, std::int64_t x, std::int64_t y, std::int64_t w,
                         std::int64_t h) {
    std::int64_t grey[3] = {0, 0, 0};
    const std::int64_t *c = p.colour[1];
    if (p.kind == "disc") {
        const std::int64_t dx = 2 * x + 1 - 2 * p.cx, dy = 2 * y + 1 - 2 * p.cy;
        if (dx * dx + dy * dy <= 4 * p.r * p.r)
            c = p.colour[0];
    } else if (p.kind == "ramp") {
        grey[0] = grey[1] = grey[2] = p.axis_x ? x * 255 / (w - 1) : y * 255 / (h - 1);
        c = grey;
    } else {
        c = (x / p.block + y / p.block) % 2 == 0 ? p.colour[2] : p.colour[3];
    }
    return luma_rgb(c);
}

// Luma of "#rrggbb".
std::int64_t background_luma(const std::string &hex) {
    std::int64_t c[3];
    for (std::size_t k = 0; k < 3; ++k)
        c[k] = std::strtol(hex.substr(1 + 2 * k, 2).c_str(), nullptr, 16);
    return luma_rgb(c);
}

path::StopReason stop_of(const std::string &s) {
    if (s == "line_limit")
        return path::kStopLineLimit;
    if (s == "length_limit")
        return path::kStopLengthLimit;
    if (s == "error_threshold")
        return path::kStopErrorThreshold;
    REQUIRE(s == "no_improvement");
    return path::kStopNoImprovement;
}

path::Rotation winding_of(const std::string &s) {
    REQUIRE((s == "CW" || s == "CCW"));
    return s == "CW" ? path::kClockwise : path::kCounterClockwise;
}

void check_case(const Value &value) {
    const Fields c(value, kEntry, "case");
    INFO("case " << c.string("id", 64));
    const Fields in = c.object("input"), frame = in.object("frame"), layout = in.object("layout");
    const Fields req = in.object("request"), spool = in.object("spool"),
                 target = in.object("target");
    const Fields exp = c.object("expected"), canvas = exp.object("canvas");

    // Frame in micrometres, origin at the centre of the bounding box; the canvas pixel is the
    // string diameter.
    const std::vector<path::Point> outline = polygon_of(frame.array("outline_mm"));
    path::Region exclusions;
    for (std::size_t i = 0; i < size_of(frame.array("exclusions_mm")); ++i) {
        exclusions.push_back(polygon_of(at(frame.array("exclusions_mm"), i)));
    }
    std::int64_t xmin = outline[0].x, xmax = xmin, ymin = outline[0].y, ymax = ymin;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        xmin = std::min(xmin, outline[i].x);
        xmax = std::max(xmax, outline[i].x);
        ymin = std::min(ymin, outline[i].y);
        ymax = std::max(ymax, outline[i].y);
    }
    const std::int64_t e = um(req.number("string_diameter_mm"));
    const std::int64_t nx = (xmax - xmin) / e, ny = (ymax - ymin) / e;
    REQUIRE((xmax - xmin) % e == 0);
    REQUIRE((ymax - ymin) % e == 0);
    REQUIRE(nx == whole_of(canvas, "nx"));
    REQUIRE(ny == whole_of(canvas, "ny"));
    REQUIRE(e == whole_of(canvas, "pixel_um"));

    std::vector<path::NailGeometry> nails;
    for (std::size_t i = 0; i < size_of(layout.array("nails")); ++i) {
        const Fields n(at(layout.array("nails"), i), kEntry, "nail");
        const path::NailGeometry g = {{um(n.number("x_mm")), um(n.number("y_mm"))},
                                      um(n.number("diameter_mm")) / 2};
        nails.push_back(g);
    }

    // Admissibility table (module builder) and mask (module canvas code).
    const path::AdmissibilityInput table_in = {
        {outline, exclusions}, nails, e, um(layout.number("min_distance_mm"))};
    path::AdmissibilityTable table(table_in);
    while (!table.build_step(64)) {
    }
    const path::Grid grid = {xmin, ymin, e, static_cast<std::uint32_t>(nx),
                             static_cast<std::uint32_t>(ny)};
    const std::vector<bool> mask =
        path::region_mask(path::allowed_region(outline, exclusions), grid);

    REQUIRE(background_luma(frame.string("background", 16)) == whole_of(exp, "background_luma"));

    // Target layers (ADR 0039): the box mean of the luma of each canvas pixel, the rows counted from the bottom of the
    // raster, and its layer count in Q8 from the layer model of the spool's opacity (canvas.hpp).
    const std::int64_t factor = whole_of(target, "raster_factor");
    const Pattern pattern = pattern_of(target.object("pattern"));
    const double alpha = spool.number("opacity");
    const std::vector<std::int64_t> layers = path::luma_layers_q8(alpha, false);
    REQUIRE(static_cast<std::int64_t>(path::layer_transparency_q32(alpha)) == whole_of(exp, "transparency_q32"));
    std::vector<std::int64_t> residual(static_cast<std::size_t>(nx * ny), 0);
    std::vector<std::uint8_t> mask_bytes(mask.size(), 0);
    std::int64_t mask_count = 0, target_sum = 0;
    for (std::int64_t iy = 0; iy < ny; ++iy) {
        for (std::int64_t ix = 0; ix < nx; ++ix) {
            // Canvas rows count up; the raster block of the pixel has row 0 at the top.
            std::int64_t total = 0;
            for (std::int64_t dy = 0; dy < factor; ++dy) {
                for (std::int64_t dx = 0; dx < factor; ++dx) {
                    total += raster_luma(pattern, factor * ix + dx, factor * (ny - 1 - iy) + dy,
                                         factor * nx, factor * ny);
                }
            }
            const std::int64_t v = (total + factor * factor / 2) / (factor * factor);
            const std::size_t k = static_cast<std::size_t>(iy * nx + ix);
            residual[k] = layers[static_cast<std::size_t>(v)];
            if (!mask[k])
                continue;
            mask_bytes[k] = 1;
            ++mask_count;
            target_sum += residual[k];
        }
    }
    REQUIRE(mask_count == whole_of(canvas, "mask_pixels"));
    REQUIRE(target_sum == whole_of(exp, "target_layers_sum_q8"));
    REQUIRE(target_sum > 0);

    // Request: start nail (layout index), string budget (micrometres), threshold, lines.
    std::int64_t cap = round_half(req.number("max_length_m") * 1e6);
    if (!json::is_null(spool.get("available_length_mm")))
        cap = std::min(cap, um(spool.number("available_length_mm")));
    const Value &start = req.get("start_nail");
    const std::size_t start_nail =
        json::is_null(start) ? 0 : static_cast<std::size_t>(whole(num(start)));
    const path::GreedyInput input = {{nx, ny, e, xmin, ymin, residual, mask_bytes},
                                     &table,
                                     nails,
                                     e,
                                     alpha,
                                     start_nail,
                                     cap,
                                     req.number("error_threshold_pct")};
    const std::size_t max_lines = static_cast<std::size_t>(whole_of(req, "line_count"));

    // The start: the error with no layer placed.
    const path::GreedySearch start_search(input);
    const std::int64_t initial_q32 = whole_of(exp, "initial_error_q32");
    REQUIRE(q32_percent(start_search.error_percent()) == initial_q32);
    REQUIRE(initial_q32 > 0);

    // The run against the vectors: steps, stop reason, lines, length and final error.
    const path::GreedyResult full = path::run_greedy(input, max_lines, nullptr, nullptr);
    const Value &steps = exp.array("steps");
    REQUIRE(full.steps.size() == size_of(steps));
    for (std::size_t k = 0; k < full.steps.size(); ++k) {
        const Value &s = at(steps, k);
        INFO("step " << k);
        CHECK(full.steps[k].kind == (k == 0 ? path::kStepStart : path::kStepSegment));
        CHECK(full.steps[k].nail == static_cast<std::size_t>(whole(num(at(s, 0)))));
        CHECK(full.steps[k].winding == winding_of(json::as_string(at(s, 1), kEntry, "", 4)));
    }
    CHECK(full.stop == stop_of(exp.string("stop_reason", 32)));
    CHECK(full.lines == static_cast<std::size_t>(whole_of(exp, "lines")));
    CHECK(full.length_um == static_cast<double>(whole_of(exp, "length_um")));
    CHECK(q32_percent(full.error_percent) == whole_of(exp, "final_error_q32"));

    // Each accepted line k: the run stopped after k lines repeats the full run's last step, and has the error of the
    // vectors after line k. The error is not asserted to fall line after line: the lines are chosen on the squared
    // residual, so an overshoot of a pixel can raise the error of a line.
    const Value &after = exp.array("error_q32_after_line");
    REQUIRE(size_of(after) == full.lines);
    for (std::size_t k = 1; k <= full.lines; ++k) {
        const path::GreedyResult part = path::run_greedy(input, k, nullptr, nullptr);
        INFO("line " << k);
        REQUIRE(part.lines == k);
        REQUIRE(part.steps.size() == k + 1);
        CHECK(part.steps[k].nail == full.steps[k].nail);
        CHECK(part.steps[k].winding == full.steps[k].winding);
        CHECK(q32_percent(part.error_percent) == whole(num(at(after, k - 1))));
    }
}

std::string read_text(const char *file) {
    std::ifstream f(file, std::ios::binary);
    INFO("vectors file " << file << " (written by python tools/gen_path_vectors.py)");
    REQUIRE(f.good());
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

} // namespace

TEST_CASE("path greedy: the reference vectors, step by step (FR-005, FR-014, SC-005)", "[path]") {
    const std::string text = read_text(LOOMORA_PATH_VECTORS_JSON);
    json::Document doc;
    json::parse_document(text.data(), text.size(), doc, kEntry);
    const Fields root(doc, kEntry, "");
    const Value &cases = root.array("cases");
    REQUIRE(size_of(cases) > 0);
    for (std::size_t i = 0; i < size_of(cases); ++i)
        check_case(at(cases, i));
}
