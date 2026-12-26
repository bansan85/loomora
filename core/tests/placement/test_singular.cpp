// Nails at the singular points of the image (spec 008, US1 to US4; research R2 to R10): the
// placement "Along the singular points of the image" (kEdge) run through place(), the selection,
// the binarisation and the Otsu default of singular.hpp, the default threshold of
// loomora_placement.h, and the adjusted luminance of loomora_image.h. The fixtures are built in
// code (no image file). The image type is not inferred from the luminance raster: each fixture
// sets image_type in its params (FR-002, stored with the image). The Solid fixtures use
// solid_shapes with the pure values 0 and 255; the Photograph fixtures use photograph with grey
// levels (40, 100, 128, 200), and so does every grey image, uniform ones included.
//
// Internal interface assumed by these tests (declared by the implementation, tasks T008 to T010,
// T014, T017c):
//   core/src/placement/singular.hpp:
//     struct SingularPoint { std::int64_t x_um; std::int64_t y_um; std::int64_t strength;
//     std::uint32_t source; }; std::vector<SingularPoint>
//     select_singular(std::vector<SingularPoint> candidates,
//                                                std::int64_t min_distance_um, std::uint32_t
//                                                count);
//         sorts by strength (largest first), ties by y_um then x_um; keeps a candidate when its
//         squared distance to every kept point is at least the squared minimum distance; stops at
//         count.
//     std::uint32_t otsu_threshold(const std::vector<std::uint8_t> &luma);
//     std::vector<std::uint8_t> binarize(const std::vector<std::uint8_t> &luma, std::uint32_t
//     threshold);
//         255 where luma >= threshold, 0 elsewhere (the convention of LOOMORA_IMAGE_ADJ_THRESHOLD).
//   core/src/placement/params.hpp:
//     Params gains: bool has_black_white_threshold; std::uint32_t black_white_threshold; (edge
//     only) Targets nailing_areas_of(Placement placement);
//   core/src/placement/placement.hpp:
//     Reason gains kNoSingular (reason no_singular); Report gains placed_singular and
//     placed_outline (FR-009).
//   core/include/loomora_placement.h: uint32_t loomora_placement_default_threshold(const uint8_t
//   *rgba,
//     int32_t width, int32_t height) (T017d).
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "placement/geometry.hpp"
#include "placement/params.hpp"
#include "placement/placement.hpp"
#include "placement/raster.hpp"
#include "placement/singular.hpp"

namespace placement = loomora::placement;
using placement::Geometry;
using placement::Outline;
using placement::Params;
using placement::PixelPoint;
using placement::PlacedNail;
using placement::Point;
using placement::Raster;
using placement::Result;
using placement::SingularPoint;

