// Greedy search, colour model (colour separation, two or more spools, greedy.hpp): a line takes one
// layer of an ink, that is its absorbance in each channel, from each masked pixel it crosses. The
// target of channel c is -ln(channel / 255), with channel 0 read as 1. With a = 0.5, a black layer
// absorbs ln 2 in each channel, and a pure red layer ln 2 in green and blue and nothing in red. The
// expected values are written from these definitions. The logarithms of the test are in double
// (allowed in the tests), and the tolerances cover the integer log (fixed_math.hpp).
//
// The geometry is the one of test_greedy_layers.cpp: two nails of radius 100 um at (250, 500) and
// (750, 500), string diameter 100 um, pixels of 100 um with pixel (0, 0) at the origin. Only pixel
// (4, 6), centre (450, 650) um, is masked, so the first line of every test is the segment over that
// pixel.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "path/admissibility.hpp"
#include "path/canvas.hpp"
#include "path/greedy.hpp"
#include "path/greedy_internal.hpp"

namespace lp = loomora::path;

namespace {

const std::uint8_t kRed[3] = {255, 0, 0};
const std::uint8_t kGreen[3] = {0, 255, 0};

// A run input and the admissibility table it points to (the table is owned here, so the pointer
// stays valid when the scene is moved).
struct Scene {
    std::unique_ptr<lp::AdmissibilityTable> table;
    lp::GreedyInput input;
};

// The ink of a colour at transparency a.
lp::Ink ink_of(const std::uint8_t rgb[3], double a) {
    lp::Ink ink = lp::Ink();
    lp::ink_absorbance_q32(rgb, a, ink.absorbance);
    return ink;
}

// The two-nail scene on a side by side canvas of 100 um pixels. Pixel (4, 6) is masked and has the
// target colour rgb, its absorbance per channel being -ln(channel / 255) in Q32. One spool per ink,
// with no length limit.
Scene colour_scene(std::int64_t side, const std::uint8_t rgb[3], const std::vector<lp::Ink> &inks,
                   double a) {
    lp::AdmissibilityInput layout;
    layout.region.outline.push_back(lp::Point{0, 0});
    layout.region.outline.push_back(lp::Point{1000, 0});
    layout.region.outline.push_back(lp::Point{1000, 1000});
    layout.region.outline.push_back(lp::Point{0, 1000});
    layout.nails.push_back(lp::NailGeometry());
    layout.nails.back().centre = lp::Point{250, 500};
    layout.nails.back().radius = 100;
    layout.nails.push_back(lp::NailGeometry());
    layout.nails.back().centre = lp::Point{750, 500};
    layout.nails.back().radius = 100;
    layout.string_diameter = 100;
    layout.min_step = 100;

    Scene s;
    s.table.reset(new lp::AdmissibilityTable(layout));
    REQUIRE(s.table->build_step(1000000));
    REQUIRE(s.table->complete());

    const std::size_t cells = static_cast<std::size_t>(side * side);
    const std::size_t masked = static_cast<std::size_t>(6 * side + 4); // pixel (4, 6)
    s.input.canvas.width = side;
    s.input.canvas.height = side;
    s.input.canvas.pixel_um = 100;
    s.input.canvas.origin_x = 0;
    s.input.canvas.origin_y = 0;
    s.input.canvas.mask.assign(cells, 0);
    s.input.canvas.mask[masked] = 1;
    for (std::size_t c = 0; c < 3; ++c) {
        s.input.canvas.target_absorbance[c].assign(cells, 0);
        s.input.canvas.target_absorbance[c][masked] =
            static_cast<std::int64_t>(lp::target_absorbance_q32(rgb[c], false));
    }
    s.input.inks = inks;
    s.input.spool_max_length.assign(inks.size(), 1000000000);
    s.input.admissibility = s.table.get();
    s.input.nails = layout.nails;
    s.input.string_diameter = 100;
    s.input.transparency = a;
    s.input.start_nail = 0;
    s.input.max_length = 1000000000;
    s.input.error_threshold_percent = 0.0;
    return s;
}

} // namespace

TEST_CASE("greedy colour: a pure red target takes the red ink on the first line",
          "[path][colour][greedy]") {
    // Red ink: absorbs (0, ln 2, ln 2). Green ink: absorbs (ln 2, 0, ln 2), a gain of 0 on the
    // target, so it is not drawn.
    const std::vector<lp::Ink> inks = {ink_of(kRed, 0.5), ink_of(kGreen, 0.5)};
    Scene s = colour_scene(10, kRed, inks, 0.5);
    lp::GreedySearch search(s.input, nullptr, lp::kWeaveInterleaved);
    REQUIRE(search.run(1, nullptr, nullptr) == lp::kStopLineLimit);
    REQUIRE(search.steps().size() == 2u);
    CHECK(search.steps()[0].kind == lp::kStepStart);
    CHECK(search.steps()[0].spool == 0u);
    CHECK(search.steps()[1].kind == lp::kStepSegment);
    CHECK(search.steps()[1].spool == 0u);
    CHECK(search.steps()[1].nail == 1u);
}

