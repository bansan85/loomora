// Vector route (spec 010, FR-009, FR-021, research R-05, R-09, R-10, R-11, R-14 and decisions D1, D3): the outline
// and the zigzag of hatching, the pairing of the odd nodes of a graph pattern, the strings drawn a second time, the Euler walk and
// the joining strings between components. The tests use declarations that do not exist yet: placement/motif.hpp
// (T011) and path/vector_route.hpp (T037, T038, T059). The file fails to compile until they exist. The declarations
// used here are:
//   placement::Nail: index, x_um, y_um (integer micrometres).
//   placement::GraphEdge: from, to (node indices) and length_um. placement::Graph: nodes (a Nail list) and edges.
//   path::StringKind: kPattern, kDuplicated, kJoining. path::RouteString: from, to, kind, length_um.
//   path::Route: strings (in drawing order), duplicated_strings and joining_strings.
//   path::HatchingPart: line, offset_um, first and second (Nail), length_um.
//   path::Pairing: kGreedyLocal and kExact.
//   path::zigzag_route(parts, start_nail), path::outline_then_zigzag_route(cycles, parts, start_nail) and
//   path::graph_route(graph, pairing, start_node).
// The first string of a route starts at the start nail or node. The exact pairing is checked against a brute-force
// enumeration of the perfect matchings, written in this file (reference only, no call into the module).
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <utility>
#include <vector>

#include "path/vector_route.hpp"
#include "placement/motif.hpp"

namespace {

namespace placement = loomora::placement;
namespace path = loomora::path;

using placement::Graph;
using placement::GraphEdge;
using placement::Nail;
using path::HatchingPart;
using path::Pairing;
using path::Route;
using path::RouteString;
using path::StringKind;

// Unordered pair of nail indices, the smaller index first.
typedef std::pair<std::size_t, std::size_t> Ends;

const std::uint32_t kSeed = 20261206u;  // fixed seed of the random graphs (FR-015)
const std::int64_t kUnreached = std::numeric_limits<std::int64_t>::max() / 4;

// ---- builders ----

Nail nail(std::size_t index, std::int64_t x_um, std::int64_t y_um) {
    Nail n = {index, x_um, y_um};
    return n;
}

GraphEdge edge(std::size_t from, std::size_t to, std::int64_t length_um) {
    GraphEdge e = {from, to, length_um};
    return e;
}

HatchingPart part(std::size_t line, std::int64_t offset_um, const Nail &first, const Nail &second,
                  std::int64_t length_um) {
    HatchingPart p = {line, offset_um, first, second, length_um};
    return p;
}

Ends normalized(std::size_t a, std::size_t b) { return a < b ? Ends(a, b) : Ends(b, a); }

// Nodes first to first + 3 at the corners of a 1000 um square, counter-clockwise from the lower left corner. The
// four sides are 1000 um and the two diagonals 1414 um, so every node has degree 3 and is odd.
void add_square_with_diagonals(Graph &graph, std::size_t first, std::int64_t x0_um) {
    graph.nodes.push_back(nail(first, x0_um, 0));
    graph.nodes.push_back(nail(first + 1, x0_um + 1000, 0));
    graph.nodes.push_back(nail(first + 2, x0_um + 1000, 1000));
    graph.nodes.push_back(nail(first + 3, x0_um, 1000));
    graph.edges.push_back(edge(first, first + 1, 1000));
    graph.edges.push_back(edge(first + 1, first + 2, 1000));
    graph.edges.push_back(edge(first + 2, first + 3, 1000));
    graph.edges.push_back(edge(first + 3, first, 1000));
    graph.edges.push_back(edge(first, first + 2, 1414));
    graph.edges.push_back(edge(first + 1, first + 3, 1414));
}

// Nodes A, B, C and D (0 to 3) on one line at 0, 1000, 1100 and 2100 um. Every pair is an edge of the length of its
// distance on the line, so the graph is K4 and all four nodes are odd.
Graph line_of_four() {
    const std::int64_t x_um[4] = {0, 1000, 1100, 2100};
    Graph graph;
    for (std::size_t i = 0; i < 4; ++i) {
        graph.nodes.push_back(nail(i, x_um[i], 0));
    }
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = i + 1; j < 4; ++j) {
            graph.edges.push_back(edge(i, j, x_um[j] - x_um[i]));
        }
    }
    return graph;
}