namespace {

const double kPi = 3.14159265358979323846;

// The frame is a square of 24 mm centred on the origin; the layout outline is the frame.
const double kFrameMm = 24.0;
const double kLayoutMm = 12.0;
// A support wider than the image: the image border lies inside the support, so the nails on it keep
// their
// distance from the support edge.
const double kWideLayoutMm = 20.0;
// Raster sides: 0.25 mm per pixel for the Solid shapes, 0.125 mm for the Photographs (SC-003 needs 0.48 mm).
const std::uint32_t kSolidSide = 96;
const std::uint32_t kPhotoSide = 192;
// Tolerance, in millimetres, between a nail and the singular point it sits on (a few pixels).
const double kCornerTol = 1.0;
// Half a pixel of the Solid raster, in millimetres (the kind rule of research R5).
const double kHalfPixelMm = kFrameMm / kSolidSide / 2.0;

// A shape: true for the points (frame millimetres, y up) that belong to it.
typedef std::function<bool(double, double)> Shape;

Shape box(double x0, double y0, double x1, double y1) {
    return [=](double x, double y) { return x >= x0 && x <= x1 && y >= y0 && y <= y1; };
}

Shape disc(double cx, double cy, double r) {
    return [=](double x, double y) { return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r; };
}

Shape polygon_shape(const std::vector<Point> &vertices) {
    return [vertices](double x, double y) { return placement::point_in_polygon(x, y, vertices); };
}

Shape union_of(const Shape &a, const Shape &b) {
    return [a, b](double x, double y) { return a(x, y) || b(x, y); };
}

// A closed square of half side h, counter-clockwise from the bottom-left corner, in millimetres.
std::vector<Point> square_points(double h) {
    std::vector<Point> p;
    p.push_back(Point{-h, -h});
    p.push_back(Point{h, -h});
    p.push_back(Point{h, h});
    p.push_back(Point{-h, h});
    return p;
}

// A ten-vertex five-point star: tips at radius 9 mm, inner corners at 3.44 mm, one tip straight up.
Shape star() {
    std::vector<Point> p;
    for (int k = 0; k < 10; ++k) {
        const double radius = (k % 2 == 0) ? 9.0 : 3.44;
        const double angle = (90.0 + 36.0 * k) * kPi / 180.0;
        const Point v = {radius * std::cos(angle), radius * std::sin(angle)};
        p.push_back(v);
    }
    return polygon_shape(p);
}

// The outline of the star tips (the five outer vertices).
std::vector<Point> star_tips() {
    std::vector<Point> tips;
    for (int k = 0; k < 10; k += 2) {
        const double angle = (90.0 + 36.0 * k) * kPi / 180.0;
        const Point v = {9.0 * std::cos(angle), 9.0 * std::sin(angle)};
        tips.push_back(v);
    }
    return tips;
}

// A T: a bar 16 mm wide on top of a stem. Its eight outline corners: six convex, two concave (the junction).
Shape t_shape() { return union_of(box(-8, 4, 8, 8), box(-2, -8, 2, 4)); }

std::vector<Point> t_corners() {
    std::vector<Point> c;
    const Point corners[8] = {{-8, 8}, {8, 8}, {8, 4}, {2, 4}, {2, -8}, {-2, -8}, {-2, 4}, {-8, 4}};
    c.assign(corners, corners + 8);
    return c;
}

// A smooth cloud: a star-shaped outline r = 7 + 1.2 cos 5 t, five bumps and no sharp corner.
Shape cloud() {
    return [](double x, double y) {
        const double r = std::sqrt(x * x + y * y);
        const double t = std::atan2(y, x);
        return r <= 7.0 + 1.2 * std::cos(5.0 * t);
    };
}

// A black cat: a body disc, a head disc and two triangular ears whose tips are sharp.
std::vector<Point> left_ear() {
    std::vector<Point> p;
    const Point v[3] = {{-3.4, 6.3}, {-5.0, 10.0}, {-0.7, 7.5}};
    p.assign(v, v + 3);
    return p;
}

std::vector<Point> right_ear() {
    std::vector<Point> p;
    const Point v[3] = {{3.4, 6.3}, {5.0, 10.0}, {0.7, 7.5}};
    p.assign(v, v + 3);
    return p;
}

Shape cat() {
    const Shape body = union_of(disc(0.0, -2.0, 5.5), disc(0.0, 4.5, 3.2));
    return union_of(body, union_of(polygon_shape(left_ear()), polygon_shape(right_ear())));
}

std::vector<Point> cat_tips() {
    std::vector<Point> tips;
    const Point left = {-5.0, 10.0};
    const Point right = {5.0, 10.0};
    tips.push_back(left);
    tips.push_back(right);
    return tips;
}

// The image of a shape at a raster side: inside_luma where the shape is, outside_luma elsewhere. The pixel
// centres are sampled in frame millimetres (row 0 at the top, y up).
Raster raster_of(const Shape &inside, std::uint32_t side, std::uint8_t inside_luma, std::uint8_t outside_luma) {
    Raster raster = Raster();
    raster.width = side;
    raster.height = side;
    raster.luma.assign(static_cast<std::size_t>(side) * side, outside_luma);
    const double pixel = kFrameMm / side;
    for (std::uint32_t row = 0; row < side; ++row) {
        for (std::uint32_t col = 0; col < side; ++col) {
            const double x = -kFrameMm / 2.0 + (col + 0.5) * pixel;
            const double y = kFrameMm / 2.0 - (row + 0.5) * pixel;
            if (inside(x, y))
                raster.luma[static_cast<std::size_t>(row) * side + col] = inside_luma;
        }
    }
    return raster;
}

// The frame of kFrameMm around the image, with a layout outline of half side layout_mm.
Geometry geometry_of(const Raster &raster, double layout_mm) {
    Geometry g = Geometry();
    g.width_mm = kFrameMm;
    g.height_mm = kFrameMm;
    g.centre_x_mm = 0.0;
    g.centre_y_mm = 0.0;
    g.outline = square_points(layout_mm);
    g.raster = raster;
    return g;
}

// Parameters of the singular-point placement: all three nailing areas (the nailing areas of kEdge),
// the image type given by the caller (image_type of params_json), the Sobel detector, which the
// Solid shapes do not use, and the Otsu threshold of the fill outline (no threshold member).
Params singular_params(std::uint32_t count, placement::ImageType image_type, double min_distance_mm = 1.0) {
    Params p = Params();
    p.frame = 1;
    p.layout = 1;
    p.has_image = true;
    p.image = 1;
    p.placement = placement::kEdge;
    p.image_type = image_type;
    p.targets.outer = true;
    p.targets.exclusions = true;
    p.targets.interior = true;
    p.computed_name = "Computed nails";
    p.detector = placement::kSobel;
    p.low_threshold = 0;
    p.high_threshold = 255;
    p.count = count;
    p.seed = 1u;
    p.min_distance_mm = min_distance_mm;
    p.nail_diameter_mm = 0.5;
    return p;
}

Result run(const Params &params, const Geometry &geometry) {
    const Result result = place(params, geometry, NULL, NULL);
    REQUIRE_FALSE(result.cancelled);
    return result;
}

double to_mm(std::int64_t um) { return static_cast<double>(um) / 1000.0; }

double gap_mm(const PlacedNail &nail, double x, double y) {
    const double dx = to_mm(nail.x_um) - x;
    const double dy = to_mm(nail.y_um) - y;
    return std::sqrt(dx * dx + dy * dy);
}

// True when a nail lies within tol millimetres of (x, y).
bool has_nail_at(const Result &result, double x, double y, double tol) {
    for (std::size_t i = 0; i < result.nails.size(); ++i)
        if (gap_mm(result.nails[i], x, y) <= tol)
            return true;
    return false;
}

// True when every nail lies within tol millimetres of one of the points.
bool every_nail_near_a_point(const Result &result, const std::vector<Point> &points, double tol) {
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        bool near = false;
        for (std::size_t k = 0; k < points.size() && !near; ++k)
            near = gap_mm(result.nails[i], points[k].x, points[k].y) <= tol;
        if (!near)
            return false;
    }
    return true;
}

// True when a circle of the given radius around (x, y) crosses the outline of the shape (some of its samples
// in the shape, some outside): the point lies on the outline within the radius.
bool near_outline(const Shape &inside, double x, double y, double radius) {
    bool in = false;
    bool out = false;
    for (int k = 0; k < 32; ++k) {
        const double a = 2.0 * kPi * k / 32.0;
        if (inside(x + radius * std::cos(a), y + radius * std::sin(a)))
            in = true;
        else
            out = true;
    }
    return in && out;
}

bool every_nail_near_outline(const Result &result, const Shape &inside, double radius) {
    for (std::size_t i = 0; i < result.nails.size(); ++i)
        if (!near_outline(inside, to_mm(result.nails[i].x_um), to_mm(result.nails[i].y_um), radius))
            return false;
    return true;
}

// The largest angle, in radians, between two consecutive nails seen from (cx, cy), the wrap-around included.
// An outline with nails spread over it has a small largest gap.
double largest_angular_gap(const Result &result, double cx, double cy) {
    std::vector<double> angles;
    for (std::size_t i = 0; i < result.nails.size(); ++i)
        angles.push_back(std::atan2(to_mm(result.nails[i].y_um) - cy, to_mm(result.nails[i].x_um) - cx));
    std::sort(angles.begin(), angles.end());
    double best = angles.front() + 2.0 * kPi - angles.back();
    for (std::size_t i = 0; i + 1 < angles.size(); ++i)
        best = std::max(best, angles[i + 1] - angles[i]);
    return best;
}

