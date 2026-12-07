// Engine comparison battery (spec 009, US4, FR-015, SC-002, research D12 layer 8): both engines on
// every vector of core/tests/vectors-006.json and on random small instances (fixed seed), one
// report line per project (compare_report.hpp). Every GPU result is checked: each step is
// admissible by the CPU table, the string stays within its budget, the stop reason agrees with the
// line count, and the error is a percentage. The test fails only on an invalid GPU result or on a
// missing line. A difference between the engines is printed and is never a failure. Public
// interfaces only: the LineSearch of the CPU engine (GreedySearch) and of the GPU engine
// (GpuSearch), the GpuRuntime, and the input of the search. The vectors are read as
// test_greedy_vectors.cpp reads them. CMake defines LOOMORA_PATH_VECTORS_JSON.
#include <catch2/catch.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "../../../include/loomora.h"
#include "../../format/fs_test_util.hpp"
#include "../fixtures/reference_project.hpp"
#include "compare_report.hpp"
#include "format/json/json_in.hpp"
#include "path/admissibility.hpp"
#include "path/canvas.hpp"
#include "path/geometry.hpp"
#include "path/gpu/gpu_capability.hpp"
#include "path/gpu/gpu_runtime.hpp"
#include "path/gpu/gpu_search.hpp"
#include "path/greedy.hpp"
#include "path/line_search.hpp"

#ifndef LOOMORA_PATH_VECTORS_JSON
#define LOOMORA_PATH_VECTORS_JSON "core/tests/vectors-006.json"
#endif

