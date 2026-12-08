// Pattern strings of the vector mode (spec 010, FR-002, FR-003, FR-005, FR-008, FR-019 b, FR-020): the hatching
// strings, the lattice strings, the triangulation and the outline strings, built from the nails of a layout.
// The tests use hand-made nails and the admissibility table of path/admissibility.hpp, and they check the result
// through the public functions only. The reference helpers (distance, point in polygon, admissibility of a chord)
// are written here in double, without calls into the module.
//
// The file fails to build until placement/motif.hpp (T011) and path/vector_pattern.hpp (T031a, T033 to T035) exist.
// Expected types: placement::Nail {index, x_um, y_um}, placement::Edge {from, to, length_um} and
// placement::Graph {nodes, edges}, all in micrometres. path::PatternString {from, to, length_um}, path::PatternStrings
// {strings, refused, left_out} and path::StringRules {region, table, min_distance_um}, with the functions used below.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "path/admissibility.hpp"
#include "path/geometry.hpp"
#include "path/vector_pattern.hpp"
#include "placement/motif.hpp"

namespace {

namespace path = loomora::path;
namespace placement = loomora::placement;

using loomora::path::AdmissibilityInput;
using loomora::path::AdmissibilityTable;
using loomora::path::NailGeometry;
using loomora::path::PatternString;
using loomora::path::PatternStrings;
using loomora::path::Point;
using loomora::path::RegionGeometry;
using loomora::path::Rotation;
using loomora::path::StringRules;
using loomora::path::kClockwise;
using loomora::path::kCounterClockwise;

const std::int64_t kNailRadiusUm = 500;      // nail radius, half the nail diameter
const std::int64_t kStringDiameterUm = 200;  // spool string diameter (0.2 mm)
const std::int64_t kMinDistanceUm = 2000;    // layout minimum distance (2 mm)
const std::size_t kBuildChunk = 64;          // nail pairs computed per build step
const double kToleranceUm = 1.0;             // outline contact tolerance (research R-13)

using NailPair = std::pair<std::size_t, std::size_t>;
using NailPairSet = std::set<NailPair>;

// ---- layout values ----

NailPair unordered(std::size_t a, std::size_t b) { return a < b ? NailPair(a, b) : NailPair(b, a); }

NailPairSet pair_set(const std::vector<NailPair> &pairs) {
    NailPairSet set;
    for (std::size_t k = 0; k < pairs.size(); ++k) {
        set.insert(unordered(pairs[k].first, pairs[k].second));
    }
    return set;
}

NailPairSet string_pairs(const std::vector<PatternString> &strings) {
    NailPairSet set;
    for (std::size_t k = 0; k < strings.size(); ++k) {
        set.insert(unordered(strings[k].from, strings[k].to));
    }
    return set;
}

NailPairSet edge_pairs(const placement::Graph &graph) {
    NailPairSet set;
    for (std::size_t k = 0; k < graph.edges.size(); ++k) {
        set.insert(unordered(graph.edges[k].from, graph.edges[k].to));
    }
    return set;
}

// The points as nails, numbered by position.
std::vector<placement::Nail> nails_of(const std::vector<Point> &points) {
    std::vector<placement::Nail> nails;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const placement::Nail nail = {i, points[i].x, points[i].y};
        nails.push_back(nail);
    }
    return nails;
}

// Length of the segment between two points, rounded to whole micrometres.
std::int64_t length_um(const Point &a, const Point &b) {
    const double dx = static_cast<double>(b.x - a.x);
    const double dy = static_cast<double>(b.y - a.y);
    return static_cast<std::int64_t>(std::floor(std::sqrt(dx * dx + dy * dy) + 0.5));
}

// The points as the nodes of a graph, and the index pairs as its edges.
placement::Graph graph_of(const std::vector<Point> &points, const std::vector<NailPair> &pairs) {
    placement::Graph graph;
    graph.nodes = nails_of(points);
    for (std::size_t k = 0; k < pairs.size(); ++k) {
        const std::size_t from = pairs[k].first;
        const std::size_t to = pairs[k].second;
        const placement::Edge edge = {from, to, length_um(points[from], points[to])};
        graph.edges.push_back(edge);
    }
    return graph;
}

// Points spaced evenly along the sides of a square, counter-clockwise from (0, 0). Each side holds per_side
// points, starting at its own corner, so per_side 1 gives the four corners.
std::vector<Point> square_outline_points(std::int64_t side_um, std::size_t per_side) {
    const std::int64_t step_um = side_um / static_cast<std::int64_t>(per_side);
    const Point corners[4] = {Point{0, 0}, Point{side_um, 0}, Point{side_um, side_um}, Point{0, side_um}};
    const std::int64_t dx[4] = {1, 0, -1, 0};
    const std::int64_t dy[4] = {0, 1, 0, -1};
    std::vector<Point> points;
    for (std::size_t side = 0; side < 4; ++side) {
        for (std::size_t t = 0; t < per_side; ++t) {
            const std::int64_t along_um = step_um * static_cast<std::int64_t>(t);
            const Point p = {corners[side].x + dx[side] * along_um, corners[side].y + dy[side] * along_um};
            points.push_back(p);
        }
    }
    return points;
}

