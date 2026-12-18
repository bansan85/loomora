// Four sections of the reference vectors (spec 005; written by tools/gen_placement_vectors.py to
// core/tests/vectors-005.json) that no other test reads: outline_arc, nailing_area_allocation,
// density_allocation and rounding. Each value is compared exactly with the core function that
// produces it. Two kinds of value are not returned by any core function, so they are not compared
// directly: the "expected" counts of the density section (only the shares they give are returned,
// by contour_density_placement), and the caps of the nailing area section (the cap is applied
// inside the placement; its effect on the count placed is checked). The inputs are rebuilt as the
// core takes them: the contours as polygons, the densities as a field.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "placement/density.hpp"
#include "placement/geometry.hpp"
#include "placement/outline.hpp"
#include "placement/params.hpp"
#include "placement/placement.hpp"

using loomora::placement::allocate_by_length;
using loomora::placement::closed_arc_length;
using loomora::placement::contour_density_placement;
using loomora::placement::ContourPlacement;
using loomora::placement::DensityField;
using loomora::placement::DensityHooks;
using loomora::placement::FrameBox;
using loomora::placement::Geometry;
using loomora::placement::kNoNailingArea;
using loomora::placement::kOutline;
using loomora::placement::Params;
using loomora::placement::place_on_contour;
using loomora::placement::place_outline;
using loomora::placement::Point;
using loomora::placement::PointUm;
using loomora::placement::Result;
using loomora::placement::round_to_um;
using loomora::placement::run_method;

#ifndef VECTORS_005_JSON
#error "VECTORS_005_JSON must name core/tests/vectors-005.json (core/tests/CMakeLists.txt)"
#endif

namespace {

// The vectors file, parsed.
void load_vectors(rapidjson::Document &doc) {
    std::ifstream file(VECTORS_005_JSON, std::ios::binary);
    REQUIRE(file.good());
    std::stringstream text;
    text << file.rdbuf();
    doc.Parse(text.str().c_str());
    REQUIRE_FALSE(doc.HasParseError());
}

// An integer of the vectors.
std::int64_t int_of(const rapidjson::Value &value) {
    REQUIRE(value.IsInt64());
    return value.GetInt64();
}

// A rational written "p/q" (the density section), as a double. The values used are exact in binary
// (1, 1/2, 16/1, 12/1).
double ratio_of(const rapidjson::Value &value) {
    REQUIRE(value.IsString());
    const std::string text = value.GetString();
    const std::size_t slash = text.find('/');
    REQUIRE(slash != std::string::npos);
    const double numerator = std::strtod(text.substr(0, slash).c_str(), NULL);
    const double denominator = std::strtod(text.substr(slash + 1).c_str(), NULL);
    REQUIRE(denominator != 0.0);
    return numerator / denominator;
}

// A closed square of the given side in millimetres, centred on (cx, cy); its perimeter is 4 side.
std::vector<Point> square_mm(double cx, double cy, double side) {
    const double h = side / 2.0;
    const Point corners[4] = {
        {cx - h, cy - h}, {cx + h, cy - h}, {cx + h, cy + h}, {cx - h, cy + h}};
    return std::vector<Point>(corners, corners + 4);
}

// A closed polygon given in micrometres (the vectors), as millimetres.
std::vector<Point> polygon_mm(const rapidjson::Value &vertices) {
    REQUIRE(vertices.IsArray());
    std::vector<Point> polygon;
    for (rapidjson::SizeType i = 0; i < vertices.Size(); ++i) {
        REQUIRE(vertices[i].IsArray());
        REQUIRE(vertices[i].Size() == 2);
        const Point p = {int_of(vertices[i][0]) / 1000.0, int_of(vertices[i][1]) / 1000.0};
        polygon.push_back(p);
    }
    return polygon;
}

// A contour of the given perimeter in micrometres: a square of that perimeter, or no polygon when
// it is zero.
std::vector<Point> contour_of_length(std::int64_t length_um) {
    if (length_um <= 0)
        return std::vector<Point>();
    return square_mm(0.0, 0.0, static_cast<double>(length_um) / 4000.0);
}

// Hooks of a contour placement run that keeps every nail: the distances are not what is checked
// here.
DensityHooks accept_all(std::vector<PointUm> &kept) {
    DensityHooks hooks;
    hooks.accepts = [](const PointUm &) { return true; };
    hooks.add = [&kept](const PointUm &p) { kept.push_back(p); };
    hooks.attempt = []() { return true; };
    return hooks;
}

} // namespace

TEST_CASE("outline_arc: the nails and the perimeters of the vector cases",
          "[placement][vectors-005]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["outline_arc"]["cases"];
    REQUIRE(cases.Size() == 5);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << one["name"].GetString());
        const std::vector<Point> polygon = polygon_mm(one["polygon_um"]);
        // The perimeter in micrometres, rounded as the outline placement rounds it.
        REQUIRE(round_to_um(closed_arc_length(polygon)) == int_of(one["perimeter_um"]));
        const std::vector<PointUm> nails =
            place_on_contour(polygon, static_cast<std::uint32_t>(int_of(one["count"])));
        const rapidjson::Value &want = one["positions_um"];
        REQUIRE(want.IsArray());
        REQUIRE(nails.size() == want.Size());
        for (rapidjson::SizeType k = 0; k < want.Size(); ++k) {
            INFO("nail " << k);
            REQUIRE(nails[k].x == int_of(want[k][0]));
            REQUIRE(nails[k].y == int_of(want[k][1]));
        }
    }
}