namespace {

namespace json = loomora::format::json;
namespace path = loomora::path;
namespace gpu = loomora::path::gpu;
namespace compare = loomora::path::gpu::compare;
typedef json::Value Value;
typedef json::Fields Fields;
typedef std::chrono::steady_clock Clock;

const char *const kEntry = "vectors-006.json";
const double kPi = 3.14159265358979323846;
const std::uint64_t kRandomSeed = 20261206;
const std::size_t kRandomProjects = 24;
const std::uint64_t kLevelSeed = 20261207;
const std::size_t kProjectsPerLevel = 4;
const std::int64_t kPixelUm = 200; // string diameter 0.2 mm, one pixel per string

// ---- JSON of the vectors (as test_greedy_vectors.cpp)
// -------------------------------------------------------------

const Value &at(const Value &list, std::size_t i) { return json::array_item(list, i, kEntry, ""); }
std::size_t size_of(const Value &list) { return json::array_size(list, kEntry, ""); }
double num(const Value &v) { return json::as_number(v, kEntry, ""); }

// A whole number. The vectors hold whole numbers only.
std::int64_t whole(double v) {
    REQUIRE(v == std::floor(v));
    return static_cast<std::int64_t>(v);
}
std::int64_t whole_of(const Fields &f, const char *name) { return whole(f.number(name)); }

// Rounds half away from zero (research D3).
std::int64_t round_half(double v) {
    return static_cast<std::int64_t>(v < 0 ? -std::floor(-v + 0.5) : std::floor(v + 0.5));
}
std::int64_t um(double mm) { return round_half(mm * 1000.0); }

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

// Luma of an RGB colour (the grayscale weights of the image operations, canvas.cpp luma_of).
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

std::string read_text(const char *file) {
    std::ifstream f(file, std::ios::binary);
    INFO("vectors file " << file << " (written by python tools/gen_path_vectors.py)");
    REQUIRE(f.good());
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// ---- Projects of the battery
// ----------------------------------------------------------------------------------------

// One project: the input of both engines, the admissibility table the input refers to, and the line
// limit. The table is kept apart from the input, so the input can be copied for each engine.
struct Project {
    std::string name;
    std::size_t nails;
    std::size_t width;
    std::size_t height;
    std::size_t max_lines;
    std::unique_ptr<path::AdmissibilityTable> table;
    path::GreedyInput input;
};

// Builds the admissibility table of the input to the end.
std::unique_ptr<path::AdmissibilityTable> build_table(const path::AdmissibilityInput &in) {
    std::unique_ptr<path::AdmissibilityTable> table(new path::AdmissibilityTable(in));
    while (!table->build_step(4096)) {
    }
    return table;
}

// The project of one case of vectors-006.json: the frame, the layout, the target and the request,
// as the greedy vectors test reads them.
Project project_of_vector(const Value &value) {
    const Fields c(value, kEntry, "case");
    const Fields in = c.object("input"), frame = in.object("frame"), layout = in.object("layout");
    const Fields req = in.object("request"), spool = in.object("spool"),
                 target = in.object("target");
    Project p;
    p.name = c.string("id", 64);

    const std::vector<path::Point> outline = polygon_of(frame.array("outline_mm"));
    path::Region exclusions;
    for (std::size_t i = 0; i < size_of(frame.array("exclusions_mm")); ++i)
        exclusions.push_back(polygon_of(at(frame.array("exclusions_mm"), i)));
    std::int64_t xmin = outline[0].x, xmax = xmin, ymin = outline[0].y, ymax = ymin;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        xmin = (std::min)(xmin, outline[i].x);
        xmax = (std::max)(xmax, outline[i].x);
        ymin = (std::min)(ymin, outline[i].y);
        ymax = (std::max)(ymax, outline[i].y);
    }
    const std::int64_t e = um(req.number("string_diameter_mm"));
    REQUIRE((xmax - xmin) % e == 0);
    REQUIRE((ymax - ymin) % e == 0);
    const std::int64_t nx = (xmax - xmin) / e, ny = (ymax - ymin) / e;

    std::vector<path::NailGeometry> nails;
    for (std::size_t i = 0; i < size_of(layout.array("nails")); ++i) {
        const Fields n(at(layout.array("nails"), i), kEntry, "nail");
        const path::NailGeometry g = {{um(n.number("x_mm")), um(n.number("y_mm"))},
                                      um(n.number("diameter_mm")) / 2};
        nails.push_back(g);
    }
    const path::AdmissibilityInput table_in = {
        {outline, exclusions}, nails, e, um(layout.number("min_distance_mm"))};
    p.table = build_table(table_in);

    // The target layers (ADR 0039): the box mean of the luma of each canvas pixel, its layer count
    // in Q8.
    const path::Grid grid = {xmin, ymin, e, static_cast<std::uint32_t>(nx),
                             static_cast<std::uint32_t>(ny)};
    const std::vector<bool> mask =
        path::region_mask(path::allowed_region(outline, exclusions), grid);
    const std::int64_t factor = whole_of(target, "raster_factor");
    const Pattern pattern = pattern_of(target.object("pattern"));
    const double alpha = spool.number("opacity");
    const std::vector<std::int64_t> layers = path::luma_layers_q8(alpha, false);
    std::vector<std::int64_t> residual(static_cast<std::size_t>(nx * ny), 0);
    std::vector<std::uint8_t> mask_bytes(mask.size(), 0);
    for (std::int64_t iy = 0; iy < ny; ++iy) {
        for (std::int64_t ix = 0; ix < nx; ++ix) {
            std::int64_t total = 0;
            for (std::int64_t dy = 0; dy < factor; ++dy)
                for (std::int64_t dx = 0; dx < factor; ++dx)
                    total += raster_luma(pattern, factor * ix + dx, factor * (ny - 1 - iy) + dy,
                                         factor * nx, factor * ny);
            const std::int64_t v = (total + factor * factor / 2) / (factor * factor);
            const std::size_t k = static_cast<std::size_t>(iy * nx + ix);
            residual[k] = layers[static_cast<std::size_t>(v)];
            mask_bytes[k] = static_cast<std::uint8_t>(mask[k] ? 1 : 0);
        }
    }

    std::int64_t cap = round_half(req.number("max_length_m") * 1e6);
    if (!json::is_null(spool.get("available_length_mm")))
        cap = (std::min)(cap, um(spool.number("available_length_mm")));
    const Value &start = req.get("start_nail");

    p.nails = nails.size();
    p.width = static_cast<std::size_t>(nx);
    p.height = static_cast<std::size_t>(ny);
    p.max_lines = static_cast<std::size_t>(whole_of(req, "line_count"));
    p.input.canvas.width = nx;
    p.input.canvas.height = ny;
    p.input.canvas.pixel_um = e;
    p.input.canvas.origin_x = xmin;
    p.input.canvas.origin_y = ymin;
    p.input.canvas.residual = residual;
    p.input.canvas.mask = mask_bytes;
    p.input.admissibility = p.table.get();
    p.input.nails = nails;
    p.input.string_diameter = e;
    p.input.transparency = alpha;
    p.input.start_nail = json::is_null(start) ? 0 : static_cast<std::size_t>(whole(num(start)));
    p.input.max_length = cap;
    p.input.error_threshold_percent = req.number("error_threshold_pct");
    return p;
}

// Deterministic generator (splitmix64): the same values on every host, unlike the distributions of
// <random>.
class Random {
  public:
    explicit Random(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next() {
        state_ += 0x9e3779b97f4a7c15ull;
        std::uint64_t z = state_;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }

    // A value from lo to hi, both included.
    std::uint64_t between(std::uint64_t lo, std::uint64_t hi) {
        return lo + next() % (hi - lo + 1);
    }

  private:
    std::uint64_t state_;
};

// The name of a resolution level in the project names of the battery.
const char *level_name(path::Resolution level) {
    if (level == path::kHighQuality)
        return "high_quality";
    if (level == path::kLowMemory)
        return "low_memory";
    return "standard";
}

// A random small instance: a circular frame that fills the canvas, nails on a circle of 0.8 frame
// radius, a random luma per pixel, a random transparency, start nail, string budget and line limit.
// The canvas is the one of the resolution level (canvas_size), so its pixel size differs from the
// string diameter for high_quality and low_memory.
Project random_project(std::size_t index, path::Resolution level, Random &rng) {
    Project p;
    p.name = std::string("random-") + level_name(level) + "-" + std::to_string(index);
    p.nails = static_cast<std::size_t>(rng.between(6, 40));
    const std::int64_t frame_nx = static_cast<std::int64_t>(rng.between(32, 160));
    const std::int64_t frame_ny = static_cast<std::int64_t>(rng.between(32, 160));
    const std::int64_t half_w = frame_nx * kPixelUm / 2, half_h = frame_ny * kPixelUm / 2;
    const path::CanvasSize canvas = path::canvas_size(2 * half_w, 2 * half_h, kPixelUm, level);
    const std::int64_t nx = canvas.nx, ny = canvas.ny;
    const std::int64_t frame_r = (std::min)(half_w, half_h);
    const std::int64_t nail_r = frame_r * 4 / 5;
    const double spacing = 2.0 * kPi * static_cast<double>(nail_r) / static_cast<double>(p.nails);
    const std::int64_t nail_radius =
        std::max<std::int64_t>(1, static_cast<std::int64_t>(spacing / 5.0));

    std::vector<path::Point> outline;
    const std::size_t sides = 72;
    for (std::size_t k = 0; k < sides; ++k) {
        const double a = 2.0 * kPi * static_cast<double>(k) / static_cast<double>(sides);
        const path::Point q = {static_cast<std::int64_t>(std::llround(frame_r * std::cos(a))),
                               static_cast<std::int64_t>(std::llround(frame_r * std::sin(a)))};
        outline.push_back(q);
    }
    std::vector<path::NailGeometry> nails;
    for (std::size_t k = 0; k < p.nails; ++k) {
        const double a = 2.0 * kPi * static_cast<double>(k) / static_cast<double>(p.nails);
        const path::NailGeometry g = {
            {static_cast<std::int64_t>(std::llround(nail_r * std::cos(a))),
             static_cast<std::int64_t>(std::llround(nail_r * std::sin(a)))},
            nail_radius};
        nails.push_back(g);
    }
    const path::AdmissibilityInput table_in = {
        {outline, path::Region()}, nails, kPixelUm, kPixelUm};
    p.table = build_table(table_in);

    const path::Grid grid = {-half_w, -half_h, canvas.pixel_um, canvas.nx, canvas.ny};
    const std::vector<bool> mask =
        path::region_mask(path::allowed_region(outline, path::Region()), grid);
    const double alpha = static_cast<double>(rng.between(5, 50)) / 100.0;
    const std::vector<std::int64_t> layers = path::luma_layers_q8(alpha, false);
    const std::size_t cells = static_cast<std::size_t>(nx * ny);
    std::vector<std::int64_t> residual(cells, 0);
    std::vector<std::uint8_t> mask_bytes(cells, 0);
    for (std::size_t k = 0; k < cells; ++k) {
        residual[k] = layers[static_cast<std::size_t>(rng.between(0, 255))];
        mask_bytes[k] = static_cast<std::uint8_t>(mask[k] ? 1 : 0);
    }

    p.width = static_cast<std::size_t>(nx);
    p.height = static_cast<std::size_t>(ny);
    p.max_lines = static_cast<std::size_t>(rng.between(20, 80));
    p.input.canvas.width = nx;
    p.input.canvas.height = ny;
    p.input.canvas.pixel_um = canvas.pixel_um;
    p.input.canvas.origin_x = -half_w;
    p.input.canvas.origin_y = -half_h;
    p.input.canvas.residual = residual;
    p.input.canvas.mask = mask_bytes;
    p.input.admissibility = p.table.get();
    p.input.nails = nails;
    p.input.string_diameter = kPixelUm;
    p.input.transparency = alpha;
    p.input.start_nail = static_cast<std::size_t>(rng.between(0, p.nails - 1));
    p.input.max_length = static_cast<std::int64_t>(rng.between(20000, 300000));
    p.input.error_threshold_percent = 0.0;
    return p;
}

// ---- Runs and checks
// ------------------------------------------------------------------------------------

// What one engine run gives the battery: the report summary and the step records.
struct Run {
    compare::EngineSummary summary;
    std::vector<path::GreedyStep> steps;
};

double ms_between(Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}

// Summary of a finished run: the stop is the value the run returned, the time is measured by the
// caller.
Run summarise(const path::LineSearch &search, path::StopReason stop, double ms) {
    Run run;
    run.summary.lines = search.lines();
    run.summary.stop = stop;
    run.summary.length_um = search.length_um();
    run.summary.error_percent = search.error_percent();
    run.summary.ms = ms;
    run.steps = search.steps();
    return run;
}

// The CPU engine to the line limit of the project.
Run run_cpu(const Project &p) {
    path::GreedySearch search(p.input);
    const Clock::time_point from = Clock::now();
    const path::StopReason stop = search.run(p.max_lines, nullptr, nullptr);
    return summarise(search, stop, ms_between(from, Clock::now()));
}

// The GPU engine on WARP to the line limit of the project. Throws gpu::GpuError when the device or
// a batch fails.
Run run_gpu(const Project &p, gpu::GpuRuntime &runtime) {
    gpu::GpuSearch search(p.input, gpu::AdapterKind::kSoftware, runtime);
    const Clock::time_point from = Clock::now();
    const path::StopReason stop = search.run(p.max_lines, nullptr, nullptr);
    return summarise(search, stop, ms_between(from, Clock::now()));
}

// The first problem of a GPU result, or an empty text when the result is valid (SC-002, FR-015):
// the start record is the start state, every segment is admissible from the record before it, the
// line count matches the records, the stop reason agrees with the line count, the string stays
// within the budget and the error is a percentage.
std::string gpu_problem(const Project &p, const Run &run) {
    const std::vector<path::GreedyStep> &steps = run.steps;
    if (steps.size() != run.summary.lines + 1)
        return "the step count is not the line count plus one";
    if (steps[0].kind != path::kStepStart || steps[0].nail != p.input.start_nail ||
        steps[0].winding != path::kClockwise)
        return "the start record is not the start state";
    for (std::size_t k = 1; k < steps.size(); ++k) {
        const path::GreedyStep &from = steps[k - 1];
        const path::GreedyStep &to = steps[k];
        if (to.kind != path::kStepSegment || to.nail >= p.nails)
            return "a record after the start is not a segment of a nail of the layout";
        if (!p.table->admissible(from.nail, from.winding, to.nail, to.winding))
            return "a step is not admissible";
    }
    if (run.summary.stop == path::kStopLineLimit && run.summary.lines != p.max_lines)
        return "the run stopped at the line limit before it drew all the lines";
    if (run.summary.lines > p.max_lines)
        return "the run drew more lines than the limit";
    if (run.summary.length_um > static_cast<double>(p.input.max_length))
        return "the string is longer than the budget";
    const double error = run.summary.error_percent;
    if (!(error >= 0.0 && error <= 100.0))
        return "the error is not a percentage";
    return "";
}

// Runs both engines on the project, checks the GPU result, prints the report line and adds it to
// lines.
void compare_project(const Project &p, gpu::GpuRuntime &runtime, std::vector<std::string> *lines) {
    INFO("project " << p.name);
    const Run cpu = run_cpu(p);
    Run gpu_run = Run();
    try {
        gpu_run = run_gpu(p, runtime);
    } catch (const gpu::GpuError &error) {
        FAIL("the GPU run of " << p.name << " failed: " << error.what());
    }
    const std::string problem = gpu_problem(p, gpu_run);
    if (!problem.empty())
        FAIL_CHECK(p.name << ": invalid GPU result: " << problem);

    compare::ProjectReport report;
    report.project = p.name;
    report.nails = p.nails;
    report.canvas_width = p.width;
    report.canvas_height = p.height;
    report.cpu = cpu.summary;
    report.gpu = gpu_run.summary;
    report.difference = compare::first_difference(cpu.steps, gpu_run.steps);
    const std::string line = compare::report_line(report);
    std::printf("%s\n", line.c_str());
    lines->push_back(line);
}

// A step record for the report tests.
path::GreedyStep make_step(path::StepKind kind, std::size_t nail, path::Rotation winding) {
    path::GreedyStep step;
    step.kind = kind;
    step.nail = nail;
    step.winding = winding;
    return step;
}

// Makes the runtime ready for a WARP run: the capability check compiles the kernels (research D8).
// A run without compiled kernels is a missing GPU result, so the test fails with the reason of the
// check.
void prepare_gpu(gpu::GpuRuntime &runtime) {
    const gpu::CapabilityReport report = runtime.capability();
    INFO("GPU capability check: " << report.reason);
    REQUIRE(!runtime.kernels().empty());
}

} // namespace

// ---- The report helpers: the first difference and the report line (no engine runs)
// ------------------------------

TEST_CASE("first difference finds the first step where the sequences differ", "[gpu-compare]") {
    const std::vector<path::GreedyStep> cpu = {
        make_step(path::kStepStart, 3, path::kClockwise),
        make_step(path::kStepSegment, 5, path::kCounterClockwise),
        make_step(path::kStepSegment, 7, path::kClockwise)};
    SECTION("equal sequences have no difference") {
        CHECK_FALSE(compare::first_difference(cpu, cpu).found);
    }
    SECTION("a different nail is found at its step") {
        std::vector<path::GreedyStep> gpu = cpu;
        gpu[2].nail = 8;
        const compare::FirstDifference d = compare::first_difference(cpu, gpu);
        CHECK(d.found);
        CHECK(d.step == 2u);
        CHECK(d.cpu_has_step);
        CHECK(d.gpu_has_step);
        CHECK(d.cpu.nail == 7u);
        CHECK(d.gpu.nail == 8u);
    }
    SECTION("a different rotation is found at its step") {
        std::vector<path::GreedyStep> gpu = cpu;
        gpu[1].winding = path::kClockwise;
        const compare::FirstDifference d = compare::first_difference(cpu, gpu);
        CHECK(d.found);
        CHECK(d.step == 1u);
        CHECK(d.cpu.winding == path::kCounterClockwise);
        CHECK(d.gpu.winding == path::kClockwise);
    }
    SECTION("a sequence that ends first differs at its end") {
        std::vector<path::GreedyStep> gpu = cpu;
        gpu.pop_back();
        const compare::FirstDifference d = compare::first_difference(cpu, gpu);
        CHECK(d.found);
        CHECK(d.step == 2u);
        CHECK(d.cpu_has_step);
        CHECK_FALSE(d.gpu_has_step);
        std::vector<path::GreedyStep> longer = cpu;
        longer.push_back(make_step(path::kStepSegment, 9, path::kClockwise));
        const compare::FirstDifference e = compare::first_difference(cpu, longer);
        CHECK(e.found);
        CHECK(e.step == 3u);
        CHECK_FALSE(e.cpu_has_step);
        CHECK(e.gpu_has_step);
    }
}

TEST_CASE("report line says identical, or the first differing step of both engines",
          "[gpu-compare]") {
    const std::vector<path::GreedyStep> cpu = {
        make_step(path::kStepStart, 3, path::kClockwise),
        make_step(path::kStepSegment, 5, path::kCounterClockwise),
        make_step(path::kStepSegment, 7, path::kClockwise)};
    compare::ProjectReport report;
    report.project = "v-031";
    report.nails = 24;
    report.canvas_width = 96;
    report.canvas_height = 96;
    report.cpu.lines = 2;
    report.cpu.stop = path::kStopLineLimit;
    report.cpu.length_um = 12345.0;
    report.cpu.error_percent = 1.5;
    report.cpu.ms = 12.3;
    report.gpu = report.cpu;
    report.gpu.error_percent = 1.62;
    report.gpu.ms = 4.5;
    const std::string prefix =
        "v-031 canvas=96x96 nails=24 cpu: lines=2 stop=line_limit length_um=12345 "
        "error=1.500000 ms=12.3 gpu: lines=2 stop=line_limit length_um=12345 "
        "error=1.620000 ms=4.5 ";
    SECTION("equal sequences are identical") {
        report.difference = compare::first_difference(cpu, cpu);
        CHECK(compare::report_line(report) == prefix + "identical");
    }
    SECTION("a different nail names the step, both nails and the error difference") {
        std::vector<path::GreedyStep> gpu = cpu;
        gpu[2].nail = 8;
        gpu[2].winding = path::kCounterClockwise;
        report.difference = compare::first_difference(cpu, gpu);
        CHECK(
            compare::report_line(report) ==
            prefix +
                "differs at step 2 (cpu: nail 7 cw, gpu: nail 8 ccw), error difference +0.120000");
    }
    SECTION("a sequence that ends first names none for the engine that ended") {
        std::vector<path::GreedyStep> gpu = cpu;
        gpu.pop_back();
        report.difference = compare::first_difference(cpu, gpu);
        CHECK(compare::report_line(report) ==
              prefix + "differs at step 2 (cpu: nail 7 cw, gpu: none), error difference +0.120000");
    }
}

TEST_CASE("engine comparison: every vector of vectors-006.json on both engines (US4)",
          "[gpu-compare]") {
    gpu::GpuRuntime runtime(gpu::system_loader_table(), gpu::system_clock());
    prepare_gpu(runtime);
    const std::string text = read_text(LOOMORA_PATH_VECTORS_JSON);
    json::Document doc;
    json::parse_document(text.data(), text.size(), doc, kEntry);
    const Fields root(doc, kEntry, "");
    const Value &cases = root.array("cases");
    REQUIRE(size_of(cases) > 0);

    std::vector<std::string> lines;
    for (std::size_t i = 0; i < size_of(cases); ++i) {
        const Project p = project_of_vector(at(cases, i));
        compare_project(p, runtime, &lines);
    }
    CHECK(lines.size() == size_of(cases));
}

TEST_CASE("engine comparison: random small instances on both engines (US4, fixed seed)",
          "[gpu-compare]") {
    gpu::GpuRuntime runtime(gpu::system_loader_table(), gpu::system_clock());
    prepare_gpu(runtime);
    Random rng(kRandomSeed);

    std::vector<std::string> lines;
    for (std::size_t i = 0; i < kRandomProjects; ++i) {
        const Project p = random_project(i, path::kStandard, rng);
        compare_project(p, runtime, &lines);
    }
    CHECK(lines.size() == kRandomProjects);
}

TEST_CASE("engine comparison: the three resolution levels on both engines (US4, FR-015)",
          "[gpu-compare]") {
    gpu::GpuRuntime runtime(gpu::system_loader_table(), gpu::system_clock());
    prepare_gpu(runtime);
    Random rng(kLevelSeed);
    const path::Resolution levels[] = {path::kStandard, path::kHighQuality, path::kLowMemory};

    std::vector<std::string> lines;
    for (const path::Resolution level : levels) {
        for (std::size_t i = 0; i < kProjectsPerLevel; ++i) {
            const Project p = random_project(i, level, rng);
            compare_project(p, runtime, &lines);
        }
    }
    CHECK(lines.size() == 3 * kProjectsPerLevel);
}

// ---- The reference project on both engines (US4, FR-015)
// ----------------------------------------------------------

namespace {

namespace fx = path_reference;

const std::uint32_t kReferenceSide = 512; // target side in pixels, as in test_gpu_hardware.cpp
const std::uint64_t kReferenceAvailable =
    1024ull * 1024ull * 1024ull; // the standard level fits (spec 006 D9)
const unsigned kReferenceLines =
    100; // the first lines of the reference computation, the same for both engines

// The admissibility table of a job is built in blocks of this many nail pairs, one block per
// advance call (core/src/path/job.cpp). The blocks of a project of `nails` nails, plus a margin.
const std::uint64_t kPrepareChunkPairs = 4096;
const std::uint64_t kPrepareMarginCalls = 4;

std::uint64_t prepare_call_bound(std::uint64_t nails) {
    const std::uint64_t pairs = nails * (nails - 1u) / 2u;
    return (pairs + kPrepareChunkPairs - 1u) / kPrepareChunkPairs + kPrepareMarginCalls;
}

// Frees a job when it goes out of scope.
struct JobGuard {
    loomora_path_job *job;
    explicit JobGuard(loomora_path_job *created) : job(created) {}
    ~JobGuard() { loomora_path_job_free(job); }
    JobGuard(const JobGuard &) = delete;
    JobGuard &operator=(const JobGuard &) = delete;
};

// The reference target as RGBA8, top row first: a gradient, as in test_gpu_result.cpp.
std::vector<std::uint8_t> reference_target() {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(kReferenceSide) * kReferenceSide * 4u);
    for (std::uint32_t y = 0; y < kReferenceSide; ++y)
        for (std::uint32_t x = 0; x < kReferenceSide; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * kReferenceSide + x) * 4u;
            px[i] = static_cast<std::uint8_t>(x * 255u / (kReferenceSide - 1));
            px[i + 1] = static_cast<std::uint8_t>(y * 255u / (kReferenceSide - 1));
            px[i + 2] = 128;
            px[i + 3] = 255;
        }
    return px;
}

