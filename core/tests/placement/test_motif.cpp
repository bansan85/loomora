// T010 and T021, spec 010 (vector mode): the Motif rules (data-model.md sections 2 and 3) and the
// placement of the Motif patterns (research R-03 to R-07), in core/src/placement/motif.hpp. Written
// before that code (test first), not run yet.
//
// The names below are the ones these tests use, and the implementation takes them:
//   enum class MotifPattern: kHatching, kTriangulation, kPolygonalPatterns, kEulerianPath
//   enum class PolygonShape: kSquares, kDiamonds, kHoneycomb
//   struct Motif with the fields pattern, hatching (angle_deg as a double, step_um), triangulation
//     (spacing_um), polygonal (shape, cell_size_um) and eulerian (spacing_um). Every length is an
//     integer count of micrometers (ADR 0034).
//   enum class RefusalCode (the closed list of T013), const char *refusal_token(RefusalCode)
//   struct Refusal with the fields code and reason (the English text of data-model.md section 3)
//   bool parse_motif(const std::string &json, Motif &out, Refusal &refusal), the members of the
//     motif object
//   bool check_string_diameter(const Motif &, std::int64_t diameter_um, Refusal &), rule V1
//   bool check_min_distance(const Motif &, std::int64_t min_distance_um, Refusal &), rule V2
//   bool check_nail_cap(std::size_t nails, std::size_t cap, Refusal &), rule V3
//   bool check_run_matches(const Motif &stored, const Motif &run, Refusal &), rules V5 and V5b
//   struct SolidShape with the fields outers (every outer ring) and holes, both in mm (placement::Point of
//     geometry.hpp)
//   struct MotifNail with the fields index, x_um and y_um
//   struct MotifEdge with the fields from, to (nail indices) and length_um
//   struct MotifPlacement with the fields nails, edges and dropped_lines
//   bool place_motif(const SolidShape &, const Motif &, std::int64_t min_distance_um,
//     MotifPlacement &, Refusal &)
//
// A lattice placement returns the nodes inside the bounding box of the outer outline and the edges
// between them. place_motif refuses with no_string_fits (V4) when no string fits the shape. A
// lattice edge fits when both its ends lie inside the shape or on its outline (1 um) and its middle
// lies inside. The tests use the 50 mm square of the quickstart, centered on the origin, in
// micrometers: [-25000, 25000].
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/motif.hpp"

namespace placement = loomora::placement;
using placement::Point;