// Nodes A to D (0 to 3). The edges A-C, B-C and A-D are 1 um, the edges A-B, B-D and C-D are 100 um. The shortest path
// from A to B runs through C, and the shortest path from C to D runs through A. Greedy pairing takes A-C first, then
// B-D, and the shortest path of B-D (B-C, C-A, A-D) shares the edge A-C with the pair A-C.
Graph shared_edge_graph() {
    Graph graph;
    for (std::size_t i = 0; i < 4; ++i) {
        graph.nodes.push_back(nail(i, static_cast<std::int64_t>(i) * 1000, 0));
    }
    graph.edges.push_back(edge(0, 1, 100));
    graph.edges.push_back(edge(0, 2, 1));
    graph.edges.push_back(edge(0, 3, 1));
    graph.edges.push_back(edge(1, 2, 1));
    graph.edges.push_back(edge(1, 3, 100));
    graph.edges.push_back(edge(2, 3, 100));
    return graph;
}

// Three hatching parts of one line each, 10000 um long, 1000 um apart: line k has the nails 2k (x = 0) and 2k + 1
// (x = 10000). The parts are returned in shuffled order.
std::vector<HatchingPart> three_shuffled_lines() {
    const Nail n0 = nail(0, 0, 0);
    const Nail n1 = nail(1, 10000, 0);
    const Nail n2 = nail(2, 0, 1000);
    const Nail n3 = nail(3, 10000, 1000);
    const Nail n4 = nail(4, 0, 2000);
    const Nail n5 = nail(5, 10000, 2000);
    std::vector<HatchingPart> parts;
    parts.push_back(part(2, 0, n4, n5, 10000));
    parts.push_back(part(0, 0, n0, n1, 10000));
    parts.push_back(part(1, 0, n2, n3, 10000));
    return parts;
}

// ---- reading a route ----

std::size_t count_kind(const Route &route, StringKind kind) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < route.strings.size(); ++i) {
        if (route.strings[i].kind == kind) {
            ++count;
        }
    }
    return count;
}

std::int64_t length_of(const Route &route, StringKind kind) {
    std::int64_t total = 0;
    for (std::size_t i = 0; i < route.strings.size(); ++i) {
        if (route.strings[i].kind == kind) {
            total += route.strings[i].length_um;
        }
    }
    return total;
}

std::size_t count_between(const Route &route, const Ends &ends, StringKind kind) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < route.strings.size(); ++i) {
        const RouteString &s = route.strings[i];
        if (s.kind == kind && normalized(s.from, s.to) == ends) {
            ++count;
        }
    }
    return count;
}

// The ends of the doubled strings, sorted.
std::vector<Ends> duplicated_ends(const Route &route) {
    std::vector<Ends> list;
    for (std::size_t i = 0; i < route.strings.size(); ++i) {
        const RouteString &s = route.strings[i];
        if (s.kind == StringKind::kDuplicated) {
            list.push_back(normalized(s.from, s.to));
        }
    }
    std::sort(list.begin(), list.end());
    return list;
}

void check_string(const RouteString &s, std::size_t from, std::size_t to, StringKind kind, std::int64_t length_um) {
    CHECK(s.from == from);
    CHECK(s.to == to);
    CHECK(s.kind == kind);
    CHECK(s.length_um == length_um);
}

bool same_route(const Route &a, const Route &b) {
    if (a.strings.size() != b.strings.size() || a.duplicated_strings != b.duplicated_strings ||
        a.joining_strings != b.joining_strings) {
        return false;
    }
    for (std::size_t i = 0; i < a.strings.size(); ++i) {
        const RouteString &x = a.strings[i];
        const RouteString &y = b.strings[i];
        if (x.from != y.from || x.to != y.to || x.kind != y.kind || x.length_um != y.length_um) {
            return false;
        }
    }
    return true;
}

// Straight distance of two nails, rounded half away from zero to whole um (research R-13).
std::int64_t distance_um(const Nail &a, const Nail &b) {
    const double dx = static_cast<double>(a.x_um - b.x_um);
    const double dy = static_cast<double>(a.y_um - b.y_um);
    return static_cast<std::int64_t>(std::llround(std::sqrt(dx * dx + dy * dy)));
}

// ---- reference for the exact pairing (reference only, no call into the module) ----

