// The Delaunay refinement of the mesh placement (spec 005, research R8 and R15; tasks T059 and T062): the
// nails keep the spacing, stay inside the outline and outside the exclusion zones, are the same for the same
// seed, and the input is refused before Triangle is called when it is not valid (checks C1 to C6). Tagged
// [delaunay].
#include <catch2/catch.hpp>

#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "placement/delaunay_refine.hpp"
#include "placement/prng.hpp"

namespace placement = loomora::placement;
using placement::DelaunayInput;
using placement::DelaunayResult;
using placement::Point;
using placement::PointUm;
using placement::ShapeLoop;

namespace {

// A square of side 2h millimeters, centered on the origin, counter-clockwise.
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

// True when the point lies inside the square or on its contour: the nodes of the outline are kept on the contour (spec 008,
// FR-012; delaunay_refine.cpp), at the rounding of one micrometer.
bool inside_square(const PointUm &p, std::int64_t half_um) {
    return p.x >= -half_um && p.x <= half_um && p.y >= -half_um && p.y <= half_um;
}

// True when the point lies strictly inside the square, so a node on its contour is not inside: the nodes of an exclusion
// contour are kept on that contour (spec 008, FR-012; delaunay_refine.cpp).
bool strictly_inside_square(const PointUm &p, std::int64_t half_um) {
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

TEST_CASE("the size criterion makes Triangle insert vertices, dropped when closer than the spacing", "[delaunay][placement]") {
    // A target of 1.2 spacings (never below the spacing, C5) asks for triangles larger than the Poisson points
    // allow: Triangle inserts circumcenters, and those closer than s to a kept nail are dropped.
    DelaunayInput in = square_input(50.0, 10000.0);
    in.target_squared_um2 = [](double, double) -> double { return 1.44e8; }; // h = 12000 um, squared
    placement::Prng prng(3u);
    const DelaunayResult r = placement::delaunay_refine(in, prng);
    REQUIRE(r.dropped_min_distance > 0u);
    REQUIRE(r.nails.size() > 40u);
}

TEST_CASE("the refinement keeps the nails out of an exclusion zone", "[delaunay][placement]") {
    DelaunayInput in = square_input(50.0, 10000.0);
    in.exclusions.push_back(square(20.0));
    placement::Prng prng(7u);
    const DelaunayResult r = placement::delaunay_refine(in, prng);
    REQUIRE(r.nails.size() > 20u);
    for (std::size_t i = 0; i < r.nails.size(); ++i)
        REQUIRE_FALSE(strictly_inside_square(r.nails[i], 20000));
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

TEST_CASE("a sharp corner that Triangle accepts is refined without error", "[delaunay][placement]") {
    // A 1 degree apex, 100 mm legs, 1 mm spacing: no angle rule refuses it (Triangle terminates on it).
    DelaunayInput in;
    in.frame.width_mm = 400.0;
    in.frame.height_mm = 400.0;
    const double t = 1.0 * 3.14159265358979323846 / 180.0;
    in.outline.push_back(Point{0.0, 0.0});
    in.outline.push_back(Point{100.0, 0.0});
    in.outline.push_back(Point{100.0 * std::cos(t), 100.0 * std::sin(t)});
    in.spacing_um = 1000;
    const double s2 = 1.0e6;
    in.target_squared_um2 = [s2](double, double) -> double { return s2; };
    std::string field;
    std::string reason;
    REQUIRE(placement::delaunay_check(in, &field, &reason));
    placement::Prng prng(5u);
    const DelaunayResult r = placement::delaunay_refine(in, prng);
    REQUIRE(r.nails.size() > 0u);
}

TEST_CASE("a needle corner closer than 1 micrometer to an edge is refused", "[delaunay][placement]") {
    DelaunayInput in = square_input(50.0, 10000.0);
    in.outline.clear();
    in.outline.push_back(Point{0.0, 0.0});
    in.outline.push_back(Point{100.0, 0.0});
    in.outline.push_back(Point{100.0, 0.001}); // the vertex (100, 0) is 0.9999 micrometer from the last edge
    std::string field;
    std::string reason;
    REQUIRE_FALSE(placement::delaunay_check(in, &field, &reason));
    REQUIRE(field == "outline");
    REQUIRE(reason.find("0.001 mm") != std::string::npos);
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

// Contour mode (ADR 0036): the nails of a solid shape. The shape is given by its closed loops in micrometers and by a
// membership test (shape_inside), which mesh.cpp builds from the image; the layout is the square of square_input.
namespace {

// A square of half side half_um micrometers, centered on the origin, in micrometers.
std::vector<PointUm> square_um(std::int64_t half_um) {
    std::vector<PointUm> p;
    p.push_back(PointUm{-half_um, -half_um});
    p.push_back(PointUm{half_um, -half_um});
    p.push_back(PointUm{half_um, half_um});
    p.push_back(PointUm{-half_um, half_um});
    return p;
}

// True when the point lies on the contour of the square, at the rounding of one micrometer.
bool on_square_contour(const PointUm &p, std::int64_t half_um) {
    const std::int64_t ax = p.x < 0 ? -p.x : p.x;
    const std::int64_t ay = p.y < 0 ? -p.y : p.y;
    const std::int64_t m = ax > ay ? ax : ay;
    return m >= half_um - 1 && m <= half_um + 1;
}

} // namespace

TEST_CASE("contour mode: the nails lie in the solid shape, on its contours or inside, and out of its hole",
          "[delaunay][placement][contours]") {
    // Layout: 100 mm square, spacing 5 mm. Shape: 40 mm square with a 10 mm square hole at its center.
    DelaunayInput in = square_input(50.0, 5000.0);
    in.contour_domain = true;
    in.shape_loops.push_back(ShapeLoop{square_um(20000), true});
    in.shape_loops.push_back(ShapeLoop{square_um(5000), true});
    in.shape_inside = [](const PointUm &p) { return inside_square(p, 20000) && !strictly_inside_square(p, 5000); };
    placement::Prng prng(7u);
    const DelaunayResult result = placement::delaunay_refine(in, prng);
    CHECK(!result.nails.empty());
    std::size_t on_outer = 0;
    std::size_t on_hole = 0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PointUm &p = result.nails[i];
        INFO("nail " << i << " at " << p.x << ", " << p.y);
        CHECK(inside_square(p, 20000));
        CHECK_FALSE(strictly_inside_square(p, 5000));
        if (on_square_contour(p, 20000))
            ++on_outer;
        if (on_square_contour(p, 5000))
            ++on_hole;
    }
    // The triangulation follows the outline: nails are on the outer contour and on the hole contour.
    CHECK(on_outer >= 4u);
    CHECK(on_hole >= 2u);
}

TEST_CASE("contour mode: the nails stay out of an exclusion zone that lies in the shape",
          "[delaunay][placement][contours]") {
    DelaunayInput in = square_input(50.0, 5000.0);
    in.contour_domain = true;
    in.exclusions.push_back(square(10.0));
    in.shape_loops.push_back(ShapeLoop{square_um(20000), true});
    in.shape_inside = [](const PointUm &p) { return inside_square(p, 20000); };
    placement::Prng prng(11u);
    const DelaunayResult result = placement::delaunay_refine(in, prng);
    CHECK(!result.nails.empty());
    std::size_t on_exclusion = 0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PointUm &p = result.nails[i];
        INFO("nail " << i << " at " << p.x << ", " << p.y);
        CHECK(inside_square(p, 20000));
        CHECK_FALSE(strictly_inside_square(p, 10000));
        if (on_square_contour(p, 10000))
            ++on_exclusion;
    }
    // The contour of the exclusion zone lies in the shape, so its nodes are kept on it (as in the layout).
    CHECK(on_exclusion >= 4u);
}

TEST_CASE("contour mode: the nails stay in the layout when the shape is larger than it",
          "[delaunay][placement][contours]") {
    DelaunayInput in = square_input(50.0, 5000.0);
    in.contour_domain = true;
    in.shape_loops.push_back(ShapeLoop{square_um(60000), true});
    in.shape_inside = [](const PointUm &p) { return inside_square(p, 60000); };
    placement::Prng prng(13u);
    const DelaunayResult result = placement::delaunay_refine(in, prng);
    CHECK(!result.nails.empty());
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        INFO("nail " << i << " at " << result.nails[i].x << ", " << result.nails[i].y);
        CHECK(inside_square(result.nails[i], 50000));
    }
}

TEST_CASE("contour mode: a shape with no contour gives no nails", "[delaunay][placement][contours]") {
    DelaunayInput in = square_input(50.0, 5000.0);
    in.contour_domain = true;
    in.shape_inside = [](const PointUm &) { return false; };
    placement::Prng prng(17u);
    const DelaunayResult result = placement::delaunay_refine(in, prng);
    CHECK(result.nails.empty());
}

// The rectangle of corners (x0, y0) and (x1, y1) in micrometers, counter-clockwise.
std::vector<PointUm> box_um(std::int64_t x0, std::int64_t y0, std::int64_t x1, std::int64_t y1) {
    std::vector<PointUm> p;
    p.push_back(PointUm{x0, y0});
    p.push_back(PointUm{x1, y0});
    p.push_back(PointUm{x1, y1});
    p.push_back(PointUm{x0, y1});
    return p;
}

// True when the point lies in the closed rectangle of corners (x0, y0) and (x1, y1), in micrometers.
bool in_box_um(const PointUm &p, std::int64_t x0, std::int64_t y0, std::int64_t x1, std::int64_t y1) {
    return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1;
}

TEST_CASE("contour mode: sides that touch at a corner are not all constraints, and the count is given",
          "[delaunay][placement][contours]") {
    // Two shape squares of 20 mm that touch at the origin: the sides at that point cannot both be constraints, so
    // Delaunay keeps the one it meets first and counts the others, instead of refusing the input (ADR 0036).
    DelaunayInput in = square_input(50.0, 5000.0);
    in.contour_domain = true;
    in.shape_loops.push_back(ShapeLoop{box_um(-20000, -20000, 0, 0), true});
    in.shape_loops.push_back(ShapeLoop{box_um(0, 0, 20000, 20000), true});
    in.shape_inside = [](const PointUm &p) {
        return in_box_um(p, -20000, -20000, 0, 0) || in_box_um(p, 0, 0, 20000, 20000);
    };
    placement::Prng prng(19u);
    const DelaunayResult result = placement::delaunay_refine(in, prng);
    CHECK(result.dropped_constraint_sides >= 1u);
    CHECK(!result.nails.empty());
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PointUm &p = result.nails[i];
        INFO("nail " << i << " at " << p.x << ", " << p.y);
        CHECK((in_box_um(p, -20000, -20000, 0, 0) || in_box_um(p, 0, 0, 20000, 20000)));
    }
}