namespace {

const double kPi = 3.14159265358979323846;

// The square of side_mm centered on the origin, without hole.
placement::SolidShape square_shape(double side_mm) {
    const double h = side_mm / 2.0;
    const Point corners[4] = {{-h, -h}, {h, -h}, {h, h}, {-h, h}};
    placement::SolidShape shape;
    shape.outers.push_back(std::vector<Point>(corners, corners + 4));
    return shape;
}

// A rectangle in mm, as a closed polygon.
std::vector<Point> rectangle(double x0, double y0, double x1, double y1) {
    const Point corners[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    return std::vector<Point>(corners, corners + 4);
}

placement::Motif hatching_motif(double angle_deg, std::int64_t step_um) {
    placement::Motif m = placement::Motif();
    m.pattern = placement::MotifPattern::kHatching;
    m.hatching.angle_deg = angle_deg;
    m.hatching.step_um = step_um;
    return m;
}

placement::Motif triangulation_motif(std::int64_t spacing_um) {
    placement::Motif m = placement::Motif();
    m.pattern = placement::MotifPattern::kTriangulation;
    m.triangulation.spacing_um = spacing_um;
    return m;
}

placement::Motif polygonal_motif(placement::PolygonShape shape, std::int64_t cell_size_um) {
    placement::Motif m = placement::Motif();
    m.pattern = placement::MotifPattern::kPolygonalPatterns;
    m.polygonal.shape = shape;
    m.polygonal.cell_size_um = cell_size_um;
    return m;
}

placement::Motif eulerian_motif(std::int64_t spacing_um) {
    placement::Motif m = placement::Motif();
    m.pattern = placement::MotifPattern::kEulerianPath;
    m.eulerian.spacing_um = spacing_um;
    return m;
}

// Parses a motif object, requiring success.
placement::Motif parse_ok(const std::string &json) {
    placement::Motif m = placement::Motif();
    placement::Refusal r = placement::Refusal();
    REQUIRE(placement::parse_motif(json, m, r));
    return m;
}

// Places a motif, requiring success.
placement::MotifPlacement place_ok(const placement::SolidShape &shape, const placement::Motif &m,
                                   std::int64_t min_distance_um) {
    placement::MotifPlacement p = placement::MotifPlacement();
    placement::Refusal r = placement::Refusal();
    REQUIRE(placement::place_motif(shape, m, min_distance_um, p, r));
    return p;
}

// Requires a refusal with this code and this exact reason.
void require_refusal(const placement::Refusal &r, placement::RefusalCode code,
                     const std::string &reason) {
    REQUIRE(r.code == code);
    REQUIRE(r.reason == reason);
}

// Requires a refusal with this code and a reason that contains `part`.
void require_refusal_part(const placement::Refusal &r, placement::RefusalCode code,
                          const std::string &part) {
    REQUIRE(r.code == code);
    REQUIRE(r.reason.find(part) != std::string::npos);
}

std::int64_t abs64(std::int64_t v) { return v < 0 ? -v : v; }

// Length of an edge in micrometers, computed from the rounded ends of the edge.
double edge_length_um(const placement::MotifPlacement &p, const placement::MotifEdge &e) {
    const placement::MotifNail &a = p.nails[e.from];
    const placement::MotifNail &b = p.nails[e.to];
    const double dx = static_cast<double>(b.x_um - a.x_um);
    const double dy = static_cast<double>(b.y_um - a.y_um);
    return std::sqrt(dx * dx + dy * dy);
}

bool has_edge(const placement::MotifPlacement &p, std::uint32_t a, std::uint32_t b) {
    for (std::size_t i = 0; i < p.edges.size(); ++i) {
        const placement::MotifEdge &e = p.edges[i];
        if ((e.from == a && e.to == b) || (e.from == b && e.to == a))
            return true;
    }
    return false;
}

// True when the nail lies on the outline of the 50 mm square (1 um tolerance).
bool on_square_outline(const placement::MotifNail &n) {
    const std::int64_t h = 25000;
    const bool in_box = abs64(n.x_um) <= h + 1 && abs64(n.y_um) <= h + 1;
    return in_box && (abs64(abs64(n.x_um) - h) <= 1 || abs64(abs64(n.y_um) - h) <= 1);
}

// The nails of one side of the 50 mm square (0 bottom, 1 right, 2 top, 3 left), as indices sorted
// along the side.
std::vector<std::uint32_t> side_nails(const placement::MotifPlacement &p, int side) {
    const std::int64_t h = 25000;
    const bool horizontal = side == 0 || side == 2;
    const std::int64_t fixed = (side == 0 || side == 3) ? -h : h;
    std::vector<std::pair<std::int64_t, std::uint32_t>> found;
    for (std::size_t i = 0; i < p.nails.size(); ++i) {
        const placement::MotifNail &n = p.nails[i];
        const std::int64_t across = horizontal ? n.y_um : n.x_um;
        const std::int64_t along = horizontal ? n.x_um : n.y_um;
        if (abs64(across - fixed) <= 1 && abs64(along) <= h + 1)
            found.push_back(std::make_pair(along, static_cast<std::uint32_t>(n.index)));
    }
    std::sort(found.begin(), found.end());
    std::vector<std::uint32_t> ids;
    for (std::size_t i = 0; i < found.size(); ++i)
        ids.push_back(found[i].second);
    return ids;
}

bool same_placement(const placement::MotifPlacement &a, const placement::MotifPlacement &b) {
    if (a.dropped_lines != b.dropped_lines || a.nails.size() != b.nails.size() ||
        a.edges.size() != b.edges.size())
        return false;
    for (std::size_t i = 0; i < a.nails.size(); ++i) {
        if (a.nails[i].index != b.nails[i].index || a.nails[i].x_um != b.nails[i].x_um ||
            a.nails[i].y_um != b.nails[i].y_um)
            return false;
    }
    for (std::size_t i = 0; i < a.edges.size(); ++i) {
        if (a.edges[i].from != b.edges[i].from || a.edges[i].to != b.edges[i].to ||
            a.edges[i].length_um != b.edges[i].length_um)
            return false;
    }
    return true;
}

// The offsets of the hatching lines along the normal of the lines, in micrometers, in increasing
// order. Each line has two nails with the same offset (2 um tolerance), so the sorted nails come in
// pairs.
std::vector<double> line_offsets(const placement::MotifPlacement &p, double angle_deg) {
    const double a = angle_deg * kPi / 180.0;
    const double nx = -std::sin(a);
    const double ny = std::cos(a);
    std::vector<double> t;
    for (std::size_t i = 0; i < p.nails.size(); ++i)
        t.push_back(nx * static_cast<double>(p.nails[i].x_um) +
                    ny * static_cast<double>(p.nails[i].y_um));
    std::sort(t.begin(), t.end());
    REQUIRE(t.size() % 2 == 0);
    std::vector<double> lines;
    for (std::size_t i = 0; i < t.size(); i += 2) {
        REQUIRE(t[i + 1] - t[i] <= 2.0);
        lines.push_back((t[i] + t[i + 1]) / 2.0);
    }
    return lines;
}

// Consecutive lines are step_um apart (2 um tolerance) and the set is centered on the origin.
void require_lines_centered_and_step_apart(const std::vector<double> &lines, double step_um) {
    REQUIRE(lines.size() >= 2);
    for (std::size_t i = 0; i + 1 < lines.size(); ++i)
        REQUIRE(std::fabs((lines[i + 1] - lines[i]) - step_um) <= 2.0);
    REQUIRE(std::fabs(lines.front() + lines.back()) <= 2.0);
}

bool has_node_at_center(const placement::MotifPlacement &p) {
    for (std::size_t i = 0; i < p.nails.size(); ++i) {
        if (p.nails[i].x_um == 0 && p.nails[i].y_um == 0)
            return true;
    }
    return false;
}

} // namespace

// ---- Motif rules: parsing and checks (data-model.md sections 2 and 3) ----

TEST_CASE("test_motif_refuses_value_out_of_range", "[placement][motif]") {
    placement::Motif m = placement::Motif();
    placement::Refusal r = placement::Refusal();
    SECTION("a hatching step below 1 mm") {
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":0.5}}", m, r));
        require_refusal(r, placement::RefusalCode::kParameterOutOfRange,
                        "hatching.step_mm (0.5 mm) is outside the range 1 to 100 mm");
    }
    SECTION("a hatching angle above 180 degrees") {
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":181,\"step_mm\":5}}", m, r));
        require_refusal(r, placement::RefusalCode::kParameterOutOfRange,
                        "hatching.angle_deg (181 degree) is outside the range 0 to 180 degree");
    }
    SECTION("a triangulation spacing above 100 mm") {
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"triangulation\",\"triangulation\":{\"spacing_mm\":100.5}}", m, r));
        require_refusal(r, placement::RefusalCode::kParameterOutOfRange,
                        "triangulation.spacing_mm (100.5 mm) is outside the range 1 to 100 mm");
    }
    SECTION("a polygonal cell size of 0 mm") {
        REQUIRE_FALSE(
            placement::parse_motif("{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{"
                                   "\"shape\":\"squares\",\"cell_size_mm\":0}}",
                                   m, r));
        require_refusal(r, placement::RefusalCode::kParameterOutOfRange,
                        "polygonal_patterns.cell_size_mm (0 mm) is outside the range 1 to 100 mm");
    }
    SECTION("the bounds of the ranges are accepted") {
        REQUIRE(placement::parse_motif(
            "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":0,\"step_mm\":1}}", m, r));
        REQUIRE(m.hatching.step_um == 1000);
        REQUIRE(placement::parse_motif(
            "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":180,\"step_mm\":100}}", m, r));
        REQUIRE(m.hatching.step_um == 100000);
        REQUIRE(m.hatching.angle_deg == 180.0);
    }
}

TEST_CASE("test_motif_refuses_more_than_three_decimals", "[placement][motif]") {
    placement::Motif m = placement::Motif();
    placement::Refusal r = placement::Refusal();
    SECTION("four decimals are refused") {
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":2.0001}}", m, r));
        require_refusal(r, placement::RefusalCode::kTooManyDecimals,
                        "hatching.step_mm has more than 3 decimals");
    }
    SECTION("three decimals are accepted, to the micrometer") {
        REQUIRE(placement::parse_motif(
            "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":2.125}}", m, r));
        REQUIRE(m.hatching.step_um == 2125);
    }
}