TEST_CASE("nailing_area_allocation: the shares, the caps and the placed counts of the vector cases",
          "[placement][vectors-005]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["nailing_area_allocation"]["cases"];
    REQUIRE(cases.Size() == 6);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << one["name"].GetString());
        const std::uint32_t count = static_cast<std::uint32_t>(int_of(one["count"]));
        // No minimum distance (null): the density placement takes 1 micrometre, whose cap never
        // binds.
        const std::int64_t d_um = one["d_min_um"].IsNull() ? 1 : int_of(one["d_min_um"]);
        const rapidjson::Value &nailing_areas = one["nailing_areas"];
        REQUIRE(nailing_areas.IsArray());

        std::vector<std::int64_t> shares;
        std::vector<std::vector<Point>> contours;
        for (rapidjson::SizeType z = 0; z < nailing_areas.Size(); ++z) {
            const std::int64_t share = int_of(nailing_areas[z]["share"]);
            const std::int64_t length = int_of(nailing_areas[z]["length_um"]);
            // The contour weight of the density placement is its length (rho 1 everywhere): the
            // vectors give the share equal to the length in every case, which this check states.
            REQUIRE(share == length);
            shares.push_back(share);
            contours.push_back(contour_of_length(length));
        }

        const rapidjson::Value &before = one["allocation_before_cap"];
        const rapidjson::Value &after = one["allocation"];
        REQUIRE(before.Size() == nailing_areas.Size());
        REQUIRE(after.Size() == nailing_areas.Size());

        // Before the cap: the largest remainder of the count over the shares (outline.hpp).
        const std::vector<std::uint32_t> share_before = allocate_by_length(count, shares);

        // After the cap: the contour nailing areas of a uniform density (rho 1 in one cell covering
        // all of them), with the same largest remainder and the cap floor(length / d_min) of
        // contour_density_placement.
        DensityField field;
        field.width = 1;
        field.height = 1;
        field.rho.assign(1, 1.0);
        field.no_detail = false;
        FrameBox frame;
        frame.width_mm = 20.0;
        frame.height_mm = 20.0;
        std::vector<PointUm> kept;
        const ContourPlacement placement = contour_density_placement(
            field, frame, d_um, count, contours, 0.0, 0.0, accept_all(kept));
        REQUIRE(placement.contours.size() == nailing_areas.Size());

        std::int64_t before_total = 0;
        std::int64_t after_total = 0;
        std::int64_t placed_total = 0;
        for (rapidjson::SizeType z = 0; z < nailing_areas.Size(); ++z) {
            INFO("nailing area " << z);
            REQUIRE(static_cast<std::int64_t>(share_before[z]) == int_of(before[z]));
            REQUIRE(static_cast<std::int64_t>(placement.contours[z].share) == int_of(before[z]));
            REQUIRE(static_cast<std::int64_t>(placement.contours[z].placed) == int_of(after[z]));
            before_total += int_of(before[z]);
            after_total += int_of(after[z]);
            placed_total += static_cast<std::int64_t>(placement.contours[z].placed);
        }
        REQUIRE(before_total - after_total == int_of(one["excess_dropped"]));
        REQUIRE(placed_total == int_of(one["placed"]));
        REQUIRE(one["placed_lower_than_requested"].GetBool() ==
                (placed_total < static_cast<std::int64_t>(count)));

        // A case with no nailing area selected. The nailing areas of the outline placement are
        // fixed by its type (FR-012: the outer contour and the exclusions), so no nailing area is
        // selected only when none of them has a length: an empty outline and no exclusion give
        // reason no_nailing_area.
        if (one.HasMember("no_nailing_area") && one["no_nailing_area"].GetBool()) {
            Params params = Params();
            params.placement = kOutline;
            params.count = count;
            params.min_distance_mm = 1.0;
            params.nail_diameter_mm = 2.0;
            params.targets.outer = true;
            params.targets.exclusions = true;
            params.targets.interior = false;
            Geometry geometry = Geometry();
            geometry.width_mm = 20.0;
            geometry.height_mm = 20.0;
            geometry.outline.clear();
            const Result none = run_method(params, geometry, place_outline, NULL, NULL);
            REQUIRE_FALSE(none.cancelled);
            REQUIRE(none.report.reason == kNoNailingArea);
            REQUIRE(none.report.placed == 0u);
        }
    }
}