bool min_distance_holds(const Result &result, double min_mm) {
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        for (std::size_t j = i + 1; j < result.nails.size(); ++j) {
            const double dx = to_mm(result.nails[i].x_um) - to_mm(result.nails[j].x_um);
            const double dy = to_mm(result.nails[i].y_um) - to_mm(result.nails[j].y_um);
            if (dx * dx + dy * dy < min_mm * min_mm)
                return false;
        }
    }
    return true;
}

// Distance in millimetres from (x, y) to the closed polygon's outline.
double distance_to_outline(double x, double y, const std::vector<Point> &polygon) {
    double best = 1.0e30;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % polygon.size()];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len2 = dx * dx + dy * dy;
        double t = len2 > 0.0 ? ((x - a.x) * dx + (y - a.y) * dy) / len2 : 0.0;
        t = std::max(0.0, std::min(1.0, t));
        const double px = a.x + t * dx - x;
        const double py = a.y + t * dy - y;
        best = std::min(best, std::sqrt(px * px + py * py));
    }
    return best;
}

// True when an outline of the list starts or ends at the pixel corner (x, y).
bool chain_ends_at(const std::vector<Outline> &outlines, std::int32_t x, std::int32_t y) {
    for (std::size_t i = 0; i < outlines.size(); ++i) {
        const std::vector<PixelPoint> &points = outlines[i].points;
        if (points.empty())
            continue;
        const PixelPoint &front = points.front();
        const PixelPoint &back = points.back();
        if ((front.x == x && front.y == y) || (back.x == x && back.y == y))
            return true;
    }
    return false;
}

// True when an open chain of the list starts or ends at the pixel corner (x, y).
bool open_chain_ends_at(const std::vector<Outline> &outlines, std::int32_t x, std::int32_t y) {
    for (std::size_t i = 0; i < outlines.size(); ++i) {
        const std::vector<PixelPoint> &points = outlines[i].points;
        if (outlines[i].closed || points.empty())
            continue;
        const PixelPoint &front = points.front();
        const PixelPoint &back = points.back();
        if ((front.x == x && front.y == y) || (back.x == x && back.y == y))
            return true;
    }
    return false;
}

// True when a nail lies exactly on a side of the frame (kFrameMm square, in micrometres).
bool on_frame_border(const PlacedNail &nail) {
    const std::int64_t half_um = static_cast<std::int64_t>(kFrameMm / 2.0 * 1000.0);
    return nail.x_um == -half_um || nail.x_um == half_um || nail.y_um == -half_um ||
           nail.y_um == half_um;
}

SingularPoint candidate(std::int64_t x_um, std::int64_t y_um, std::int64_t strength) {
    SingularPoint p = SingularPoint();
    p.x_um = x_um;
    p.y_um = y_um;
    p.strength = strength;
    p.source = 0;
    return p;
}

