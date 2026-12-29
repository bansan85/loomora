// Greedy search on string layers (spec 006, the layer model of ADR 0039, canvas.hpp): one segment takes one layer, 256
// units (Q8), from each pixel it crosses. The transmittance of k units is T = exp(-c k / 256), with c = -ln(1 - a) in
// Q32 (integers only). The transmittance error (greedy.hpp) is the mean over the mask of |T_target - T_reached|, in
// percent. The expected values are written by hand from these definitions; the logarithms of the test are in double
// (allowed in the tests), and the tolerances cover the error of the integer log (fixed_math.hpp).
//
// The geometry is fixed: two nails of radius 100 um at (250, 500) and (750, 500), string diameter 100 um, pixels of
// 100 um with pixel (0, 0) at the origin, so that the external tangent of two clockwise rotations runs along the row
// of pixel centres y = 650 um. Only pixel (4, 6), centre (450, 650) um, is masked, and no other tangent covers it, so
// the first line of every test is the segment over that pixel.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "path/admissibility.hpp"
#include "path/canvas.hpp"
#include "path/fixed_math.hpp"
#include "path/greedy.hpp"

namespace lp = loomora::path;

namespace {

const std::int64_t kLayer = 256; // one string layer, Q8 units

lp::Point point(std::int64_t x, std::int64_t y) {
    lp::Point p = {x, y};
    return p;
}

lp::NailGeometry nail(std::int64_t x, std::int64_t y, std::int64_t radius) {
    lp::NailGeometry n = lp::NailGeometry();
    n.centre = point(x, y);
    n.radius = radius;
    return n;
}

// The tolerance in percent of a test value that the integer c moves. The error of c is at most 32 Q32 units
// (fixed_math.hpp), and a transmittance T = exp(-c k / 256) moves by T (c k / 256) (32 / c) at most, that is at most
// 1/e (32 / 2^32) / c, where T (-ln T) <= 1/e. A reached transmittance adds a second term, so `terms` is 1 when one of
// the two transmittances is exact (no layer placed: T = 1) and 2 otherwise. The margin 1e-6 covers the rounding of exp.
double log_tolerance_percent(double a, int terms) {
    const double c = -std::log1p(-a);
    return 100.0 * terms * (1.0 / 2.718281828459045) * (32.0 / 4294967296.0) / c + 1e-6;
}

// A run input and the admissibility table it points to (the table is owned here, so the pointer stays valid when the
// scene is moved).
struct Scene {
    std::unique_ptr<lp::AdmissibilityTable> table;
    lp::GreedyInput input;
};

// The two-nail scene of the file, with one masked pixel of target `target` (Q8 layers) and transparency `a`.
Scene one_pixel(std::int64_t target, double a, double threshold) {
    lp::AdmissibilityInput layout;
    layout.region.outline.push_back(point(0, 0));
    layout.region.outline.push_back(point(1000, 0));
    layout.region.outline.push_back(point(1000, 1000));
    layout.region.outline.push_back(point(0, 1000));
    layout.nails.push_back(nail(250, 500, 100));
    layout.nails.push_back(nail(750, 500, 100));
    layout.string_diameter = 100;
    layout.min_step = 100;

    Scene s;
    s.table.reset(new lp::AdmissibilityTable(layout));
    REQUIRE(s.table->build_step(1000000));
    REQUIRE(s.table->complete());

    const std::size_t cells = 10 * 10;
    const std::size_t masked = 6 * 10 + 4; // pixel (4, 6)
    s.input.canvas.width = 10;
    s.input.canvas.height = 10;
    s.input.canvas.pixel_um = 100;
    s.input.canvas.origin_x = 0;
    s.input.canvas.origin_y = 0;
    s.input.canvas.residual.assign(cells, 0);
    s.input.canvas.mask.assign(cells, 0);
    s.input.canvas.residual[masked] = target;
    s.input.canvas.mask[masked] = 1;
    s.input.admissibility = s.table.get();
    s.input.nails = layout.nails;
    s.input.string_diameter = 100;
    s.input.transparency = a;
    s.input.start_nail = 0;
    s.input.max_length = 1000000000;
    s.input.error_threshold_percent = threshold;
    return s;
}

} // namespace

