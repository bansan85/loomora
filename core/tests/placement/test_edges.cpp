// Edge placement (spec 005, T053; research R6; data-model.md sections 1 and 4). The integer pipeline of
// edges.hpp (Gaussian, Sobel, Canny) against the reference values of core/tests/vectors-005.json (sections
// gaussian, sobel and canny), the outline weight and the quantile positions of outline.hpp against section
// outline_quantile, and the edge placement run through place(): reason no_edge on an image without edges,
// the thresholds unused by Sobel, no outline mass (SC-007), the minimum distance (FR-006) and
// the exclusion zones (SC-002). The refusal of a high threshold below the low one is in test_params.cpp.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "placement/edges.hpp"
#include "placement/geometry.hpp"
#include "placement/outline.hpp"
#include "placement/params.hpp"
#include "placement/placement.hpp"
#include "placement/raster.hpp"

using loomora::placement::Geometry;
using loomora::placement::Gradients;
using loomora::placement::Params;
using loomora::placement::PlacedNail;
using loomora::placement::Point;
using loomora::placement::PointUm;
using loomora::placement::Raster;
using loomora::placement::Result;
using loomora::placement::canny_edges;
using loomora::placement::edge_map;
using loomora::placement::gaussian_blur;
using loomora::placement::gaussian_horizontal_sums;
using loomora::placement::kEdge;
using loomora::placement::kKindBoundary;
using loomora::placement::kKindExclusionBoundary;
using loomora::placement::kKindInterior;
using loomora::placement::kMinDistance;
using loomora::placement::kNoSingular;
using loomora::placement::kNone;
using loomora::placement::kSobel;
using loomora::placement::kSolidShapes;
using loomora::placement::method_of;
using loomora::placement::non_maximum_suppression;
using loomora::placement::place;
using loomora::placement::place_on_quantiles;
using loomora::placement::point_in_polygon;
using loomora::placement::sample_step_um;
using loomora::placement::sample_weights;
using loomora::placement::sobel_detector_edges;
using loomora::placement::sobel_gradients;
using loomora::placement::sobel_strength;

#ifndef VECTORS_005_JSON
#error "VECTORS_005_JSON must name core/tests/vectors-005.json (core/tests/CMakeLists.txt)"
#endif