// A colour image of grey levels: red, green, blue equal to the level, alpha 255.
std::vector<std::uint8_t> rgba_of_grey(const std::vector<std::uint8_t> &luma) {
    std::vector<std::uint8_t> rgba;
    for (std::size_t i = 0; i < luma.size(); ++i) {
        rgba.push_back(luma[i]);
        rgba.push_back(luma[i]);
        rgba.push_back(luma[i]);
        rgba.push_back(255);
    }
    return rgba;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// Selection (US1, research R4; FR-006, FR-007).

TEST_CASE("singular: the strongest candidates are kept first", "[placement][singular]") {
    const std::vector<SingularPoint> candidates = {candidate(0, 0, 1), candidate(10000, 0, 5),
                                                   candidate(20000, 0, 3)};
    const std::vector<SingularPoint> kept = placement::select_singular(candidates, 1, 3);
    REQUIRE(kept.size() == 3u);
    CHECK(kept[0].strength == 5);
    CHECK(kept[1].strength == 3);
    CHECK(kept[2].strength == 1);
}

TEST_CASE("singular: ties go to the top (larger y) first, then by x", "[placement][singular]") {
    // The layout y grows upwards: the top of the image has the larger y_um.
    const std::vector<SingularPoint> candidates = {candidate(5000, 2000, 7), candidate(0, 2000, 7),
                                                   candidate(9000, 1000, 7), candidate(0, 9000, 7)};
    const std::vector<SingularPoint> kept = placement::select_singular(candidates, 1, 4);
    REQUIRE(kept.size() == 4u);
    CHECK(kept[0].x_um == 0);
    CHECK(kept[0].y_um == 9000);
    CHECK(kept[1].x_um == 0);
    CHECK(kept[1].y_um == 2000);
    CHECK(kept[2].x_um == 5000);
    CHECK(kept[2].y_um == 2000);
    CHECK(kept[3].x_um == 9000);
    CHECK(kept[3].y_um == 1000);
}

TEST_CASE("singular: the minimum distance is squared, at least is kept and less is dropped", "[placement][singular]") {
    // Minimum distance 1000 micrometres. B is 998.4 um from A (dropped); C and D are exactly 1000 um from A
    // (kept, the distance is at least the minimum); E is 1000 um from A and far from C and D (kept).
    const std::vector<SingularPoint> candidates = {
        candidate(0, 0, 10),        // A
        candidate(600, 799, 9),     // B: distance squared 998401 < 1000000, dropped
        candidate(600, 800, 8),     // C: distance squared 1000000, kept
        candidate(-1000, 0, 7),     // D: distance squared 1000000, kept
        candidate(0, -1000, 6)};    // E: distance squared 1000000, kept
    const std::vector<SingularPoint> kept = placement::select_singular(candidates, 1000, 10);
    REQUIRE(kept.size() == 4u);
    CHECK(kept[0].strength == 10);
    CHECK(kept[1].strength == 8);
    CHECK(kept[2].strength == 7);
    CHECK(kept[3].strength == 6);
}

TEST_CASE("singular: the selection stops at the requested count", "[placement][singular]") {
    const std::vector<SingularPoint> candidates = {candidate(0, 0, 10), candidate(5000, 0, 9),
                                                   candidate(10000, 0, 8), candidate(15000, 0, 7),
                                                   candidate(20000, 0, 6)};
    const std::vector<SingularPoint> kept = placement::select_singular(candidates, 1000, 2);
    REQUIRE(kept.size() == 2u);
    CHECK(kept[0].strength == 10);
    CHECK(kept[1].strength == 9);
}

// ---------------------------------------------------------------------------------------------------------
// Solid shapes: the fixtures of the user stories (US1, research R2; SC-001, SC-004).

TEST_CASE("singular: a black square gets one nail on each corner and none on its sides", "[placement][singular]") {
    const Raster raster = raster_of(box(-6, -6, 6, 6), kSolidSide, 0, 255);
    const Result result = run(singular_params(4, placement::kSolidShapes), geometry_of(raster, kLayoutMm));
    REQUIRE(result.nails.size() == 4u);
    const std::vector<Point> corners = square_points(6.0);
    for (std::size_t k = 0; k < corners.size(); ++k) {
        INFO("corner " << k);
        CHECK(has_nail_at(result, corners[k].x, corners[k].y, kCornerTol));
    }
    CHECK(every_nail_near_a_point(result, corners, kCornerTol));
}

TEST_CASE("singular: a five-point star gets one nail on each tip", "[placement][singular]") {
    const Raster raster = raster_of(star(), kSolidSide, 0, 255);
    const Result result = run(singular_params(5, placement::kSolidShapes), geometry_of(raster, kLayoutMm));
    REQUIRE(result.nails.size() == 5u);
    const std::vector<Point> tips = star_tips();
    for (std::size_t k = 0; k < tips.size(); ++k) {
        INFO("tip " << k);
        CHECK(has_nail_at(result, tips[k].x, tips[k].y, kCornerTol));
    }
    CHECK(every_nail_near_a_point(result, tips, kCornerTol));
}

TEST_CASE("singular: a T shape gets one nail on each of its eight corners, the concave two included",
          "[placement][singular]") {
    const Raster raster = raster_of(t_shape(), kSolidSide, 0, 255);
    const Result result = run(singular_params(8, placement::kSolidShapes), geometry_of(raster, kLayoutMm));
    REQUIRE(result.nails.size() == 8u);
    const std::vector<Point> corners = t_corners();
    for (std::size_t k = 0; k < corners.size(); ++k) {
        INFO("corner " << k);
        CHECK(has_nail_at(result, corners[k].x, corners[k].y, kCornerTol));
    }
    CHECK(every_nail_near_a_point(result, corners, kCornerTol));
}

TEST_CASE("singular: a black cloud with 40 nails is spread along the whole outline (SC-001)",
          "[placement][singular]") {
    const Shape shape = cloud();
    const Raster raster = raster_of(shape, kSolidSide, 0, 255);
    const Result result = run(singular_params(40, placement::kSolidShapes, 1.0), geometry_of(raster, kLayoutMm));
    REQUIRE(result.nails.size() == 40u);
    CHECK(every_nail_near_outline(result, shape, 0.75));
    CHECK(min_distance_holds(result, 1.0));
    // No stretch of outline longer than one fifth of the perimeter is left without a nail: seen from the
    // centre of the cloud, the largest gap between consecutive nails is at most one fifth of the turn.
    CHECK(largest_angular_gap(result, 0.0, 0.0) <= 2.0 * kPi / 5.0);
}

TEST_CASE("singular: a black cat gets a nail on each ear tip", "[placement][singular]") {
    const Shape shape = cat();
    const Raster raster = raster_of(shape, kSolidSide, 0, 255);
    const Result result = run(singular_params(4, placement::kSolidShapes), geometry_of(raster, kLayoutMm));
    REQUIRE(result.nails.size() == 4u);
    const std::vector<Point> tips = cat_tips();
    for (std::size_t k = 0; k < tips.size(); ++k) {
        INFO("ear tip " << k);
        CHECK(has_nail_at(result, tips[k].x, tips[k].y, kCornerTol));
    }
    CHECK(every_nail_near_outline(result, shape, 0.75));
}

TEST_CASE("singular: a uniform image gives no nail and the reason no_singular", "[placement][singular]") {
    const Raster white = raster_of(box(-100, -100, 100, 100), kSolidSide, 255, 255);
    const Result solid = run(singular_params(10, placement::kSolidShapes), geometry_of(white, kLayoutMm));
    CHECK(solid.nails.empty());
    CHECK(solid.report.placed == 0u);
    CHECK(solid.report.reason == placement::kNoSingular);

    // A grey Photograph with no shape outline gets none either.
    const Raster grey = raster_of(box(-100, -100, 100, 100), kPhotoSide, 128, 128);
    const Result photo = run(singular_params(10, placement::kPhotograph), geometry_of(grey, kLayoutMm));
    CHECK(photo.nails.empty());
    CHECK(photo.report.placed == 0u);
    CHECK(photo.report.reason == placement::kNoSingular);
}

// ---------------------------------------------------------------------------------------------------------
// Otsu threshold and black-and-white conversion (US1 T013, US2 T013a; research R10).

TEST_CASE("singular: the Otsu default of a known histogram lies between the two groups", "[placement][singular]") {
    // 10 black, 10 at 100 and 10 white: the best split is {0, 100} against {255}, so the threshold is 101 to 255.
    std::vector<std::uint8_t> three;
    for (int i = 0; i < 10; ++i)
        three.push_back(0);
    for (int i = 0; i < 10; ++i)
        three.push_back(100);
    for (int i = 0; i < 10; ++i)
        three.push_back(255);
    std::vector<std::uint8_t> rgba = rgba_of_grey(three);
    const std::uint32_t t3 = loomora_placement_default_threshold(rgba.data(), 30, 1);
    CHECK(t3 >= 101u);
    CHECK(t3 <= 255u);

    // 50 and 200 only: any threshold from 51 to 200 separates the two groups.
    std::vector<std::uint8_t> two;
    for (int i = 0; i < 10; ++i)
        two.push_back(50);
    for (int i = 0; i < 10; ++i)
        two.push_back(200);
    std::vector<std::uint8_t> rgba2 = rgba_of_grey(two);
    const std::uint32_t t2 = loomora_placement_default_threshold(rgba2.data(), 20, 1);
    CHECK(t2 >= 51u);
    CHECK(t2 <= 200u);
    CHECK(placement::otsu_threshold(two) == t2);
}

TEST_CASE("singular: the black-and-white conversion splits at the threshold, and the Otsu default separates",
          "[placement][singular]") {
    const std::vector<std::uint8_t> luma = {0, 127, 128, 255};
    const std::vector<std::uint8_t> split = placement::binarize(luma, 128);
    REQUIRE(split.size() == 4u);
    CHECK(split[0] == 0);
    CHECK(split[1] == 0);
    CHECK(split[2] == 255);
    CHECK(split[3] == 255);

    std::vector<std::uint8_t> two_level;
    for (int i = 0; i < 10; ++i)
        two_level.push_back(0);
    for (int i = 0; i < 10; ++i)
        two_level.push_back(255);
    const std::uint32_t t = placement::otsu_threshold(two_level);
    CHECK(t >= 1u);
    CHECK(t <= 255u);
    CHECK(placement::binarize(two_level, t) == two_level);
}

// ---------------------------------------------------------------------------------------------------------
// Photographs (US2; research R3, R10; SC-003).

TEST_CASE("singular: a bright rectangle on a dark background gets nails on its corners only", "[placement][singular]") {
    const Raster raster = raster_of(box(-6, -6, 6, 6), kPhotoSide, 200, 40);
    const Result result = run(singular_params(4, placement::kPhotograph), geometry_of(raster, kLayoutMm));
    REQUIRE(result.nails.size() == 4u);
    const std::vector<Point> corners = square_points(6.0);
    for (std::size_t k = 0; k < corners.size(); ++k) {
        INFO("corner " << k);
        CHECK(has_nail_at(result, corners[k].x, corners[k].y, 0.5));
    }
    // SC-003: every nail on a singular point is within 2 % of the larger side of the layout from a corner.
    const double limit = 0.02 * kFrameMm;
    CHECK(every_nail_near_a_point(result, corners, limit));
    // The flat dark background receives no nail: every nail is on the outline of the rectangle.
    CHECK(every_nail_near_outline(result, box(-6, -6, 6, 6), 0.5));
}

TEST_CASE("singular: a detailed area receives more nails than a flat area", "[placement][singular]") {
    // The left half is flat grey; the right half is a checkerboard of 1 mm cells, grey 60 and 200.
    const Shape checker = [](double x, double y) {
        const int cx = static_cast<int>(std::floor(x));
        const int cy = static_cast<int>(std::floor(y));
        return ((cx + cy) & 1) == 0;
    };
    Raster detailed = Raster();
    detailed.width = kPhotoSide;
    detailed.height = kPhotoSide;
    detailed.luma.assign(static_cast<std::size_t>(kPhotoSide) * kPhotoSide, 100);
    const double pixel = kFrameMm / kPhotoSide;
    for (std::uint32_t row = 0; row < kPhotoSide; ++row) {
        for (std::uint32_t col = 0; col < kPhotoSide; ++col) {
            const double x = -kFrameMm / 2.0 + (col + 0.5) * pixel;
            const double y = kFrameMm / 2.0 - (row + 0.5) * pixel;
            if (x >= 0.0)
                detailed.luma[static_cast<std::size_t>(row) * kPhotoSide + col] = checker(x, y) ? 200 : 60;
        }
    }
    const Result result = run(singular_params(20, placement::kPhotograph), geometry_of(detailed, kLayoutMm));
    std::size_t left = 0;
    std::size_t right = 0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        if (result.nails[i].x_um < 0)
            ++left;
        else
            ++right;
    }
    INFO("left " << left << ", right " << right);
    CHECK(right >= 10u);
    CHECK(left < right);
}