// The compute_path request of the reference project for one engine. The GPU request names the
// software adapter (WARP), so the battery runs on a machine without a graphics card.
std::string reference_request(const fx::Ids &ids, const char *engine) {
    const std::string adapter = std::string(engine) == "gpu" ? ",\"gpu_adapter\":\"software\"" : "";
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) +
           "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":" +
           fx::uint_text(kReferenceLines) +
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,"
           "\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"" +
           engine + "\"" + adapter + ",\"strategy\":\"sequential\",\"start_nail\":null}";
}

// The progress callback of a run that never stops.
int32_t keep_going(void *user, uint64_t done, uint64_t total) {
    (void)user;
    (void)done;
    (void)total;
    return 0;
}

// One engine on the reference project: its report summary, its steps and the engine that ran the
// job.
struct ReferenceRun {
    compare::EngineSummary summary;
    std::vector<path::GreedyStep> steps;
    std::string used;
    std::uint32_t canvas_w;
    std::uint32_t canvas_h;
};

// The step record of the report from a C API step: type 1 is the start, rotation 0 is clockwise
// (loomora_project.h).
path::GreedyStep step_of(const loomora_step &raw) {
    path::GreedyStep step;
    step.kind = raw.type == 1 ? path::kStepStart : path::kStepSegment;
    step.nail = raw.nail;
    step.winding = raw.rotation == 0 ? path::kClockwise : path::kCounterClockwise;
    return step;
}