namespace {

// Kinds as the stored nails carry them (loomora_nail.kind).
const std::uint32_t kBoundary = kKindBoundary;
const std::uint32_t kExclusion = kKindExclusionBoundary;

// The vectors file, parsed. Every value of the edge sections is an integer.
void load_vectors(rapidjson::Document &doc) {
    std::ifstream file(VECTORS_005_JSON, std::ios::binary);
    REQUIRE(file.good());
    std::stringstream text;
    text << file.rdbuf();
    doc.Parse(text.str().c_str());
    REQUIRE_FALSE(doc.HasParseError());
}

// A two-dimensional array of integers, written row by row, as a flat row-major vector.
template <typename T>
std::vector<T> flatten(const rapidjson::Value &rows) {
    REQUIRE(rows.IsArray());
    std::vector<T> flat;
    for (rapidjson::SizeType y = 0; y < rows.Size(); ++y) {
        REQUIRE(rows[y].IsArray());
        for (rapidjson::SizeType x = 0; x < rows[y].Size(); ++x) {
            REQUIRE(rows[y][x].IsInt());
            flat.push_back(static_cast<T>(rows[y][x].GetInt()));
        }
    }
    return flat;
}

// A one-dimensional array of integers.
template <typename T>
std::vector<T> ints(const rapidjson::Value &array) {
    REQUIRE(array.IsArray());
    std::vector<T> values;
    for (rapidjson::SizeType i = 0; i < array.Size(); ++i) {
        REQUIRE(array[i].IsInt());
        values.push_back(static_cast<T>(array[i].GetInt()));
    }
    return values;
}

// The gradients as plain integers, for comparison with the vectors.
std::vector<int> widen(const std::vector<std::int16_t> &values) {
    return std::vector<int>(values.begin(), values.end());
}

// A polygon given in micrometres, as millimetres (frame convention).
std::vector<Point> polygon_of(const rapidjson::Value &vertices) {
    REQUIRE(vertices.IsArray());
    std::vector<Point> polygon;
    for (rapidjson::SizeType i = 0; i < vertices.Size(); ++i) {
        REQUIRE(vertices[i].Size() == 2);
        const Point p = {vertices[i][0].GetInt() / 1000.0, vertices[i][1].GetInt() / 1000.0};
        polygon.push_back(p);
    }
    return polygon;
}

// A square of half_mm around the origin, counter-clockwise from the bottom-left corner.
std::vector<Point> square(double half_mm) {
    const Point corners[4] = {{-half_mm, -half_mm}, {half_mm, -half_mm}, {half_mm, half_mm},
                              {-half_mm, half_mm}};
    return std::vector<Point>(corners, corners + 4);
}

Raster raster_of(std::uint32_t width, std::uint32_t height, const std::vector<std::uint8_t> &luma) {
    Raster raster = Raster();
    raster.width = width;
    raster.height = height;
    raster.luma = luma;
    return raster;
}

// A frame whose bounding box is the square of half_mm (the outline), with the exclusion polygons given.
Geometry frame_of(double half_mm, const std::vector<std::vector<Point> > &exclusions,
                  const Raster &raster) {
    Geometry geometry = Geometry();
    geometry.width_mm = 2.0 * half_mm;
    geometry.height_mm = 2.0 * half_mm;
    geometry.outline = square(half_mm);
    geometry.exclusions = exclusions;
    geometry.raster = raster;
    return geometry;
}

// Parameters of an edge placement on the outer contour (and on the exclusion polygons when asked), with the
// Sobel detector and the thresholds 0 and 255, which Sobel does not use.
Params edge_params(std::uint32_t count, double min_distance_mm, double diameter_mm, bool exclusions) {
    Params params = Params();
    params.placement = kEdge;
    params.image_type = kSolidShapes; // the images of these tests are shapes (spec 008, FR-002)
    params.frame = 1;
    params.layout = 2;
    params.has_image = true;
    params.image = 3;
    params.computed_name = "Computed nails";
    params.targets.outer = true;
    params.targets.exclusions = exclusions;
    params.targets.interior = false;
    params.detector = kSobel;
    params.low_threshold = 0;
    params.high_threshold = 255;
    params.count = count;
    params.min_distance_mm = min_distance_mm;
    params.nail_diameter_mm = diameter_mm;
    return params;
}

// Distance in millimetres from (x, y) to the boundary of the closed polygon.
double boundary_distance(double x, double y, const std::vector<Point> &polygon) {
    double best = 1.0e30;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % polygon.size()];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        double t = ((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy);
        if (t < 0.0)
            t = 0.0;
        if (t > 1.0)
            t = 1.0;
        const double px = a.x + t * dx - x;
        const double py = a.y + t * dy - y;
        const double d = std::sqrt(px * px + py * py);
        if (d < best)
            best = d;
    }
    return best;
}

} // namespace

TEST_CASE("the integer Gaussian gives the reference sums and blur of each case", "[placement][edges]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["gaussian"]["cases"];
    REQUIRE(cases.Size() == 5);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << one["name"].GetString());
        const std::uint32_t width = static_cast<std::uint32_t>(one["width"].GetInt());
        const std::uint32_t height = static_cast<std::uint32_t>(one["height"].GetInt());
        const std::vector<std::uint8_t> luma = flatten<std::uint8_t>(one["input"]);
        REQUIRE(luma.size() == static_cast<std::size_t>(width) * height);
        REQUIRE(gaussian_horizontal_sums(luma, width, height) == flatten<std::uint32_t>(one["horizontal_sums"]));
        REQUIRE(gaussian_blur(luma, width, height) == flatten<std::uint8_t>(one["output"]));
    }
}