TEST_CASE("greedy layers: a segment takes one layer, 256 units, from a pixel of two layers", "[path][greedy]") {
    // a = 0.5: T = (1/2)^2 = 1/4 for the two target layers, and T = 1 with no layer placed. The error starts at
    // |1/4 - 1| = 3/4, that is 75 percent (one masked pixel: the mean is the value itself).
    Scene s = one_pixel(2 * kLayer, 0.5, 0.0);
    lp::GreedySearch search(s.input);
    REQUIRE(search.error_percent() == Approx(75.0).margin(log_tolerance_percent(0.5, 1)));

    REQUIRE(search.run(1, nullptr, nullptr) == lp::kStopLineLimit);
    REQUIRE(search.lines() == 1);
    REQUIRE(search.steps()[1].kind == lp::kStepSegment);
    REQUIRE(search.steps()[1].nail == 1);
    // One layer placed: T = 1/2 against the target 1/4, so the error is |1/2 - 1/4| = 25 percent. Had the line placed
    // both layers, the error would be 0.
    REQUIRE(search.error_percent() == Approx(25.0).margin(log_tolerance_percent(0.5, 2)));
}

TEST_CASE("greedy layers: the error is 0 when the pixel reaches its target", "[path][greedy]") {
    // One target layer at a = 0.5: T = 1/2, so the error starts at 50 percent. The segment places the layer: the reached
    // count and the target count are the same integer, so the error is exactly 0, and the run stops with the error
    // threshold after one line.
    Scene start = one_pixel(kLayer, 0.5, 0.5);
    lp::GreedySearch before(start.input);
    REQUIRE(before.error_percent() == Approx(50.0).margin(log_tolerance_percent(0.5, 1)));

    Scene s = one_pixel(kLayer, 0.5, 0.5);
    const lp::GreedyResult result = lp::run_greedy(s.input, 10, nullptr, nullptr);
    REQUIRE(result.lines == 1);
    REQUIRE(result.stop == lp::kStopErrorThreshold);
    REQUIRE(result.error_percent == 0.0);
}

TEST_CASE("greedy layers: a pixel with no layer to place is not consumed further", "[path][greedy]") {
    // Target 0 (T = 1 already, the error is 0). A segment would take the pixel to -1 layer: its gain is 256 (2 * 0 -
    // 256) < 0, so no line is drawn and the run ends with no improvement, the error staying at 0.
    Scene s = one_pixel(0, 0.5, 0.0);
    const lp::GreedyResult result = lp::run_greedy(s.input, 10, nullptr, nullptr);
    REQUIRE(result.lines == 0);
    REQUIRE(result.stop == lp::kStopNoImprovement);
    REQUIRE(result.error_percent == 0.0);

    // With a threshold above 0, the error 0 is already below it: the run stops before the first line.
    Scene early = one_pixel(0, 0.5, 1.0);
    const lp::GreedyResult stopped = lp::run_greedy(early.input, 10, nullptr, nullptr);
    REQUIRE(stopped.lines == 0);
    REQUIRE(stopped.stop == lp::kStopErrorThreshold);
}

