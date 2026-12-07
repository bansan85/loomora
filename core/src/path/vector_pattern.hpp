// Pattern strings of the vector mode (spec 010, FR-002, FR-003, FR-005, FR-008, FR-019 b, FR-020): the hatching
// strings, the lattice strings, the triangulation and its strings, and the Eulerian outline strings, built from
// the nails of a layout. Every function takes its input as values (nails, graphs, regions) and returns values.
// The lattice edges and the hatching parts are produced elsewhere (placement of the motif), they are inputs here.
// The result is deterministic (FR-015): nails and edges are ordered by index, with no hash container, no clock
// and no pointer value in any ordering. Every length is an integer count of micrometres. Internal header, never
// installed.
#ifndef LOOMORA_PATH_VECTOR_PATTERN_HPP
#define LOOMORA_PATH_VECTOR_PATTERN_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include "path/admissibility.hpp"
#include "placement/motif.hpp"

namespace loomora {
namespace path {

// The tolerance of the outline contact, in micrometres (research R-13, K-2). A point within this distance of an
// outline counts as on it.
const double kOutlineToleranceUm = 1.0;

// One string of a pattern: it joins two nails of the layout. Contract: `from` and `to` are nail indices of the
// layout (the `index` of a placement::Nail), and `length_um` is the distance between the two nail centres,
// rounded to whole micrometres. The order of `from` and `to` is the order of the source edge or cycle.
struct PatternString {
    std::size_t from;
    std::size_t to;
    std::int64_t length_um;
};

// The strings kept by a function and the counts of the candidates it dropped. Contract: `strings` keeps the
// order of the candidates. `refused` counts the candidates that the check of the strings refused (shorter than
// the minimum distance, or no winding pair admitted by the table, FR-002, V2). `left_out` counts the lattice
// edges whose end nail is missing from the layout (FR-008). A lattice edge outside the shape is not a string
// and is not counted.
struct PatternStrings {
    PatternStrings() : refused(0), left_out(0) {}
    std::vector<PatternString> strings;
    std::size_t refused;
    std::size_t left_out;
};

// What the check of a string reads. Contract: `region` is the frame of the layout in micrometres, `table` is
// the admissibility table built on the nails of the layout (its nail index is the nail `index`, so it was built
// for every nail the strings may name), and `min_distance_um` is the layout minimum distance. The table must
// outlive the value. It is an aggregate, so {region, table, min_distance_um} initialises it.
struct StringRules {
    RegionGeometry region;
    const AdmissibilityTable &table;
    std::int64_t min_distance_um;
};

// The hatching strings (FR-002, V2). Each edge of `parts` is one hatching part and joins its two nodes, which
// are nails of the layout with the same index. The string is kept when its length is at least
// rules.min_distance_um and some winding pair is admitted by rules.table, otherwise it is counted in `refused`.
// A part with an end beyond the node list is counted in `left_out`.
PatternStrings hatching_strings(const placement::Graph &parts, const StringRules &rules);

// The strings of a triangulation (FR-002, FR-003). Each edge of `mesh` (the graph of triangulation_graph) is a
// candidate string and passes the same check as a hatching part.
PatternStrings triangulation_strings(const placement::Graph &mesh, const StringRules &rules);

// The strings of a lattice (FR-008, K-2). Each edge of `lattice` is a candidate. Its ends are matched to the
// nails of the layout by exact coordinates (nails at equal coordinates are merged, the lowest index is taken).
// An edge with an end that has no nail is left out and counted in `left_out`. An edge that does not lie inside
// the shape or on its outline (with kOutlineToleranceUm) is dropped. Each remaining edge passes the check of
// hatching_strings. The strings name the nail indices of `nails`. A node pair seen twice gives one string.
PatternStrings lattice_strings(const placement::Graph &lattice, const std::vector<placement::Nail> &nails,
                               const StringRules &rules);

// The Delaunay triangulation of the nails, without refinement and without added point (D5, FR-002). The nodes
// are the nails, with the index equal to the position. The edges are the sides of the triangles, each once with
// from < to, ordered by (from, to), and their length is in micrometres. The nails within kOutlineToleranceUm of
// the outer outline, and of each exclusion, are taken as one cycle each, ordered along the outline. Each side
// between two consecutive nails of a cycle is a constrained edge, so it is an edge of the result (FR-005, K-3),
// and the triangles outside the outer cycle or inside a closed exclusion cycle are removed, so no edge crosses
// a notch. When the outer outline has fewer than 3 nails, or the nails are all on one line, there is no
// constrained cycle and the result is the plain Delaunay triangulation of the nails, or the chain of the nails
// along the line.
placement::Graph triangulation_graph(const std::vector<placement::Nail> &nails, const RegionGeometry &region);

// The strings of the Eulerian outline (research R-08, R-10). The nails come from the layout, because the
// Eulerian path has no motif. The nails within kOutlineToleranceUm of the outer outline, and of each exclusion,
// form one cycle each, ordered along the outline, and each side between two consecutive nails of a cycle is a
// string. A cycle of two nails gives one string and a cycle of fewer than two nails gives none. The strings
// follow the order of the cycles (outer outline first) then the order along each cycle, and name the nail
// indices.
std::vector<PatternString> outline_strings(const std::vector<placement::Nail> &nails, const RegionGeometry &region);

} // namespace path
} // namespace loomora

#endif