TEST_CASE("test_motif_refuses_foreign_member", "[placement][motif]") {
    placement::Motif m = placement::Motif();
    placement::Refusal r = placement::Refusal();
    SECTION("a member that the pattern does not have") {
        REQUIRE_FALSE(placement::parse_motif("{\"pattern\":\"hatching\",\"hatching\":{\"angle_"
                                             "deg\":45,\"step_mm\":5,\"spacing_mm\":10}}",
                                             m, r));
        require_refusal_part(r, placement::RefusalCode::kForeignMember,
                             "spacing_mm is not a member of hatching");
        REQUIRE(placement::refusal_token(r.code) == std::string("foreign_member"));
    }
    SECTION("the parameter object of another pattern is kept and checked") {
        REQUIRE(placement::parse_motif(
            "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5},"
            "\"triangulation\":{\"spacing_mm\":10}}",
            m, r));
        CHECK(m.pattern == placement::MotifPattern::kHatching);
        CHECK(m.triangulation.spacing_um == 10000);
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5},"
            "\"triangulation\":{\"spacing_mm\":100.5}}",
            m, r));
        require_refusal_part(r, placement::RefusalCode::kParameterOutOfRange, "triangulation.spacing_mm");
    }
    SECTION("an unknown member of the motif object") {
        REQUIRE_FALSE(placement::parse_motif("{\"pattern\":\"hatching\",\"color\":\"red\","
                                             "\"hatching\":{\"angle_deg\":45,\"step_mm\":5}}",
                                             m, r));
        require_refusal_part(r, placement::RefusalCode::kForeignMember, "color");
    }
}

TEST_CASE("test_motif_refuses_unknown_token", "[placement][motif]") {
    // spec 010 T098 (coverage), data-model.md section 2: a token outside its list is refused with the code unknown_token.
    placement::Motif m = placement::Motif();
    placement::Refusal r = placement::Refusal();
    SECTION("a pattern outside hatching, triangulation, polygonal_patterns and eulerian_path") {
        REQUIRE_FALSE(placement::parse_motif("{\"pattern\":\"spiral\"}", m, r));
        require_refusal(r, placement::RefusalCode::kUnknownToken,
                        "pattern value spiral is not one of hatching, triangulation, "
                        "polygonal_patterns, eulerian_path");
        REQUIRE(placement::refusal_token(r.code) == std::string("unknown_token"));
    }
    SECTION("a cell shape outside squares, diamonds and honeycomb") {
        REQUIRE_FALSE(placement::parse_motif("{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{"
                                             "\"shape\":\"hexagons\",\"cell_size_mm\":10}}",
                                             m, r));
        require_refusal(r, placement::RefusalCode::kUnknownToken,
                        "polygonal_patterns.shape value hexagons is not one of squares, diamonds, honeycomb");
    }
    SECTION("a token that is not a text") {
        REQUIRE_FALSE(placement::parse_motif("{\"pattern\":3}", m, r));
        REQUIRE(r.code == placement::RefusalCode::kUnknownToken);
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{\"shape\":1}}", m, r));
        REQUIRE(r.code == placement::RefusalCode::kUnknownToken);
    }
}

TEST_CASE("test_motif_absent_member_takes_default", "[placement][motif]") {
    SECTION("hatching angle and step") {
        const placement::Motif m = parse_ok("{\"pattern\":\"hatching\",\"hatching\":{}}");
        REQUIRE(m.pattern == placement::MotifPattern::kHatching);
        REQUIRE(m.hatching.angle_deg == 45.0);
        REQUIRE(m.hatching.step_um == 5000);
    }
    SECTION("triangulation spacing") {
        const placement::Motif m = parse_ok("{\"pattern\":\"triangulation\",\"triangulation\":{}}");
        REQUIRE(m.pattern == placement::MotifPattern::kTriangulation);
        REQUIRE(m.triangulation.spacing_um == 10000);
    }
    SECTION("polygonal shape and cell size") {
        const placement::Motif m =
            parse_ok("{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{}}");
        REQUIRE(m.pattern == placement::MotifPattern::kPolygonalPatterns);
        REQUIRE(m.polygonal.shape == placement::PolygonShape::kSquares);
        REQUIRE(m.polygonal.cell_size_um == 10000);
    }
    SECTION("polygonal shape absent, cell size given") {
        const placement::Motif m = parse_ok(
            "{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{\"cell_size_mm\":12}}");
        REQUIRE(m.polygonal.shape == placement::PolygonShape::kSquares);
        REQUIRE(m.polygonal.cell_size_um == 12000);
    }
    SECTION("polygonal cell size absent, shape given") {
        const placement::Motif m = parse_ok("{\"pattern\":\"polygonal_patterns\",\"polygonal_"
                                            "patterns\":{\"shape\":\"honeycomb\"}}");
        REQUIRE(m.polygonal.shape == placement::PolygonShape::kHoneycomb);
        REQUIRE(m.polygonal.cell_size_um == 10000);
    }
}

TEST_CASE("test_eulerian_path_is_a_motif_pattern", "[placement][motif]") {
    // The Eulerian path has one member, spacing_mm, in the range of the other lengths (1 to 100
    // mm), with a default of 10 mm.
    placement::Motif m = placement::Motif();
    placement::Refusal r = placement::Refusal();
    SECTION("a valid spacing is accepted") {
        REQUIRE(placement::parse_motif(
            "{\"pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":5}}", m, r));
        REQUIRE(m.pattern == placement::MotifPattern::kEulerianPath);
        REQUIRE(m.eulerian.spacing_um == 5000);
    }
    SECTION("the bounds of the range are accepted") {
        REQUIRE(placement::parse_motif(
            "{\"pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":1}}", m, r));
        REQUIRE(m.eulerian.spacing_um == 1000);
        REQUIRE(placement::parse_motif(
            "{\"pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":100}}", m, r));
        REQUIRE(m.eulerian.spacing_um == 100000);
    }
    SECTION("an absent spacing takes the default of 10 mm") {
        const placement::Motif d = parse_ok("{\"pattern\":\"eulerian_path\",\"eulerian_path\":{}}");
        REQUIRE(d.pattern == placement::MotifPattern::kEulerianPath);
        REQUIRE(d.eulerian.spacing_um == 10000);
    }
    SECTION("a spacing below 1 mm is refused") {
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":0.5}}", m, r));
        require_refusal(r, placement::RefusalCode::kParameterOutOfRange,
                        "eulerian_path.spacing_mm (0.5 mm) is outside the range 1 to 100 mm");
    }
    SECTION("a spacing above 100 mm is refused") {
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":100.5}}", m, r));
        require_refusal(r, placement::RefusalCode::kParameterOutOfRange,
                        "eulerian_path.spacing_mm (100.5 mm) is outside the range 1 to 100 mm");
    }
    SECTION("four decimals are refused") {
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":5.0001}}", m, r));
        require_refusal(r, placement::RefusalCode::kTooManyDecimals,
                        "eulerian_path.spacing_mm has more than 3 decimals");
    }
    SECTION("a member other than spacing_mm is refused") {
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"eulerian_path\",\"eulerian_path\":{\"step_mm\":5}}", m, r));
        require_refusal(r, placement::RefusalCode::kForeignMember,
                        "step_mm is not a member of eulerian_path");
    }
    SECTION("the object of another pattern is kept and checked") {
        REQUIRE(placement::parse_motif(
            "{\"pattern\":\"eulerian_path\",\"triangulation\":{\"spacing_mm\":5}}", m, r));
        REQUIRE(m.pattern == placement::MotifPattern::kEulerianPath);
        REQUIRE(m.triangulation.spacing_um == 5000);
        REQUIRE_FALSE(placement::parse_motif(
            "{\"pattern\":\"eulerian_path\",\"triangulation\":{\"spacing_mm\":100.5}}", m, r));
        require_refusal_part(r, placement::RefusalCode::kParameterOutOfRange,
                             "triangulation.spacing_mm");
    }
    SECTION("the spool string diameter does not apply to it") {
        REQUIRE(placement::check_string_diameter(eulerian_motif(1000), 5000, r));
    }
}