TEST_CASE("the integer Sobel gradients, strength and detector give the reference values", "[placement][edges]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["sobel"]["cases"];
    REQUIRE(cases.Size() == 5);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << one["name"].GetString());
        const std::uint32_t width = static_cast<std::uint32_t>(one["width"].GetInt());
        const std::uint32_t height = static_cast<std::uint32_t>(one["height"].GetInt());
        const std::vector<std::uint8_t> luma = flatten<std::uint8_t>(one["input"]);
        const std::vector<std::uint8_t> blur = gaussian_blur(luma, width, height);
        REQUIRE(blur == flatten<std::uint8_t>(one["blur"]));
        const Gradients gradients = sobel_gradients(blur, width, height);
        REQUIRE(widen(gradients.gx) == flatten<int>(one["gx"]));
        REQUIRE(widen(gradients.gy) == flatten<int>(one["gy"]));
        const std::vector<std::uint8_t> strength = sobel_strength(gradients);
        REQUIRE(strength == flatten<std::uint8_t>(one["m"]));
        REQUIRE(sobel_detector_edges(strength) == flatten<std::uint8_t>(one["detector_edges"]));
    }
}

TEST_CASE("the Canny stages of the 16 x 16 case give the reference values", "[placement][edges]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &section = doc["canny"];
    const std::uint32_t width = static_cast<std::uint32_t>(section["width"].GetInt());
    const std::uint32_t height = static_cast<std::uint32_t>(section["height"].GetInt());
    const std::vector<std::uint8_t> luma = flatten<std::uint8_t>(section["input"]);
    const std::vector<std::uint8_t> blur = gaussian_blur(luma, width, height);
    REQUIRE(blur == flatten<std::uint8_t>(section["blur"]));
    const Gradients gradients = sobel_gradients(blur, width, height);
    REQUIRE(widen(gradients.gx) == flatten<int>(section["gx"]));
    REQUIRE(widen(gradients.gy) == flatten<int>(section["gy"]));
    const std::vector<std::uint8_t> strength = sobel_strength(gradients);
    REQUIRE(strength == flatten<std::uint8_t>(section["m"]));
    REQUIRE(non_maximum_suppression(gradients, strength) == flatten<std::uint8_t>(section["nms"]));
    REQUIRE(sobel_detector_edges(strength) == flatten<std::uint8_t>(section["sobel_detector_edges"]));

    const rapidjson::Value &thresholds = section["canny"];
    REQUIRE(thresholds.Size() == 3);
    for (rapidjson::SizeType t = 0; t < thresholds.Size(); ++t) {
        const int low = thresholds[t]["low"].GetInt();
        const int high = thresholds[t]["high"].GetInt();
        INFO("thresholds " << low << " and " << high);
        REQUIRE(canny_edges(gradients, strength, static_cast<std::uint32_t>(low),
                            static_cast<std::uint32_t>(high)) == flatten<std::uint8_t>(thresholds[t]["edges"]));
    }
}

TEST_CASE("the Sobel detector does not use the thresholds", "[placement][edges]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &section = doc["canny"];
    const std::uint32_t width = static_cast<std::uint32_t>(section["width"].GetInt());
    const std::uint32_t height = static_cast<std::uint32_t>(section["height"].GetInt());
    const Raster raster = raster_of(width, height, flatten<std::uint8_t>(section["input"]));
    const std::vector<std::uint8_t> sobel = edge_map(raster, kSobel, 0, 255);
    REQUIRE(sobel == edge_map(raster, kSobel, 200, 200));
    REQUIRE(sobel == flatten<std::uint8_t>(section["sobel_detector_edges"]));
}

TEST_CASE("the outline sampling step is min(d_min, diameter) / 10, raised above the sample limit",
          "[placement][edges]") {
    REQUIRE(sample_step_um(16000, 2000, 1500) == 150);
    REQUIRE(sample_step_um(16000, 1500, 2000) == 150);
    REQUIRE(sample_step_um(12000, 1500, 1000) == 100);
    REQUIRE(sample_step_um(16000, 2005, 2005) == 200);
    REQUIRE(sample_step_um(1000000000, 1500, 1500) == 1000);
    REQUIRE(sample_step_um(1000000 * 150, 1500, 1500) == 150);
    REQUIRE(sample_step_um(1000000 * 150 + 1, 1500, 1500) == 151);
}