TEST_CASE("greedy colour: a pure green target takes the green ink, the second spool",
          "[path][colour][greedy]") {
    // Green ink: absorbs (ln 2, 0, ln 2) and the target is (ln 255, 0, ln 255), a gain of 2 ln 2.
    // Red ink: gain 0.
    const std::vector<lp::Ink> inks = {ink_of(kRed, 0.5), ink_of(kGreen, 0.5)};
    Scene s = colour_scene(10, kGreen, inks, 0.5);
    lp::GreedySearch search(s.input, nullptr, lp::kWeaveInterleaved);
    REQUIRE(search.run(1, nullptr, nullptr) == lp::kStopLineLimit);
    REQUIRE(search.steps().size() == 2u);
    CHECK(search.steps()[1].spool == 1u);
}

TEST_CASE("greedy colour: a tie between two equal inks goes to the earlier spool",
          "[path][colour][greedy]") {
    const std::vector<lp::Ink> inks = {ink_of(kRed, 0.5), ink_of(kRed, 0.5)};
    Scene s = colour_scene(10, kRed, inks, 0.5);
    lp::GreedySearch search(s.input, nullptr, lp::kWeaveInterleaved);
    REQUIRE(search.run(1, nullptr, nullptr) == lp::kStopLineLimit);
    REQUIRE(search.steps().size() == 2u);
    CHECK(search.steps()[1].spool == 0u);
}

TEST_CASE("greedy colour: the error is the mean over the three channels, before and after a line",
          "[path][colour][greedy]") {
    // The target is pure red: channel R is 1 (no absorbance), G and B are 1/255. With no layer
    // placed, the transmittance error of G and of B is 1 - 1/255 each, and that of R is 0. The mean
    // over the channels is 100 * 2 (254 / 255) / 3.
    const std::vector<lp::Ink> inks = {ink_of(kRed, 0.5), ink_of(kGreen, 0.5)};
    Scene s = colour_scene(10, kRed, inks, 0.5);
    lp::GreedySearch search(s.input, nullptr, lp::kWeaveInterleaved);
    REQUIRE(search.error_percent() == Approx(66.40522876).margin(1e-3));

    // The red line places ln 2 in G and in B: T = 1/2 against 1/255 in each, so the error is 100 *
    // 2 (1/2 - 1/255) / 3.
    REQUIRE(search.run(1, nullptr, nullptr) == lp::kStopLineLimit);
    REQUIRE(search.error_percent() == Approx(33.07189542).margin(1e-3));
}

TEST_CASE("greedy colour: the budget is charged for the three planes of the canvas",
          "[path][colour][greedy]") {
    // 100 by 100 pixels: the colour model holds 3 residual planes and 3 target planes of int64, the
    // job charged one of each (16 bytes per pixel), so the search charges the 32 bytes per pixel
    // that remain. The heaps: two inks, each with two nails and two states, a vector and a flag per
    // state (greedy.cpp).
    const std::vector<lp::Ink> inks = {ink_of(kRed, 0.5), ink_of(kGreen, 0.5)};
    const std::uint64_t planes = 100 * 100 * 32;
    const std::uint64_t heaps =
        2 * 2 * 2 * (sizeof(std::vector<lp::detail::Candidate>) + sizeof(char));

    lp::MemoryBudget exact(planes + heaps);
    Scene s = colour_scene(100, kRed, inks, 0.5);
    lp::GreedySearch search(s.input, &exact, lp::kWeaveInterleaved);
    CHECK(exact.charged() == planes + heaps);

    lp::MemoryBudget one_byte_short(planes + heaps - 1);
    Scene t = colour_scene(100, kRed, inks, 0.5);
    CHECK_THROWS_AS(lp::GreedySearch(t.input, &one_byte_short, lp::kWeaveInterleaved),
                    lp::MemoryBudgetExceeded);
}

TEST_CASE("greedy colour: a canvas past 2^26 pixels is refused before its planes are read", "[path][colour][greedy]") {
    // The colour sums are exact in int64 up to 2^26 pixels (greedy.cpp). The size is checked first, so the empty mask
    // and planes of this canvas are not read.
    const std::vector<lp::Ink> inks = {ink_of(kRed, 0.5), ink_of(kGreen, 0.5)};
    Scene s = colour_scene(10, kRed, inks, 0.5);
    s.input.canvas.width = std::int64_t(1) << 14;
    s.input.canvas.height = std::int64_t(1) << 14;
    CHECK_THROWS_AS(lp::GreedySearch(s.input, nullptr, lp::kWeaveInterleaved), lp::MemoryBudgetExceeded);
}

TEST_CASE("greedy colour: the luma model charges only its heap, not the colour planes", "[path][greedy]") {
    // The same 100 by 100 canvas with one luma spool: the search charges the heaps of its one set
    // of states, two nails with two states each, and no plane of the colour model.
    Scene s = colour_scene(100, kRed, std::vector<lp::Ink>(), 0.5);
    for (std::size_t c = 0; c < 3; ++c)
        s.input.canvas.target_absorbance[c].clear();
    s.input.canvas.residual.assign(100 * 100, 0);
    s.input.spool_max_length.clear();
    const std::uint64_t heaps = 2 * 2 * (sizeof(std::vector<lp::detail::Candidate>) + sizeof(char));
    lp::MemoryBudget budget(heaps);
    lp::GreedySearch search(s.input, &budget, lp::kWeaveSequential);
    CHECK(budget.charged() == heaps);
}
