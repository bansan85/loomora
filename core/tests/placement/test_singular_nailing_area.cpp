// Nails along the singular points of a solid picture ("Along the singular points of the image",
// edge with picture_type solid_shapes) inside a shape nailing area. The nailing area comes from
// params_json as the UI sends it: the shape outline is written in its own convention, y downwards
// (shape.hpp), and the placement frame has y up (geometry.hpp). The picture and the nailing area
// are the same heart, so the nails must lie on the heart's outline, all around it, and nowhere on
// its mirror image.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/params.hpp"
#include "placement/placement.hpp"
#include "placement/raster.hpp"

namespace placement = loomora::placement;
using placement::Geometry;
using placement::Params;
using placement::PlacedNail;
using placement::Point;
using placement::Raster;
using placement::Result;

namespace {

const double kPi = 3.14159265358979323846;
const double kFrameMm = 24.0; // the support: a square of 24 mm centred on the origin
const std::uint32_t kSide = 96; // 0.25 mm per pixel

// The heart of shape.cpp (x = 16 sin^3 t, y = 13 cos t - 5 cos 2t - 2 cos 3t - cos 4t), its bounding box stretched to
// width by height and centred on the origin, with y UP: the cleft is at the top and the tip at the bottom.
std::vector<Point> heart_yup(double width, double height) {
    const int samples = 720;
    std::vector<Point> raw;
    for (int i = 0; i < samples; ++i) {
        const double t = 2 * kPi * i / samples;
        const double st = std::sin(t);
        const Point p = {16 * st * st * st,
                         13 * std::cos(t) - 5 * std::cos(2 * t) - 2 * std::cos(3 * t) - std::cos(4 * t)};
        raw.push_back(p);
    }
    double minx = raw[0].x, maxx = raw[0].x, miny = raw[0].y, maxy = raw[0].y;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        minx = std::min(minx, raw[i].x);
        maxx = std::max(maxx, raw[i].x);
        miny = std::min(miny, raw[i].y);
        maxy = std::max(maxy, raw[i].y);
    }
    std::vector<Point> out;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const Point p = {(raw[i].x - (minx + maxx) / 2) / (maxx - minx) * width,
                         (raw[i].y - (miny + maxy) / 2) / (maxy - miny) * height};
        out.push_back(p);
    }
    return out;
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
        t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
        const double px = a.x + t * dx - x;
        const double py = a.y + t * dy - y;
        const double d = std::sqrt(px * px + py * py);
        if (d < best)
            best = d;
    }
    return best;
}

// The solid picture of the outline: black inside, white outside, row 0 at the top of the frame.
Raster raster_of(const std::vector<Point> &outline) {
    Raster raster = Raster();
    raster.width = kSide;
    raster.height = kSide;
    raster.luma.assign(static_cast<std::size_t>(kSide) * kSide, 255);
    const double pixel = kFrameMm / kSide;
    for (std::uint32_t row = 0; row < kSide; ++row) {
        for (std::uint32_t col = 0; col < kSide; ++col) {
            const double x = -kFrameMm / 2.0 + (col + 0.5) * pixel;
            const double y = kFrameMm / 2.0 - (row + 0.5) * pixel;
            if (placement::point_in_polygon(x, y, outline))
                raster.luma[static_cast<std::size_t>(row) * kSide + col] = 0;
        }
    }
    return raster;
}

Geometry geometry_of(const Raster &raster) {
    Geometry g = Geometry();
    g.width_mm = kFrameMm;
    g.height_mm = kFrameMm;
    g.centre_x_mm = 0.0;
    g.centre_y_mm = 0.0;
    const double h = kFrameMm / 2.0;
    g.outline.push_back(Point{-h, -h});
    g.outline.push_back(Point{h, -h});
    g.outline.push_back(Point{h, h});
    g.outline.push_back(Point{-h, h});
    g.raster = raster;
    return g;
}

// The params of the singular-point placement with a heart nailing area of 16 by 14 mm, as the UI
// sends them.
std::string params_json(std::uint32_t count) {
    const std::string n = std::to_string(count);
    return "{\"frame\":1,\"layout\":1,\"placement\":\"edge\",\"computed_name\":\"Computed nails\",\"count\":" + n +
           ",\"seed\":\"0123456789abcdef\",\"min_distance_mm\":0.5,\"nail_diameter_mm\":0.5,\"image\":1,"
           "\"picture_type\":\"solid_shapes\",\"edge\":{\"detector\":\"sobel\",\"low_threshold\":0,"
           "\"high_threshold\":255},\"shape\":{\"shape\":\"heart\",\"width_mm\":16,\"height_mm\":14}}";
}

Params params_of(std::uint32_t count) {
    const std::string text = params_json(count);
    return placement::parse_params(text.c_str(), text.size());
}

// The same parameters with the nailing area given by `shape` (the JSON of a shape, as the layout's
// "shape" member).
Params params_with_nailing_area(std::uint32_t count, const std::string &shape) {
    std::string text = params_json(count);
    const std::string heart = "\"shape\":{\"shape\":\"heart\",\"width_mm\":16,\"height_mm\":14}";
    text.replace(text.find(heart), heart.size(), "\"shape\":" + shape);
    return placement::parse_params(text.c_str(), text.size());
}