// The engine that ran a job, from its engine information (loomora_path.h).
std::string engine_used(const loomora_path_job *job) {
    std::vector<char> buf(4096);
    const int64_t size = loomora_path_job_engine(job, &buf[0], buf.size());
    REQUIRE(size > 0);
    rapidjson::Document doc;
    doc.Parse(std::string(buf.begin(), buf.begin() + size).c_str());
    REQUIRE(doc.IsObject());
    return doc["used"].GetString();
}

// Runs one engine on the reference project to the line limit and reads its progress, steps and
// engine back.
ReferenceRun run_reference(loomora_project *project, const fx::Ids &ids, const char *engine,
                           const std::vector<std::uint8_t> &target) {
    loomora_path_job *created = nullptr;
    REQUIRE(loomora_path_job_create(project, reference_request(ids, engine).c_str(), &target[0],
                                    kReferenceSide, kReferenceSide, kReferenceAvailable,
                                    &created) == 0);
    JobGuard guard(created);
    const Clock::time_point from = Clock::now();
    // The first calls build the admissibility table, one block each. The call that completes it
    // draws the lines.
    const std::uint64_t bound = prepare_call_bound(fx::kReferenceNailCount);
    loomora_path_progress progress;
    std::memset(&progress, 0, sizeof progress);
    std::uint64_t calls = 0;
    do {
        REQUIRE(loomora_path_job_advance(created, 100000, keep_going, nullptr) == 0);
        REQUIRE(loomora_path_job_progress(created, &progress) == 0);
        ++calls;
    } while (progress.phase == 0u && calls < bound);
    REQUIRE(progress.phase != 0u); // the prepare phase ended within the bound

    ReferenceRun run;
    run.summary.ms = ms_between(from, Clock::now());
    run.summary.lines = static_cast<std::size_t>(progress.lines);
    run.summary.stop = static_cast<path::StopReason>(progress.stop_reason);
    run.summary.length_um = progress.length_mm * 1000.0;
    run.summary.error_percent = progress.error_percent;
    run.canvas_w = progress.canvas_w;
    run.canvas_h = progress.canvas_h;

    const int64_t count = loomora_path_job_step_count(created);
    REQUIRE(count == static_cast<int64_t>(progress.lines) + 1);
    std::vector<loomora_step> raw(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_read_steps(created, 0, raw.size(), &raw[0]) == count);
    for (const loomora_step &step : raw)
        run.steps.push_back(step_of(step));
    run.used = engine_used(created);
    return run;
}

} // namespace