RegionGeometry square_region(std::int64_t side_um) {
    RegionGeometry region;
    region.outline = square_outline_points(side_um, 1);
    return region;
}

// The C-shaped solid (K-3): a 50 mm square with a notch open to the right, from (10, 10) to (50, 40) mm.
// Counter-clockwise from (0, 0).
std::vector<Point> c_vertices() {
    std::vector<Point> vertices;
    vertices.push_back(Point{0, 0});
    vertices.push_back(Point{50000, 0});
    vertices.push_back(Point{50000, 10000});
    vertices.push_back(Point{10000, 10000});
    vertices.push_back(Point{10000, 40000});
    vertices.push_back(Point{50000, 40000});
    vertices.push_back(Point{50000, 50000});
    vertices.push_back(Point{0, 50000});
    return vertices;
}

RegionGeometry c_region() {
    RegionGeometry region;
    region.outline = c_vertices();
    return region;
}

// Each vertex of the C-shape followed by the midpoint of the side that starts there: 16 nails in outline order.
std::vector<Point> c_outline_points() {
    const std::vector<Point> vertices = c_vertices();
    std::vector<Point> points;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const Point &a = vertices[i];
        const Point &b = vertices[(i + 1) % vertices.size()];
        points.push_back(a);
        points.push_back(Point{(a.x + b.x) / 2, (a.y + b.y) / 2});
    }
    return points;
}

// Ten horizontal lines 5 mm apart, each from the left side to the right side of the 50 mm square. Line k has its
// ends in nails 2k and 2k + 1.
std::vector<Point> hatching_points() {
    std::vector<Point> points;
    for (std::int64_t k = 0; k < 10; ++k) {
        const std::int64_t y_um = 2500 + 5000 * k;
        points.push_back(Point{0, y_um});
        points.push_back(Point{50000, y_um});
    }
    return points;
}

std::vector<NailPair> hatching_parts() {
    std::vector<NailPair> parts;
    for (std::size_t k = 0; k < 10; ++k) {
        parts.push_back(NailPair(2 * k, 2 * k + 1));
    }
    return parts;
}

// ---- admissibility (FR-002) ----

// The admissibility table of the nails, built in the chunks of the module.
std::unique_ptr<AdmissibilityTable> build_table(const std::vector<placement::Nail> &nails,
                                                const RegionGeometry &region) {
    AdmissibilityInput input;
    input.region = region;
    for (std::size_t i = 0; i < nails.size(); ++i) {
        NailGeometry nail = NailGeometry();
        nail.centre = Point{nails[i].x_um, nails[i].y_um};
        nail.radius = kNailRadiusUm;
        input.nails.push_back(nail);
    }
    input.string_diameter = kStringDiameterUm;
    input.min_step = kMinDistanceUm;
    std::unique_ptr<AdmissibilityTable> table(new AdmissibilityTable(input));
    while (!table->build_step(kBuildChunk)) {}
    return table;
}

// True when some winding pair admits the string from nail i to nail j.
bool chord_admissible(const AdmissibilityTable &table, std::size_t i, std::size_t j) {
    const Rotation windings[2] = {kClockwise, kCounterClockwise};
    for (std::size_t a = 0; a < 2; ++a) {
        for (std::size_t b = 0; b < 2; ++b) {
            if (table.admissible(i, windings[a], j, windings[b])) {
                return true;
            }
        }
    }
    return false;
}

// ---- reference geometry in double (no module call) ----

// Distance from (px, py) to the segment from (ax, ay) to (bx, by).
double distance_to_segment(double px, double py, double ax, double ay, double bx, double by) {
    const double dx = bx - ax;
    const double dy = by - ay;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0.0;
    t = std::max(0.0, std::min(1.0, t));
    const double cx = ax + t * dx - px;
    const double cy = ay + t * dy - py;
    return std::sqrt(cx * cx + cy * cy);
}

// True when (x, y) lies inside the polygon or within the outline tolerance of its boundary (ray casting).
bool inside_or_on(const std::vector<Point> &polygon, double x, double y) {
    const std::size_t n = polygon.size();
    bool inside = false;
    for (std::size_t i = 0, j = n - 1; i < n; j = i, ++i) {
        const double ax = static_cast<double>(polygon[j].x);
        const double ay = static_cast<double>(polygon[j].y);
        const double bx = static_cast<double>(polygon[i].x);
        const double by = static_cast<double>(polygon[i].y);
        if (distance_to_segment(x, y, ax, ay, bx, by) <= kToleranceUm) {
            return true;
        }
        if ((by > y) != (ay > y) && x < (ax - bx) * (y - by) / (ay - by) + bx) {
            inside = !inside;
        }
    }
    return inside;
}

} // namespace