TEST_CASE("test_motif_refuses_step_below_string_diameter", "[placement][motif]") {
    const placement::Motif m = hatching_motif(45.0, 1000);
    placement::Refusal r = placement::Refusal();
    SECTION("a step below the spool string diameter") {
        REQUIRE_FALSE(placement::check_string_diameter(m, 1500, r));
        require_refusal(r, placement::RefusalCode::kStepBelowStringDiameter,
                        "hatching.step_mm (1 mm) is below the spool string diameter (1.5 mm)");
    }
    SECTION("a step equal to the spool string diameter") {
        REQUIRE(placement::check_string_diameter(m, 1000, r));
    }
}

TEST_CASE("test_motif_refuses_cell_below_min_distance", "[placement][motif]") {
    placement::Refusal r = placement::Refusal();
    SECTION("a hatching step below the layout minimum distance") {
        REQUIRE_FALSE(placement::check_min_distance(hatching_motif(45.0, 2000), 3000, r));
        require_refusal(r, placement::RefusalCode::kCellBelowMinDistance,
                        "hatching.step_mm (2 mm) is below the layout minimum distance (3 mm)");
    }
    SECTION("a triangulation spacing below the layout minimum distance") {
        REQUIRE_FALSE(placement::check_min_distance(triangulation_motif(2000), 3000, r));
        require_refusal(
            r, placement::RefusalCode::kCellBelowMinDistance,
            "triangulation.spacing_mm (2 mm) is below the layout minimum distance (3 mm)");
    }
    SECTION("a polygonal cell size below the layout minimum distance") {
        REQUIRE_FALSE(placement::check_min_distance(
            polygonal_motif(placement::PolygonShape::kSquares, 2000), 3000, r));
        require_refusal(
            r, placement::RefusalCode::kCellBelowMinDistance,
            "polygonal_patterns.cell_size_mm (2 mm) is below the layout minimum distance (3 mm)");
    }
    SECTION("an Eulerian spacing below the layout minimum distance") {
        REQUIRE_FALSE(placement::check_min_distance(eulerian_motif(2000), 3000, r));
        require_refusal(
            r, placement::RefusalCode::kCellBelowMinDistance,
            "eulerian_path.spacing_mm (2 mm) is below the layout minimum distance (3 mm)");
    }
    SECTION("a value equal to the layout minimum distance is accepted") {
        REQUIRE(placement::check_min_distance(hatching_motif(45.0, 3000), 3000, r));
    }
}

TEST_CASE("test_motif_refuses_above_cap", "[placement][motif]") {
    placement::Refusal r = placement::Refusal();
    SECTION("more nails than the layout cap") {
        REQUIRE_FALSE(placement::check_nail_cap(120, 100, r));
        require_refusal(r, placement::RefusalCode::kNailCapExceeded,
                        "the motif needs 120 nails, above the limit of 100");
    }
    SECTION("as many nails as the layout cap") { REQUIRE(placement::check_nail_cap(100, 100, r)); }
}

TEST_CASE("test_motif_refuses_empty_result", "[placement][motif]") {
    placement::MotifPlacement p = placement::MotifPlacement();
    placement::Refusal r = placement::Refusal();
    SECTION("a hatching step with no line across the shape") {
        REQUIRE_FALSE(
            placement::place_motif(square_shape(50.0), hatching_motif(45.0, 100000), 2000, p, r));
        require_refusal(r, placement::RefusalCode::kNoStringFits,
                        "no string of the pattern fits the shape: no line of hatching crosses the "
                        "shape at this step");
    }
    SECTION("a lattice cell with no edge inside the shape") {
        REQUIRE_FALSE(placement::place_motif(
            square_shape(50.0), polygonal_motif(placement::PolygonShape::kSquares, 90000), 2000, p,
            r));
        require_refusal(
            r, placement::RefusalCode::kNoStringFits,
            "no string of the pattern fits the shape: no lattice edge lies inside the shape");
    }
}

TEST_CASE("test_motif_mismatch_names_parameter", "[placement][motif]") {
    const placement::Motif stored = hatching_motif(45.0, 5000);
    placement::Refusal r = placement::Refusal();
    SECTION("the angle differs") {
        REQUIRE_FALSE(placement::check_run_matches(stored, hatching_motif(30.0, 5000), r));
        require_refusal(r, placement::RefusalCode::kParameterMismatch,
                        "the motif was made with angle_deg = 45, the run asks for 30: make a new "
                        "motif in Compute nails");
    }
    SECTION("the step differs") {
        REQUIRE_FALSE(placement::check_run_matches(stored, hatching_motif(45.0, 6000), r));
        require_refusal(r, placement::RefusalCode::kParameterMismatch,
                        "the motif was made with step_mm = 5, the run asks for 6: make a new motif "
                        "in Compute nails");
    }
    SECTION("the same parameters are accepted") {
        REQUIRE(placement::check_run_matches(stored, hatching_motif(45.0, 5000), r));
    }
}