// Shortest path lengths between all node pairs, by Floyd-Warshall. kUnreached marks a pair with no path.
std::vector<std::vector<std::int64_t> > shortest_distances(const Graph &graph) {
    const std::size_t count = graph.nodes.size();
    std::vector<std::vector<std::int64_t> > dist(count, std::vector<std::int64_t>(count, kUnreached));
    for (std::size_t i = 0; i < count; ++i) {
        dist[i][i] = 0;
    }
    for (std::size_t e = 0; e < graph.edges.size(); ++e) {
        const GraphEdge &g = graph.edges[e];
        const std::int64_t length_um = std::min(dist[g.from][g.to], g.length_um);
        dist[g.from][g.to] = length_um;
        dist[g.to][g.from] = length_um;
    }
    for (std::size_t k = 0; k < count; ++k) {
        for (std::size_t i = 0; i < count; ++i) {
            for (std::size_t j = 0; j < count; ++j) {
                if (dist[i][k] < kUnreached && dist[k][j] < kUnreached) {
                    dist[i][j] = std::min(dist[i][j], dist[i][k] + dist[k][j]);
                }
            }
        }
    }
    return dist;
}

// The nodes of odd degree, in index order.
std::vector<std::size_t> odd_nodes(const Graph &graph) {
    std::vector<std::size_t> degree(graph.nodes.size(), 0);
    for (std::size_t e = 0; e < graph.edges.size(); ++e) {
        ++degree[graph.edges[e].from];
        ++degree[graph.edges[e].to];
    }
    std::vector<std::size_t> odd;
    for (std::size_t i = 0; i < degree.size(); ++i) {
        if (degree[i] % 2 == 1) {
            odd.push_back(i);
        }
    }
    return odd;
}

// The smallest total distance of a perfect matching of the nodes in `open`, found by enumeration.
std::int64_t min_matching(const std::vector<std::vector<std::int64_t> > &dist, const std::vector<std::size_t> &open) {
    if (open.empty()) {
        return 0;
    }
    std::int64_t best = kUnreached;
    for (std::size_t k = 1; k < open.size(); ++k) {
        const std::int64_t pair = dist[open[0]][open[k]];
        if (pair >= kUnreached) {
            continue;
        }
        std::vector<std::size_t> rest;
        for (std::size_t m = 1; m < open.size(); ++m) {
            if (m != k) {
                rest.push_back(open[m]);
            }
        }
        const std::int64_t tail = min_matching(dist, rest);
        if (tail < kUnreached) {
            best = std::min(best, pair + tail);
        }
    }
    return best;
}

std::int64_t total_edge_length(const Graph &graph) {
    std::int64_t total = 0;
    for (std::size_t e = 0; e < graph.edges.size(); ++e) {
        total += graph.edges[e].length_um;
    }
    return total;
}

// ---- random connected graphs (fixed seed, no distributions of the standard library) ----

std::size_t index_below(std::mt19937 &rng, std::size_t count) {
    return static_cast<std::size_t>(rng() % static_cast<std::uint32_t>(count));
}

void link_nodes(Graph &graph, std::vector<std::vector<bool> > &linked, std::size_t a, std::size_t b,
                std::int64_t length_um) {
    graph.edges.push_back(edge(a, b, length_um));
    linked[a][b] = true;
    linked[b][a] = true;
}

// `count` nodes on the x axis, 1000 um apart. A random spanning tree links them, then random extra edges are added.
// Every edge is 1 to 1000 um long, and no pair of nodes is linked twice.
Graph random_connected_graph(std::mt19937 &rng, std::size_t count) {
    Graph graph;
    std::vector<std::vector<bool> > linked(count, std::vector<bool>(count, false));
    for (std::size_t i = 0; i < count; ++i) {
        graph.nodes.push_back(nail(i, static_cast<std::int64_t>(i) * 1000, 0));
    }
    for (std::size_t i = 1; i < count; ++i) {
        const std::size_t parent = index_below(rng, i);
        const std::int64_t length_um = 1 + static_cast<std::int64_t>(index_below(rng, 1000));
        link_nodes(graph, linked, parent, i, length_um);
    }
    for (std::size_t attempt = 0; attempt < 2 * count; ++attempt) {
        const std::size_t a = index_below(rng, count);
        const std::size_t b = index_below(rng, count);
        const std::int64_t length_um = 1 + static_cast<std::int64_t>(index_below(rng, 1000));
        if (a != b && !linked[a][b]) {
            link_nodes(graph, linked, a, b, length_um);
        }
    }
    return graph;
}

