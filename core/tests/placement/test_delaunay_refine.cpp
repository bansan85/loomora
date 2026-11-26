// The Delaunay refinement of the mesh placement (spec 005, research R8 and R15; tasks T059 and T062): the
// nails keep the spacing, stay inside the outline and outside the exclusion zones, are the same for the same
// seed, and the input is refused before Triangle is called when it is not valid (checks C1 to C6). Tagged
// [delaunay].
#include <catch2/catch.hpp>

#include <stdexcept>
#include <string>
#include <vector>

#include "placement/delaunay_refine.hpp"
#include "placement/prng.hpp"

namespace placement = loomora::placement;
using placement::DelaunayInput;
using placement::DelaunayResult;
using placement::Point;
using placement::PointUm;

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

// The input of a 100 mm square at a spacing of 10 mm, with the constant size criterion h = s (h^2 = s^2).
DelaunayInput square_input(double half_mm, double spacing_um) {
    DelaunayInput in;
    in.frame.width_mm = 2.0 * half_mm;
    in.frame.height_mm = 2.0 * half_mm;
    in.outline = square(half_mm);
    in.spacing_um = static_cast<std::int64_t>(spacing_um);
    const double s2 = spacing_um * spacing_um;
    in.target_squared_um2 = [s2](double, double) -> double { return s2; };
    return in;
}

bool inside_square(const PointUm &p, std::int64_t half_um) {
    return p.x > -half_um && p.x < half_um && p.y > -half_um && p.y < half_um;
}

} // namespace

TEST_CASE("the refinement keeps the nails inside the outline at the spacing", "[delaunay][placement]") {
    const DelaunayInput in = square_input(50.0, 10000.0);
    placement::Prng prng(20261125u);
    const DelaunayResult r = placement::delaunay_refine(in, prng);
    REQUIRE(r.nails.size() > 40u);
    for (std::size_t i = 0; i < r.nails.size(); ++i) {
        REQUIRE(inside_square(r.nails[i], 50000));
        for (std::size_t j = i + 1; j < r.nails.size(); ++j) {
            const std::int64_t dx = r.nails[i].x - r.nails[j].x;
            const std::int64_t dy = r.nails[i].y - r.nails[j].y;
            REQUIRE(dx * dx + dy * dy >= 10000 * 10000);
        }
    }
}

TEST_CASE("the refinement keeps the nails out of an exclusion zone", "[delaunay][placement]") {
    DelaunayInput in = square_input(50.0, 10000.0);
    in.exclusions.push_back(square(20.0));
    placement::Prng prng(7u);
    const DelaunayResult r = placement::delaunay_refine(in, prng);
    REQUIRE(r.nails.size() > 20u);
    for (std::size_t i = 0; i < r.nails.size(); ++i)
        REQUIRE_FALSE(inside_square(r.nails[i], 20000));
}

TEST_CASE("the same seed gives the same nails", "[delaunay][placement]") {
    const DelaunayInput in = square_input(50.0, 10000.0);
    placement::Prng first(99u);
    placement::Prng second(99u);
    const DelaunayResult a = placement::delaunay_refine(in, first);
    const DelaunayResult b = placement::delaunay_refine(in, second);
    REQUIRE(a.nails.size() == b.nails.size());
    REQUIRE(a.dropped_min_distance == b.dropped_min_distance);
    for (std::size_t i = 0; i < a.nails.size(); ++i) {
        REQUIRE(a.nails[i].x == b.nails[i].x);
        REQUIRE(a.nails[i].y == b.nails[i].y);
    }
}

TEST_CASE("a self-crossing outline is refused before Triangle", "[delaunay][placement]") {
    DelaunayInput in = square_input(50.0, 10000.0);
    in.outline.clear();
    in.outline.push_back(Point{0.0, 0.0});
    in.outline.push_back(Point{10.0, 10.0});
    in.outline.push_back(Point{10.0, 0.0});
    in.outline.push_back(Point{0.0, 10.0});
    std::string field;
    std::string reason;
    REQUIRE_FALSE(placement::delaunay_check(in, &field, &reason));
    REQUIRE(field == "outline");
    placement::Prng prng(1u);
    REQUIRE_THROWS_AS(placement::delaunay_refine(in, prng), std::invalid_argument);
}

TEST_CASE("a corner sharper than 60 degrees is refused", "[delaunay][placement]") {
    DelaunayInput in = square_input(50.0, 10000.0);
    in.outline.clear();
    in.outline.push_back(Point{0.0, 0.0});
    in.outline.push_back(Point{100.0, 0.0});
    in.outline.push_back(Point{1.0, 1.0}); // a 45 degree corner at the origin
    std::string field;
    std::string reason;
    REQUIRE_FALSE(placement::delaunay_check(in, &field, &reason));
    REQUIRE(field == "outline");
    REQUIRE(reason == "a corner is sharper than 60 degrees");
}

TEST_CASE("an exclusion zone outside the outline is refused", "[delaunay][placement]") {
    DelaunayInput in = square_input(50.0, 10000.0);
    in.exclusions.push_back(square(10.0));
    for (std::size_t i = 0; i < in.exclusions.back().size(); ++i)
        in.exclusions.back()[i].x += 200.0;
    std::string field;
    std::string reason;
    REQUIRE_FALSE(placement::delaunay_check(in, &field, &reason));
    REQUIRE(field == "exclusions");
}

TEST_CASE("a spacing too fine for the outline is refused", "[delaunay][placement]") {
    DelaunayInput in = square_input(500.0, 100.0);
    std::string field;
    std::string reason;
    REQUIRE_FALSE(placement::delaunay_check(in, &field, &reason));
    REQUIRE(field == "grid_spacing_mm");
}

TEST_CASE("fewer than three distinct vertices are refused", "[delaunay][placement]") {
    DelaunayInput in = square_input(50.0, 10000.0);
    in.outline.clear();
    in.outline.push_back(Point{1.0, 1.0});
    in.outline.push_back(Point{1.0, 1.0});
    in.outline.push_back(Point{1.0, 1.0});
    std::string field;
    std::string reason;
    REQUIRE_FALSE(placement::delaunay_check(in, &field, &reason));
    REQUIRE(field == "outline");
}