TEST_CASE("test_motif_mismatch_names_pattern", "[placement][motif]") {
    placement::Refusal r = placement::Refusal();
    SECTION("a triangulation run on a hatching motif") {
        REQUIRE_FALSE(placement::check_run_matches(hatching_motif(45.0, 5000),
                                                   triangulation_motif(10000), r));
        require_refusal(r, placement::RefusalCode::kMotifOfOtherPattern,
                        "the layout is the motif of hatching, not of triangulation");
    }
    SECTION("a hatching run on a triangulation motif") {
        REQUIRE_FALSE(placement::check_run_matches(triangulation_motif(10000),
                                                   hatching_motif(45.0, 5000), r));
        require_refusal(r, placement::RefusalCode::kMotifOfOtherPattern,
                        "the layout is the motif of triangulation, not of hatching");
    }
}

TEST_CASE("test_motif_mismatch_eulerian_spacing", "[placement][motif]") {
    placement::Refusal r = placement::Refusal();
    SECTION("the spacing differs") {
        REQUIRE_FALSE(placement::check_run_matches(eulerian_motif(5000), eulerian_motif(6000), r));
        require_refusal(r, placement::RefusalCode::kParameterMismatch,
                        "the motif was made with spacing_mm = 5, the run asks for 6: make a new "
                        "motif in Compute nails");
    }
    SECTION("the same spacing is accepted") {
        REQUIRE(placement::check_run_matches(eulerian_motif(5000), eulerian_motif(5000), r));
    }
    SECTION("a hatching run on an Eulerian motif") {
        REQUIRE_FALSE(
            placement::check_run_matches(eulerian_motif(5000), hatching_motif(45.0, 5000), r));
        require_refusal(r, placement::RefusalCode::kMotifOfOtherPattern,
                        "the layout is the motif of eulerian_path, not of hatching");
    }
}

// ---- Placement of the four patterns (research R-03 to R-07) ----

TEST_CASE("test_hatching_lines_are_centered_and_step_apart", "[placement][motif]") {
    // The 50 mm solid square of quickstart Q-1 (the layout's 40 outline nails of spec US1 are the
    // run's input, not the placement's), with a 5 mm step and a 2 mm minimum distance.
    SECTION("horizontal lines") {
        const placement::MotifPlacement p =
            place_ok(square_shape(50.0), hatching_motif(0.0, 5000), 2000);
        REQUIRE(p.dropped_lines == 0);
        REQUIRE(p.nails.size() == 20);
        const std::vector<double> lines = line_offsets(p, 0.0);
        REQUIRE(lines.size() == 10);
        require_lines_centered_and_step_apart(lines, 5000.0);
        // Each line joins the left side and the right side of the square.
        for (std::size_t i = 0; i < p.nails.size(); ++i)
            REQUIRE((p.nails[i].x_um == 25000 || p.nails[i].x_um == -25000));
    }
    SECTION("lines at 45 degrees") {
        const placement::MotifPlacement p =
            place_ok(square_shape(50.0), hatching_motif(45.0, 5000), 2000);
        REQUIRE(p.dropped_lines == 0);
        REQUIRE(p.nails.size() == 28);
        const std::vector<double> lines = line_offsets(p, 45.0);
        REQUIRE(lines.size() == 14);
        require_lines_centered_and_step_apart(lines, 5000.0);
    }
}

TEST_CASE("test_hatching_parts_stop_at_holes", "[placement][motif]") {
    // A 10 mm hole at the center. The lines at -2.5 mm and 2.5 mm cross it, and each gives two
    // parts.
    placement::SolidShape shape = square_shape(50.0);
    shape.holes.push_back(rectangle(-5.0, -5.0, 5.0, 5.0));
    const placement::MotifPlacement p = place_ok(shape, hatching_motif(0.0, 5000), 2000);
    REQUIRE(p.dropped_lines == 0);
    REQUIRE(p.edges.size() == 12);
    REQUIRE(p.nails.size() == 24);
    // No nail lies inside the hole.
    for (std::size_t i = 0; i < p.nails.size(); ++i)
        REQUIRE_FALSE((abs64(p.nails[i].x_um) < 5000 && abs64(p.nails[i].y_um) < 5000));
    // The two lines that cross the hole end at x = -5 mm and x = 5 mm on each side of it.
    std::size_t at_hole_sides = 0;
    for (std::size_t i = 0; i < p.nails.size(); ++i) {
        if (abs64(p.nails[i].y_um) == 2500 && abs64(p.nails[i].x_um) == 5000)
            ++at_hole_sides;
    }
    REQUIRE(at_hole_sides == 4);
    // No string crosses the hole: the middle of each string lies outside it.
    for (std::size_t i = 0; i < p.edges.size(); ++i) {
        const placement::MotifNail &a = p.nails[p.edges[i].from];
        const placement::MotifNail &b = p.nails[p.edges[i].to];
        const std::int64_t mx = (a.x_um + b.x_um) / 2;
        const std::int64_t my = (a.y_um + b.y_um) / 2;
        REQUIRE_FALSE((abs64(mx) < 5000 && abs64(my) < 5000));
    }
}

TEST_CASE("test_hatching_drops_short_parts", "[placement][motif]") {
    // A hole from x = -24 mm to 20 mm, from y = -10 mm to 10 mm. The lines at -7.5, -2.5, 2.5
    // and 7.5 mm cross it, and each of them leaves a 1 mm part on the left (dropped, below the 2 mm
    // minimum) and a 5 mm part on the right.
    placement::SolidShape shape = square_shape(50.0);
    shape.holes.push_back(rectangle(-24.0, -10.0, 20.0, 10.0));
    const placement::MotifPlacement p = place_ok(shape, hatching_motif(0.0, 5000), 2000);
    REQUIRE(p.dropped_lines == 4);
    REQUIRE(p.edges.size() == 10);
    REQUIRE(p.nails.size() == 20);
    // On the four lines that cross the hole, only the right part is kept.
    for (std::size_t i = 0; i < p.nails.size(); ++i) {
        if (abs64(p.nails[i].y_um) <= 7500)
            REQUIRE((p.nails[i].x_um == 20000 || p.nails[i].x_um == 25000));
    }
}