// ---- outline and fill ----

// The eight nails of the outline of a 10000 um square, counter-clockwise from the lower left corner. Nail k has index k,
// the corners have the even indices and the midpoints of the sides the odd ones. Every side is 5000 um long.
std::vector<Nail> square_outline() {
    const std::int64_t x_um[8] = {0, 5000, 10000, 10000, 10000, 5000, 0, 0};
    const std::int64_t y_um[8] = {0, 0, 0, 5000, 10000, 10000, 10000, 5000};
    std::vector<Nail> ring;
    for (std::size_t k = 0; k < 8; ++k) {
        ring.push_back(nail(k, x_um[k], y_um[k]));
    }
    return ring;
}

// The four nails (indices 8 to 11) of a hole of 2000 um, counter-clockwise, inside the square.
std::vector<Nail> hole_outline() {
    const std::int64_t x_um[4] = {4000, 6000, 6000, 4000};
    const std::int64_t y_um[4] = {4000, 4000, 6000, 6000};
    std::vector<Nail> ring;
    for (std::size_t k = 0; k < 4; ++k) {
        ring.push_back(nail(8 + k, x_um[k], y_um[k]));
    }
    return ring;
}

// Two hatching parts with their ends on the outline: line 0 from nail 1 to nail 5, line 1 from nail 3 to nail 7.
std::vector<HatchingPart> two_outline_parts() {
    std::vector<HatchingPart> parts;
    parts.push_back(part(0, 0, nail(1, 5000, 0), nail(5, 5000, 10000), 10000));
    parts.push_back(part(1, 0, nail(3, 10000, 5000), nail(7, 0, 5000), 10000));
    return parts;
}

// True when every string starts where the previous one ended, the first one at `start`.
bool is_continuous(const Route &route, std::size_t start) {
    std::size_t at = start;
    for (std::size_t i = 0; i < route.strings.size(); ++i) {
        if (route.strings[i].from != at) {
            return false;
        }
        at = route.strings[i].to;
    }
    return true;
}

}  // namespace

TEST_CASE("test_zigzag_visits_each_part_once", "[path][route]") {
    // The parts of three lines are given in shuffled order. The start nail is the first end of line 0.
    const std::vector<HatchingPart> parts = three_shuffled_lines();
    const Route route = path::zigzag_route(parts, nail(0, 0, 0));

    // Line 0 from its start, then the nearer end of line 1 (nail 3), then the nearer end of line 2 (nail 4).
    REQUIRE(route.strings.size() == 5);
    check_string(route.strings[0], 0, 1, StringKind::kPattern, 10000);
    check_string(route.strings[1], 1, 3, StringKind::kJoining, 1000);
    check_string(route.strings[2], 3, 2, StringKind::kPattern, 10000);
    check_string(route.strings[3], 2, 4, StringKind::kJoining, 1000);
    check_string(route.strings[4], 4, 5, StringKind::kPattern, 10000);
    CHECK(count_kind(route, StringKind::kPattern) == parts.size());
    CHECK(route.duplicated_strings == 0);
    CHECK(route.joining_strings == 2);

    SECTION("parts of one line are visited by their offset along the line") {
        // Two parts on line 0, at offsets 0 and 20000 um. The later part is given first.
        std::vector<HatchingPart> line_parts;
        line_parts.push_back(part(0, 20000, nail(6, 20000, 0), nail(7, 30000, 0), 10000));
        line_parts.push_back(part(0, 0, nail(0, 0, 0), nail(1, 10000, 0), 10000));
        const Route ordered = path::zigzag_route(line_parts, nail(0, 0, 0));

        // The first part is drawn from nail 0 to nail 1. Nail 6 is nearer to nail 1 than nail 7 is.
        REQUIRE(ordered.strings.size() == 3);
        check_string(ordered.strings[0], 0, 1, StringKind::kPattern, 10000);
        check_string(ordered.strings[1], 1, 6, StringKind::kJoining, 10000);
        check_string(ordered.strings[2], 6, 7, StringKind::kPattern, 10000);
    }
}