TEST_CASE("greedy layers: the error at the start is 100 times the mean of 1 - T over the mask", "[path][greedy]") {
    // Four masked pixels of 0, 1, 2 and 4 layers at a = 0.5: T = 1, 1/2, 1/4 and 1/16. The mean of 1 - T is
    // (0 + 1/2 + 3/4 + 15/16) / 4 = 0.546875, so the error is 54.6875 percent. No line is drawn.
    lp::GreedyInput input;
    input.canvas.width = 2;
    input.canvas.height = 2;
    input.canvas.pixel_um = 100;
    input.canvas.origin_x = 0;
    input.canvas.origin_y = 0;
    input.canvas.residual.push_back(0);
    input.canvas.residual.push_back(kLayer);
    input.canvas.residual.push_back(2 * kLayer);
    input.canvas.residual.push_back(4 * kLayer);
    for (int p = 0; p < 4; ++p)
        input.canvas.mask.push_back(1);
    input.admissibility = nullptr;
    input.string_diameter = 100;
    input.transparency = 0.5;
    input.start_nail = 0;
    input.max_length = 1000000000;
    input.error_threshold_percent = 0.0;
    lp::GreedySearch search(input);
    REQUIRE(search.error_percent() == Approx(54.6875).margin(log_tolerance_percent(0.5, 1)));
    REQUIRE(search.lines() == 0);
}

TEST_CASE("greedy layers: the overflow bounds hold at a = 0.001 on 1000 x 1000", "[path][greedy]") {
    // The largest count is at a = 0.001: c = -ln(0.999) = 0.0010005, and ln(255) / c = 5538.5 layers, that is about
    // 1.4179e6 units (the bounds below are written with 5530 and 5545 layers).
    const double a = 0.001;
    const std::int64_t n = 1000 * 1000;
    const std::int64_t most = lp::max_layers_q8(a);
    REQUIRE(most >= 5530 * kLayer);
    REQUIRE(most <= 5545 * kLayer);
    // Sum of squared residuals of a full canvas at the largest count (the energy, were it summed): n most^2 is about
    // 2.0e18, below 2^63 = 9.2e18. Checked in double, as the int64 product is the quantity being bounded.
    REQUIRE(static_cast<double>(n) * static_cast<double>(most) * static_cast<double>(most) < 9.2e18);
    // The gain of a segment, kLayer (2 sum - count kLayer) with sum <= count most, is bounded by 2 n most kLayer, about
    // 7.3e14, below 2^62.
    REQUIRE(2 * n * most * kLayer < (std::int64_t(1) << 62));

    // A full canvas at the largest count, nothing placed: every pixel has T = exp(-c most / 256), that is 1/255 (black),
    // and the error is 100 (1 - 1/255) percent. Only the start term is exact, so one term of the log tolerance.
    lp::GreedyInput input;
    input.canvas.width = 1000;
    input.canvas.height = 1000;
    input.canvas.pixel_um = 100;
    input.canvas.origin_x = 0;
    input.canvas.origin_y = 0;
    input.canvas.residual.assign(static_cast<std::size_t>(n), most);
    input.canvas.mask.assign(static_cast<std::size_t>(n), 1);
    input.admissibility = nullptr;
    input.string_diameter = 100;
    input.transparency = a;
    input.start_nail = 0;
    input.max_length = 1000000000;
    input.error_threshold_percent = 0.0;
    lp::GreedySearch search(input);
    REQUIRE(search.error_percent() == Approx(100.0 * (1.0 - 1.0 / 255.0)).margin(log_tolerance_percent(a, 1)));
}