TEST_CASE("test_triangulation_ignores_image_density", "[placement][motif]") {
    // The placement takes the outline and the spacing only, so the nail density follows the spacing
    // alone.
    const placement::MotifPlacement p =
        place_ok(square_shape(50.0), triangulation_motif(10000), 2000);
    // The perimeter is 200 mm, so the outline has at least 20 nails at 10 mm, corners included.
    std::size_t outline_nails = 0;
    for (std::size_t i = 0; i < p.nails.size(); ++i) {
        if (on_square_outline(p.nails[i]))
            ++outline_nails;
    }
    REQUIRE(outline_nails >= 20);
    // The mean distance to the nearest other nail is about the spacing.
    REQUIRE(p.nails.size() >= 20);
    double sum = 0.0;
    for (std::size_t i = 0; i < p.nails.size(); ++i) {
        double best = 1e300;
        for (std::size_t j = 0; j < p.nails.size(); ++j) {
            if (i == j)
                continue;
            const double dx = static_cast<double>(p.nails[j].x_um - p.nails[i].x_um);
            const double dy = static_cast<double>(p.nails[j].y_um - p.nails[i].y_um);
            best = std::min(best, std::sqrt(dx * dx + dy * dy));
        }
        sum += best;
    }
    const double mean = sum / static_cast<double>(p.nails.size());
    REQUIRE(mean >= 0.5 * 10000.0);
    REQUIRE(mean <= 1.5 * 10000.0);
}

TEST_CASE("test_triangulation_outline_sides_are_edges", "[placement][motif]") {
    const placement::MotifPlacement p =
        place_ok(square_shape(50.0), triangulation_motif(10000), 2000);
    // Each side of the square: an edge joins every two consecutive nails of that side (FR-005).
    std::size_t pairs = 0;
    for (int side = 0; side < 4; ++side) {
        const std::vector<std::uint32_t> ids = side_nails(p, side);
        for (std::size_t i = 0; i + 1 < ids.size(); ++i) {
            REQUIRE(has_edge(p, ids[i], ids[i + 1]));
            ++pairs;
        }
    }
    REQUIRE(pairs >= 20);
}

namespace {

// True when a nail of the placement lies at these micrometers.
bool has_nail_at(const placement::MotifPlacement &p, std::int64_t x_um, std::int64_t y_um) {
    for (std::size_t i = 0; i < p.nails.size(); ++i) {
        if (p.nails[i].x_um == x_um && p.nails[i].y_um == y_um)
            return true;
    }
    return false;
}

// Requires every edge of the placement to be at least min_um long. The edges of an Eulerian
// placement join the consecutive nails of each cycle, the closing pair included.
void require_edges_at_least(const placement::MotifPlacement &p, double min_um) {
    REQUIRE_FALSE(p.edges.empty());
    for (std::size_t i = 0; i < p.edges.size(); ++i)
        REQUIRE(edge_length_um(p, p.edges[i]) >= min_um);
}

} // namespace

TEST_CASE("test_eulerian_path_places_the_outline_nails", "[placement][motif]") {
    // The outline generator of the triangulation: every corner, and each side cut into floor(L /
    // spacing) parts. The 50 mm square at 10 mm has 5 nails a side, 20 in all, corners included.
    const placement::MotifPlacement p = place_ok(square_shape(50.0), eulerian_motif(10000), 2000);
    REQUIRE(p.nails.size() == 20);
    REQUIRE(p.dropped_lines == 0);
    for (std::size_t i = 0; i < p.nails.size(); ++i)
        REQUIRE(on_square_outline(p.nails[i]));
    REQUIRE(has_nail_at(p, -25000, -25000));
    REQUIRE(has_nail_at(p, 25000, -25000));
    REQUIRE(has_nail_at(p, 25000, 25000));
    REQUIRE(has_nail_at(p, -25000, 25000));
    // One edge joins each two consecutive nails of the cycle, the last one closing it.
    REQUIRE(p.edges.size() == 20);
    for (int side = 0; side < 4; ++side) {
        const std::vector<std::uint32_t> ids = side_nails(p, side);
        for (std::size_t i = 0; i + 1 < ids.size(); ++i)
            REQUIRE(has_edge(p, ids[i], ids[i + 1]));
    }
}

TEST_CASE("test_eulerian_path_long_spacing_keeps_the_far_corners", "[placement][motif]") {
    // A spacing above the side length keeps only the corners at least the spacing apart: the two
    // diagonal corners, 70.7 mm apart, joined by one string.
    const placement::MotifPlacement p = place_ok(square_shape(50.0), eulerian_motif(60000), 2000);
    REQUIRE(p.nails.size() == 2);
    REQUIRE(p.edges.size() == 1);
    REQUIRE(has_nail_at(p, -25000, -25000));
    REQUIRE(has_nail_at(p, 25000, 25000));
}

TEST_CASE("test_eulerian_path_places_hole_outlines", "[placement][motif]") {
    // A hole is a cycle of its own, cut the same way: its 10 mm sides give one nail each, at its
    // corners. The square gives 20 nails and the hole 4.
    placement::SolidShape shape = square_shape(50.0);
    shape.holes.push_back(rectangle(-5.0, -5.0, 5.0, 5.0));
    const placement::MotifPlacement p = place_ok(shape, eulerian_motif(10000), 2000);
    REQUIRE(p.nails.size() == 24);
    REQUIRE(p.edges.size() == 24);
    REQUIRE(has_nail_at(p, -5000, -5000));
    REQUIRE(has_nail_at(p, 5000, -5000));
    REQUIRE(has_nail_at(p, 5000, 5000));
    REQUIRE(has_nail_at(p, -5000, 5000));
}

TEST_CASE("test_eulerian_step_keeps_consecutive_nails_apart", "[placement][motif]") {
    // A 10 mm square with a 0.4 mm step on its bottom side. The 0.4 mm side keeps its start corner
    // (4, 0) only, and the corner (4, 0.4) lies 0.4 mm from it: that corner is dropped (spacing and
    // minimum distance 1 mm).
    const Point corners[6] = {{0.0, 0.0},  {4.0, 0.0},   {4.0, 0.4},
                              {10.0, 0.4}, {10.0, 10.0}, {0.0, 10.0}};
    placement::SolidShape shape;
    shape.outers.push_back(std::vector<Point>(corners, corners + 6));
    const placement::MotifPlacement p = place_ok(shape, eulerian_motif(1000), 1000);
    require_edges_at_least(p, 1000.0);
    REQUIRE(p.edges.size() == p.nails.size());
    REQUIRE(has_nail_at(p, 4000, 0));
    REQUIRE_FALSE(has_nail_at(p, 4000, 400));
}

