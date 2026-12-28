// The density placement through place() (spec 005, T051; research R7): the contour part and the
// interior part wired into placement.cpp, the nailing areas, the minimum distance, the reasons, and
// the determinism of a seed. Tagged [density-run].
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/placement.hpp"
#include "placement/params.hpp"

namespace placement = loomora::placement;
using placement::Geometry;
using placement::Params;
using placement::PlacedNail;
using placement::Point;

namespace {

// A square of side 2h millimetres, centred on the origin, counter-clockwise.
std::vector<Point> square(double h) {
    std::vector<Point> p;
    p.push_back(Point{-h, -h});
    p.push_back(Point{h, -h});
    p.push_back(Point{h, h});
    p.push_back(Point{-h, h});
    return p;
}

// A 100 mm square support, a 64 by 64 image of one grey level.
Geometry flat_geometry(std::uint8_t luma) {
    Geometry g = Geometry();
    g.width_mm = 100.0;
    g.height_mm = 100.0;
    g.outline = square(50.0);
    g.raster.width = 64;
    g.raster.height = 64;
    g.raster.luma.assign(64 * 64, luma);
    return g;
}

Params density_params() {
    Params p = Params();
    p.frame = 1;
    p.layout = 1;
    p.has_image = true;
    p.image = 1;
    p.placement = placement::kDensity;
    p.targets.outer = true;
    p.targets.exclusions = false;
    p.targets.interior = true;
    p.computed_name = "nails";
    p.density_method = placement::kBlueNoise;
    p.density_percent = 0.0;
    p.count = 200;
    p.seed = 20261126u;
    p.min_distance_mm = 5.0;
    p.nail_diameter_mm = 1.0;
    return p;
}

// True when every pair of nails is at least d_um apart.
bool min_distance_holds(const std::vector<PlacedNail> &nails, std::int64_t d_um) {
    for (std::size_t i = 0; i < nails.size(); ++i) {
        for (std::size_t j = i + 1; j < nails.size(); ++j) {
            const std::int64_t dx = nails[i].x_um - nails[j].x_um;
            const std::int64_t dy = nails[i].y_um - nails[j].y_um;
            if (dx * dx + dy * dy < d_um * d_um)
                return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("the density run places nails inside the support at the minimum distance", "[density-run][placement]") {
    const Geometry g = flat_geometry(128);
    const placement::Result r = placement::place(density_params(), g, NULL, NULL);
    REQUIRE_FALSE(r.cancelled);
    REQUIRE(r.nails.size() > 150u);
    REQUIRE(min_distance_holds(r.nails, 5000));
    for (std::size_t i = 0; i < r.nails.size(); ++i) {
        // The nails stay inside the support: the bounds are closed, as a nail on the edge is
        // refused.
        REQUIRE(r.nails[i].x_um >= -50000);
        REQUIRE(r.nails[i].x_um <= 50000);
        REQUIRE(r.nails[i].y_um >= -50000);
        REQUIRE(r.nails[i].y_um <= 50000);
    }
}

TEST_CASE("without the interior target every nail lies on the selected contour",
          "[density-run][placement]") {
    // An exclusion square of 60 mm in the 100 mm support: its 240 mm of contour takes the 40 nails,
    // 6 mm apart along it. The two nails around a corner are 4.24 mm apart in a straight line, so
    // the minimum distance is 4 mm. The outer contour is not selected, so no nail is refused for
    // the support edge.
    Geometry g = flat_geometry(128);
    g.exclusions.push_back(square(30.0));
    Params p = density_params();
    p.targets.outer = false;
    p.targets.exclusions = true;
    p.targets.interior = false;
    p.count = 40;
    p.min_distance_mm = 4.0;
    const placement::Result r = placement::place(p, g, NULL, NULL);
    REQUIRE(r.nails.size() == 40u);
    // The image is flat, so the reason is no_detail (R7), though every nail is placed.
    REQUIRE(r.report.reason == placement::kNoDetail);
    for (std::size_t i = 0; i < r.nails.size(); ++i)
        REQUIRE(r.nails[i].kind == static_cast<std::uint32_t>(placement::kKindExclusionBoundary));
}

TEST_CASE("an interior density run keeps every nail the minimum distance from a close support edge",
          "[density-run][placement][edge]") {
    // A 20 mm support and a 3 mm minimum distance: the interior nails lie in the 14 mm square 3 mm
    // inside the edge.
    Geometry g = flat_geometry(128);
    g.width_mm = 20.0;
    g.height_mm = 20.0;
    g.outline = square(10.0);
    Params p = density_params();
    p.targets.outer = false;
    p.targets.interior = true;
    p.min_distance_mm = 3.0;
    p.count = 10;
    const placement::Result r = placement::place(p, g, NULL, NULL);
    REQUIRE_FALSE(r.nails.empty());
    REQUIRE(min_distance_holds(r.nails, 3000));
    for (std::size_t i = 0; i < r.nails.size(); ++i) {
        INFO("nail " << i << " at " << r.nails[i].x_um << ", " << r.nails[i].y_um);
        REQUIRE(r.nails[i].kind == static_cast<std::uint32_t>(placement::kKindInterior));
        REQUIRE(r.nails[i].x_um >= -7000);
        REQUIRE(r.nails[i].x_um <= 7000);
        REQUIRE(r.nails[i].y_um >= -7000);
        REQUIRE(r.nails[i].y_um <= 7000);
    }
}

TEST_CASE("the interior nails stay out of an exclusion zone", "[density-run][placement]") {
    Geometry g = flat_geometry(128);
    g.exclusions.push_back(square(20.0));
    Params p = density_params();
    p.targets.outer = false;
    p.targets.exclusions = false;
    p.count = 150;
    const placement::Result r = placement::place(p, g, NULL, NULL);
    REQUIRE(r.nails.size() > 60u);
    for (std::size_t i = 0; i < r.nails.size(); ++i) {
        REQUIRE(r.nails[i].kind == static_cast<std::uint32_t>(placement::kKindInterior));
        const bool inside_zone = r.nails[i].x_um > -20000 && r.nails[i].x_um < 20000 &&
                                 r.nails[i].y_um > -20000 && r.nails[i].y_um < 20000;
        REQUIRE_FALSE(inside_zone);
    }
}

TEST_CASE("at density 100 % the black half gets the nails and the white half none", "[density-run][placement]") {
    // The independent test of SC-006: left half black, right half white (rho 0 there, so no nail is drawn).
    // A grey light half is checked by the blue noise darkness test at the end of this file.
    Geometry g = flat_geometry(0);
    for (std::uint32_t row = 0; row < 64; ++row)
        for (std::uint32_t column = 32; column < 64; ++column)
            g.raster.luma[row * 64 + column] = 255;
    Params p = density_params();
    p.targets.outer = false;
    p.density_percent = 100.0;
    p.count = 150;
    p.min_distance_mm = 4.0;
    const placement::Result r = placement::place(p, g, NULL, NULL);
    std::size_t dark = 0;
    std::size_t light = 0;
    for (std::size_t i = 0; i < r.nails.size(); ++i)
        (r.nails[i].x_um < 0 ? dark : light) += 1;
    REQUIRE(r.nails.size() > 60u);
    REQUIRE(light == 0u);
    REQUIRE(dark >= 2u * light);
}

TEST_CASE("a white image at 100 % gives reason no_detail", "[density-run][placement]") {
    Params p = density_params();
    p.density_percent = 100.0;
    const placement::Result r = placement::place(p, flat_geometry(255), NULL, NULL);
    REQUIRE(r.nails.size() > 0u);
    REQUIRE(r.report.reason == placement::kNoDetail);
}

TEST_CASE("a flat grey image gives reason no_detail, and the nails are placed", "[density-run][placement]") {
    // Edge case of spec 005 (research R7): a 64 by 64 image of one grey level has no variation, so the reason
    // is no_detail; the nails are still placed, spread at the minimum distance.
    Params p = density_params();
    p.density_percent = 100.0;
    const placement::Result r = placement::place(p, flat_geometry(128), NULL, NULL);
    // The outer contour takes its share on the support edge, where the rule refuses every nail: the
    // run ends
    // short of the count, with the interior nails only.
    REQUIRE_FALSE(r.nails.empty());
    REQUIRE(r.nails.size() < static_cast<std::size_t>(p.count));
    REQUIRE(min_distance_holds(r.nails, 5000));
    REQUIRE(r.report.reason == placement::kNoDetail);
    for (std::size_t i = 0; i < r.nails.size(); ++i)
        REQUIRE(r.nails[i].kind == static_cast<std::uint32_t>(placement::kKindInterior));
}

TEST_CASE("the density run with the same seed gives the same nails", "[density-run][placement]") {
    const Geometry g = flat_geometry(100);
    const placement::Result a = placement::place(density_params(), g, NULL, NULL);
    const placement::Result b = placement::place(density_params(), g, NULL, NULL);
    REQUIRE(a.nails.size() == b.nails.size());
    for (std::size_t i = 0; i < a.nails.size(); ++i) {
        REQUIRE(a.nails[i].kind == b.nails[i].kind);
        REQUIRE(a.nails[i].x_um == b.nails[i].x_um);
        REQUIRE(a.nails[i].y_um == b.nails[i].y_um);
    }
}

TEST_CASE("each density method keeps the minimum distance", "[density-run][placement]") {
    const placement::DensityMethod methods[] = {placement::kBlueNoise, placement::kVoronoiHalftoning,
                                                placement::kPoissonDiskSampling};
    for (std::size_t m = 0; m < 3; ++m) {
        Params p = density_params();
        p.density_method = methods[m];
        p.count = 100;
        p.min_distance_mm = 6.0;
        p.density_percent = 50.0;
        const placement::Result r = placement::place(p, flat_geometry(90), NULL, NULL);
        REQUIRE(r.nails.size() >= 50u);
        REQUIRE(min_distance_holds(r.nails, 6000));
    }
}

TEST_CASE("no selected nailing area gives reason no_nailing_area", "[density-run][placement]") {
    Params p = density_params();
    p.targets.outer = false;
    p.targets.exclusions = false;
    p.targets.interior = false;
    const placement::Result r = placement::place(p, flat_geometry(128), NULL, NULL);
    REQUIRE(r.nails.empty());
    REQUIRE(r.report.reason == placement::kNoNailingArea);
}

TEST_CASE("an interior covered by its exclusion zones gives reason no_room", "[density-run][placement]") {
    // Black left half, white right half: a flat image would give no_detail first (the edge case of R7).
    Geometry g = flat_geometry(0);
    for (std::uint32_t row = 0; row < 64; ++row)
        for (std::uint32_t column = 32; column < 64; ++column)
            g.raster.luma[row * 64 + column] = 255;
    g.exclusions.push_back(square(50.0));
    Params p = density_params();
    p.targets.outer = false;
    p.targets.interior = true;
    const placement::Result r = placement::place(p, g, NULL, NULL);
    REQUIRE(r.nails.empty());
    REQUIRE(r.report.reason == placement::kNoRoom);
}

namespace {

// Progress callback of the cancel test: returns 1 on its second call, and keeps the done count of
// that call.
struct CancelOnSecond {
    int calls;
    std::uint64_t done_at_second;
};

std::int32_t cancel_on_second(void *user, std::uint64_t done, std::uint64_t total) {
    (void)total;
    CancelOnSecond *c = static_cast<CancelOnSecond *>(user);
    ++c->calls;
    if (c->calls != 2)
        return 0;
    c->done_at_second = done;
    return 1;
}

} // namespace

TEST_CASE("a cancel of the Voronoi method is seen inside its first Lloyd step",
          "[density-run][placement]") {
    // A 64 by 64 grid, interior only: the progress callback is called every 1,000 candidates, so
    // its second call comes inside the first Lloyd step, before any nail is accepted (a contour
    // nail would be accepted first otherwise).
    Params p = density_params();
    p.targets.outer = false;
    p.density_method = placement::kVoronoiHalftoning;
    p.density_percent = 50.0;
    p.count = 3000;
    p.min_distance_mm = 2.0;
    CancelOnSecond rec = {0, 0};
    const placement::Result r = placement::place(p, flat_geometry(100), cancel_on_second, &rec);
    REQUIRE(r.cancelled);
    REQUIRE(r.nails.empty());
    REQUIRE(rec.calls == 2);
    REQUIRE(rec.done_at_second == 0u);
}

namespace {

// A 100 mm square support over a 64 by 64 image whose left half is black and whose right half is white.
Geometry two_halves_geometry() {
    Geometry g = flat_geometry(255);
    for (std::uint32_t row = 0; row < 64; ++row)
        for (std::uint32_t column = 0; column < 32; ++column)
            g.raster.luma[row * 64 + column] = 0;
    return g;
}

// Share of the nails on the left (black) half of the frame.
double left_share(const std::vector<PlacedNail> &nails) {
    std::size_t left = 0;
    for (std::size_t i = 0; i < nails.size(); ++i)
        if (nails[i].x_um < 0)
            ++left;
    return nails.empty() ? 0.0 : static_cast<double>(left) / static_cast<double>(nails.size());
}

} // namespace

TEST_CASE("the outer contour of a density run keeps no nail, each lies on the support edge",
          "[density-run][placement][edge]") {
    // Only the outer contour is selected: its nails all lie on the edge, under the 4 mm minimum, so
    // none is kept.
    // The image has two levels (not flat), so the reason is min_distance.
    Params p = density_params();
    p.targets.interior = false;
    p.density_percent = 50.0;
    p.count = 60;
    p.min_distance_mm = 4.0;
    const placement::Result r = placement::place(p, two_halves_geometry(), NULL, NULL);
    REQUIRE_FALSE(r.cancelled);
    REQUIRE(r.nails.empty());
    REQUIRE(r.report.reason == placement::kMinDistance);
}

TEST_CASE("the Poisson disk nails of a density run follow the darkness, not one cluster", "[density-run][placement]") {
    // Density 50 %: rho is 1 on the black half and 0.5 on the white one, so the black half should take 2 / 3 of the
    // nails. Before the dart throwing the nails grew from one seed and stayed on one side (about 0.2 on the black half
    // with 300 nails).
    Params p = density_params();
    p.targets.outer = false;
    p.density_method = placement::kPoissonDiskSampling;
    p.density_percent = 50.0;
    p.count = 150;
    p.min_distance_mm = 3.0;
    const placement::Result r = placement::place(p, two_halves_geometry(), NULL, NULL);
    REQUIRE(r.nails.size() == 150u);
    REQUIRE(min_distance_holds(r.nails, 3000));
    CHECK(left_share(r.nails) > 0.55);
    CHECK(left_share(r.nails) < 0.8);
}

TEST_CASE("at density 0 % the Poisson disk nails ignore the image", "[density-run][placement]") {
    Params p = density_params();
    p.targets.outer = false;
    p.density_method = placement::kPoissonDiskSampling;
    p.density_percent = 0.0;
    p.count = 150;
    p.min_distance_mm = 3.0;
    const placement::Result r = placement::place(p, two_halves_geometry(), NULL, NULL);
    REQUIRE(r.nails.size() == 150u);
    CHECK(left_share(r.nails) > 0.4);
    CHECK(left_share(r.nails) < 0.6);
}

TEST_CASE("the Poisson disk nails of a density run cover the four quarters of the frame",
          "[density-run][placement]") {
    // A flat grey image: the nails spread over the whole support, not over one cluster around their first nail.
    Params p = density_params();
    p.targets.outer = false;
    p.density_method = placement::kPoissonDiskSampling;
    p.density_percent = 100.0;
    p.count = 60;
    p.min_distance_mm = 4.0;
    const placement::Result r = placement::place(p, flat_geometry(128), NULL, NULL);
    REQUIRE(r.nails.size() == 60u);
    std::size_t quarter[4] = {0, 0, 0, 0};
    for (std::size_t i = 0; i < r.nails.size(); ++i)
        ++quarter[(r.nails[i].x_um < 0 ? 0 : 1) + (r.nails[i].y_um < 0 ? 0 : 2)];
    for (std::size_t q = 0; q < 4; ++q) {
        INFO("quarter " << q);
        CHECK(quarter[q] >= 5u);
    }
}

TEST_CASE("at density 100 % no density method puts a nail on the white half", "[density-run][placement]") {
    const placement::DensityMethod methods[] = {placement::kBlueNoise, placement::kVoronoiHalftoning,
                                                placement::kPoissonDiskSampling};
    for (std::size_t m = 0; m < 3; ++m) {
        INFO("density method " << m);
        Params p = density_params();
        p.targets.outer = false;
        p.density_method = methods[m];
        p.density_percent = 100.0;
        p.count = 150;
        p.min_distance_mm = 4.0;
        const placement::Result r = placement::place(p, two_halves_geometry(), NULL, NULL);
        REQUIRE(r.nails.size() > 60u);
        CHECK(left_share(r.nails) == Approx(1.0));
    }
}

TEST_CASE("the blue noise nails of a density run follow the darkness, not the gaps", "[density-run][placement]") {
    // Density 50 %: the black half should take 1 / (1 + 0.5) = 2 / 3 of the nails. The best-candidate rule by distance
    // alone gave about 0.43 on the heart (with rho proposals), against 0.56 expected from the darkness.
    Params p = density_params();
    p.targets.outer = false;
    p.density_method = placement::kBlueNoise;
    p.density_percent = 50.0;
    p.count = 150;
    p.min_distance_mm = 3.0;
    const placement::Result r = placement::place(p, two_halves_geometry(), NULL, NULL);
    REQUIRE(r.nails.size() == 150u);
    REQUIRE(min_distance_holds(r.nails, 3000));
    CHECK(left_share(r.nails) > 0.55);
    CHECK(left_share(r.nails) < 0.8);
}
