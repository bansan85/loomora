// Outline placement (spec 005, T030, research R5, spec US1 scenarios 1 to 3): each sharp corner of a selected
// contour takes a nail first, the other nails of the contour are spaced by equal arc length between the corners,
// and the count is shared between the selected contours by length. The nails are checked against the
// minimum distance on their stored positions and against the support edge. The tests run place_outline
// through run_method, the dispatch of place(), and the helpers of outline.hpp (place_on_contour,
// place_on_open_arc, place_on_open_chain and allocate_by_length).
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/outline.hpp"
#include "placement/placement.hpp"
#include "placement/singular.hpp"

using loomora::placement::allocate_by_length;
using loomora::placement::closed_arc_length;
using loomora::placement::Geometry;
using loomora::placement::kKindBoundary;
using loomora::placement::kKindExclusionBoundary;
using loomora::placement::kMinDistance;
using loomora::placement::kNoNailingArea;
using loomora::placement::kNone;
using loomora::placement::kOutline;
using loomora::placement::layout_kind;
using loomora::placement::method_of;
using loomora::placement::Params;
using loomora::placement::place;
using loomora::placement::place_on_contour;
using loomora::placement::place_on_open_arc;
using loomora::placement::place_on_open_chain;
using loomora::placement::place_outline;
using loomora::placement::PlacedNail;
using loomora::placement::Point;
using loomora::placement::point_in_polygon;
using loomora::placement::PointUm;
using loomora::placement::Result;
using loomora::placement::run_method;

namespace {

const double kPi = 3.14159265358979323846;

// Kinds as the stored nails carry them (loomora_nail.kind).
const std::uint32_t kBoundary = kKindBoundary;
const std::uint32_t kExclusion = kKindExclusionBoundary;

// A regular polygon approximating a circle of radius_mm, `vertices` vertices, the first one at angle 0.
std::vector<Point> circle(double radius_mm, std::size_t vertices) {
    std::vector<Point> polygon;
    for (std::size_t i = 0; i < vertices; ++i) {
        const double angle = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(vertices);
        const Point p = {radius_mm * std::cos(angle), radius_mm * std::sin(angle)};
        polygon.push_back(p);
    }
    return polygon;
}

// The points of a half circle of radius_mm from angle 0 to angle pi, in `segments` segments: an open chain whose
// two ends lie on the diameter.
std::vector<Point> half_circle(double radius_mm, std::size_t segments) {
    std::vector<Point> arc;
    for (std::size_t i = 0; i <= segments; ++i) {
        const double angle = kPi * static_cast<double>(i) / static_cast<double>(segments);
        const Point p = {radius_mm * std::cos(angle), radius_mm * std::sin(angle)};
        arc.push_back(p);
    }
    return arc;
}

// The four corners of a rectangle, from the bottom-left one, counter-clockwise.
std::vector<Point> rectangle(double x0, double y0, double x1, double y1) {
    const Point corners[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    return std::vector<Point>(corners, corners + 4);
}

// A frame with no image: the outline and the exclusion polygons only.
Geometry geometry_of(const std::vector<Point> &outline,
                     const std::vector<std::vector<Point> > &exclusions) {
    Geometry geometry = Geometry();
    geometry.width_mm = 1000.0;
    geometry.height_mm = 1000.0;
    geometry.outline = outline;
    geometry.exclusions = exclusions;
    return geometry;
}

// Parameters of an outline placement: the count, the minimum distance and the target nailing areas.
Params params_of(std::uint32_t count, double min_distance_mm, bool outer, bool exclusions) {
    Params params = Params();
    params.placement = kOutline;
    params.count = count;
    params.min_distance_mm = min_distance_mm;
    params.nail_diameter_mm = 2.0;
    params.targets.outer = outer;
    params.targets.exclusions = exclusions;
    params.targets.interior = false;
    return params;
}

Result run_outline(const Params &params, const Geometry &geometry) {
    return run_method(params, geometry, place_outline, NULL, NULL);
}

// A support of 1000 mm square with the given exclusion polygons. Their nails lie far from the
// support edge, so no nail is refused for the edge. The outer contour is not selected by the tests
// that use it.
Geometry geometry_with_exclusions(const std::vector<std::vector<Point> > &exclusions) {
    return geometry_of(rectangle(-500.0, -500.0, 500.0, 500.0), exclusions);
}

Geometry geometry_with_hole(const std::vector<Point> &contour) {
    return geometry_with_exclusions(std::vector<std::vector<Point> >(1, contour));
}

// Millimetres of a value in micrometres.
double mm_of(std::int64_t um) { return static_cast<double>(um) / 1000.0; }

Point position_mm(const PlacedNail &nail) {
    const Point p = {mm_of(nail.x_um), mm_of(nail.y_um)};
    return p;
}

// Distance in millimetres from (x, y) to the boundary of the closed polygon.
double distance_to_contour(double x, double y, const std::vector<Point> &polygon) {
    double best = 1.0e300;
    const std::size_t n = polygon.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % n];
        const double vx = b.x - a.x;
        const double vy = b.y - a.y;
        const double len2 = vx * vx + vy * vy;
        double t = ((x - a.x) * vx + (y - a.y) * vy) / len2;
        if (t < 0.0)
            t = 0.0;
        if (t > 1.0)
            t = 1.0;
        const double dx = x - (a.x + t * vx);
        const double dy = y - (a.y + t * vy);
        const double d = std::sqrt(dx * dx + dy * dy);
        if (d < best)
            best = d;
    }
    return best;
}