TEST_CASE("test_eulerian_step_with_hole_keeps_consecutive_nails_apart", "[placement][motif]") {
    // The step of the previous test and a 2 mm hole. The hole has 8 nails, 1 mm apart, and each
    // cycle closes on its own.
    const Point corners[6] = {{0.0, 0.0},  {4.0, 0.0},   {4.0, 0.4},
                              {10.0, 0.4}, {10.0, 10.0}, {0.0, 10.0}};
    placement::SolidShape shape;
    shape.outers.push_back(std::vector<Point>(corners, corners + 6));
    shape.holes.push_back(rectangle(6.0, 3.0, 8.0, 5.0));
    const placement::MotifPlacement p = place_ok(shape, eulerian_motif(1000), 1000);
    require_edges_at_least(p, 1000.0);
    REQUIRE(p.edges.size() == p.nails.size());
    REQUIRE_FALSE(has_nail_at(p, 4000, 400));
    REQUIRE(has_nail_at(p, 6000, 3000));
}

TEST_CASE("test_eulerian_closing_pair_keeps_nails_apart", "[placement][motif]") {
    // A notch on the left side. The nail (0.4, 5) lies 0.4 mm from (0, 5), so it is dropped. The
    // last nail, (0.4, 0), lies 0.4 mm from the first corner (0, 0), so it is dropped too: the
    // closing edge joins (0, 0) to (0.4, 1).
    const Point corners[7] = {{0.0, 0.0}, {10.0, 0.0}, {10.0, 10.0}, {0.0, 10.0},
                              {0.0, 5.0}, {0.4, 5.0},  {0.4, 0.0}};
    placement::SolidShape shape;
    shape.outers.push_back(std::vector<Point>(corners, corners + 7));
    const placement::MotifPlacement p = place_ok(shape, eulerian_motif(1000), 1000);
    require_edges_at_least(p, 1000.0);
    REQUIRE_FALSE(has_nail_at(p, 400, 0));
    REQUIRE(has_nail_at(p, 0, 0));
    REQUIRE(has_edge(p, 0, static_cast<std::uint32_t>(p.nails.size() - 1)));
}

TEST_CASE("test_eulerian_sides_at_least_spacing_keep_all_nails", "[placement][motif]") {
    // A 30 mm by 20 mm rectangle at 5 mm: every side is at least the spacing, so no nail is
    // dropped. The nails follow the cycle from the first corner, as they did before the minimum
    // distance rule.
    const Point corners[4] = {{0.0, 0.0}, {30.0, 0.0}, {30.0, 20.0}, {0.0, 20.0}};
    placement::SolidShape shape;
    shape.outers.push_back(std::vector<Point>(corners, corners + 4));
    const placement::MotifPlacement p = place_ok(shape, eulerian_motif(5000), 2000);
    const std::int64_t expected[20][2] = {
        {0, 0},         {5000, 0},      {10000, 0},     {15000, 0},     {20000, 0},
        {25000, 0},     {30000, 0},     {30000, 5000},  {30000, 10000}, {30000, 15000},
        {30000, 20000}, {25000, 20000}, {20000, 20000}, {15000, 20000}, {10000, 20000},
        {5000, 20000},  {0, 20000},     {0, 15000},     {0, 10000},     {0, 5000}};
    REQUIRE(p.nails.size() == 20);
    for (std::size_t i = 0; i < 20; ++i) {
        REQUIRE(p.nails[i].x_um == expected[i][0]);
        REQUIRE(p.nails[i].y_um == expected[i][1]);
    }
    require_edges_at_least(p, 5000.0);
}

TEST_CASE("test_eulerian_side_equal_to_spacing_keeps_its_nails", "[placement][motif]") {
    // A 10 mm by 30 mm rectangle at 10 mm. The 10 mm sides keep one nail each, and the corners lie
    // exactly 10 mm apart, which is not nearer than the spacing.
    const Point corners[4] = {{0.0, 0.0}, {10.0, 0.0}, {10.0, 30.0}, {0.0, 30.0}};
    placement::SolidShape shape;
    shape.outers.push_back(std::vector<Point>(corners, corners + 4));
    const placement::MotifPlacement p = place_ok(shape, eulerian_motif(10000), 2000);
    const std::int64_t expected[8][2] = {{0, 0},         {10000, 0}, {10000, 10000}, {10000, 20000},
                                         {10000, 30000}, {0, 30000}, {0, 20000},     {0, 10000}};
    REQUIRE(p.nails.size() == 8);
    for (std::size_t i = 0; i < 8; ++i) {
        REQUIRE(p.nails[i].x_um == expected[i][0]);
        REQUIRE(p.nails[i].y_um == expected[i][1]);
    }
    require_edges_at_least(p, 10000.0);
}

TEST_CASE("test_squares_spacing_equals_cell_size", "[placement][motif]") {
    const placement::MotifPlacement p = place_ok(
        square_shape(50.0), polygonal_motif(placement::PolygonShape::kSquares, 10000), 2000);
    // The nodes at -20, -10, 0, 10 and 20 mm on each axis lie in the square: 5 by 5 nodes give 40
    // edges between them.
    std::size_t inside = 0;
    for (std::size_t i = 0; i < p.edges.size(); ++i) {
        REQUIRE(std::fabs(edge_length_um(p, p.edges[i]) - 10000.0) <= 1.0);
        const placement::MotifNail &a = p.nails[p.edges[i].from];
        const placement::MotifNail &b = p.nails[p.edges[i].to];
        if (abs64(a.x_um) <= 25000 && abs64(a.y_um) <= 25000 && abs64(b.x_um) <= 25000 &&
            abs64(b.y_um) <= 25000)
            ++inside;
    }
    REQUIRE(inside == 40);
    // A node lies at the center of the lattice (research R-07).
    REQUIRE(has_node_at_center(p));
}

TEST_CASE("test_diamonds_edge_within_one_micrometer", "[placement][motif]") {
    const placement::MotifPlacement p = place_ok(
        square_shape(50.0), polygonal_motif(placement::PolygonShape::kDiamonds, 10000), 2000);
    REQUIRE_FALSE(p.edges.empty());
    for (std::size_t i = 0; i < p.edges.size(); ++i)
        REQUIRE(std::fabs(edge_length_um(p, p.edges[i]) - 10000.0) <= 1.0);
    REQUIRE(has_node_at_center(p));
}

TEST_CASE("test_honeycomb_edge_equals_cell_size", "[placement][motif]") {
    const placement::MotifPlacement p = place_ok(
        square_shape(50.0), polygonal_motif(placement::PolygonShape::kHoneycomb, 10000), 2000);
    REQUIRE_FALSE(p.edges.empty());
    for (std::size_t i = 0; i < p.edges.size(); ++i)
        REQUIRE(std::fabs(edge_length_um(p, p.edges[i]) - 10000.0) <= 1.0);
}