TEST_CASE("greedy layers: the layer counts stay in the int64 bounds at a = 0.01 on 1000 x 1000", "[path][greedy]") {
    const double a = 0.01;
    const std::int64_t n = 1000 * 1000;
    const std::int64_t most = lp::max_layers_q8(a);

    // ln(255) / -ln(0.99) = 551.3 layers, so the saturation is 141,000 units or so (550 and 552 layers bound it).
    REQUIRE(most >= 550 * kLayer);
    REQUIRE(most <= 552 * kLayer);
    // Bound of the squared residuals (the energy of a residual, were it summed): n most^2 about 2e16, below 2^62.
    // The greedy sums the residuals linearly, and its gain is kLayer (2 sum - count kLayer), about 7e13 here, below
    // 2^62 as well.
    REQUIRE(n * most * most < (std::int64_t(1) << 62));
    REQUIRE(2 * n * most * kLayer < (std::int64_t(1) << 62));

    // A full canvas at the saturation, nothing placed yet: every pixel has T = (1 - a)^(most / 256), and the error is
    // 100 (1 - T) percent.
    lp::GreedyInput input;
    input.canvas.width = 1000;
    input.canvas.height = 1000;
    input.canvas.pixel_um = 100;
    input.canvas.origin_x = 0;
    input.canvas.origin_y = 0;
    input.canvas.residual.assign(static_cast<std::size_t>(n), most);
    input.canvas.mask.assign(static_cast<std::size_t>(n), 1);
    input.admissibility = nullptr;
    input.string_diameter = 100;
    input.transparency = a;
    input.start_nail = 0;
    input.max_length = 1000000000;
    input.error_threshold_percent = 0.0;
    lp::GreedySearch search(input);
    // The same integer transmittance as Search::transmittance: T = exp(-c most / 256) in Q32, with c from the layer
    // model of the transparency and the argument rounded half up (exp(-c k / 256) = (1 - a)^(k / 256)).
    const std::uint64_t c = lp::layer_coefficient_q32(lp::layer_transparency_q32(a));
    const std::uint64_t t_q32 = lp::exp_neg_q32((c * static_cast<std::uint64_t>(most) + 128) / 256);
    const double t = static_cast<double>(t_q32) / 4294967296.0;
    REQUIRE(search.error_percent() == Approx(100.0 * (1.0 - t)).margin(log_tolerance_percent(a, 1)));
}

// ---- several spools (spec 006, the weaving of the spools of a run) ----

TEST_CASE("greedy spools: one spool writes its start at construction, as before", "[path][greedy][spools]") {
    Scene s = one_pixel(2 * kLayer, 0.5, 0.0);
    lp::GreedySearch search(s.input);
    REQUIRE(search.steps().size() == 1);
    CHECK(search.steps()[0].kind == lp::kStepStart);
    CHECK(search.steps()[0].nail == 0);
    CHECK(search.steps()[0].spool == 0);
}

TEST_CASE("greedy spools: sequential weaves spool 0 to its budget, then spool 1 from the nail where spool 0 ended",
          "[path][greedy][spools]") {
    // The first segment is the straight tangent of 500 um from nail 0 to nail 1, so a budget of 500 um ends spool 0
    // after it. Spool 1 starts at nail 1 and its segment draws the pixel back to nail 0.
    Scene s = one_pixel(2 * kLayer, 0.5, 0.0);
    s.input.spool_max_length.push_back(500);
    s.input.spool_max_length.push_back(1000000000);
    lp::GreedySearch search(s.input, nullptr, lp::kWeaveSequential);
    search.run(10, nullptr, nullptr);

    const std::vector<lp::GreedyStep> &steps = search.steps();
    REQUIRE(steps.size() == 4);
    CHECK(steps[0].kind == lp::kStepStart);
    CHECK(steps[0].spool == 0);
    CHECK(steps[0].nail == 0);
    CHECK(steps[1].kind == lp::kStepSegment);
    CHECK(steps[1].spool == 0);
    CHECK(steps[1].nail == 1);
    CHECK(steps[1].length_um == 500);
    CHECK(steps[2].kind == lp::kStepStart);
    CHECK(steps[2].spool == 1);
    CHECK(steps[2].nail == 1);
    CHECK(steps[3].kind == lp::kStepSegment);
    CHECK(steps[3].spool == 1);
    CHECK(steps[3].nail == 0);
    CHECK(search.lines() == 2);
}

TEST_CASE("greedy spools: a spool whose first segment exceeds its budget draws nothing, the next starts at the start nail",
          "[path][greedy][spools]") {
    Scene s = one_pixel(2 * kLayer, 0.5, 0.0);
    s.input.spool_max_length.push_back(100);
    s.input.spool_max_length.push_back(1000000000);
    lp::GreedySearch search(s.input, nullptr, lp::kWeaveSequential);
    search.run(10, nullptr, nullptr);

    const std::vector<lp::GreedyStep> &steps = search.steps();
    REQUIRE(steps.size() == 3);
    CHECK(steps[0].kind == lp::kStepStart);
    CHECK(steps[0].spool == 1);
    CHECK(steps[0].nail == 0);
    CHECK(steps[1].kind == lp::kStepSegment);
    CHECK(steps[1].spool == 1);
    CHECK(steps[1].nail == 1);
    CHECK(steps[2].spool == 1);
    CHECK(steps[2].nail == 0);
    CHECK(search.lines() == 2);
}