TEST_CASE("singular: a disc has no corner, and its nails are spread along the disc outline (FR-007a)",
          "[placement][singular]") {
    const Shape shape = disc(0.0, 0.0, 8.0);
    const Raster raster = raster_of(shape, kPhotoSide, 200, 40);
    const Result result = run(singular_params(40, placement::kPhotograph, 1.0), geometry_of(raster, kLayoutMm));
    REQUIRE(result.nails.size() == 40u);
    CHECK(every_nail_near_outline(result, shape, 0.5));
    CHECK(min_distance_holds(result, 1.0));
    CHECK(largest_angular_gap(result, 0.0, 0.0) <= 2.0 * kPi / 5.0);
}

TEST_CASE("singular: the luminance of a colour image and of its grey twin give the same nails",
          "[placement][singular]") {
    const Shape shape = box(-6, -6, 6, 6);
    const Raster grey = raster_of(shape, kPhotoSide, 200, 40);
    // A colour image whose adjusted luminance is the grey level: (G + 10, G, G - 29) has the Rec. 709 luma G.
    std::vector<std::uint8_t> colour(static_cast<std::size_t>(kPhotoSide) * kPhotoSide * 4, 255);
    for (std::size_t i = 0; i < grey.luma.size(); ++i) {
        const int g = grey.luma[i];
        colour[4 * i + 0] = static_cast<std::uint8_t>(g + 10);
        colour[4 * i + 1] = static_cast<std::uint8_t>(g);
        colour[4 * i + 2] = static_cast<std::uint8_t>(g - 29);
    }
    std::vector<std::uint8_t> adjusted(colour.size(), 0);
    const std::int64_t written = loomora_image_adjust(colour.data(), static_cast<int32_t>(kPhotoSide),
                                                 static_cast<int32_t>(kPhotoSide), 0.0, 0.0, 1.0, 0.0, 0,
                                                 LOOMORA_IMAGE_ADJ_GRAYSCALE, adjusted.data(), adjusted.size(),
                                                 nullptr, 0);
    REQUIRE(written == static_cast<std::int64_t>(adjusted.size()));
    Raster from_colour = Raster();
    from_colour.width = kPhotoSide;
    from_colour.height = kPhotoSide;
    for (std::size_t i = 0; i < grey.luma.size(); ++i)
        from_colour.luma.push_back(adjusted[4 * i]);
    REQUIRE(from_colour.luma == grey.luma);

    const Result a = run(singular_params(4, placement::kPhotograph), geometry_of(grey, kLayoutMm));
    const Result b = run(singular_params(4, placement::kPhotograph), geometry_of(from_colour, kLayoutMm));
    REQUIRE(a.nails.size() == b.nails.size());
    for (std::size_t i = 0; i < a.nails.size(); ++i) {
        CHECK(a.nails[i].x_um == b.nails[i].x_um);
        CHECK(a.nails[i].y_um == b.nails[i].y_um);
    }
}