TEST_CASE("test_pairing_is_deterministic", "[path][route]") {
    SECTION("the same graph gives the same route on every call") {
        std::mt19937 rng(kSeed);
        for (std::size_t round = 0; round < 10; ++round) {
            const Graph graph = random_connected_graph(rng, 4 + round % 5);
            INFO("random graph " << round);
            const Route first = path::graph_route(graph, Pairing::kGreedyLocal, 0);
            const Route second = path::graph_route(graph, Pairing::kGreedyLocal, 0);
            REQUIRE(same_route(first, second));
        }
    }

    SECTION("equal distances are broken by index: nail 0 pairs with 1, and 2 with 3") {
        // All four sides are 1000 um, so the first shortest pair in index order is 0-1. The exchange keeps it,
        // because 0-2 with 1-3 (2828 um) and 0-3 with 1-2 (2000 um) do not lower the total.
        Graph graph;
        add_square_with_diagonals(graph, 0, 0);
        const Route route = path::graph_route(graph, Pairing::kGreedyLocal, 0);
        const std::vector<Ends> expected = {Ends(0, 1), Ends(2, 3)};
        CHECK(duplicated_ends(route) == expected);
    }
}

TEST_CASE("test_shared_duplicate_edge_counted_once", "[path][route]") {
    // The greedy pairs A-C and B-D share the edge A-C on their shortest paths. The exchange replaces them by A-D and
    // B-C, which share no edge. The doubled strings are then A-D and B-C, one copy each, and A-C is not doubled.
    const Graph graph = shared_edge_graph();
    const Route route = path::graph_route(graph, Pairing::kGreedyLocal, 0);

    const std::vector<Ends> expected = {Ends(0, 3), Ends(1, 2)};
    CHECK(duplicated_ends(route) == expected);
    CHECK(route.duplicated_strings == 2);
    CHECK(length_of(route, StringKind::kDuplicated) == 2);
    CHECK(count_between(route, Ends(0, 2), StringKind::kPattern) == 1);
    CHECK(count_between(route, Ends(0, 2), StringKind::kDuplicated) == 0);
    // Six pattern strings (303 um in total) and the two doubled strings.
    CHECK(route.strings.size() == 8);
    CHECK(length_of(route, StringKind::kPattern) == 303);
}

TEST_CASE("test_two_opt_exchange_on_pairs", "[path][route]") {
    // Nodes A, B, C and D at 0, 1000, 1100 and 2100 um on one line. Greedy pairing gives B-C (100 um) and A-D
    // (2100 um), 2200 um in total. The exchange of the pairs (A, D) and (B, C) gives A-B and C-D, 2000 um in total.
    const Graph graph = line_of_four();
    const Route route = path::graph_route(graph, Pairing::kGreedyLocal, 0);

    const std::vector<Ends> expected = {Ends(0, 1), Ends(2, 3)};
    CHECK(duplicated_ends(route) == expected);
    CHECK(route.duplicated_strings == 2);
    CHECK(length_of(route, StringKind::kDuplicated) == 2000);
    CHECK(route.strings.size() == 8);
    CHECK(route.joining_strings == 0);
}

TEST_CASE("test_euler_walk_draws_every_string", "[path][route]") {
    // The square with diagonals has 6 edges. Its doubled strings are 0-1 and 2-3 (see test_pairing_is_deterministic).
    Graph graph;
    add_square_with_diagonals(graph, 0, 0);
    const Route route = path::graph_route(graph, Pairing::kGreedyLocal, 0);
    REQUIRE(route.strings.size() == 8);

    // Every edge is drawn once as a pattern string, and the doubled edges once more.
    const std::vector<Ends> doubled = duplicated_ends(route);
    for (std::size_t e = 0; e < graph.edges.size(); ++e) {
        const Ends key = normalized(graph.edges[e].from, graph.edges[e].to);
        const bool is_doubled = std::find(doubled.begin(), doubled.end(), key) != doubled.end();
        INFO("edge " << key.first << "-" << key.second);
        CHECK(count_between(route, key, StringKind::kPattern) == 1);
        CHECK(count_between(route, key, StringKind::kDuplicated) == (is_doubled ? 1u : 0u));
    }

    // One continuous sequence from the start node, which the closed Euler circuit returns to.
    CHECK(route.strings.front().from == 0);
    CHECK(route.strings.back().to == 0);
    for (std::size_t i = 1; i < route.strings.size(); ++i) {
        INFO("step " << i);
        CHECK(route.strings[i].from == route.strings[i - 1].to);
    }
    CHECK(route.joining_strings == 0);
}