TEST_CASE("greedy spools: interleaved gives a tie of gains to the earlier spool", "[path][greedy][spools]") {
    // Both spools start at nail 0 with the same candidates, so the gains tie at every line: spool 0 draws them all.
    Scene s = one_pixel(2 * kLayer, 0.5, 0.0);
    s.input.spool_max_length.push_back(1000000000);
    s.input.spool_max_length.push_back(1000000000);
    lp::GreedySearch search(s.input, nullptr, lp::kWeaveInterleaved);
    CHECK(search.run(10, nullptr, nullptr) == lp::kStopNoImprovement);

    const std::vector<lp::GreedyStep> &steps = search.steps();
    REQUIRE(steps.size() == 3);
    CHECK(steps[0].kind == lp::kStepStart);
    CHECK(steps[0].spool == 0);
    CHECK(steps[1].kind == lp::kStepSegment);
    CHECK(steps[1].spool == 0);
    CHECK(steps[1].nail == 1);
    CHECK(steps[2].spool == 0);
    CHECK(steps[2].nail == 0);
    CHECK(search.lines() == 2);
}

TEST_CASE("greedy spools: interleaved takes the spool of larger gain at the next line", "[path][greedy][spools]") {
    // Pixels (4, 5) and (4, 4), centres (450, 550) and (450, 450) um, with 3 and 1 layers. The first line of spool 0
    // is the internal tangent from nail 0 (340, 620) to nail 1 (660, 380), which covers only (4, 5) and arrives
    // counter-clockwise. At line 2, spool 1 (unused, clockwise at nail 1) reaches (4, 5), now at 2 layers, by the same
    // tangent reversed. Spool 0 (counter-clockwise at nail 1) reaches only (4, 4), at 1 layer. A pixel of r layers adds
    // 2 r - 1 units of gain, so spool 1 has 3 units against 1 unit and draws next, from nail 1.
    Scene s = one_pixel(3 * kLayer, 0.5, 0.0);
    s.input.canvas.mask[64] = 0;
    s.input.canvas.residual[64] = 0;
    s.input.canvas.mask[54] = 1;
    s.input.canvas.residual[54] = 3 * kLayer;
    s.input.canvas.mask[44] = 1;
    s.input.canvas.residual[44] = kLayer;
    s.input.spool_max_length.push_back(1000000000);
    s.input.spool_max_length.push_back(1000000000);
    lp::GreedySearch search(s.input, nullptr, lp::kWeaveInterleaved);
    CHECK(search.run(2, nullptr, nullptr) == lp::kStopLineLimit);

    const std::vector<lp::GreedyStep> &steps = search.steps();
    REQUIRE(steps.size() == 4);
    CHECK(steps[0].kind == lp::kStepStart);
    CHECK(steps[0].spool == 0);
    CHECK(steps[0].nail == 0);
    CHECK(steps[1].kind == lp::kStepSegment);
    CHECK(steps[1].spool == 0);
    CHECK(steps[1].nail == 1);
    CHECK(steps[1].winding == lp::kCounterClockwise);
    CHECK(steps[1].length_um == 400);
    CHECK(steps[2].kind == lp::kStepStart);
    CHECK(steps[2].spool == 1);
    CHECK(steps[2].nail == 1);
    CHECK(steps[3].kind == lp::kStepSegment);
    CHECK(steps[3].spool == 1);
    CHECK(steps[3].nail == 0);
    CHECK(search.lines() == 2);
}
