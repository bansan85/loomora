// Vector route (spec 010, FR-009, research R-05, R-09, R-10, R-11, R-14 and decisions D1, D3, O-6): the order in
// which the strings of a vector pattern are drawn. The outline and zigzag route of hatching, the Eulerian route of the
// outline cycles and the route of the graph patterns (triangulation and polygonal patterns) with the pairing of the odd
// nodes. Every length is an integer count of micrometres. Values only: the parts, the graph and the cycles are
// input values, and no function reads a file, a clock or a project. The results are deterministic (FR-015):
// nodes and nails are ordered by index, ties are broken by index, and no hash container, clock or pointer value
// takes part in an ordering. Internal header, never installed.
#ifndef LOOMORA_PATH_VECTOR_ROUTE_HPP
#define LOOMORA_PATH_VECTOR_ROUTE_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/motif.hpp"

namespace loomora {
namespace path {

// The kind of one drawn string (data-model.md E-5). `kPattern` is a string of the pattern, drawn for the first
// time. `kDuplicated` is the second draw of a pattern string (FR-009). `kJoining` is a new string that joins two
// parts, two components or two cycles (O-6, option A), counted in `added_strings`.
enum class StringKind {
    kPattern,
    kDuplicated,
    kJoining,
};

// The pairing of the odd nodes of a graph pattern (research R-09, data-model.md, the `pairing` member of the request).
// `kGreedyLocal` is the shortest pair first, then 2-opt exchanges on the pairs (decision D1). `kExact` is the
// minimum-weight perfect matching (O-7), computed with LEMON in vector_route.cpp.
enum class Pairing {
    kGreedyLocal,
    kExact,
};

// One string of a route, drawn from node `from` to node `to`. Contract: both are node (nail) indices, `length_um`
// is the length in micrometres. For a pattern or duplicated string it is the length of the pattern string, for a
// joining string it is the straight distance of the two nails rounded half away from zero (research R-13).
struct RouteString {
    std::size_t from;
    std::size_t to;
    StringKind kind;
    std::int64_t length_um;
};

// A route: the strings in drawing order, and the counts of the strings of two kinds. Contract: `strings` is one
// continuous sequence (each string starts where the previous one ended), `duplicated_strings` is the number of
// `kDuplicated` strings and `joining_strings` the number of `kJoining` strings. A route with no string has both
// counts 0.
struct Route {
    Route() : duplicated_strings(0), joining_strings(0) {}
    std::vector<RouteString> strings;
    std::size_t duplicated_strings;
    std::size_t joining_strings;
};

// One part of a hatching line (the piece of a line inside the shape), as produced by the hatching pattern.
// Contract: `line` is the index of the hatching line, from 0, `offset_um` is the position of the part along its
// line, `first` and `second` are its two end nails (distinct nails) and `length_um` is the length of the part. It
// is an aggregate, so {line, offset_um, first, second, length_um} initialises it.
struct HatchingPart {
    std::size_t line;
    std::int64_t offset_um;
    placement::Nail first;
    placement::Nail second;
    std::int64_t length_um;
};

// The zigzag route of hatching (research R-05). The parts are visited by line, then by `offset_um` along the line
// (equal keys keep the order of `parts`). Each part is drawn once, from its end nearer to the current nail to its
// other end (an equal distance takes the lower nail index). The move from the last end to the entry end of the next
// part is a joining string, unless the two are the same nail. The first part is entered at `start_nail`. When
// `start_nail` is not an end of the first part, the first string is a joining string from `start_nail` to the
// nearer end of that part. Contract: `parts` may be given in any order and may be empty, which gives an empty route.
// `duplicated_strings` is always 0.
Route zigzag_route(const std::vector<HatchingPart> &parts, const placement::Nail &start_nail);

// The route of a graph pattern (research R-09, R-11). Each connected component is walked as its own closed
// circuit. The odd nodes of a component are paired by `pairing`, the shortest paths of the pairs are doubled (an
// edge that lies on an even number of the paths is not doubled, so it is counted once), and the circuit is found
// with Hierholzer's algorithm. Each doubled edge is drawn first as a `kPattern` string and later as a
// `kDuplicated` string. The route starts at `start_node` and ends there when the graph has one component. The next
// component is the one with the node nearest to the current node (ties by index), and a joining string leads to
// that node (O-6). Contract: node `index` equals the position in `graph.nodes`, an edge with an unknown end is
// ignored, and a node with no edge takes no part in the route. When `start_node` is out of range or has no edge,
// the route starts at the lowest node that has an edge.
Route graph_route(const placement::Graph &graph, Pairing pairing, std::size_t start_node);

// The Eulerian outline route (research R-10). Each cycle is a closed outline (the outer outline, then each hole)
// given as its nails in order, the last nail joined to the first. Each cycle is walked once, from its first nail
// and back to it, with one pattern string per side. The first nail of the first cycle is the start nail, so the
// caller rotates the cycles to choose the entry. The cycles share no nail, so k cycles need k - 1 joining strings,
// each from the first nail of a cycle to the first nail of the next. The route does not return. A cycle with fewer
// than 3 nails is not a cycle and is skipped. `duplicated_strings` is always 0.
Route outline_route(const std::vector<std::vector<placement::Nail> > &cycles);

// The route of open outline chains (FR-008, research R-10). A chain is a run of nails of an
// outline in walk order, and its consecutive nails are joined by one pattern string each. A closed
// cycle is a chain whose last nail is its first nail again. The walk goes on from the last nail of
// a chain to the first nail of the next chain with a joining string. A chain with fewer than 2
// nails has no string and is skipped. outline_route is this route over the closed cycles.
// `duplicated_strings` is always 0.
Route outline_chains_route(const std::vector<std::vector<placement::Nail>> &chains);

// The outline, then the zigzag of hatching on a solid shape (spec 010, research R-05, R-10). The outline is the route
// of outline_route over `cycles`. The zigzag of `parts` starts at the first nail of the last cycle walked, where the
// outline ends. Contract: `cycles` are in route order, and the cycle that holds `start_nail` comes first and starts at
// it (the caller rotates it, as for outline_route). When `start_nail` is not the first nail of the first cycle, the
// route starts with a joining string from `start_nail` to that nail. A cycle with fewer than 3 nails is skipped. With
// no cycle, the route is zigzag_route(parts, start_nail). A fill string equal to a side of the outline is its second
// draw, so it is a `kDuplicated` string. `joining_strings` and `duplicated_strings` count the strings of their kind.
Route outline_then_zigzag_route(const std::vector<std::vector<placement::Nail> > &cycles,
                                const std::vector<HatchingPart> &parts, const placement::Nail &start_nail);

} // namespace path
} // namespace loomora

#endif