// Both engines on the reference project (250 nails, standard resolution) through the C API. The
// line is reported whatever the difference. The admissibility of the steps is not checked here: the
// C API gives no table, and the battery above checks it on the vectors and the random projects.
TEST_CASE("engine comparison: the reference project on both engines (US4, FR-015)",
          "[gpu-compare]") {
    fstest::ScratchDir dir("gpu-compare-reference");
    const std::string file_path = dir.file("reference-compare.loomora");
    fx::Ids ids;
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, fx::kReferenceNailCount, &ids) == 0);
    REQUIRE(fx::save_project(editor, file_path.c_str()) == 0);
    loomora_editor_close(editor);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(file_path.c_str(), nullptr, nullptr, &project, &report) == 0);
    loomora_report_free(report);

    const std::vector<std::uint8_t> target = reference_target();
    const ReferenceRun cpu = run_reference(project, ids, "cpu", target);
    const ReferenceRun gpu = run_reference(project, ids, "gpu", target);
    loomora_project_close(project);

    CHECK(cpu.used == "cpu");
    CHECK(gpu.used == "gpu");
    CHECK(gpu.summary.lines > 0u);

    compare::ProjectReport row;
    row.project = "reference";
    row.nails = fx::kReferenceNailCount;
    row.canvas_width = gpu.canvas_w;
    row.canvas_height = gpu.canvas_h;
    row.cpu = cpu.summary;
    row.gpu = gpu.summary;
    row.difference = compare::first_difference(cpu.steps, gpu.steps);
    const std::string line = compare::report_line(row);
    std::printf("%s\n", line.c_str());
    CHECK(!line.empty());
}
