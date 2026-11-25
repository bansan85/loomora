// Outline placement (spec 005, T030; research R5; spec US1 scenarios 1 to 3): the nails are spaced by
// equal arc length along the outline, shared between the selected contours by length, and checked
// against the minimum distance on their stored positions. The tests run place_outline through
// run_method, the dispatch of place(), and the two helpers of outline.hpp (place_on_contour and
// allocate_by_length).
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/outline.hpp"
#include "placement/placement.hpp"

using loomora::placement::Geometry;
using loomora::placement::Params;
using loomora::placement::PlacedNail;
using loomora::placement::Point;
using loomora::placement::PointUm;
using loomora::placement::Result;
using loomora::placement::allocate_by_length;
using loomora::placement::closed_arc_length;
using loomora::placement::kKindBoundary;
using loomora::placement::kKindExclusionBoundary;
using loomora::placement::kMinDistance;
using loomora::placement::kNoZone;
using loomora::placement::kNone;
using loomora::placement::kOutline;
using loomora::placement::method_of;
using loomora::placement::place;
using loomora::placement::place_on_contour;
using loomora::placement::place_outline;
using loomora::placement::point_in_polygon;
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

// The four corners of a rectangle, from the bottom-left one, counter-clockwise.
std::vector<Point> rectangle(double x0, double y0, double x1, double y1) {
    const Point corners[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    return std::vector<Point>(corners, corners + 4);
}

// A frame with no picture: the outline and the exclusion polygons only.
Geometry geometry_of(const std::vector<Point> &outline,
                     const std::vector<std::vector<Point> > &exclusions) {
    Geometry geometry = Geometry();
    geometry.width_mm = 1000.0;
    geometry.height_mm = 1000.0;
    geometry.outline = outline;
    geometry.exclusions = exclusions;
    return geometry;
}

// Parameters of an outline placement: the count, the minimum distance and the target zones.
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
    // A 400 mm support: 1256.6 mm of outline, so 6.28 mm between nails, above the 5 mm minimum.
    const double radius = 200.0;
    const std::vector<Point> outline = circle(radius, 3600);
    const double step = closed_arc_length(outline) / 200.0;

    const Result result = run_outline(params_of(200, 5.0, true, false), geometry_of(outline, {}));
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
        REQUIRE(nail.kind == kBoundary);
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
    // A 400 x 200 mm rectangle: 1200 mm of outline and 120 nails, 10 mm apart, the nail k at arc
    // length 10 (k + 0.5) mm from the corner (-200, -100).
    const std::vector<Point> outline = rectangle(-200.0, -100.0, 200.0, 100.0);
    const Result result = run_outline(params_of(120, 5.0, true, false), geometry_of(outline, {}));
    REQUIRE(result.report.placed == 120u);
    REQUIRE(result.report.reason == kNone);

    REQUIRE(result.nails[0].x_um == -195000);   // 5 mm along the first side
    REQUIRE(result.nails[0].y_um == -100000);
    REQUIRE(result.nails[39].x_um == 195000);   // last nail before the corner (200, -100)
    REQUIRE(result.nails[39].y_um == -100000);
    REQUIRE(result.nails[40].x_um == 200000);   // first nail after it, on the second side
    REQUIRE(result.nails[40].y_um == -95000);
    REQUIRE(result.nails[59].x_um == 200000);   // last nail before the corner (200, 100)
    REQUIRE(result.nails[59].y_um == 95000);
    REQUIRE(result.nails[60].x_um == 195000);   // first nail after it, on the third side
    REQUIRE(result.nails[60].y_um == 100000);
    REQUIRE(result.nails[119].x_um == -200000); // last nail, 5 mm before the first corner
    REQUIRE(result.nails[119].y_um == -95000);

    for (std::size_t k = 0; k < result.nails.size(); ++k) {
        const Point p = position_mm(result.nails[k]);
        REQUIRE(distance_to_contour(p.x, p.y, outline) <= 0.001);
    }
    REQUIRE(keeps_minimum_distance(result.nails, 5000));
}