double to_mm(std::int64_t um) { return static_cast<double>(um) / 1000.0; }

} // namespace

TEST_CASE("singular nailing area: the heart nailing area has the orientation of the picture (y up)",
          "[placement][singular][nailing-area]") {
    const std::vector<Point> picture = heart_yup(16, 14);
    const Params params = params_of(50);
    REQUIRE(params.nailing_area.size() >= 3);

    // Every vertex of the nailing area lies on the outline of the heart picture (the nailing area
    // is the same heart, 192 samples).
    double worst = 0.0;
    for (std::size_t i = 0; i < params.nailing_area.size(); ++i) {
        const double d = distance_to_outline(params.nailing_area[i].first,
                                             params.nailing_area[i].second, picture);
        if (d > worst)
            worst = d;
    }
    INFO("largest distance from a nailing area vertex to the heart picture: " << worst << " mm");
    CHECK(worst <= 0.15);
}

TEST_CASE("singular nailing area: the nails follow the heart picture all around its outline",
          "[placement][singular][nailing-area]") {
    const std::vector<Point> picture = heart_yup(16, 14);
    const Params params = params_of(50);
    const Geometry geometry = geometry_of(raster_of(picture));
    const Result result = placement::place(params, geometry, NULL, NULL);
    REQUIRE_FALSE(result.cancelled);
    // Most of the requested nails are placed: a nail on the pixel outline that lies less than half
    // a pixel outside the nailing area is refused (layout_kind keeps a 1 micrometre tolerance on
    // the outline), so one or two may be missing.
    REQUIRE(result.nails.size() >= 45);

    // Each nail lies on the outline of the picture (within the pixel grid, a quarter of a pixel and more).
    double worst_nail = 0.0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PlacedNail &nail = result.nails[i];
        const double d = distance_to_outline(to_mm(nail.x_um), to_mm(nail.y_um), picture);
        if (d > worst_nail)
            worst_nail = d;
    }
    INFO("largest distance from a nail to the heart outline: " << worst_nail << " mm, "
                                                              << result.nails.size() << " nails");
    CHECK(worst_nail <= 0.5);

    // Every part of the outline has a nail near it: the outline sampled about every 0.5 mm is within 1.5 mm of one.
    double worst_gap = 0.0;
    for (std::size_t i = 0; i < picture.size(); i += 8) {
        double nearest = 1.0e30;
        for (std::size_t k = 0; k < result.nails.size(); ++k) {
            const double dx = to_mm(result.nails[k].x_um) - picture[i].x;
            const double dy = to_mm(result.nails[k].y_um) - picture[i].y;
            const double d = std::sqrt(dx * dx + dy * dy);
            if (d < nearest)
                nearest = d;
        }
        if (nearest > worst_gap)
            worst_gap = nearest;
    }
    INFO("largest distance from the outline to its nearest nail: " << worst_gap << " mm");
    CHECK(worst_gap <= 1.5);
}

TEST_CASE("singular nailing area: a circle nailing area that cuts the picture keeps the nails "
          "inside it and along the outline inside it",
          "[placement][singular][nailing-area]") {
    // A heart of 16 by 14 mm and a circle of 12 mm across: the lobes and the tip lie outside the circle.
    const std::vector<Point> picture = heart_yup(16, 14);
    const Params circle =
        params_with_nailing_area(40, "{\"shape\":\"circle\",\"width_mm\":12,\"height_mm\":12}");
    REQUIRE(circle.nailing_area.size() >= 3);
    const Geometry geometry = geometry_of(raster_of(picture));
    const Result result = placement::place(circle, geometry, NULL, NULL);
    REQUIRE_FALSE(result.cancelled);
    REQUIRE(result.nails.size() >= 30);

    // Every nail lies inside the circle (6 mm radius, a hundredth of a millimetre of tolerance).
    double worst_radius = 0.0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const double r = std::sqrt(to_mm(result.nails[i].x_um) * to_mm(result.nails[i].x_um) +
                                   to_mm(result.nails[i].y_um) * to_mm(result.nails[i].y_um));
        if (r > worst_radius)
            worst_radius = r;
    }
    INFO("largest distance of a nail from the centre: " << worst_radius << " mm");
    CHECK(worst_radius <= 6.01);

    // The outline of the heart inside the circle, sampled, has a nail near it: the nails are spread along it.
    double worst_gap = 0.0;
    std::size_t sampled = 0;
    for (std::size_t i = 0; i < picture.size(); i += 4) {
        if (std::sqrt(picture[i].x * picture[i].x + picture[i].y * picture[i].y) > 5.9)
            continue;
        ++sampled;
        double nearest = 1.0e30;
        for (std::size_t k = 0; k < result.nails.size(); ++k) {
            const double dx = to_mm(result.nails[k].x_um) - picture[i].x;
            const double dy = to_mm(result.nails[k].y_um) - picture[i].y;
            const double d = std::sqrt(dx * dx + dy * dy);
            if (d < nearest)
                nearest = d;
        }
        if (nearest > worst_gap)
            worst_gap = nearest;
    }
    REQUIRE(sampled > 0);
    INFO("largest distance from the outline inside the circle to its nearest nail: " << worst_gap << " mm");
    CHECK(worst_gap <= 2.0);
}