namespace {

// The pi of the tests, as the other placement tests write it.
const double kPi = 3.14159265358979323846;

// The vertices of a half circle of radius_um micrometers centered on the origin, from (radius, 0)
// through the upper half plane to (-radius, 0), with steps equal angles.
std::vector<PointUm> half_circle_um(double radius_um, int steps) {
    std::vector<PointUm> p;
    for (int k = 0; k <= steps; ++k) {
        const double angle = kPi * static_cast<double>(k) / static_cast<double>(steps);
        const std::int64_t x = static_cast<std::int64_t>(std::lround(radius_um * std::cos(angle)));
        const std::int64_t y = static_cast<std::int64_t>(std::lround(radius_um * std::sin(angle)));
        p.push_back(PointUm{x, y});
    }
    return p;
}

// True when two positions are the same micrometer.
bool same_um(const PointUm &a, const PointUm &b) {
    return a.x == b.x && a.y == b.y;
}

} // namespace

TEST_CASE("contour mode: an open chain has the sides between its points, no side back to its first",
          "[delaunay][placement][contours]") {
    // A half circle of 20 mm radius in 30 steps, as an open chain in the 100 mm layout: 30 sides,
    // one per step.
    const std::vector<PointUm> chain = half_circle_um(20000.0, 30);
    DelaunayInput in = square_input(50.0, 5000.0);
    in.contour_domain = true;
    in.shape_loops.push_back(ShapeLoop{chain, false});
    const std::vector<std::pair<PointUm, PointUm> > sides = placement::contour_constraint_sides(in);
    REQUIRE(sides.size() == 30u);
    for (std::size_t k = 0; k < sides.size(); ++k) {
        INFO("side " << k);
        CHECK(same_um(sides[k].first, chain[k]));
        CHECK(same_um(sides[k].second, chain[k + 1]));
        // The last point starts no side and the first point ends none: no side closes the chain.
        CHECK_FALSE(same_um(sides[k].first, chain.back()));
        CHECK_FALSE(same_um(sides[k].second, chain.front()));
    }
}