TEST_CASE("test_joining_strings_counted_as_added", "[path][route]") {
    SECTION("a start nail that is no part end joins the nearest end") {
        // The start nail (6) lies 1000 um below nail 0, which is the nearer end of line 0.
        const std::vector<HatchingPart> parts = three_shuffled_lines();
        const Route route = path::zigzag_route(parts, nail(6, 0, -1000));

        REQUIRE(route.strings.size() == 6);
        check_string(route.strings[0], 6, 0, StringKind::kJoining, 1000);
        check_string(route.strings[1], 0, 1, StringKind::kPattern, 10000);
        check_string(route.strings[2], 1, 3, StringKind::kJoining, 1000);
        check_string(route.strings[3], 3, 2, StringKind::kPattern, 10000);
        check_string(route.strings[4], 2, 4, StringKind::kJoining, 1000);
        check_string(route.strings[5], 4, 5, StringKind::kPattern, 10000);
        CHECK(route.joining_strings == 3);
        CHECK(count_kind(route, StringKind::kJoining) == 3);
        CHECK(route.duplicated_strings == 0);
    }

    SECTION("three components give two joining strings, and each joins two components") {
        // Three copies of the square with diagonals, 10 mm apart. Each copy has nodes 4k to 4k + 3.
        Graph graph;
        for (std::size_t k = 0; k < 3; ++k) {
            add_square_with_diagonals(graph, 4 * k, static_cast<std::int64_t>(10000 * k));
        }
        const Route route = path::graph_route(graph, Pairing::kGreedyLocal, 0);

        CHECK(route.joining_strings == 2);
        CHECK(count_kind(route, StringKind::kJoining) == 2);
        CHECK(route.duplicated_strings == 6);
        CHECK(count_kind(route, StringKind::kDuplicated) == 6);
        CHECK(count_kind(route, StringKind::kPattern) == 18);
        for (std::size_t i = 0; i < route.strings.size(); ++i) {
            const RouteString &s = route.strings[i];
            if (s.kind != StringKind::kJoining) {
                continue;
            }
            INFO("joining string " << s.from << " to " << s.to);
            CHECK(s.from / 4 != s.to / 4);
            CHECK(s.length_um == distance_um(graph.nodes[s.from], graph.nodes[s.to]));
        }
    }
}

TEST_CASE("test_exact_pairing_matches_brute_force", "[path][route]") {
    // Small connected graphs with 4 to 8 nodes. The total length of the doubled strings equals the smallest total of
    // the pairs of odd nodes, found by enumeration of all perfect matchings. The doubled strings are the symmetric
    // difference of the shortest paths of the pairs, so their total is the total of the pairs.
    std::mt19937 rng(kSeed);
    for (std::size_t round = 0; round < 40; ++round) {
        const Graph graph = random_connected_graph(rng, 4 + round % 5);
        INFO("random graph " << round << " with " << graph.nodes.size() << " nodes");
        const std::vector<std::vector<std::int64_t> > dist = shortest_distances(graph);
        const std::int64_t best = min_matching(dist, odd_nodes(graph));

        const Route route = path::graph_route(graph, Pairing::kExact, 0);
        CHECK(length_of(route, StringKind::kDuplicated) == best);
        CHECK(count_kind(route, StringKind::kPattern) == graph.edges.size());
        CHECK(length_of(route, StringKind::kPattern) == total_edge_length(graph));
    }
}

TEST_CASE("test_exact_and_greedy_both_report_doubled_strings", "[path][route]") {
    const Pairing pairings[2] = {Pairing::kGreedyLocal, Pairing::kExact};

    SECTION("the counts of both pairings match the steps of the route") {
        std::mt19937 rng(kSeed);
        for (std::size_t round = 0; round < 40; ++round) {
            const Graph graph = random_connected_graph(rng, 4 + round % 5);
            INFO("random graph " << round);
            const std::int64_t best = min_matching(shortest_distances(graph), odd_nodes(graph));
            for (std::size_t p = 0; p < 2; ++p) {
                INFO("pairing " << p);
                const Route route = path::graph_route(graph, pairings[p], 0);
                CHECK(route.duplicated_strings == count_kind(route, StringKind::kDuplicated));
                CHECK(route.joining_strings == count_kind(route, StringKind::kJoining));
                // Any pairing doubles at least the minimum total, so the greedy total is never below it.
                CHECK(length_of(route, StringKind::kDuplicated) >= best);
            }
        }
    }

    SECTION("the line of four reports two doubled strings with both pairings") {
        for (std::size_t p = 0; p < 2; ++p) {
            INFO("pairing " << p);
            const Route route = path::graph_route(line_of_four(), pairings[p], 0);
            CHECK(route.duplicated_strings == 2);
            CHECK(count_kind(route, StringKind::kDuplicated) == 2);
        }
    }
}