TEST_CASE("test_hatching_strings_join_two_nails", "[path]") {
    // Spec US1, scenario 1: the lines of a 50 mm square, 5 mm apart, each joins its two end nails.
    const RegionGeometry region = square_region(50000);
    const placement::Graph lines = graph_of(hatching_points(), hatching_parts());
    const std::unique_ptr<AdmissibilityTable> table = build_table(lines.nodes, region);
    const StringRules rules = {region, *table, kMinDistanceUm};

    const PatternStrings result = path::hatching_strings(lines, rules);

    REQUIRE(result.strings.size() == 10u);
    CHECK(result.refused == 0u);
    CHECK(result.left_out == 0u);
    CHECK(string_pairs(result.strings) == edge_pairs(lines));
    for (std::size_t k = 0; k < result.strings.size(); ++k) {
        CHECK(result.strings[k].from != result.strings[k].to);
        CHECK(result.strings[k].length_um == 50000);
    }
}

TEST_CASE("test_lattice_edges_inside_shape_only", "[path]") {
    // The C-shaped solid. Of the five lattice edges, the two that cross the notch are not drawn: the edge from
    // nail 1 to nail 2 and the diagonal from nail 0 to nail 2. The three edges inside the arms are the strings.
    const RegionGeometry region = c_region();
    const std::vector<Point> corners = {Point{5000, 5000}, Point{40000, 5000}, Point{40000, 45000}, Point{5000, 45000}};
    const std::vector<NailPair> lattice_pairs = {NailPair(0, 1), NailPair(1, 2), NailPair(2, 3), NailPair(3, 0),
                                                 NailPair(0, 2)};
    const placement::Graph lattice = graph_of(corners, lattice_pairs);
    const std::vector<placement::Nail> nails = nails_of(corners);
    const std::unique_ptr<AdmissibilityTable> table = build_table(nails, region);
    const StringRules rules = {region, *table, kMinDistanceUm};

    const PatternStrings result = path::lattice_strings(lattice, nails, rules);

    const NailPairSet expected = pair_set({NailPair(0, 1), NailPair(2, 3), NailPair(0, 3)});
    REQUIRE(result.strings.size() == 3u);
    CHECK(string_pairs(result.strings) == expected);
    CHECK(result.left_out == 0u);
}

TEST_CASE("test_missing_end_nail_leaves_string_out", "[path]") {
    // The lattice has a third node at (30 mm, 10 mm), and the layout has no nail there (FR-008).
    const RegionGeometry region = square_region(50000);
    const std::vector<Point> layout = {Point{10000, 10000}, Point{20000, 10000}};
    const std::vector<placement::Nail> nails = nails_of(layout);
    const std::vector<Point> lattice_nodes = {Point{10000, 10000}, Point{20000, 10000}, Point{30000, 10000}};
    const placement::Graph lattice = graph_of(lattice_nodes, {NailPair(0, 1), NailPair(1, 2)});
    const std::unique_ptr<AdmissibilityTable> table = build_table(nails, region);
    const StringRules rules = {region, *table, kMinDistanceUm};

    const PatternStrings result = path::lattice_strings(lattice, nails, rules);

    const NailPairSet expected = pair_set({NailPair(0, 1)});
    REQUIRE(result.strings.size() == 1u);
    CHECK(string_pairs(result.strings) == expected);
    CHECK(result.strings[0].length_um == 10000);
    CHECK(result.left_out == 1u);
    CHECK(result.refused == 0u);
}

TEST_CASE("test_outline_sides_join_consecutive_nails", "[path]") {
    // Outer outline: 40 nails on a 50 mm square, 5 mm apart, corners included (nails 0 to 39, US1 picture).
    // Hole: 4 nails on the corners of a 10 mm square (nails 40 to 43). Each cycle gives one string per side.
    std::vector<Point> points = square_outline_points(50000, 10);
    const std::vector<Point> hole = {Point{20000, 20000}, Point{30000, 20000}, Point{30000, 30000},
                                     Point{20000, 30000}};
    points.insert(points.end(), hole.begin(), hole.end());
    const std::vector<placement::Nail> nails = nails_of(points);
    RegionGeometry region = square_region(50000);
    region.exclusions.push_back(hole);

    const std::vector<PatternString> strings = path::outline_strings(nails, region);

    REQUIRE(strings.size() == 44u);
    NailPairSet expected;
    for (std::size_t i = 0; i < 40; ++i) {
        expected.insert(unordered(i, (i + 1) % 40));
    }
    for (std::size_t h = 0; h < 4; ++h) {
        expected.insert(unordered(40 + h, 40 + (h + 1) % 4));
    }
    CHECK(string_pairs(strings) == expected);
    for (std::size_t k = 0; k < strings.size(); ++k) {
        const bool outer = strings[k].from < 40 && strings[k].to < 40;
        CHECK(strings[k].length_um == (outer ? 5000 : 10000));
    }
}