// ---------------------------------------------------------------------------------------------------------
// Outline fill (US1 T017a, US2 T017a; FR-007a, FR-009; research R9, R10).

TEST_CASE("singular: the nails beyond the singular points are spread along the whole outline of the cloud",
          "[placement][singular]") {
    // The cloud has no sharp corner: all 40 nails come from the outline fill, spread by equal arc length.
    const Shape shape = cloud();
    const Raster raster = raster_of(shape, kSolidSide, 0, 255);
    const Result result = run(singular_params(40, placement::kSolidShapes, 1.0), geometry_of(raster, kLayoutMm));
    REQUIRE(result.nails.size() == 40u);
    CHECK(result.report.placed == 40u);
    CHECK(result.report.placed_singular + result.report.placed_outline == result.report.placed);
    CHECK(largest_angular_gap(result, 0.0, 0.0) <= 2.0 * kPi / 5.0);
    CHECK(min_distance_holds(result, 1.0));
}

TEST_CASE("singular: a Photograph fill follows the cloud outline at the threshold 128", "[placement][singular]") {
    // A grey cloud (200) on a dark background (40). The black-and-white threshold 128 gives the cloud outline.
    const Shape shape = cloud();
    const Raster raster = raster_of(shape, kPhotoSide, 200, 40);
    Params params = singular_params(40, placement::kPhotograph, 1.0);
    params.has_black_white_threshold = true;
    params.black_white_threshold = 128;
    const Result result = run(params, geometry_of(raster, kLayoutMm));
    REQUIRE(result.nails.size() == 40u);
    CHECK(every_nail_near_outline(result, shape, 0.75));
    CHECK(largest_angular_gap(result, 0.0, 0.0) <= 2.0 * kPi / 5.0);
    CHECK(min_distance_holds(result, 1.0));
}

// ---------------------------------------------------------------------------------------------------------
// Layout filter and nail kinds (US3; research R5; FR-004, FR-005).

TEST_CASE("singular: a nail is a boundary, an exclusion boundary or interior by its distance, and none lies inside an "
          "exclusion",
          "[placement][singular]") {
    const std::vector<Point> outer = square_points(kLayoutMm);
    const std::vector<Point> hole = square_points(4.0);
    // A black square in the exclusion (its points are dropped), and two black squares in the layout.
    const Shape scene = union_of(box(-3, -3, 3, 3), union_of(box(7, 7, 10, 10), box(-10, -10, -8, -8)));
    Geometry geometry = geometry_of(raster_of(scene, kSolidSide, 0, 255), kLayoutMm);
    geometry.exclusions.push_back(hole);
    const Result result = run(singular_params(12, placement::kSolidShapes), geometry);
    REQUIRE_FALSE(result.nails.empty());
    const double eps = 0.001;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PlacedNail &nail = result.nails[i];
        const double x = to_mm(nail.x_um);
        const double y = to_mm(nail.y_um);
        const double to_outer = distance_to_outline(x, y, outer);
        const double to_hole = distance_to_outline(x, y, hole);
        INFO("nail " << i << " at " << x << ", " << y);
        // Never inside the exclusion zone (a point on its contour is allowed).
        REQUIRE((!placement::point_in_polygon(x, y, hole) || to_hole <= kHalfPixelMm + eps));
        if (nail.kind == placement::kKindBoundary) {
            REQUIRE(to_outer <= kHalfPixelMm + eps);
        } else if (nail.kind == placement::kKindExclusionBoundary) {
            REQUIRE(to_hole <= kHalfPixelMm + eps);
        } else {
            REQUIRE(nail.kind == placement::kKindInterior);
            REQUIRE(to_outer > kHalfPixelMm - eps);
            REQUIRE(to_hole > kHalfPixelMm - eps);
        }
    }
    // The two squares in the layout are used: each of their corners has a nail.
    CHECK(has_nail_at(result, 7.0, 7.0, kCornerTol));
    CHECK(has_nail_at(result, -8.0, -8.0, kCornerTol));
}

TEST_CASE("singular: a shape crossing the layout contour gives nails only in the part inside", "[placement][singular]") {
    // The layout is a square of half side 6 mm; the black square crosses its right side (x = 6).
    const Shape shape = box(2, -2, 10, 2);
    const Raster raster = raster_of(shape, kSolidSide, 0, 255);
    Geometry geometry = geometry_of(raster, 6.0);
    const Result result = run(singular_params(6, placement::kSolidShapes), geometry);
    REQUIRE_FALSE(result.nails.empty());
    for (std::size_t i = 0; i < result.nails.size(); ++i)
        CHECK(to_mm(result.nails[i].x_um) <= 6.0 + 0.01);
    CHECK(has_nail_at(result, 2.0, 2.0, kCornerTol));
    CHECK(has_nail_at(result, 2.0, -2.0, kCornerTol));
}

TEST_CASE("singular: no nail lies inside an exclusion zone that holds singular points (US3.1)",
          "[placement][singular]") {
    const std::vector<Point> hole = square_points(4.0);
    // A small black square entirely inside the exclusion, and a second one in the layout.
    const Shape scene = union_of(box(-3, -3, 3, 3), box(7, 7, 10, 10));
    Geometry geometry = geometry_of(raster_of(scene, kSolidSide, 0, 255), kLayoutMm);
    geometry.exclusions.push_back(hole);
    const Result result = run(singular_params(8, placement::kSolidShapes), geometry);
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const double x = to_mm(result.nails[i].x_um);
        const double y = to_mm(result.nails[i].y_um);
        INFO("nail " << i);
        REQUIRE((!placement::point_in_polygon(x, y, hole) || distance_to_outline(x, y, hole) <= kHalfPixelMm + 0.001));
    }
    CHECK(has_nail_at(result, 7.0, 7.0, kCornerTol));
}