// True when every pair of nails is at least min_um micrometres apart, with the squared integer check.
bool keeps_minimum_distance(const std::vector<PlacedNail> &nails, std::int64_t min_um) {
    for (std::size_t i = 0; i < nails.size(); ++i) {
        for (std::size_t j = i + 1; j < nails.size(); ++j) {
            const std::int64_t dx = nails[i].x_um - nails[j].x_um;
            const std::int64_t dy = nails[i].y_um - nails[j].y_um;
            if (dx * dx + dy * dy < min_um * min_um)
                return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("a circle of 200 nails: each nail one two-hundredth of the outline after the previous one",
          "[placement][outline]") {
    // A 400 mm circle held as an exclusion: 1256.6 mm of outline, so 6.28 mm between nails, above
    // the 5 mm minimum.
    const double radius = 200.0;
    const std::vector<Point> outline = circle(radius, 3600);
    const double step = closed_arc_length(outline) / 200.0;

    const Result result =
        run_outline(params_of(200, 5.0, false, true), geometry_with_hole(outline));
    REQUIRE_FALSE(result.cancelled);
    REQUIRE(result.report.requested == 200u);
    REQUIRE(result.report.placed == 200u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.nails.size() == 200u);

    // The angle of each nail about the centre, in [0, 2 pi): the arc from one nail to the next is the
    // radius times the turn between their angles.
    const double two_pi = 2.0 * kPi;
    std::vector<double> angle(200);
    for (std::size_t k = 0; k < 200; ++k) {
        const PlacedNail &nail = result.nails[k];
        REQUIRE(nail.kind == kExclusion);
        const Point p = position_mm(nail);
        REQUIRE(std::fabs(std::sqrt(p.x * p.x + p.y * p.y) - radius) < 0.001);
        double a = std::atan2(p.y, p.x);
        if (a < 0.0)
            a += two_pi;
        angle[k] = a;
    }
    double worst = 0.0;
    for (std::size_t k = 0; k < 200; ++k) {
        const std::size_t next = (k + 1) % 200;
        double turn = angle[next] - angle[k];
        if (turn < 0.0)
            turn += two_pi;
        const double error = std::fabs(radius * turn - step) / step;
        if (error > worst)
            worst = error;
    }
    REQUIRE(worst <= 0.001); // within 0.1 %
}

TEST_CASE("the nails follow every side and corner of a rectangle", "[placement][outline]") {
    // A 400 x 200 mm rectangle held as an exclusion, and 120 nails. The four corners take a nail
    // first, and the 116
    // others share the sides by length: 39 on each 400 mm side and 19 on each 200 mm side, at their
    // half steps. In
    // contour order the nails are the corner (-200, -100), the 39 fills of that side, the corner
    // (200, -100), and so
    // on, so the corners are the nails 0, 40, 60 and 100.
    const std::vector<Point> outline = rectangle(-200.0, -100.0, 200.0, 100.0);
    const Result result =
        run_outline(params_of(120, 5.0, false, true), geometry_with_hole(outline));
    REQUIRE(result.report.placed == 120u);
    REQUIRE(result.report.reason == kNone);

    REQUIRE(result.nails[0].x_um == -200000);   // the corner (-200, -100)
    REQUIRE(result.nails[0].y_um == -100000);
    REQUIRE(result.nails[1].x_um == -194872);   // first fill: 400 / 39 / 2 = 5.128 mm from the corner
    REQUIRE(result.nails[1].y_um == -100000);
    REQUIRE(result.nails[39].x_um == 194872);   // last fill of the first side
    REQUIRE(result.nails[39].y_um == -100000);
    REQUIRE(result.nails[40].x_um == 200000);   // the corner (200, -100)
    REQUIRE(result.nails[40].y_um == -100000);
    REQUIRE(result.nails[41].x_um == 200000);   // first fill of the second side: 200 / 19 / 2 = 5.263 mm
    REQUIRE(result.nails[41].y_um == -94737);
    REQUIRE(result.nails[59].x_um == 200000);   // last fill of the second side
    REQUIRE(result.nails[59].y_um == 94737);
    REQUIRE(result.nails[60].x_um == 200000);   // the corner (200, 100)
    REQUIRE(result.nails[60].y_um == 100000);
    REQUIRE(result.nails[61].x_um == 194872);   // first fill of the third side
    REQUIRE(result.nails[61].y_um == 100000);
    REQUIRE(result.nails[99].x_um == -194872);  // last fill of the third side
    REQUIRE(result.nails[99].y_um == 100000);
    REQUIRE(result.nails[100].x_um == -200000); // the corner (-200, 100)
    REQUIRE(result.nails[100].y_um == 100000);
    REQUIRE(result.nails[119].x_um == -200000); // last fill of the fourth side, 5.263 mm before the first corner
    REQUIRE(result.nails[119].y_um == -94737);

    for (std::size_t k = 0; k < result.nails.size(); ++k) {
        const Point p = position_mm(result.nails[k]);
        REQUIRE(distance_to_contour(p.x, p.y, outline) <= 0.001);
    }
    REQUIRE(keeps_minimum_distance(result.nails, 5000));
}

TEST_CASE("an irregular contour is followed on every side", "[placement][outline]") {
    // An L-shaped contour of 160 mm, held as an exclusion, with 16 nails, 10 mm apart: each nail
    // lies on the
    // contour, and the chords across the corners stay at or above the 5 mm minimum.
    const Point shape_points[6] = {{0.0, 0.0},  {40.0, 0.0}, {40.0, 10.0},
                                   {10.0, 10.0}, {10.0, 40.0}, {0.0, 40.0}};
    const std::vector<Point> shape(shape_points, shape_points + 6);
    const Result result = run_outline(params_of(16, 5.0, false, true), geometry_with_hole(shape));
    REQUIRE(result.report.placed == 16u);
    REQUIRE(result.report.reason == kNone);
    for (std::size_t k = 0; k < result.nails.size(); ++k) {
        const Point p = position_mm(result.nails[k]);
        REQUIRE(distance_to_contour(p.x, p.y, shape) <= 0.001);
    }
    REQUIRE(keeps_minimum_distance(result.nails, 5000));
}

TEST_CASE("exclusion contours share the nails by length and keep their nails on them",
          "[placement][outline]") {
    // Two exclusion squares, of 800 mm and 160 mm, in a 1000 mm support: 96 nails split 80 and 16,
    // the first
    // square's nails first in generation order, then the second square's nails.
    const std::vector<Point> large = rectangle(-100.0, -100.0, 100.0, 100.0);
    const std::vector<Point> small = rectangle(-20.0, -20.0, 20.0, 20.0);
    std::vector<std::vector<Point> > exclusions;
    exclusions.push_back(large);
    exclusions.push_back(small);
    const Result result =
        run_outline(params_of(96, 5.0, false, true), geometry_with_exclusions(exclusions));

    REQUIRE(result.report.placed == 96u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.report.placed_outer == 0u);
    REQUIRE(result.report.placed_exclusions == 96u);
    REQUIRE(result.nails.size() == 96u);
    for (std::size_t k = 0; k < 80; ++k) {
        REQUIRE(result.nails[k].kind == kExclusion);
        const Point p = position_mm(result.nails[k]);
        REQUIRE(distance_to_contour(p.x, p.y, large) <= 0.001);
        REQUIRE_FALSE(point_in_polygon(p.x, p.y, small)); // no nail inside the other zone
    }
    for (std::size_t k = 80; k < 96; ++k) {
        REQUIRE(result.nails[k].kind == kExclusion);
        const Point p = position_mm(result.nails[k]);
        REQUIRE(distance_to_contour(p.x, p.y, small) <= 0.001);
    }
    REQUIRE(keeps_minimum_distance(result.nails, 5000));
}

TEST_CASE("the leftover nail of the shares goes to the largest remainder", "[placement][outline]") {
    // 97 nails over lengths 800 and 160: the exact shares are 80.83 and 16.17, the leftover nail goes to
    // the first square, whose remainder is the larger one.
    const std::vector<Point> large = rectangle(-100.0, -100.0, 100.0, 100.0);
    const std::vector<Point> small = rectangle(-20.0, -20.0, 20.0, 20.0);
    std::vector<std::vector<Point> > exclusions;
    exclusions.push_back(large);
    exclusions.push_back(small);
    const Result result =
        run_outline(params_of(97, 5.0, false, true), geometry_with_exclusions(exclusions));
    REQUIRE(result.report.placed == 97u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.report.placed_exclusions == 97u);
    for (std::size_t k = 0; k < 81; ++k) {
        const Point p = position_mm(result.nails[k]);
        REQUIRE(distance_to_contour(p.x, p.y, large) <= 0.001);
    }
    for (std::size_t k = 81; k < 97; ++k) {
        const Point p = position_mm(result.nails[k]);
        REQUIRE(distance_to_contour(p.x, p.y, small) <= 0.001);
    }
}

TEST_CASE("with only the exclusion contours selected, the outer contour gets no nail",
          "[placement][outline]") {
    const std::vector<Point> outer = rectangle(-100.0, -100.0, 100.0, 100.0);
    const std::vector<Point> hole = rectangle(-20.0, -20.0, 20.0, 20.0);
    const std::vector<std::vector<Point> > exclusions(1, hole);
    const Result result = run_outline(params_of(16, 5.0, false, true), geometry_of(outer, exclusions));
    REQUIRE(result.report.placed == 16u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.report.placed_outer == 0u);
    REQUIRE(result.report.placed_exclusions == 16u);
    for (std::size_t k = 0; k < result.nails.size(); ++k)
        REQUIRE(result.nails[k].kind == kExclusion);
}

TEST_CASE("the count above the minimum-distance cap is dropped, not moved", "[placement][outline]") {
    // A circle of radius 100 mm held as an exclusion: 628.3 mm of outline, so the cap is
    // floor(628.3 / 5) = 125
    // nails. The 75 nails above the cap are dropped (reason min_distance), not given to another
    // contour.
    const std::vector<Point> outline = circle(100.0, 3600);
    const Result result =
        run_outline(params_of(200, 5.0, false, true), geometry_with_hole(outline));
    REQUIRE(result.report.requested == 200u);
    REQUIRE(result.report.placed == 125u);
    REQUIRE(result.report.reason == kMinDistance);
    REQUIRE(result.report.placed_exclusions == 125u);
    REQUIRE(result.nails.size() == 125u);
    REQUIRE(keeps_minimum_distance(result.nails, 5000));
}

TEST_CASE("a nail too close to an accepted one is dropped with reason min_distance",
          "[placement][outline]") {
    // A 10 mm square and 8 nails at a 6 mm minimum distance. The cap floor(40 / 6) = 6 keeps six nails: the four
    // corners, 10 mm apart, and two fill nails, one on each of two sides. Each fill nail is 5 mm from a corner, so
    // both are refused and four nails are placed.
    const std::vector<Point> square = rectangle(0.0, 0.0, 10.0, 10.0);
    const Result result = run_outline(params_of(8, 6.0, false, true), geometry_with_hole(square));
    REQUIRE(result.report.requested == 8u);
    REQUIRE(result.report.placed == 4u);
    REQUIRE(result.report.reason == kMinDistance);
    REQUIRE(result.nails.size() == result.report.placed);
    REQUIRE(keeps_minimum_distance(result.nails, 6000));
}

TEST_CASE("no selected nailing area gives reason no_nailing_area and no nail",
          "[placement][outline]") {
    const std::vector<Point> outer = rectangle(-100.0, -100.0, 100.0, 100.0);
    const std::vector<Point> hole = rectangle(-20.0, -20.0, 20.0, 20.0);
    const std::vector<std::vector<Point> > exclusions(1, hole);

    // No target checked at all.
    const Result none = run_outline(params_of(50, 5.0, false, false), geometry_of(outer, exclusions));
    REQUIRE_FALSE(none.cancelled);
    REQUIRE(none.report.reason == kNoNailingArea);
    REQUIRE(none.report.placed == 0u);
    REQUIRE(none.report.requested == 50u);
    REQUIRE(none.nails.empty());

    // Exclusion contours selected, but the frame has none.
    const Result empty = run_outline(params_of(50, 5.0, false, true), geometry_of(outer, {}));
    REQUIRE(empty.report.reason == kNoNailingArea);
    REQUIRE(empty.report.placed == 0u);
    REQUIRE(empty.nails.empty());
}

TEST_CASE("the dispatch of place() runs the outline placement", "[placement][outline]") {
    REQUIRE(method_of(kOutline) != NULL);
    const Result result =
        place(params_of(200, 5.0, false, true), geometry_with_hole(circle(200.0, 720)), NULL, NULL);
    REQUIRE(result.report.placed == 200u);
    REQUIRE(result.report.reason == kNone);
}

TEST_CASE("place_on_contour: the nails sit at half a step and on the segments", "[placement][outline]") {
    // A 10 mm square with 4 nails: one per side, at the middle of each side (arc lengths 5, 15, 25
    // and 35 mm from the first vertex, the seam is never a nail).
    const std::vector<Point> square = rectangle(0.0, 0.0, 10.0, 10.0);
    const std::vector<PointUm> nails = place_on_contour(square, 4);
    REQUIRE(nails.size() == 4u);
    REQUIRE(nails[0].x == 5000);
    REQUIRE(nails[0].y == 0);
    REQUIRE(nails[1].x == 10000);
    REQUIRE(nails[1].y == 5000);
    REQUIRE(nails[2].x == 5000);
    REQUIRE(nails[2].y == 10000);
    REQUIRE(nails[3].x == 0);
    REQUIRE(nails[3].y == 5000);
}

TEST_CASE("place_on_contour: no count gives no nail", "[placement][outline]") {
    const std::vector<Point> square = rectangle(0.0, 0.0, 10.0, 10.0);
    REQUIRE(place_on_contour(square, 0).empty());
}

TEST_CASE("place_on_open_arc: the ends sit half a step in from the first and last point",
          "[placement][outline]") {
    // A straight open chain of 10 mm with uneven vertices and 3 nails: the nails sit at 10 / 6 mm, 5 mm and
    // 10 - 10 / 6 mm, so the spacing is 10 / 3 mm and the margin at each end is half of it.
    const std::vector<Point> chain = {{0.0, 0.0}, {1.0, 0.0}, {4.0, 0.0}, {10.0, 0.0}};
    const std::vector<PointUm> nails = place_on_open_arc(chain, 3);
    REQUIRE(nails.size() == 3u);
    REQUIRE(nails[0].x == 1667);
    REQUIRE(nails[1].x == 5000);
    REQUIRE(nails[2].x == 8333);
    for (std::size_t k = 0; k < nails.size(); ++k)
        REQUIRE(nails[k].y == 0);
    // The two spacings are equal to the micrometre.
    REQUIRE(nails[1].x - nails[0].x == nails[2].x - nails[1].x);
}

TEST_CASE("place_on_open_arc: a half circle gets no nail on its chord", "[placement][outline]") {
    // A half circle of 10 mm radius from (10, 0) over the top to (-10, 0), 180 segments of 1 degree: its
    // chord is the diameter on the x axis. Nine nails sit at 10, 30, ..., 170 degrees, which is half a step
    // from each end of the arc. Each nail lies on the arc, strictly above the chord.
    const double radius_mm = 10.0;
    const std::vector<PointUm> nails = place_on_open_arc(half_circle(radius_mm, 180), 9);
    REQUIRE(nails.size() == 9u);
    for (std::size_t k = 0; k < nails.size(); ++k) {
        const double x = static_cast<double>(nails[k].x) / 1000.0;
        const double y = static_cast<double>(nails[k].y) / 1000.0;
        const double angle = (2.0 * static_cast<double>(k) + 1.0) * kPi / 18.0;
        CHECK(std::fabs(x - radius_mm * std::cos(angle)) < 0.01);
        CHECK(std::fabs(y - radius_mm * std::sin(angle)) < 0.01);
        CHECK(y > 0.0);
    }
}

TEST_CASE("place_on_open_arc: one nail sits at the middle of the arc", "[placement][outline]") {
    const std::vector<Point> chain = {{0.0, 0.0}, {4.0, 0.0}};
    const std::vector<PointUm> nails = place_on_open_arc(chain, 1);
    REQUIRE(nails.size() == 1u);
    REQUIRE(nails[0].x == 2000);
    REQUIRE(nails[0].y == 0);
}

TEST_CASE("place_on_open_arc: no count, or fewer than two points, gives no nail",
          "[placement][outline]") {
    const std::vector<Point> chain = {{0.0, 0.0}, {10.0, 0.0}};
    REQUIRE(place_on_open_arc(chain, 0).empty());
    REQUIRE(place_on_open_arc(std::vector<Point>(), 3).empty());
    const std::vector<Point> single = {{1.0, 1.0}};
    REQUIRE(place_on_open_arc(single, 3).empty());
}

TEST_CASE("place_on_open_chain: a half circle gets the nails of place_on_open_arc",
          "[placement][outline]") {
    const std::vector<Point> chain = half_circle(10.0, 180);
    const std::vector<PointUm> nails = place_on_open_chain(chain, 6, 1000);
    const std::vector<PointUm> expected = place_on_open_arc(chain, 6);
    REQUIRE(nails.size() == 6u);
    for (std::size_t k = 0; k < nails.size(); ++k) {
        REQUIRE(nails[k].x == expected[k].x);
        REQUIRE(nails[k].y == expected[k].y);
        // The chord is the x axis between the ends: every nail lies above it.
        CHECK(nails[k].y > 0);
    }
}

TEST_CASE("place_on_open_chain: nails inside an exclusion over one end are dropped",
          "[placement][outline]") {
    // Nine nails on the half circle of radius 10 mm sit at 10, 30, ..., 170 degrees. The exclusion
    // from (-11, -1) to (-6, 4) holds the nail at 170 degrees only. The one at 150 degrees is at y = 5.
    const std::vector<Point> chain = half_circle(10.0, 180);
    const std::vector<PointUm> nails = place_on_open_chain(chain, 9, 1000);
    const std::vector<PointUm> expected = place_on_open_arc(chain, 9);
    REQUIRE(nails.size() == 9u);

    std::vector<std::vector<Point> > exclusions(1, rectangle(-11.0, -1.0, -6.0, 4.0));
    const Geometry geometry = geometry_of(rectangle(-50.0, -50.0, 50.0, 50.0), exclusions);
    std::vector<PointUm> kept;
    for (std::size_t k = 0; k < nails.size(); ++k) {
        // The fill drops a nail whose layout_kind is 0 (outside the layout or inside an exclusion).
        if (layout_kind(geometry, 0.0, nails[k].x, nails[k].y) != 0)
            kept.push_back(nails[k]);
    }
    REQUIRE(kept.size() == 8u);
    // The kept nails are the first eight nails of place_on_open_arc, in order.
    for (std::size_t k = 0; k < kept.size(); ++k) {
        CHECK(kept[k].x == expected[k].x);
        CHECK(kept[k].y == expected[k].y);
    }
    CHECK(layout_kind(geometry, 0.0, expected[8].x, expected[8].y) == 0);
}

TEST_CASE("place_on_open_chain: the count is capped by the open length over the minimum distance",
          "[placement][outline]") {
    // The half circle of 10 mm radius has an open length of about 31.4 mm, and 51.4 mm with its
    // chord. At a minimum distance of 4 mm the cap is floor(31.4 / 4) = 7, not floor(51.4 / 4) = 12.
    // The closed length would give 12, so the test tells the two apart.
    const std::vector<Point> chain = half_circle(10.0, 180);
    const std::vector<PointUm> nails = place_on_open_chain(chain, 20, 4000);
    const std::vector<PointUm> expected = place_on_open_arc(chain, 7);
    REQUIRE(nails.size() == 7u);
    for (std::size_t k = 0; k < nails.size(); ++k) {
        CHECK(nails[k].x == expected[k].x);
        CHECK(nails[k].y == expected[k].y);
    }
    // A count under the cap is placed whole.
    REQUIRE(place_on_open_chain(chain, 5, 4000).size() == 5u);
}

TEST_CASE("allocation by length: largest remainder, ties by index, zero lengths get nothing",
          "[placement][outline]") {
    std::vector<std::int64_t> lengths(2);
    lengths[0] = 800;
    lengths[1] = 160;

    // 97 nails: exact shares 80.83 and 16.17, the leftover goes to the larger remainder.
    std::vector<std::uint32_t> share = allocate_by_length(97, lengths);
    REQUIRE(share.size() == 2u);
    REQUIRE(share[0] == 81u);
    REQUIRE(share[1] == 16u);

    // 96 nails: exact shares, nothing left over.
    share = allocate_by_length(96, lengths);
    REQUIRE(share[0] == 80u);
    REQUIRE(share[1] == 16u);

    // Four equal contours and 2 nails: equal remainders, so the two first indices get one each.
    std::vector<std::int64_t> equal(4, 5);
    share = allocate_by_length(2, equal);
    REQUIRE(share[0] == 1u);
    REQUIRE(share[1] == 1u);
    REQUIRE(share[2] == 0u);
    REQUIRE(share[3] == 0u);

    // Three equal contours and 10 nails: one leftover nail, to the first index.
    std::vector<std::int64_t> three(3, 3);
    share = allocate_by_length(10, three);
    REQUIRE(share[0] == 4u);
    REQUIRE(share[1] == 3u);
    REQUIRE(share[2] == 3u);

    // An empty contour gets no nail; a frame with no length gets none either.
    std::vector<std::int64_t> with_empty(2);
    with_empty[0] = 0;
    with_empty[1] = 5;
    share = allocate_by_length(10, with_empty);
    REQUIRE(share[0] == 0u);
    REQUIRE(share[1] == 10u);
    share = allocate_by_length(10, std::vector<std::int64_t>(2, 0));
    REQUIRE(share[0] == 0u);
    REQUIRE(share[1] == 0u);
}

TEST_CASE("a rectangle of four nails: each corner holds a nail at its position", "[placement][outline]") {
    // A 400 x 200 mm rectangle held as an exclusion and 4 nails: the four corners take them, from
    // the bottom-left
    // one, counter-clockwise.
    const std::vector<Point> outline = rectangle(-200.0, -100.0, 200.0, 100.0);
    const Result result = run_outline(params_of(4, 5.0, false, true), geometry_with_hole(outline));
    REQUIRE(result.report.placed == 4u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.nails.size() == 4u);
    const std::int64_t corners[4][2] = {{-200000, -100000}, {200000, -100000}, {200000, 100000}, {-200000, 100000}};
    for (std::size_t k = 0; k < 4; ++k) {
        INFO("corner " << k);
        REQUIRE(result.nails[k].kind == kExclusion);
        REQUIRE(result.nails[k].x_um == corners[k][0]);
        REQUIRE(result.nails[k].y_um == corners[k][1]);
    }
}

TEST_CASE("a square with 12 nails: the four corners and two nails per side", "[placement][outline]") {
    // A 100 mm square (400 mm of outline) held as an exclusion, and 12 nails: 4 corners and 8
    // fills, two per side,
    // at 25 and 75 mm from the first corner of that side.
    const std::vector<Point> outline = rectangle(-50.0, -50.0, 50.0, 50.0);
    const Result result = run_outline(params_of(12, 5.0, false, true), geometry_with_hole(outline));
    REQUIRE(result.report.placed == 12u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.nails.size() == 12u);
    const std::int64_t expected[12][2] = {
        {-50000, -50000}, {-25000, -50000}, {25000, -50000}, {50000, -50000},
        {50000, -25000},  {50000, 25000},   {50000, 50000},  {25000, 50000},
        {-25000, 50000},  {-50000, 50000},  {-50000, 25000}, {-50000, -25000}};
    for (std::size_t k = 0; k < 12; ++k) {
        INFO("nail " << k);
        REQUIRE(result.nails[k].x_um == expected[k][0]);
        REQUIRE(result.nails[k].y_um == expected[k][1]);
    }
}

TEST_CASE("more corners than nails: the strongest corners keep their nails, in contour order",
          "[placement][outline]") {
    // A triangle (0, 0), (100, 0), (0, 10) mm and 2 nails. The strengths, -dot of the two segments at each corner,
    // are 0, 10000 and 100 mm squared, so (100, 0) and (0, 10) keep the nails, and no fill nail is placed.
    const Point triangle_points[3] = {{0.0, 0.0}, {100.0, 0.0}, {0.0, 10.0}};
    const std::vector<Point> triangle(triangle_points, triangle_points + 3);
    const Result result = run_outline(params_of(2, 5.0, false, true), geometry_with_hole(triangle));
    REQUIRE(result.report.placed == 2u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.nails.size() == 2u);
    REQUIRE(result.nails[0].x_um == 100000);
    REQUIRE(result.nails[0].y_um == 0);
    REQUIRE(result.nails[1].x_um == 0);
    REQUIRE(result.nails[1].y_um == 10000);
}

TEST_CASE("corners of equal strength: the first ones along the contour keep their nails",
          "[placement][outline]") {
    // A 10 mm square and 2 nails: the four corners turn by 90 degrees, so they have the same strength, and the two
    // first along the contour, (0, 0) and (10, 0), keep the nails.
    const std::vector<Point> square = rectangle(0.0, 0.0, 10.0, 10.0);
    const Result result = run_outline(params_of(2, 5.0, false, true), geometry_with_hole(square));
    REQUIRE(result.report.placed == 2u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.nails.size() == 2u);
    REQUIRE(result.nails[0].x_um == 0);
    REQUIRE(result.nails[0].y_um == 0);
    REQUIRE(result.nails[1].x_um == 10000);
    REQUIRE(result.nails[1].y_um == 0);
}

TEST_CASE("an exclusion square: its corners hold nails of the exclusion kind", "[placement][outline]") {
    // The exclusion square of 200 mm, then the exclusion square of 40 mm, with 96 nails: the 40 mm
    // square takes 16,
    // its four corners and 3 fills per side. Its corners are the nails 80, 84, 88 and 92, of the
    // exclusion kind.
    const std::vector<Point> large = rectangle(-100.0, -100.0, 100.0, 100.0);
    const std::vector<Point> hole = rectangle(-20.0, -20.0, 20.0, 20.0);
    std::vector<std::vector<Point> > exclusions;
    exclusions.push_back(large);
    exclusions.push_back(hole);
    const Result result =
        run_outline(params_of(96, 5.0, false, true), geometry_with_exclusions(exclusions));
    REQUIRE(result.report.placed == 96u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.report.placed_exclusions == 96u);
    const std::int64_t corners[4][2] = {{-20000, -20000}, {20000, -20000}, {20000, 20000}, {-20000, 20000}};
    for (std::size_t c = 0; c < 4; ++c) {
        INFO("corner " << c);
        const PlacedNail &nail = result.nails[80 + 4 * c];
        REQUIRE(nail.kind == kExclusion);
        REQUIRE(nail.x_um == corners[c][0]);
        REQUIRE(nail.y_um == corners[c][1]);
    }
}

TEST_CASE("a corner refused by the minimum distance gives reason min_distance", "[placement][outline]") {
    // A rectangle 3 mm wide and 100 mm high, 4 nails at a 5 mm minimum distance. The corners (0, 0) and (3, 100) are
    // kept. The corners (3, 0) and (0, 100) lie 3 mm from them and are refused, so 2 of the 4 nails are placed.
    const std::vector<Point> strip = rectangle(0.0, 0.0, 3.0, 100.0);
    const Result result = run_outline(params_of(4, 5.0, false, true), geometry_with_hole(strip));
    REQUIRE(result.report.requested == 4u);
    REQUIRE(result.report.placed == 2u);
    REQUIRE(result.report.reason == kMinDistance);
    REQUIRE(result.nails.size() == 2u);
    REQUIRE(result.nails[0].x_um == 0);
    REQUIRE(result.nails[0].y_um == 0);
    REQUIRE(result.nails[1].x_um == 3000);
    REQUIRE(result.nails[1].y_um == 100000);
}

TEST_CASE("a circle has no corner: its nails are those of place_on_contour", "[placement][outline]") {
    // A circle of 720 vertices turns by half a degree at each vertex, so no vertex is a corner.
    const std::vector<Point> outline = circle(200.0, 720);
    const Result result =
        run_outline(params_of(200, 5.0, false, true), geometry_with_hole(outline));
    const std::vector<PointUm> expected = place_on_contour(outline, 200);
    REQUIRE(result.report.placed == 200u);
    REQUIRE(result.nails.size() == expected.size());
    for (std::size_t k = 0; k < expected.size(); ++k) {
        INFO("nail " << k);
        REQUIRE(result.nails[k].x_um == expected[k].x);
        REQUIRE(result.nails[k].y_um == expected[k].y);
    }
}

TEST_CASE("a repeated vertex is not a corner of its own", "[placement][outline]") {
    // The square (0, 0), (10, 0), (10, 0), (10, 10), (0, 10) mm and 4 nails: the repeated vertex (10, 0) is one
    // corner, so the four corners take the four nails.
    const Point points[5] = {{0.0, 0.0}, {10.0, 0.0}, {10.0, 0.0}, {10.0, 10.0}, {0.0, 10.0}};
    const std::vector<Point> polygon(points, points + 5);
    const Result result = run_outline(params_of(4, 5.0, false, true), geometry_with_hole(polygon));
    REQUIRE(result.report.placed == 4u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.nails.size() == 4u);
    const std::int64_t corners[4][2] = {{0, 0}, {10000, 0}, {10000, 10000}, {0, 10000}};
    for (std::size_t k = 0; k < 4; ++k) {
        INFO("corner " << k);
        REQUIRE(result.nails[k].x_um == corners[k][0]);
        REQUIRE(result.nails[k].y_um == corners[k][1]);
    }
}

TEST_CASE("a regular 12-gon turns by exactly the corner angle: it has no corner", "[placement][outline]") {
    // Each vertex of the regular 12-gon turns by 30 degrees, the corner angle itself, and the turn is not a corner,
    // so the nails are those of place_on_contour.
    const std::vector<Point> polygon = circle(100.0, 12);
    const Result result = run_outline(params_of(12, 5.0, false, true), geometry_with_hole(polygon));
    const std::vector<PointUm> expected = place_on_contour(polygon, 12);
    REQUIRE(result.report.placed == 12u);
    REQUIRE(result.nails.size() == expected.size());
    for (std::size_t k = 0; k < expected.size(); ++k) {
        INFO("nail " << k);
        REQUIRE(result.nails[k].x_um == expected[k].x);
        REQUIRE(result.nails[k].y_um == expected[k].y);
    }
}

TEST_CASE("a plain support keeps no outline nail on its edge, under the minimum distance",
          "[placement][outline]") {
    // A 200 mm square support and an outline fill of 40 nails at 5 mm. Every nail lies on the edge,
    // so none is
    // kept: the refusals leave the run short, and the reason is min_distance.
    const std::vector<Point> outline = rectangle(-100.0, -100.0, 100.0, 100.0);
    const Result result = run_outline(params_of(40, 5.0, true, false), geometry_of(outline, {}));
    REQUIRE_FALSE(result.cancelled);
    REQUIRE(result.report.requested == 40u);
    REQUIRE(result.report.placed == 0u);
    REQUIRE(result.report.reason == kMinDistance);
    REQUIRE(result.nails.empty());
}

TEST_CASE("an exclusion nail near the support edge is refused, whatever its contour",
          "[placement][outline]") {
    // An exclusion square 3 mm inside the 200 mm support: every nail of its outline lies under the
    // 5 mm minimum from
    // the edge, so none is kept. An exclusion square 10 mm inside keeps all its nails.
    const std::vector<Point> outer = rectangle(-100.0, -100.0, 100.0, 100.0);
    const std::vector<std::vector<Point> > near(1, rectangle(-97.0, -97.0, 97.0, 97.0));
    const Result refused = run_outline(params_of(20, 5.0, false, true), geometry_of(outer, near));
    REQUIRE(refused.report.placed == 0u);
    REQUIRE(refused.report.reason == kMinDistance);
    REQUIRE(refused.nails.empty());

    const std::vector<std::vector<Point> > far(1, rectangle(-90.0, -90.0, 90.0, 90.0));
    const Result kept = run_outline(params_of(20, 5.0, false, true), geometry_of(outer, far));
    REQUIRE(kept.report.placed == 20u);
    REQUIRE(kept.report.reason == kNone);
    for (std::size_t k = 0; k < kept.nails.size(); ++k) {
        INFO("nail " << k);
        const Point p = position_mm(kept.nails[k]);
        CHECK(distance_to_contour(p.x, p.y, outer) >= 5.0 - 0.001);
    }
}

TEST_CASE("the outline fill of a nailing area keeps its nails off the shared edges",
          "[placement][outline]") {
    // A 200 mm square support and a nailing area of 200 x 100 mm that shares its two vertical sides
    // with the
    // support. No nail lies on those sides: the nails on the horizontal sides keep 5 mm from the
    // vertical edges.
    const std::vector<Point> outline = rectangle(-100.0, -100.0, 100.0, 100.0);
    Params params = params_of(40, 5.0, true, false);
    params.nailing_area.push_back(std::make_pair(-100.0, -50.0));
    params.nailing_area.push_back(std::make_pair(100.0, -50.0));
    params.nailing_area.push_back(std::make_pair(100.0, 50.0));
    params.nailing_area.push_back(std::make_pair(-100.0, 50.0));
    const Result result = run_outline(params, geometry_of(outline, {}));
    REQUIRE_FALSE(result.cancelled);
    REQUIRE(result.report.reason == kMinDistance);
    REQUIRE(result.report.placed > 0u);
    REQUIRE(result.report.placed < 40u);
    REQUIRE(result.nails.size() == result.report.placed);
    for (std::size_t k = 0; k < result.nails.size(); ++k) {
        INFO("nail " << k);
        const Point p = position_mm(result.nails[k]);
        CHECK(distance_to_contour(p.x, p.y, outline) >= 5.0 - 0.001);
        CHECK(std::fabs(p.x) <= 95.0 + 0.001);
    }
}