TEST_CASE("test_triangulation_adds_no_point", "[path]") {
    // 40 outline nails of a 50 mm square and three nails inside it. The triangulation has the same nodes as the
    // nails: Triangle runs without refinement and adds no point (D5, FR-002).
    std::vector<Point> points = square_outline_points(50000, 10);
    points.push_back(Point{25000, 25000});
    points.push_back(Point{15000, 35000});
    points.push_back(Point{35000, 15000});
    const std::vector<placement::Nail> nails = nails_of(points);

    const placement::Graph mesh = path::triangulation_graph(nails, square_region(50000));

    REQUIRE(mesh.nodes.size() == nails.size());
    for (std::size_t k = 0; k < nails.size(); ++k) {
        CHECK(mesh.nodes[k].index == k);
        CHECK(mesh.nodes[k].x_um == nails[k].x_um);
        CHECK(mesh.nodes[k].y_um == nails[k].y_um);
    }
    REQUIRE(!mesh.edges.empty());
    for (std::size_t k = 0; k < mesh.edges.size(); ++k) {
        CHECK(mesh.edges[k].from < mesh.nodes.size());
        CHECK(mesh.edges[k].to < mesh.nodes.size());
        CHECK(mesh.edges[k].from != mesh.edges[k].to);
    }
}

TEST_CASE("test_triangulation_outline_sides_on_c_shape", "[path]") {
    // The C-shaped solid with 16 nails in outline order. Every outline side between consecutive nails is an edge
    // (FR-005). Every edge lies inside the solid or on its outline, so no edge crosses the notch (K-3, FR-003).
    const RegionGeometry region = c_region();
    const std::vector<placement::Nail> nails = nails_of(c_outline_points());

    const placement::Graph mesh = path::triangulation_graph(nails, region);

    REQUIRE(!mesh.edges.empty());
    const NailPairSet edges = edge_pairs(mesh);
    const std::size_t n = nails.size();
    for (std::size_t k = 0; k < n; ++k) {
        CHECK(edges.count(unordered(k, (k + 1) % n)) == 1u);
    }
    for (std::size_t k = 0; k < mesh.edges.size(); ++k) {
        const placement::Nail &a = mesh.nodes[mesh.edges[k].from];
        const placement::Nail &b = mesh.nodes[mesh.edges[k].to];
        const double mid_x = 0.5 * static_cast<double>(a.x_um + b.x_um);
        const double mid_y = 0.5 * static_cast<double>(a.y_um + b.y_um);
        CHECK(inside_or_on(region.outline, mid_x, mid_y));
    }
}

TEST_CASE("test_refused_string_count_matches_admissibility", "[path]") {
    // The ten lines of test_hatching_strings_join_two_nails, and one part of 1 mm (below the 2 mm minimum)
    // between nails 20 and 21. The refused count is the number of parts that no winding pair admits (FR-002),
    // or that are shorter than the minimum distance (V2). The route draws only the admitted strings, so a refused
    // string is absent from the result.
    std::vector<Point> points = hatching_points();
    points.push_back(Point{20000, 25000});
    points.push_back(Point{21000, 25000});
    std::vector<NailPair> parts = hatching_parts();
    parts.push_back(NailPair(20, 21));
    const RegionGeometry region = square_region(50000);
    const placement::Graph lines = graph_of(points, parts);
    const std::unique_ptr<AdmissibilityTable> table = build_table(lines.nodes, region);
    const StringRules rules = {region, *table, kMinDistanceUm};

    std::size_t expected_refused = 0;
    for (std::size_t k = 0; k < lines.edges.size(); ++k) {
        const placement::Edge &edge = lines.edges[k];
        if (edge.length_um < kMinDistanceUm || !chord_admissible(*table, edge.from, edge.to)) {
            ++expected_refused;
        }
    }
    REQUIRE(expected_refused == 1u);

    const PatternStrings result = path::hatching_strings(lines, rules);

    CHECK(result.refused == expected_refused);
    CHECK(result.strings.size() == 10u);
    CHECK(string_pairs(result.strings).count(unordered(20, 21)) == 0u);
    for (std::size_t k = 0; k < result.strings.size(); ++k) {
        CHECK(result.strings[k].length_um >= kMinDistanceUm);
        CHECK(chord_admissible(*table, result.strings[k].from, result.strings[k].to));
    }
}