TEST_CASE("singular: singular points outside the layout are not moved and give "
          "outside_nailing_area (US3.2)",
          "[placement][singular]") {
    // The layout is a square of half side 6 mm: the black square of 8 to 10 mm lies outside it entirely.
    const Raster outside = raster_of(box(8, 8, 10, 10), kSolidSide, 0, 255);
    const Result none = run(singular_params(4, placement::kSolidShapes), geometry_of(outside, 6.0));
    CHECK(none.nails.empty());
    CHECK(none.report.placed == 0u);
    CHECK(none.report.reason == placement::kOutsideNailingArea);

    // A square whose corner (2, 2) lies inside the layout: that corner keeps its place, nothing is moved onto
    // the contour, and every nail is inside the layout.
    const Raster partly = raster_of(box(2, 2, 10, 10), kSolidSide, 0, 255);
    const Result some = run(singular_params(4, placement::kSolidShapes), geometry_of(partly, 6.0));
    REQUIRE_FALSE(some.nails.empty());
    CHECK(has_nail_at(some, 2.0, 2.0, kCornerTol));
    for (std::size_t i = 0; i < some.nails.size(); ++i) {
        CHECK(std::abs(to_mm(some.nails[i].x_um)) <= 6.0 + 0.01);
        CHECK(std::abs(to_mm(some.nails[i].y_um)) <= 6.0 + 0.01);
    }
}

TEST_CASE("singular: a nail on an exclusion contour is kept with the kind exclusion_boundary (US3.3)",
          "[placement][singular]") {
    // A black bar whose left side lies on the right side of the exclusion square (x = 4, y from -1 to 1).
    const std::vector<Point> hole = square_points(4.0);
    const Shape scene = box(4, -1, 8, 1);
    Geometry geometry = geometry_of(raster_of(scene, kSolidSide, 0, 255), kLayoutMm);
    geometry.exclusions.push_back(hole);
    const Result result = run(singular_params(4, placement::kSolidShapes), geometry);
    std::size_t on_hole = 0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PlacedNail &nail = result.nails[i];
        if (distance_to_outline(to_mm(nail.x_um), to_mm(nail.y_um), hole) <= kHalfPixelMm + 0.001) {
            CHECK(nail.kind == placement::kKindExclusionBoundary);
            ++on_hole;
        }
    }
    CHECK(on_hole >= 1u);
}

TEST_CASE("singular: two runs with the same inputs give identical nails (SC-005)", "[placement][singular]") {
    const Raster cloud_raster = raster_of(cloud(), kSolidSide, 0, 255);
    const Result a = run(singular_params(40, placement::kSolidShapes, 1.0), geometry_of(cloud_raster, kLayoutMm));
    const Result b = run(singular_params(40, placement::kSolidShapes, 1.0), geometry_of(cloud_raster, kLayoutMm));
    REQUIRE(a.nails.size() == b.nails.size());
    for (std::size_t i = 0; i < a.nails.size(); ++i) {
        CHECK(a.nails[i].kind == b.nails[i].kind);
        CHECK(a.nails[i].x_um == b.nails[i].x_um);
        CHECK(a.nails[i].y_um == b.nails[i].y_um);
    }
    CHECK(a.report.placed == b.report.placed);

    const Raster photo = raster_of(box(-6, -6, 6, 6), kPhotoSide, 200, 40);
    const Result p = run(singular_params(12, placement::kPhotograph), geometry_of(photo, kLayoutMm));
    const Result q = run(singular_params(12, placement::kPhotograph), geometry_of(photo, kLayoutMm));
    REQUIRE(p.nails.size() == q.nails.size());
    for (std::size_t i = 0; i < p.nails.size(); ++i) {
        CHECK(p.nails[i].x_um == q.nails[i].x_um);
        CHECK(p.nails[i].y_um == q.nails[i].y_um);
    }
}

TEST_CASE("singular: a disc cut by the image border is an open arc (FR-002b)",
          "[placement][singular]") {
    // Centred on the top edge, the disc gives an open chain with both ends on the border.
    // The border is not part of the shape: the arc stays open and no nail lies on the top edge of
    // the image.
    const Shape shape = disc(0.0, kFrameMm / 2.0, 8.0);
    const Raster raster = raster_of(shape, kSolidSide, 0, 255);
    const std::vector<Outline> outlines = placement::trace_solid_outlines(raster);
    const std::vector<Outline> fills =
        placement::closed_fill_outlines(outlines, kSolidSide, kSolidSide);
    REQUIRE_FALSE(fills.empty());
    for (std::size_t i = 0; i < fills.size(); ++i) {
        INFO("fill " << i);
        CHECK_FALSE(fills[i].closed);
    }
    const Result result =
        run(singular_params(40, placement::kSolidShapes, 0.5), geometry_of(raster, kWideLayoutMm));
    REQUIRE(result.nails.size() == 40u);
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        INFO("nail " << i);
        CHECK_FALSE(on_frame_border(result.nails[i]));
    }
    CHECK(every_nail_near_outline(result, shape, 0.5));
}