TEST_CASE("an irregular contour is followed on every side", "[placement][outline]") {
    // An L-shaped contour of 160 mm with 16 nails, 10 mm apart: each nail lies on the contour, and the
    // chords across the corners stay at or above the 5 mm minimum.
    const Point shape_points[6] = {{0.0, 0.0},  {40.0, 0.0}, {40.0, 10.0},
                                   {10.0, 10.0}, {10.0, 40.0}, {0.0, 40.0}};
    const std::vector<Point> shape(shape_points, shape_points + 6);
    const Result result = run_outline(params_of(16, 5.0, true, false), geometry_of(shape, {}));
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
    // Outer square of 800 mm and exclusion square of 160 mm: 96 nails split 80 and 16, the outer
    // nails first in generation order, then the exclusion nails.
    const std::vector<Point> outer = rectangle(-100.0, -100.0, 100.0, 100.0);
    const std::vector<Point> hole = rectangle(-20.0, -20.0, 20.0, 20.0);
    const std::vector<std::vector<Point> > exclusions(1, hole);
    const Result result = run_outline(params_of(96, 5.0, true, true), geometry_of(outer, exclusions));

    REQUIRE(result.report.placed == 96u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.report.placed_outer == 80u);
    REQUIRE(result.report.placed_exclusions == 16u);
    REQUIRE(result.nails.size() == 96u);
    for (std::size_t k = 0; k < 80; ++k) {
        REQUIRE(result.nails[k].kind == kBoundary);
        const Point p = position_mm(result.nails[k]);
        REQUIRE(distance_to_contour(p.x, p.y, outer) <= 0.001);
        REQUIRE_FALSE(point_in_polygon(p.x, p.y, hole)); // no nail inside the zone
    }
    for (std::size_t k = 80; k < 96; ++k) {
        REQUIRE(result.nails[k].kind == kExclusion);
        const Point p = position_mm(result.nails[k]);
        REQUIRE(distance_to_contour(p.x, p.y, hole) <= 0.001);
    }
    REQUIRE(keeps_minimum_distance(result.nails, 5000));
}

TEST_CASE("the leftover nail of the shares goes to the largest remainder", "[placement][outline]") {
    // 97 nails over lengths 800 and 160: the exact shares are 80.83 and 16.17, the leftover nail goes to
    // the outer contour, whose remainder is the larger one.
    const std::vector<Point> outer = rectangle(-100.0, -100.0, 100.0, 100.0);
    const std::vector<Point> hole = rectangle(-20.0, -20.0, 20.0, 20.0);
    const std::vector<std::vector<Point> > exclusions(1, hole);
    const Result result = run_outline(params_of(97, 5.0, true, true), geometry_of(outer, exclusions));
    REQUIRE(result.report.placed == 97u);
    REQUIRE(result.report.reason == kNone);
    REQUIRE(result.report.placed_outer == 81u);
    REQUIRE(result.report.placed_exclusions == 16u);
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
    // A circle of radius 100 mm: 628.3 mm of outline, so the cap is floor(628.3 / 5) = 125 nails.
    // The 75 nails above the cap are dropped (reason min_distance), not given to another contour.
    const std::vector<Point> outline = circle(100.0, 3600);
    const Result result = run_outline(params_of(200, 5.0, true, false), geometry_of(outline, {}));
    REQUIRE(result.report.requested == 200u);
    REQUIRE(result.report.placed == 125u);
    REQUIRE(result.report.reason == kMinDistance);
    REQUIRE(result.report.placed_outer == 125u);
    REQUIRE(result.nails.size() == 125u);
    REQUIRE(keeps_minimum_distance(result.nails, 5000));
}

TEST_CASE("a nail too close to an accepted one is dropped with reason min_distance",
          "[placement][outline]") {
    // A 10 mm square, 8 nails 5 mm apart along the outline: the chords across the corners are about
    // 3.5 mm, so some nails break the minimum distance and are dropped.
    const std::vector<Point> square = rectangle(0.0, 0.0, 10.0, 10.0);
    const Result result = run_outline(params_of(8, 5.0, true, false), geometry_of(square, {}));
    REQUIRE(result.report.requested == 8u);
    REQUIRE(result.report.placed < 8u);
    REQUIRE(result.report.reason == kMinDistance);
    REQUIRE(result.nails.size() == result.report.placed);
    REQUIRE(keeps_minimum_distance(result.nails, 5000));
}

TEST_CASE("no selected zone gives reason no_zone and no nail", "[placement][outline]") {
    const std::vector<Point> outer = rectangle(-100.0, -100.0, 100.0, 100.0);
    const std::vector<Point> hole = rectangle(-20.0, -20.0, 20.0, 20.0);
    const std::vector<std::vector<Point> > exclusions(1, hole);

    // No target checked at all.
    const Result none = run_outline(params_of(50, 5.0, false, false), geometry_of(outer, exclusions));
    REQUIRE_FALSE(none.cancelled);
    REQUIRE(none.report.reason == kNoZone);
    REQUIRE(none.report.placed == 0u);
    REQUIRE(none.report.requested == 50u);
    REQUIRE(none.nails.empty());

    // Exclusion contours selected, but the frame has none.
    const Result empty = run_outline(params_of(50, 5.0, false, true), geometry_of(outer, {}));
    REQUIRE(empty.report.reason == kNoZone);
    REQUIRE(empty.report.placed == 0u);
    REQUIRE(empty.nails.empty());
}

TEST_CASE("the dispatch of place() runs the outline placement", "[placement][outline]") {
    REQUIRE(method_of(kOutline) != NULL);
    const Result result =
        place(params_of(200, 5.0, true, false), geometry_of(circle(200.0, 720), {}), NULL, NULL);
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