TEST_CASE("test_motif_is_deterministic", "[placement][motif]") {
    SECTION("hatching") {
        const placement::SolidShape shape = square_shape(50.0);
        const placement::Motif m = hatching_motif(45.0, 5000);
        REQUIRE(same_placement(place_ok(shape, m, 2000), place_ok(shape, m, 2000)));
    }
    SECTION("triangulation") {
        const placement::SolidShape shape = square_shape(50.0);
        const placement::Motif m = triangulation_motif(10000);
        REQUIRE(same_placement(place_ok(shape, m, 2000), place_ok(shape, m, 2000)));
    }
    SECTION("honeycomb") {
        const placement::SolidShape shape = square_shape(50.0);
        const placement::Motif m = polygonal_motif(placement::PolygonShape::kHoneycomb, 10000);
        REQUIRE(same_placement(place_ok(shape, m, 2000), place_ok(shape, m, 2000)));
    }
}

// ---- An image of several outer rings is placed as a whole (R-03, R-07) ----

// Two 20 mm squares, one at the origin and one at (30, 30), in mm: the image two_squares of the reference vectors.
// Its bounding box over both outer rings is [0, 50] by [0, 50], so its center is (25, 25).
placement::SolidShape two_squares() {
    placement::SolidShape shape;
    shape.outers.push_back(rectangle(0.0, 0.0, 20.0, 20.0));
    shape.outers.push_back(rectangle(30.0, 30.0, 50.0, 50.0));
    return shape;
}

bool within_um(std::int64_t v, std::int64_t low, std::int64_t high) { return v >= low && v <= high; }

// True when the nail lies in one of the two squares of two_squares(), with a tolerance of 1 um.
bool in_two_squares(const placement::MotifNail &n) {
    const bool first = within_um(n.x_um, -1, 20001) && within_um(n.y_um, -1, 20001);
    const bool second = within_um(n.x_um, 29999, 50001) && within_um(n.y_um, 29999, 50001);
    return first || second;
}

TEST_CASE("test_hatching_of_two_outer_rings_shares_one_family", "[placement][motif]") {
    // 7 mm step: the box height is 50 mm, so 7 lines centered on y = 25 mm, at 4, 11, 18, 25, 32, 39 and 46 mm. The
    // lines at 4, 11 and 18 cross the first square and those at 32, 39 and 46 cross the second one. A family of its
    // own for each square would put 2 lines on each square.
    const placement::MotifPlacement p = place_ok(two_squares(), hatching_motif(0.0, 7000), 2000);
    REQUIRE(p.nails.size() == 12);
    REQUIRE(p.edges.size() == 6);
    std::vector<std::int64_t> ys;
    for (std::size_t i = 0; i < p.nails.size(); ++i)
        ys.push_back(p.nails[i].y_um);
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    const std::int64_t expected[6] = {4000, 11000, 18000, 32000, 39000, 46000};
    REQUIRE(ys == std::vector<std::int64_t>(expected, expected + 6));
    for (std::size_t i = 0; i < p.nails.size(); ++i)
        REQUIRE(in_two_squares(p.nails[i]));
}

TEST_CASE("test_hatching_of_two_outer_rings_stops_at_a_hole", "[placement][motif]") {
    // A hole in the second square cuts the three lines that cross it in two parts each (the even-odd rule over all
    // the rings): the line at 39 mm crosses the hole [35, 45] in x, so it gives two parts, the others one.
    placement::SolidShape shape = two_squares();
    shape.holes.push_back(rectangle(35.0, 35.0, 45.0, 45.0));
    const placement::MotifPlacement p = place_ok(shape, hatching_motif(0.0, 7000), 2000);
    REQUIRE(p.edges.size() == 7);
    REQUIRE(p.nails.size() == 14);
}

TEST_CASE("test_polygonal_of_two_outer_rings_shares_one_lattice", "[placement][motif]") {
    // One lattice of 10 mm squares centered on (25, 25) mm has its nodes at 5, 15, 25, 35 and 45 mm. The first square
    // holds the nodes at 5 and 15 in x and y, the second one those at 35 and 45: 4 nails and 4 edges in each.
    const placement::MotifPlacement p =
        place_ok(two_squares(), polygonal_motif(placement::PolygonShape::kSquares, 10000), 2000);
    REQUIRE(p.nails.size() == 8);
    REQUIRE(p.edges.size() == 8);
    for (std::size_t i = 0; i < p.nails.size(); ++i) {
        const std::int64_t x = p.nails[i].x_um, y = p.nails[i].y_um;
        REQUIRE((x == 5000 || x == 15000 || x == 35000 || x == 45000));
        REQUIRE((y == 5000 || y == 15000 || y == 35000 || y == 45000));
    }
}

TEST_CASE("test_triangulation_of_two_outer_rings_is_one_refinement", "[placement][motif]") {
    // 10 mm spacing: each 20 mm square gets 8 outline nails, every corner included. The nails of the refinement lie in
    // the squares and not in the gap between them, and the sides of each outline between two consecutive nails are
    // edges.
    const placement::SolidShape shape = two_squares();
    const placement::MotifPlacement p = place_ok(shape, triangulation_motif(10000), 2000);
    for (std::size_t i = 0; i < p.nails.size(); ++i)
        REQUIRE(in_two_squares(p.nails[i]));
    const std::int64_t offsets[2] = {0, 30000};
    for (int s = 0; s < 2; ++s) {
        const std::int64_t o = offsets[s];
        const std::int64_t ring[8][2] = {{0, 0},     {10000, 0},     {20000, 0},     {20000, 10000},
                                         {20000, 20000}, {10000, 20000}, {0, 20000}, {0, 10000}};
        std::vector<std::size_t> found;
        for (int k = 0; k < 8; ++k) {
            bool present = false;
            for (std::size_t i = 0; i < p.nails.size(); ++i) {
                if (p.nails[i].x_um == o + ring[k][0] && p.nails[i].y_um == o + ring[k][1]) {
                    found.push_back(i);
                    present = true;
                }
            }
            REQUIRE(present);
        }
        for (int k = 0; k < 8; ++k)
            REQUIRE(has_edge(p, static_cast<std::uint32_t>(found[static_cast<std::size_t>(k)]),
                             static_cast<std::uint32_t>(found[static_cast<std::size_t>((k + 1) % 8)])));
    }
    REQUIRE(same_placement(p, place_ok(shape, triangulation_motif(10000), 2000)));
}