TEST_CASE("singular: two lobes cut by the top edge are not closed along the light gap between them "
          "(FR-002b)",
          "[placement][singular]") {
    // A heart-like shape: two discs cut by the top edge, and a block below them. The background
    // between the lobes reaches the top edge in the pixel columns 45 to 50 (the lobes end at the
    // corners 45 and 51). The lobe chains stay open, so no node of the fill lies on the top edge
    // between the lobes.
    const Shape heart =
        union_of(disc(-4.0, 10.0, 3.8), union_of(disc(4.0, 10.0, 3.8), box(-8, -6, 8, 10)));
    const Raster raster = raster_of(heart, kSolidSide, 0, 255);
    const std::vector<Outline> outlines = placement::trace_solid_outlines(raster);
    // The lobes stay outlined: their chains start at the sides of the gap on the top edge.
    CHECK(chain_ends_at(outlines, 45, 0));
    CHECK(chain_ends_at(outlines, 51, 0));
    const std::vector<Outline> fills =
        placement::closed_fill_outlines(outlines, kSolidSide, kSolidSide);
    // Both lobe chains are open arcs. The heart has no hole, so no fill outline is closed.
    CHECK(open_chain_ends_at(fills, 45, 0));
    CHECK(open_chain_ends_at(fills, 51, 0));
    for (std::size_t i = 0; i < fills.size(); ++i) {
        INFO("fill " << i);
        CHECK_FALSE(fills[i].closed);
    }
    bool on_gap = false;
    for (std::size_t i = 0; i < fills.size(); ++i) {
        for (std::size_t k = 0; k < fills[i].points.size(); ++k) {
            const PixelPoint &p = fills[i].points[k];
            on_gap = on_gap || (p.y == 0 && p.x > 45 && p.x < 51);
        }
    }
    CHECK_FALSE(on_gap);
}

TEST_CASE("singular: a solid shape touching the left and right borders keeps its contour nails",
          "[placement][singular]") {
    // Two discs of 8 mm radius, 6 mm either side of the centre: both reach the left and right
    // borders, so the outline is made of open chains, each from the left border to the right one.
    const Shape shape = union_of(disc(-6.0, 0.0, 8.0), disc(6.0, 0.0, 8.0));
    const Raster raster = raster_of(shape, kSolidSide, 0, 255);
    const Result result =
        run(singular_params(40, placement::kSolidShapes, 1.0), geometry_of(raster, kWideLayoutMm));
    CHECK(result.nails.size() >= 30u);
    std::size_t left = 0;
    std::size_t right = 0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        INFO("nail " << i);
        CHECK_FALSE(on_frame_border(result.nails[i]));
        if (result.nails[i].x_um < 0)
            ++left;
        else if (result.nails[i].x_um > 0)
            ++right;
    }
    CHECK(left > 0u);
    CHECK(right > 0u);
    CHECK(every_nail_near_outline(result, shape, 0.75));
}

TEST_CASE("singular: the threshold of a Solid shape is ignored (FR-011)", "[placement][singular]") {
    const Raster raster = raster_of(star(), kSolidSide, 0, 255);
    Params with_threshold = singular_params(5, placement::kSolidShapes);
    with_threshold.has_black_white_threshold = true;
    with_threshold.black_white_threshold = 0;
    Params other_threshold = singular_params(5, placement::kSolidShapes);
    other_threshold.has_black_white_threshold = true;
    other_threshold.black_white_threshold = 255;
    const Result a = run(with_threshold, geometry_of(raster, kLayoutMm));
    const Result b = run(other_threshold, geometry_of(raster, kLayoutMm));
    REQUIRE(a.nails.size() == b.nails.size());
    for (std::size_t i = 0; i < a.nails.size(); ++i) {
        CHECK(a.nails[i].x_um == b.nails[i].x_um);
        CHECK(a.nails[i].y_um == b.nails[i].y_um);
    }
}

TEST_CASE("singular: a node on a slanted outline is an outline node with no half-pixel tolerance",
          "[placement][singular]") {
    // The side from (0, 0) to (10, 7) mm is slanted. The point (3.333, 2.333) mm lies 0.08
    // micrometre inside it and (3.333, 2.334) mm lies 0.74 micrometre outside it: the rounding of a
    // mesh node to whole micrometres. The tolerance of a support without a pixel is zero, and the
    // kind is still the outline kind.
    Geometry geometry = Geometry();
    geometry.outline.push_back(Point{0.0, 0.0});
    geometry.outline.push_back(Point{10.0, 0.0});
    geometry.outline.push_back(Point{10.0, 7.0});
    CHECK(placement::layout_kind(geometry, 0.0, 3333, 2333) == placement::kKindBoundary);
    CHECK(placement::layout_kind(geometry, 0.0, 3333, 2334) == placement::kKindBoundary);
    // A point well inside the triangle keeps the interior kind.
    CHECK(placement::layout_kind(geometry, 0.0, 5000, 2000) == placement::kKindInterior);
}

// ----------------------------------------------------------------------------------------------
// Support edge: no singular point or fill nail lies within the minimum distance of the edge.

TEST_CASE("singular: a singular point on the support edge is refused, the rest keep the distance",
          "[placement][singular][edge]") {
    // A black block in a corner of the frame, from (-12, -12) to (0, 0) mm: its corners (-12, -12),
    // (0, -12) and
    // (-12, 0) lie on the support edge and are refused. The corner (0, 0) is 12 mm from the edge
    // and is kept.
    const Raster raster = raster_of(box(-12.0, -12.0, 0.0, 0.0), kSolidSide, 0, 255);
    const Geometry geometry = geometry_of(raster, kLayoutMm);
    const Result result = run(singular_params(6, placement::kSolidShapes), geometry);
    REQUIRE_FALSE(result.nails.empty());
    CHECK_FALSE(has_nail_at(result, -12.0, -12.0, kCornerTol));
    CHECK(has_nail_at(result, 0.0, 0.0, kCornerTol));
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        INFO("nail " << i << " at " << to_mm(result.nails[i].x_um) << ", "
                     << to_mm(result.nails[i].y_um));
        const double edge_mm = distance_to_outline(to_mm(result.nails[i].x_um),
                                                   to_mm(result.nails[i].y_um), geometry.outline);
        CHECK(edge_mm >= 1.0 - 0.001);
    }
}

TEST_CASE("singular: points all within the minimum distance of the edge give reason min_distance",
          "[placement][singular][edge]") {
    // A black square of 0.5 mm in a corner of the frame: each of its points lies within 1 mm of the
    // support edge.
    const Raster raster = raster_of(box(-12.0, -12.0, -11.5, -11.5), kSolidSide, 0, 255);
    const Result result =
        run(singular_params(4, placement::kSolidShapes), geometry_of(raster, kLayoutMm));
    CHECK(result.nails.empty());
    CHECK(result.report.placed == 0u);
    CHECK(result.report.reason == placement::kMinDistance);
}
