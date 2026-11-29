// Benchmark of one singular-point placement run per picture type (spec 008, quickstart.md section 4). It is
// not a test: the optional target loomora_bench_single_run builds it (core/tests/CMakeLists.txt, EXCLUDE_FROM_ALL),
// and ctest does not run it. Time it in Release only. Usage: loomora_bench_single_run (no argument).
//
// Each run calls loomora_placement_run once (the C API of core/include/loomora_placement.h), timed around that
// call only with the steady clock. The picture is 1,000 by 1,000 pixels of 8-bit luminance, on a 300 mm square
// support; the placement asks for 200 nails, a minimum distance of 2 mm, the singular-point method (edge):
//   solid_shapes: white background (255) with a black five-point star in the middle;
//   photograph:   dark background (40) with a disc of radius 350 pixels in the middle, its value going from
//                 220 at the left edge of the picture to 240 at the right edge (a gradient inside the disc);
//                 black_white_threshold is 128.
// Each picture is run 5 times: one line per run, then the median of the 5 times per picture.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../include/loomora.h"
#include "../include/loomora_placement.h"
#include "basic_project.hpp"

namespace {

typedef std::chrono::steady_clock Clock;

const std::uint32_t kSide = 1000;     // the picture side, in pixels
const double kSupportMm = 300.0;      // the side of the square support, in millimetres
const std::uint32_t kCount = 200;     // the nails asked for
const double kDistanceMm = 2.0;       // the minimum distance between two nails
const double kNailDiameterMm = 1.0;   // the nail diameter
const int kRuns = 5;                  // the runs of each picture
const std::size_t kFieldCap = 256;    // the buffer of the refusal field

struct Point2 {
    double x;
    double y;
};

typedef std::vector<std::uint8_t> Gray; // luminance, row 0 at the top, kSide * kSide bytes

// Whether the point (px, py) lies inside the polygon (even-odd rule).
bool inside_polygon(const std::vector<Point2> &polygon, double px, double py) {
    bool inside = false;
    const std::size_t n = polygon.size();
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const Point2 &a = polygon[i];
        const Point2 &b = polygon[j];
        if ((a.y > py) != (b.y > py) && px < (b.x - a.x) * (py - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

// The ten vertices of a five-point star centred in the picture, one point up, inner radius 0.381966 of the outer.
std::vector<Point2> star_polygon() {
    const double pi = 3.14159265358979323846;
    const double outer = 380.0;
    const double inner = outer * 0.381966;
    const double centre = kSide / 2.0;
    std::vector<Point2> star;
    for (int k = 0; k < 10; ++k) {
        const double radius = (k % 2 == 0) ? outer : inner;
        const double angle = -pi / 2.0 + k * pi / 5.0;
        Point2 p = {centre + radius * std::cos(angle), centre + radius * std::sin(angle)};
        star.push_back(p);
    }
    return star;
}

// The Solid shapes picture: a black star on a white background.
Gray make_solid_shapes() {
    const std::vector<Point2> star = star_polygon();
    Gray gray(static_cast<std::size_t>(kSide) * kSide, 255);
    for (std::uint32_t y = 0; y < kSide; ++y) {
        for (std::uint32_t x = 0; x < kSide; ++x) {
            if (inside_polygon(star, x + 0.5, y + 0.5))
                gray[static_cast<std::size_t>(y) * kSide + x] = 0;
        }
    }
    return gray;
}

// The Photograph picture: a dark background of 40 with a bright disc in the middle, graded from 220 to 240.
// The black and white threshold (128) separates the two, so the fill outline exists (the disc boundary).
Gray make_photograph() {
    const double radius = 350.0;
    const double centre = kSide / 2.0;
    Gray gray(static_cast<std::size_t>(kSide) * kSide, 40);
    for (std::uint32_t y = 0; y < kSide; ++y) {
        for (std::uint32_t x = 0; x < kSide; ++x) {
            const double dx = x + 0.5 - centre;
            const double dy = y + 0.5 - centre;
            if (dx * dx + dy * dy < radius * radius)
                gray[static_cast<std::size_t>(y) * kSide + x] =
                    static_cast<std::uint8_t>(220 + (20 * x) / (kSide - 1));
        }
    }
    return gray;
}

std::string number(double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6f", value);
    return std::string(buffer);
}

// The params_json of a run: the singular-point placement (edge) of a Solid shapes or a Photograph picture.
// The edge object holds the detector and its thresholds for both picture types, as the parser requires them;
// black_white_threshold is written for the Photograph only (FR-011).
std::string params_json(bool photograph, std::uint32_t frame, std::uint32_t layout) {
    std::string json = "{\"frame\":" + basic_project::num(frame) + ",\"layout\":" + basic_project::num(layout);
    json += ",\"image\":7,\"placement\":\"edge\"";
    json += photograph ? ",\"picture_type\":\"photograph\"" : ",\"picture_type\":\"solid_shapes\"";
    json += ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150";
    if (photograph)
        json += ",\"black_white_threshold\":128";
    json += "}";
    json += ",\"count\":" + basic_project::num(kCount);
    json += ",\"seed\":\"0123456789abcdef\",\"computed_name\":\"benchmark\"";
    json += ",\"min_distance_mm\":" + number(kDistanceMm);
    json += ",\"nail_diameter_mm\":" + number(kNailDiameterMm) + "}";
    return json;
}

// One timed call of loomora_placement_run. Returns false when the run is refused; nails gets the nail count.
bool run_once(const loomora_editor *editor, const std::string &json, const Gray &gray, double &ms,
              long long &nails) {
    const double half = kSupportMm / 2.0;
    std::vector<loomora_point> outline(4);
    const double corners[4][2] = {{-half, -half}, {half, -half}, {half, half}, {-half, half}};
    for (std::size_t i = 0; i < 4; ++i) {
        outline[i].x = corners[i][0];
        outline[i].y = corners[i][1];
    }
    loomora_placement_input in = loomora_placement_input();
    in.params_json = json.c_str();
    in.width_mm = kSupportMm;
    in.height_mm = kSupportMm;
    in.outline = &outline[0];
    in.outline_count = outline.size();
    in.gray = &gray[0];
    in.gray_width = kSide;
    in.gray_height = kSide;

    char field[kFieldCap];
    field[0] = '\0';
    loomora_placement *handle = NULL;
    const Clock::time_point start = Clock::now();
    const int32_t rc = loomora_placement_run(editor, &in, NULL, NULL, &handle, field, sizeof field);
    const Clock::time_point end = Clock::now();
    if (rc != 0) {
        std::fprintf(stderr, "loomora_placement_run failed: code %d, field \"%s\"\n", static_cast<int>(rc), field);
        return false;
    }
    nails = static_cast<long long>(loomora_placement_count(handle));
    loomora_placement_free(handle);
    ms = std::chrono::duration<double, std::milli>(end - start).count();
    return true;
}

// The median of an odd number of values.
double median_of(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

} // namespace

int main() {
#ifdef NDEBUG
    std::printf("build: optimised (NDEBUG defined)\n");
#else
    std::printf("build: NOT optimised (NDEBUG not defined): the timings are not meaningful\n");
#endif
    std::printf("picture %u x %u pixels, support %.0f x %.0f mm, %u nails, minimum distance %.1f mm, "
                "method edge (singular points)\n",
                static_cast<unsigned int>(kSide), static_cast<unsigned int>(kSide), kSupportMm, kSupportMm,
                static_cast<unsigned int>(kCount), kDistanceMm);

    loomora_editor *editor = NULL;
    uint32_t frame = 0;
    uint32_t layout = 0;
    if (basic_project::create(&editor) != 0 || basic_project::add_frame_and_layout(editor, &frame, &layout) != 0) {
        std::fprintf(stderr, "cannot create the project of the benchmark\n");
        if (editor != NULL)
            loomora_editor_close(editor);
        return 2;
    }

    const char *const names[2] = {"solid_shapes", "photograph"};
    const Gray pictures[2] = {make_solid_shapes(), make_photograph()};
    std::vector<double> times[2];
    bool ok = true;
    std::printf("%-13s %5s %12s %8s\n", "picture", "run", "time (ms)", "nails");
    for (int p = 0; p < 2 && ok; ++p) {
        const std::string json = params_json(p == 1, frame, layout);
        for (int run = 1; run <= kRuns && ok; ++run) {
            double ms = 0.0;
            long long nails = 0;
            if (!run_once(editor, json, pictures[p], ms, nails)) {
                ok = false;
                break;
            }
            times[p].push_back(ms);
            std::printf("%-13s %5d %12.3f %8lld\n", names[p], run, ms, nails);
        }
    }
    if (ok) {
        for (int p = 0; p < 2; ++p)
            std::printf("median %s: %.3f ms (%d runs)\n", names[p], median_of(times[p]), kRuns);
    }
    loomora_editor_close(editor);
    return ok ? 0 : 1;
}
