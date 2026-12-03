// Greedy search on string layers (spec 006, the layer model of canvas.hpp): one segment takes one layer, 256 units
// (Q8), from each pixel it crosses; the transmittance error (greedy.hpp) is 100 sum |T_target - T_achieved| / sum
// T_target over the mask, with T = (1 - a)^layers; the layer counts stay in the int64 bounds at a transparency of 0.01
// on a 1000 x 1000 canvas. Every expected value is written by hand from these definitions.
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
#include "path/greedy.hpp"

namespace lp = loomora::path;

namespace {

const std::int64_t kLayer = 256; // one string layer, Q8 units

lp::Point point(std::int64_t x, std::int64_t y) {
    lp::Point p = {x, y};
    return p;
}

lp::NailGeometry nail(std::int64_t x, std::int64_t y, std::int64_t radius) {
    lp::NailGeometry n;
    n.centre = point(x, y);
    n.radius = radius;
    return n;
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
    // a = 0.5: T = (1/2)^2 = 1/4 for the two target layers, and 1 with no layer placed. The error starts at
    // 100 (1 - 1/4) / (1/4) = 300 percent.
    Scene s = one_pixel(2 * kLayer, 0.5, 0.0);
    lp::GreedySearch search(s.input);
    REQUIRE(search.error_percent() == Approx(300.0).margin(1e-9));

    REQUIRE(search.run(1, nullptr, nullptr) == lp::kStopLineLimit);
    REQUIRE(search.lines() == 1);
    REQUIRE(search.steps()[1].kind == lp::kStepSegment);
    REQUIRE(search.steps()[1].nail == 1);
    // One layer placed: T = 1/2 against the target 1/4, so the error is 100 (1/2 - 1/4) / (1/4) = 100 percent. Had the
    // line placed both layers, the error would be 0.
    REQUIRE(search.error_percent() == Approx(100.0).margin(1e-9));
}

TEST_CASE("greedy layers: the error is 0 when the pixel reaches its target", "[path][greedy]") {
    // One target layer at a = 0.5: T = 1/2. The error starts at 100 and is 0 once the segment has placed the layer, so
    // the run stops with the error threshold after one line.
    Scene start = one_pixel(kLayer, 0.5, 0.5);
    lp::GreedySearch before(start.input);
    REQUIRE(before.error_percent() == Approx(100.0).margin(1e-9));

    Scene s = one_pixel(kLayer, 0.5, 0.5);
    const lp::GreedyResult result = lp::run_greedy(s.input, 10, nullptr, nullptr);
    REQUIRE(result.lines == 1);
    REQUIRE(result.stop == lp::kStopErrorThreshold);
    REQUIRE(result.error_percent == Approx(0.0).margin(1e-12));
}

TEST_CASE("greedy layers: a pixel with no layer to place is not consumed further", "[path][greedy]") {
    // Target 0 (T = 1 already). A segment would take the pixel to -1 layer: its gain is 256 (2 * 0 - 256) < 0, so no
    // line is drawn and the run ends with no improvement, the error staying at 0.
    Scene s = one_pixel(0, 0.5, 0.0);
    const lp::GreedyResult result = lp::run_greedy(s.input, 10, nullptr, nullptr);
    REQUIRE(result.lines == 0);
    REQUIRE(result.stop == lp::kStopNoImprovement);
    REQUIRE(result.error_percent == Approx(0.0).margin(1e-12));

    // With a threshold above 0, the error 0 is already below it: the run stops before the first line.
    Scene early = one_pixel(0, 0.5, 1.0);
    const lp::GreedyResult stopped = lp::run_greedy(early.input, 10, nullptr, nullptr);
    REQUIRE(stopped.lines == 0);
    REQUIRE(stopped.stop == lp::kStopErrorThreshold);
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
    // 2^62 as well. A transparency below a few 1e-7 would break the second bound, so the format range must not go
    // that low.
    REQUIRE(n * most * most < (std::int64_t(1) << 62));
    REQUIRE(2 * n * most * kLayer < (std::int64_t(1) << 62));

    // A full canvas at the saturation, nothing placed yet: every pixel has T = (1 - a)^(most / 256), and the error is
    // 100 (1 - T) / T.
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
    const double t = std::pow(1.0 - a, static_cast<double>(most) / static_cast<double>(kLayer));
    REQUIRE(search.error_percent() == Approx(100.0 * (1.0 - t) / t).epsilon(1e-9));
}