TEST_CASE("contour mode: a closed loop keeps the side from its last point back to its first",
          "[delaunay][placement][contours]") {
    DelaunayInput in = square_input(50.0, 5000.0);
    in.contour_domain = true;
    in.shape_loops.push_back(ShapeLoop{square_um(20000), true});
    const std::vector<std::pair<PointUm, PointUm> > sides = placement::contour_constraint_sides(in);
    REQUIRE(sides.size() == 4u);
    const std::vector<PointUm> corners = square_um(20000);
    CHECK(same_um(sides[3].first, corners[3]));
    CHECK(same_um(sides[3].second, corners[0]));
}

TEST_CASE("contour mode: an open chain gives nails on the chain only",
          "[delaunay][placement][contours]") {
    // No point lies in the shape, so the nails are the points on the chain.
    DelaunayInput in = square_input(50.0, 5000.0);
    in.contour_domain = true;
    in.shape_loops.push_back(ShapeLoop{half_circle_um(20000.0, 30), false});
    in.shape_inside = [](const PointUm &) { return false; };
    placement::Prng prng(23u);
    const DelaunayResult result = placement::delaunay_refine(in, prng);
    CHECK(!result.nails.empty());
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PointUm &p = result.nails[i];
        INFO("nail " << i << " at " << p.x << ", " << p.y);
        // A chord lies inside the arc by at most 30 um (the sagitta of a 6 degree step at 20 mm).
        const double r = std::sqrt(static_cast<double>(p.x) * static_cast<double>(p.x) +
                                   static_cast<double>(p.y) * static_cast<double>(p.y));
        CHECK(r >= 19960.0);
        CHECK(r <= 20002.0);
        CHECK(p.y >= -1);
    }
}