TEST_CASE("density_allocation: the shares, the caps and the placed counts of the vector cases",
          "[placement][vectors-005]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["density_allocation"]["cases"];
    REQUIRE(cases.Size() == 2);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << one["name"].GetString());
        const std::uint32_t count = static_cast<std::uint32_t>(int_of(one["count"]));
        const std::int64_t d_um = int_of(one["d_min_um"]);
        const rapidjson::Value &nailing_areas = one["nailing_areas"];
        REQUIRE(nailing_areas.IsArray());
        REQUIRE(nailing_areas.Size() >= 2);

        // The contour nailing areas come first, the interior nailing area last.
        std::size_t contour_count = 0;
        for (rapidjson::SizeType z = 0; z < nailing_areas.Size(); ++z) {
            if (std::string(nailing_areas[z]["kind"].GetString()) == "contour")
                ++contour_count;
        }
        REQUIRE(contour_count + 1 == nailing_areas.Size());

        // Each contour is a square in its own column (10 mm wide) of a one-row field, so that the
        // mean of rho along it is the mean_rho of the vector; the interior mean is passed as it is.
        std::vector<std::vector<Point>> contours;
        std::vector<double> column_rho;
        double interior_area_mm2 = 0.0;
        double interior_mean_rho = 0.0;
        for (rapidjson::SizeType z = 0; z < nailing_areas.Size(); ++z) {
            const rapidjson::Value &nailing_area = nailing_areas[z];
            const std::string kind = nailing_area["kind"].GetString();
            const double mean = ratio_of(nailing_area["mean_rho"]);
            if (kind == "contour") {
                REQUIRE(std::string(nailing_area["unit"].GetString()) == "mm");
                const double length_mm =
                    static_cast<double>(int_of(nailing_area["input_um_or_um2"])) / 1000.0;
                const double cx =
                    -5.0 * static_cast<double>(contour_count) + 10.0 * static_cast<double>(z) + 5.0;
                contours.push_back(square_mm(cx, 0.0, length_mm / 4.0));
                column_rho.push_back(mean);
            } else {
                REQUIRE(z + 1 == nailing_areas.Size());
                REQUIRE(std::string(nailing_area["unit"].GetString()) == "mm2");
                interior_area_mm2 =
                    static_cast<double>(int_of(nailing_area["input_um_or_um2"])) / 1000000.0;
                interior_mean_rho = mean;
            }
        }

        DensityField field;
        field.width = static_cast<std::uint32_t>(contour_count);
        field.height = 1;
        field.rho = column_rho;
        field.no_detail = false;
        FrameBox frame;
        frame.width_mm = 10.0 * static_cast<double>(contour_count);
        frame.height_mm = 10.0;
        std::vector<PointUm> kept;
        const ContourPlacement placement =
            contour_density_placement(field, frame, d_um, count, contours, interior_area_mm2,
                                      interior_mean_rho, accept_all(kept));

        const rapidjson::Value &before = one["allocation_before_cap"];
        const rapidjson::Value &after = one["allocation"];
        REQUIRE(before.Size() == nailing_areas.Size());
        REQUIRE(after.Size() == nailing_areas.Size());
        std::int64_t before_total = 0;
        std::int64_t after_total = 0;
        std::int64_t placed_total = 0;
        for (std::size_t i = 0; i < contour_count; ++i) {
            INFO("contour " << i);
            const rapidjson::SizeType nailing_area_index = static_cast<rapidjson::SizeType>(i);
            REQUIRE(static_cast<std::int64_t>(placement.contours[i].share) ==
                    int_of(before[nailing_area_index]));
            REQUIRE(static_cast<std::int64_t>(placement.contours[i].placed) ==
                    int_of(after[nailing_area_index]));
            placed_total += static_cast<std::int64_t>(placement.contours[i].placed);
        }
        // The interior nailing area takes its share as it is: no cap and no nail placed here.
        const rapidjson::SizeType interior = static_cast<rapidjson::SizeType>(contour_count);
        REQUIRE(static_cast<std::int64_t>(placement.interior_share) == int_of(before[interior]));
        REQUIRE(static_cast<std::int64_t>(placement.interior_share) == int_of(after[interior]));
        placed_total += static_cast<std::int64_t>(placement.interior_share);
        for (rapidjson::SizeType z = 0; z < nailing_areas.Size(); ++z) {
            before_total += int_of(before[z]);
            after_total += int_of(after[z]);
        }
        REQUIRE(before_total - after_total == int_of(one["excess_dropped"]));
        REQUIRE(placed_total == int_of(one["placed"]));
        REQUIRE(one["placed_lower_than_requested"].GetBool() ==
                (placed_total < static_cast<std::int64_t>(count)));
    }
}

TEST_CASE("rounding: round_to_um gives the vector results, ties away from zero",
          "[placement][vectors-005]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["rounding"]["cases"];
    REQUIRE(cases.Size() == 12);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << c);
        REQUIRE(one.IsArray());
        REQUIRE(one.Size() == 3);
        const std::int64_t numerator = int_of(one[0]);
        const std::int64_t denominator = int_of(one[1]);
        // The exact value numerator / denominator, in micrometres, given to round_to_um in
        // millimetres: the scaling by 1000 of round_to_um brings it back to numerator /
        // denominator.
        const double mm =
            static_cast<double>(numerator) / static_cast<double>(denominator) / 1000.0;
        REQUIRE(round_to_um(mm) == int_of(one[2]));
    }
}