TEST_CASE("the outline weight and the quantile positions give the reference values", "[placement][edges]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["outline_quantile"]["cases"];
    REQUIRE(cases.Size() == 4);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << one["name"].GetString());
        const std::vector<Point> contour = polygon_of(one["polygon_um"]);
        const rapidjson::Value &image = one["image"];
        const std::uint32_t width = static_cast<std::uint32_t>(image["width"].GetInt());
        const std::uint32_t height = static_cast<std::uint32_t>(image["height"].GetInt());
        const std::vector<std::uint8_t> luma = flatten<std::uint8_t>(image["input"]);
        // The weights read the floored Sobel strength of the blurred image (R6).
        const std::vector<std::uint8_t> blur = gaussian_blur(luma, width, height);
        const std::vector<std::uint8_t> edges =
            sobel_detector_edges(sobel_strength(sobel_gradients(blur, width, height)));

        // The vectors give d_min and the diameter in micrometres; the step comes from them.
        const std::int64_t step = sample_step_um(one["perimeter_um"].GetInt64(), one["d_min_um"].GetInt64(),
                                                 one["nail_diameter_um"].GetInt64());
        REQUIRE(step == one["step_um"].GetInt64());

        const std::vector<std::uint32_t> weights =
            sample_weights(contour, contour, step, edges, width, height);
        REQUIRE(weights.size() == static_cast<std::size_t>(one["samples"].GetInt()));
        REQUIRE(weights == ints<std::uint32_t>(one["weights"]));

        const std::vector<PointUm> positions =
            place_on_quantiles(contour, static_cast<std::uint32_t>(one["count"].GetInt()), step, weights);
        const rapidjson::Value &expected = one["positions_um"];
        REQUIRE(positions.size() == expected.Size());
        for (rapidjson::SizeType k = 0; k < expected.Size(); ++k) {
            INFO("nail " << k);
            REQUIRE(positions[k].x == expected[k][0].GetInt64());
            REQUIRE(positions[k].y == expected[k][1].GetInt64());
        }
    }
}

TEST_CASE("an image without edge gives reason no_singular and no nail", "[placement][edges]") {
    const std::uint32_t side = 16;
    const Raster raster = raster_of(side, side, std::vector<std::uint8_t>(side * side, 77));
    const Geometry geometry = frame_of(8.0, std::vector<std::vector<Point> >(), raster);
    REQUIRE(method_of(kEdge) != NULL);
    const Result result = place(edge_params(40, 2.0, 1.0, false), geometry, NULL, NULL);
    REQUIRE_FALSE(result.cancelled);
    REQUIRE(result.report.reason == kNoSingular);
    REQUIRE(result.report.placed == 0);
    REQUIRE(result.nails.empty());
}

TEST_CASE("the thresholds do not change a Sobel placement", "[placement][edges]") {
    const std::uint32_t side = 16;
    std::vector<std::uint8_t> luma(side * side, 0);
    for (std::uint32_t y = 0; y < side; ++y)
        for (std::uint32_t x = 8; x < side; ++x)
            luma[y * side + x] = 255;
    const Geometry geometry = frame_of(10.0, std::vector<std::vector<Point> >(), raster_of(side, side, luma));
    Params wide = edge_params(40, 2.0, 1.0, false);
    Params narrow = edge_params(40, 2.0, 1.0, false);
    narrow.low_threshold = 200;
    narrow.high_threshold = 200;
    const Result a = place(wide, geometry, NULL, NULL);
    const Result b = place(narrow, geometry, NULL, NULL);
    REQUIRE(a.nails.size() == b.nails.size());
    REQUIRE(a.nails.size() > 0);
    for (std::size_t i = 0; i < a.nails.size(); ++i) {
        REQUIRE(a.nails[i].x_um == b.nails[i].x_um);
        REQUIRE(a.nails[i].y_um == b.nails[i].y_um);
    }
}