TEST_CASE("test_outline_sides_come_first_and_visit_each_nail", "[path][route]") {
    // The sides of the outline come first: side k runs from nail k to nail k + 1, and the last one back to nail 0.
    const std::vector<std::vector<Nail> > cycles(1, square_outline());
    const Route route = path::outline_then_zigzag_route(cycles, two_outline_parts(), nail(0, 0, 0));

    REQUIRE(route.strings.size() > 8);
    std::vector<std::size_t> visits(8, 0);
    for (std::size_t i = 0; i < 8; ++i) {
        INFO("outline string " << i);
        check_string(route.strings[i], i, (i + 1) % 8, StringKind::kPattern, 5000);
        ++visits[route.strings[i].from];
    }
    for (std::size_t k = 0; k < 8; ++k) {
        INFO("outline nail " << k);
        CHECK(visits[k] == 1);
    }
}

TEST_CASE("test_zigzag_starts_where_outline_ends", "[path][route]") {
    // The outline ends at nail 0, the first nail of its cycle, and the zigzag starts there. Its first part is entered at
    // nail 1, 5000 um away. The second part is entered at nail 3, the same distance from nail 5 as nail 7, and the lower
    // index wins the tie.
    const std::vector<std::vector<Nail> > cycles(1, square_outline());
    const Route route = path::outline_then_zigzag_route(cycles, two_outline_parts(), nail(0, 0, 0));

    REQUIRE(route.strings.size() == 12);
    check_string(route.strings[8], 0, 1, StringKind::kJoining, 5000);
    check_string(route.strings[9], 1, 5, StringKind::kPattern, 10000);
    check_string(route.strings[10], 5, 3, StringKind::kJoining, 7071);
    check_string(route.strings[11], 3, 7, StringKind::kPattern, 10000);
    CHECK(route.joining_strings == 2);
    CHECK(route.duplicated_strings == 0);
    CHECK(is_continuous(route, 0));
}

TEST_CASE("test_start_off_outline_joins_first_cycle", "[path][route]") {
    // Nail 9 at (0, -10000) lies on no cycle. The route starts with a joining string to nail 0, the first nail of the
    // cycle, then walks the outline and fills as before.
    const std::vector<std::vector<Nail> > cycles(1, square_outline());
    const Route route = path::outline_then_zigzag_route(cycles, two_outline_parts(), nail(9, 0, -10000));

    REQUIRE(route.strings.size() == 13);
    check_string(route.strings[0], 9, 0, StringKind::kJoining, 10000);
    check_string(route.strings[1], 0, 1, StringKind::kPattern, 5000);
    check_string(route.strings[9], 0, 1, StringKind::kJoining, 5000);
    CHECK(route.joining_strings == 3);
    CHECK(is_continuous(route, 9));
}

TEST_CASE("test_outline_joins_outer_cycle_and_hole_once", "[path][route]") {
    // The outer cycle, then the hole. One joining string leads from the first nail of the outer cycle (0) to the first
    // nail of the hole (8). The zigzag starts at the first nail of the hole.
    std::vector<std::vector<Nail> > cycles;
    cycles.push_back(square_outline());
    cycles.push_back(hole_outline());
    const Route route = path::outline_then_zigzag_route(cycles, two_outline_parts(), nail(0, 0, 0));

    REQUIRE(route.strings.size() == 17);
    check_string(route.strings[8], 0, 8, StringKind::kJoining, 5657);
    check_string(route.strings[9], 8, 9, StringKind::kPattern, 2000);
    check_string(route.strings[10], 9, 10, StringKind::kPattern, 2000);
    check_string(route.strings[11], 10, 11, StringKind::kPattern, 2000);
    check_string(route.strings[12], 11, 8, StringKind::kPattern, 2000);
    check_string(route.strings[13], 8, 1, StringKind::kJoining, 4123);
    check_string(route.strings[14], 1, 5, StringKind::kPattern, 10000);
    check_string(route.strings[15], 5, 3, StringKind::kJoining, 7071);
    check_string(route.strings[16], 3, 7, StringKind::kPattern, 10000);
    CHECK(route.joining_strings == 3);
    CHECK(count_between(route, Ends(0, 8), StringKind::kJoining) == 1);
    CHECK(is_continuous(route, 0));
}

