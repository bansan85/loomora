// Motif types of the vector mode (spec 010, data-model.md sections 2 and 3, ADR 0034): the pattern
// of a motif and its parameters, the nail and edge values shared by the placement and by the string
// and route code, the graph a pattern is routed on, and the closed list of refusal codes. Every
// length is an integer count of micrometres. A motif holds no coordinate: the nails of a layout
// stay in its own nail list (data-model.md E-3). Values only, no I/O. Internal header, never
// installed.
#ifndef LOOMORA_PLACEMENT_MOTIF_HPP
#define LOOMORA_PLACEMENT_MOTIF_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "placement/geometry.hpp"

namespace loomora {
namespace placement {

// The pattern of a motif. The set is closed (ADR 0025): `eulerian_path` has no motif, because its
// nails come from the outline of the layout, and `none` is not a vector pattern.
enum class MotifPattern {
    kHatching,          // token `hatching`: parallel lines across the shape
    kTriangulation,     // token `triangulation`: a uniform triangle mesh
    kPolygonalPatterns, // token `polygonal_patterns`: a lattice of squares, diamonds or hexagons
};

// The cell shape of the pattern `polygonal_patterns`. The set is closed. Tokens: `squares`,
// `diamonds` and `honeycomb`.
enum class PolygonShape {
    kSquares,
    kDiamonds,
    kHoneycomb,
};

// The parameters of `hatching`. Contract: the angle is in degrees from the horizontal axis of the
// layout frame, in the range 0 to 180 once parsed. The step is the distance between two
// consecutive lines in micrometres, in the range 1000 to 100000 once parsed. The defaults are the
// ones of data-model.md section 2 (45 degrees and 5000 um).
struct HatchingParams {
    HatchingParams() : angle_deg(45.0), step_um(5000) {}
    double angle_deg;
    std::int64_t step_um;
};

// The parameters of `triangulation`. Contract: the spacing is the nail spacing on the outline and
// inside, in micrometres, in the range 1000 to 100000 once parsed. The default is 10000 um.
struct TriangulationParams {
    TriangulationParams() : spacing_um(10000) {}
    std::int64_t spacing_um;
};

// The parameters of `polygonal_patterns`. Contract: the cell size is the edge length of a cell and
// the spacing of the lattice nails, in micrometres, in the range 1000 to 100000 once parsed. The
// defaults are `squares` and 10000 um.
struct PolygonalParams {
    PolygonalParams() : shape(PolygonShape::kSquares), cell_size_um(10000) {}
    PolygonShape shape;
    std::int64_t cell_size_um;
};

// A motif: one pattern and every parameter of every pattern, written out, with no coordinate
// (data-model.md E-3). Contract: only the parameter struct that matches `pattern` is meaningful, the
// other two keep their defaults and are never read or compared. A default-constructed motif is a
// hatching motif with the default parameters. Two motifs of the same pattern are equal when the
// parameters of that pattern are equal, which is how a run compares itself with a stored motif (V5).
struct Motif {
    Motif() : pattern(MotifPattern::kHatching) {}
    MotifPattern pattern;
    HatchingParams hatching;
    TriangulationParams triangulation;
    PolygonalParams polygonal;
};

// A nail in the layout frame, in integer micrometres (data-model.md E-4). Contract: `index` is the
// position in the nail list, from 0, and is stable for a layout. Nails at equal coordinates merge
// into one (research R-13). It is an aggregate, so {index, x_um, y_um} initialises it.
struct Nail {
    std::size_t index;
    std::int64_t x_um;
    std::int64_t y_um;
};

// An edge between two nodes of a graph or two nails of a placement. Contract: `from` and `to` are
// indices into the node (or nail) list of the owner and differ, and `length_um` is the length of
// the segment in micrometres, computed from the rounded ends. It is an aggregate, so
// {from, to, length_um} initialises it.
struct GraphEdge {
    std::size_t from;
    std::size_t to;
    std::int64_t length_um;
};

// Names used by the placement tests and by the pattern tests for the same two values.
typedef GraphEdge Edge;
typedef Nail MotifNail;
typedef GraphEdge MotifEdge;

// A graph of nodes and edges with integer micrometre lengths, the input value of the string and
// route code (hatching parts, lattices and meshes are routed on it). Contract: the node `index`
// equals its position in `nodes`, every edge ends on two existing nodes, and an edge appears once.
// The order of both lists is part of the value: ties are broken by index, so the same graph always
// gives the same result.
struct Graph {
    std::vector<Nail> nodes;
    std::vector<GraphEdge> edges;
};

// The result of placing a motif on a shape. Contract: `nails` are ordered by index, the nails of
// one hatching line come as a pair, `edges` are the candidate strings of the pattern between the
// nails (hatching parts, lattice edges inside the shape, triangulation edges), and `dropped_lines`
// counts the hatching parts shorter than the layout minimum distance that were left out. It is 0
// for the other patterns.
struct MotifPlacement {
    MotifPlacement() : dropped_lines(0) {}
    std::vector<Nail> nails;
    std::vector<GraphEdge> edges;
    std::size_t dropped_lines;
};

// A solid shape in millimetres, in the frame convention of geometry.hpp. Contract: `outer` is the
// closed outer outline and each entry of `holes` is the closed outline of one hole, both with the
// last vertex joined to the first. The even-odd rule decides what lies inside.
struct SolidShape {
    std::vector<Point> outer;
    std::vector<std::vector<Point> > holes;
};

// The closed list of refusal codes of the vector mode (data-model.md section 3). Contract: the list
// is closed, a code is never removed or renumbered, and its token (refusal_token) is stable for the
// tests and the UI. The path module uses the same enum.
enum class RefusalCode {
    kGpuEngine,                // `gpu_engine`: the engine GPU is asked for a vector run
    kNotSolidShapes,           // `not_solid_shapes`: the picture is a photograph
    kNoSolidShape,             // `no_solid_shape`: the layout has no outline inside it
    kNoNailInShape,            // `no_nail_in_shape`: no nail of the layout lies in the shape
    kPatternNotVector,         // `pattern_not_vector`: fill_pattern is `none`
    kParameterOutOfRange,      // `parameter_out_of_range`: a value is outside its range
    kTooManyDecimals,          // `too_many_decimals`: a value has more than 3 decimals
    kForeignMember,            // `foreign_member`: a member of another pattern or an unknown one
    kStepBelowStringDiameter,  // `step_below_string_diameter` (V1)
    kCellBelowMinDistance,     // `cell_below_min_distance` (V2)
    kNailCapExceeded,          // `nail_cap_exceeded` (V3)
    kNoStringFits,             // `no_string_fits` (V4)
    kParameterMismatch,        // `parameter_mismatch` (V5)
    kMotifOfOtherPattern,      // `motif_of_other_pattern` (V5b)
    kStartNailMissing,         // `start_nail_missing` (V6)
    kUnknownToken,             // `unknown_token`: a token is not in its list
};

// A refusal: the code and the English reason with every placeholder filled in. Contract: `code`
// and `reason` are meaningful only after a function returned false, and a function that returns
// true leaves them unchanged.
struct Refusal {
    Refusal() : code(RefusalCode::kGpuEngine) {}
    RefusalCode code;
    std::string reason;
};

// The stable token of a code, such as "foreign_member" (data-model.md section 3). Never null.
const char *refusal_token(RefusalCode code);

// The reason text of a code with its placeholders left in, such as "`<member>` has more than 3
// decimals", written with angle brackets around each name (data-model.md section 3). The checks
// fill the placeholders in. Never null.
const char *refusal_text(RefusalCode code);

} // namespace placement
} // namespace loomora

#endif