TEST_CASE("the edge placement uses no outline mass: its nails lie on the shape only (FR-001, SC-007)",
          "[placement][edges]") {
    // A bright square well inside the layout: its strong edges never reach the outer contour. The singular-point
    // placement puts the nails on the square (its corners, then the fill along its outline), so no nail is of kind
    // boundary and each lies on the square.
    const std::uint32_t side = 16;
    std::vector<std::uint8_t> luma(side * side, 0);
    for (std::uint32_t y = 4; y < 12; ++y)
        for (std::uint32_t x = 4; x < 12; ++x)
            luma[y * side + x] = 255;
    const Geometry geometry = frame_of(10.0, std::vector<std::vector<Point> >(), raster_of(side, side, luma));
    const Result result = place(edge_params(60, 1.0, 0.5, false), geometry, NULL, NULL);
    REQUIRE_FALSE(result.cancelled);
    REQUIRE_FALSE(result.nails.empty());
    // The square covers pixels 4 to 11: from -5 to 5 mm with 1.25 mm pixels.
    const std::vector<Point> shape = square(5.0);
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PlacedNail &nail = result.nails[i];
        const double x = nail.x_um / 1000.0;
        const double y = nail.y_um / 1000.0;
        INFO("nail " << i << " at " << x << ", " << y);
        REQUIRE(nail.kind == loomora::placement::kKindInterior);
        REQUIRE(boundary_distance(x, y, shape) <= 1.5 * 1.25);
    }
}

TEST_CASE("the minimum distance holds between the edge nails (FR-006)", "[placement][edges]") {
    const std::uint32_t side = 16;
    std::vector<std::uint8_t> luma(side * side, 0);
    for (std::uint32_t y = 0; y < side; ++y)
        for (std::uint32_t x = 8; x < side; ++x)
            luma[y * side + x] = 255;
    const Geometry geometry = frame_of(10.0, std::vector<std::vector<Point> >(), raster_of(side, side, luma));
    const Result result = place(edge_params(40, 2.0, 1.0, false), geometry, NULL, NULL);
    REQUIRE(result.nails.size() > 0);
    const std::int64_t min_um = 2000;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        for (std::size_t j = i + 1; j < result.nails.size(); ++j) {
            const std::int64_t dx = result.nails[i].x_um - result.nails[j].x_um;
            const std::int64_t dy = result.nails[i].y_um - result.nails[j].y_um;
            INFO("nails " << i << " and " << j);
            REQUIRE(dx * dx + dy * dy >= min_um * min_um);
        }
    }
    REQUIRE((result.report.reason == kNone || result.report.reason == kMinDistance));
}

TEST_CASE("no nail lies inside an exclusion zone for the edge placement (SC-002)", "[placement][edges]") {
    const std::uint32_t side = 16;
    std::vector<std::uint8_t> luma(side * side, 0);
    for (std::uint32_t y = 0; y < side; ++y)
        for (std::uint32_t x = 8; x < side; ++x)
            luma[y * side + x] = 255;
    const std::vector<std::vector<Point> > exclusions(1, square(3.0));
    const Geometry geometry = frame_of(10.0, exclusions, raster_of(side, side, luma));
    const Result result = place(edge_params(60, 1.0, 0.5, true), geometry, NULL, NULL);
    REQUIRE_FALSE(result.cancelled);
    // Half a pixel of the 20 mm frame at 16 pixels: the band of the nail kinds (layout_kind).
    const double half_pixel_mm = 20.0 / side / 2.0;
    std::uint32_t on_exclusion = 0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PlacedNail &nail = result.nails[i];
        const double x = nail.x_um / 1000.0;
        const double y = nail.y_um / 1000.0;
        INFO("nail " << i);
        if (nail.kind == kBoundary) {
            REQUIRE_FALSE(point_in_polygon(x, y, exclusions[0]));
        } else if (nail.kind == kExclusion) {
            // Within half a pixel of the zone (kKindExclusionBoundary, spec 008, T029).
            REQUIRE(boundary_distance(x, y, exclusions[0]) <= half_pixel_mm);
            ++on_exclusion;
        } else {
            // An interior nail (kKindInterior, allowed by FR-012 for this placement): outside the zone.
            REQUIRE(nail.kind == kKindInterior);
            REQUIRE_FALSE(point_in_polygon(x, y, exclusions[0]));
        }
    }
    REQUIRE(on_exclusion > 0);
}