namespace {

// The distance in micrometers from p to the contour of a square of half side half_um, for a point
// inside it: the nearest of its four sides.
std::int64_t square_margin_um(const PointUm &p, std::int64_t half_um) {
    const std::int64_t ax = p.x < 0 ? -p.x : p.x;
    const std::int64_t ay = p.y < 0 ? -p.y : p.y;
    return half_um - (ax > ay ? ax : ay);
}

} // namespace

TEST_CASE("the node rule refuses the nails too close to the outline, and counts them",
          "[delaunay][placement]") {
    // The 100 mm square of square_input: a node 3 mm from the outline is refused, and so are the
    // nodes on the outline.
    DelaunayInput in = square_input(50.0, 10000.0);
    in.node_accepts = [](const PointUm &p) -> bool { return square_margin_um(p, 50000) >= 3000; };
    placement::Prng prng(20261225u);
    const DelaunayResult r = placement::delaunay_refine(in, prng);
    REQUIRE(r.nails.size() > 20u);
    for (std::size_t i = 0; i < r.nails.size(); ++i) {
        INFO("nail " << i << " at " << r.nails[i].x << ", " << r.nails[i].y);
        CHECK(square_margin_um(r.nails[i], 50000) >= 3000);
    }
    // Without the rule, the same run keeps nails under 3 mm from the outline.
    DelaunayInput unruled_input = square_input(50.0, 10000.0);
    placement::Prng unruled_prng(20261225u);
    const DelaunayResult unruled = placement::delaunay_refine(unruled_input, unruled_prng);
    std::size_t near_edge = 0;
    for (std::size_t i = 0; i < unruled.nails.size(); ++i)
        if (square_margin_um(unruled.nails[i], 50000) < 3000)
            ++near_edge;
    CHECK(near_edge > 0u);
    CHECK(r.dropped_min_distance > 0u);
}

TEST_CASE("a node rule that accepts every node leaves the nails and the count as they are",
          "[delaunay][placement]") {
    DelaunayInput plain = square_input(50.0, 10000.0);
    DelaunayInput accepting = square_input(50.0, 10000.0);
    accepting.node_accepts = [](const PointUm &) -> bool { return true; };
    placement::Prng plain_prng(20261225u);
    placement::Prng accepting_prng(20261225u);
    const DelaunayResult a = placement::delaunay_refine(plain, plain_prng);
    const DelaunayResult b = placement::delaunay_refine(accepting, accepting_prng);
    REQUIRE(a.nails.size() == b.nails.size());
    for (std::size_t i = 0; i < a.nails.size(); ++i) {
        CHECK(a.nails[i].x == b.nails[i].x);
        CHECK(a.nails[i].y == b.nails[i].y);
    }
    CHECK(a.dropped_min_distance == b.dropped_min_distance);
}