TEST_CASE("test_no_cycle_gives_zigzag_route", "[path][route]") {
    const std::vector<HatchingPart> parts = three_shuffled_lines();
    const Nail start = nail(6, 0, -1000);

    SECTION("no cycle at all: the route is the zigzag of the parts from the start nail") {
        const std::vector<std::vector<Nail> > no_cycles;
        const Route route = path::outline_then_zigzag_route(no_cycles, parts, start);
        CHECK(same_route(route, path::zigzag_route(parts, start)));
    }

    SECTION("a cycle of fewer than 3 nails is not a cycle") {
        std::vector<Nail> two = square_outline();
        two.resize(2);
        const std::vector<std::vector<Nail> > short_cycles(1, two);
        const Route route = path::outline_then_zigzag_route(short_cycles, parts, start);
        CHECK(same_route(route, path::zigzag_route(parts, start)));
    }
}

TEST_CASE("test_fill_string_equal_to_outline_side_is_duplicated", "[path][route]") {
    // The part from nail 0 to nail 1 is the first side of the outline. The side is drawn first, so the part is its second
    // draw: kDuplicated, counted in duplicated_strings. No joining string is needed, since the outline ends at nail 0.
    const std::vector<HatchingPart> parts(1, part(0, 0, nail(0, 0, 0), nail(1, 5000, 0), 5000));
    const std::vector<std::vector<Nail> > cycles(1, square_outline());
    const Route route = path::outline_then_zigzag_route(cycles, parts, nail(0, 0, 0));

    REQUIRE(route.strings.size() == 9);
    check_string(route.strings[0], 0, 1, StringKind::kPattern, 5000);
    check_string(route.strings[8], 0, 1, StringKind::kDuplicated, 5000);
    CHECK(route.duplicated_strings == 1);
    CHECK(route.joining_strings == 0);
    CHECK(is_continuous(route, 0));
}

TEST_CASE("test_outline_chains_join_open_chains", "[path][route]") {
    // The walk of an outline cut at a refused nail is two chains. The first is walked, then a
    // joining string leads from its last nail to the first nail of the second, which is walked
    // too. The strings of the cut nail are not drawn.
    const std::vector<Nail> ring = square_outline();
    std::vector<std::vector<Nail>> chains;
    chains.push_back(std::vector<Nail>(ring.begin(), ring.begin() + 3));
    chains.push_back(std::vector<Nail>(ring.begin() + 3, ring.begin() + 5));
    const Route route = path::outline_chains_route(chains);

    REQUIRE(route.strings.size() == 4);
    check_string(route.strings[0], 0, 1, StringKind::kPattern, 5000);
    check_string(route.strings[1], 1, 2, StringKind::kPattern, 5000);
    check_string(route.strings[2], 2, 3, StringKind::kJoining, 5000);
    check_string(route.strings[3], 3, 4, StringKind::kPattern, 5000);
    CHECK(route.joining_strings == 1);
    CHECK(route.duplicated_strings == 0);
    CHECK(is_continuous(route, 0));
}

TEST_CASE("test_outline_chains_skip_chain_of_one_nail", "[path][route]") {
    // A chain of one nail has no string, so it is skipped and no joining string leads to it.
    std::vector<std::vector<Nail>> chains;
    chains.push_back(std::vector<Nail>(1, nail(0, 0, 0)));
    std::vector<Nail> two_nails;
    two_nails.push_back(nail(1, 5000, 0));
    two_nails.push_back(nail(2, 10000, 0));
    chains.push_back(two_nails);
    const Route route = path::outline_chains_route(chains);

    REQUIRE(route.strings.size() == 1);
    check_string(route.strings[0], 1, 2, StringKind::kPattern, 5000);
    CHECK(route.joining_strings == 0);
}

TEST_CASE("test_closed_cycle_as_chain_is_outline_route", "[path][route]") {
    // A closed cycle given with its first nail again at the end is walked as outline_route does.
    std::vector<Nail> closed = square_outline();
    const Nail first = closed.front();
    closed.push_back(first);
    const std::vector<std::vector<Nail>> chains(1, closed);
    const std::vector<std::vector<Nail>> cycles(1, square_outline());
    CHECK(same_route(path::outline_chains_route(chains), path::outline_route(cycles)));
}
