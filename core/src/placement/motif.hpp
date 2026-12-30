// Motif types of the vector mode (spec 010, data-model.md sections 2 and 3, ADR 0034): the pattern
// of a motif and its parameters, the nail and edge values shared by the placement and by the string
// and route code, the graph a pattern is routed on, and the closed list of refusal codes. Every
// length is an integer count of micrometers. A motif holds no coordinate: the nails of a layout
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

// The pattern of a motif. The set is closed (ADR 0025). `none` is not a vector pattern.
enum class MotifPattern {
    kHatching,          // token `hatching`: parallel lines across the shape
    kTriangulation,     // token `triangulation`: a uniform triangle mesh
    kPolygonalPatterns, // token `polygonal_patterns`: a lattice of squares, diamonds or hexagons
    kEulerianPath,      // token `eulerian_path`: nails along the outline of the shape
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
// consecutive lines in micrometers, in the range 1000 to 100000 once parsed. The defaults are the
// ones of data-model.md section 2 (45 degrees and 5000 um).
struct HatchingParams {
    HatchingParams() : angle_deg(45.0), step_um(5000) {}
    double angle_deg;
    std::int64_t step_um;
};

// The parameters of `triangulation`. Contract: the spacing is the nail spacing on the outline and
// inside, in micrometers, in the range 1000 to 100000 once parsed. The default is 10000 um.
struct TriangulationParams {
    TriangulationParams() : spacing_um(10000) {}
    std::int64_t spacing_um;
};

// The parameters of `polygonal_patterns`. Contract: the cell size is the edge length of a cell and
// the spacing of the lattice nails, in micrometers, in the range 1000 to 100000 once parsed. The
// defaults are `squares` and 10000 um.
struct PolygonalParams {
    PolygonalParams() : shape(PolygonShape::kSquares), cell_size_um(10000) {}
    PolygonShape shape;
    std::int64_t cell_size_um;
};

// The parameters of `eulerian_path`. Contract: the spacing is the nail spacing on the outline of
// every outer ring and hole, in micrometers, in the range 1000 to 100000 once parsed. The default
// is 10000 um.
struct EulerianParams {
    EulerianParams() : spacing_um(10000) {}
    std::int64_t spacing_um;
};

// A motif: one pattern and every parameter of every pattern, written out, with no coordinate
// (data-model.md E-3). Contract: only the parameter struct that matches `pattern` is meaningful, the
// others keep their defaults and are never read or compared. A default-constructed motif is a
// hatching motif with the default parameters. Two motifs of the same pattern are equal when the
// parameters of that pattern are equal, which is how a run compares itself with a stored motif (V5).
struct Motif {
    Motif() : pattern(MotifPattern::kHatching) {}
    MotifPattern pattern;
    HatchingParams hatching;
    TriangulationParams triangulation;
    PolygonalParams polygonal;
    EulerianParams eulerian;
};

// A nail in the layout frame, in integer micrometers (data-model.md E-4). Contract: `index` is the
// position in the nail list, from 0, and is stable for a layout. Nails at equal coordinates merge
// into one (research R-13). It is an aggregate, so {index, x_um, y_um} initializes it.
struct Nail {
    std::size_t index;
    std::int64_t x_um;
    std::int64_t y_um;
};

// An edge between two nodes of a graph or two nails of a placement. Contract: `from` and `to` are
// indices into the node (or nail) list of the owner and differ, and `length_um` is the length of
// the segment in micrometers, computed from the rounded ends. It is an aggregate, so
// {from, to, length_um} initializes it.
struct GraphEdge {
    std::size_t from;
    std::size_t to;
    std::int64_t length_um;
};

// Names used by the placement tests and by the pattern tests for the same two values.
typedef GraphEdge Edge;
typedef Nail MotifNail;
typedef GraphEdge MotifEdge;

// A graph of nodes and edges with integer micrometer lengths, the input value of the string and
// route code (hatching parts, lattices and meshes are routed on it). Contract: the node `index`
// equals its position in `nodes`, every edge ends on two existing nodes, and an edge appears once.
// The order of both lists is part of the value: ties are broken by index, so the same graph always
// gives the same result.
struct Graph {
    std::vector<Nail> nodes;
    std::vector<GraphEdge> edges;
};

// The result of placing a motif on an image. Contract: `nails` are ordered by index, the nails of
// one hatching part come as a pair, `edges` are the candidate strings of the pattern between the
// nails (hatching parts, lattice edges inside the shape, and for the triangulation and the Eulerian
// path the sides of the outline cycles between two consecutive nails, the other triangulation edges
// come from the Delaunay triangulation of the nails in the path module), and `dropped_lines` counts
// the hatching parts shorter than the layout minimum distance that were left out. It is 0 for the
// other patterns.
struct MotifPlacement {
    MotifPlacement() : dropped_lines(0) {}
    std::vector<Nail> nails;
    std::vector<GraphEdge> edges;
    std::size_t dropped_lines;
};

// An image of solid shapes in millimeters, in the frame convention of geometry.hpp. Contract: each entry of
// `outers` is the closed outline of one outer ring and each entry of `holes` is the closed outline of one hole,
// all with the last vertex joined to the first. The image is one whole: its bounding box is the box of every outer
// ring, and the even-odd rule over all the rings (outer rings and holes together) decides what lies inside. The rings
// do not overlap or cross each other. An image with a single shape has one outer ring.
struct SolidShape {
    std::vector<std::vector<Point> > outers;
    std::vector<std::vector<Point> > holes;
};

// The closed list of refusal codes of the vector mode (data-model.md section 3). Contract: the list
// is closed, a code is never removed or renumbered, and its token (refusal_token) is stable for the
// tests and the UI. The path module uses the same enum.
enum class RefusalCode {
    kGpuEngine,                // `gpu_engine`: the engine GPU is asked for a vector run
    kNotSolidShapes,           // `not_solid_shapes`: the image is a photograph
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

// The reason of no_nail_in_shape, shared by the vector run (path/job.cpp) and the motif fill. The text of
// refusal_text keeps the period of spec 010 and is not this constant.
constexpr char kNoNailInShapeReason[] = "no nail of the layout lies in the shape";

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

// ---- Placement of a motif (spec 010, research R-03 to R-07, R-13, R-14) ----

// Places the nails of a motif on an image of solid shapes, in integer micrometers of the layout frame. The
// placement is made on the image as a whole: one bounding box over every outer ring, one hatching family, one
// lattice centered on that box, and one triangulation, never one placement per shape.
// `min_distance_um` is the layout minimum distance. The pattern decides the result:
//   hatching: parallel lines at `angle_deg` and `step_um`, centered on the bounding box of all the outer
//     rings. Each inside interval of a line, cut by every outer ring and by every hole (even-odd rule
//     with the half-open crossing rule), is one part: two nails and one edge. A part shorter than
//     `min_distance_um` is left out and counted in `dropped_lines`.
//   triangulation: nails at `spacing_um` along each outline cycle (every outer ring and every hole, every
//     corner included) and Poisson-disk nails inside at the same spacing, refined by Triangle (minimum angle 20
//     degrees). The density is flat and the image is not read. The seed is a fixed constant,
//     never the project `seed`.
//   polygonal_patterns: a lattice of squares, diamonds or honeycomb centered on the bounding box of
//     all the outer rings. An edge is kept when both its ends and its middle lie inside the image
//     (even-odd rule over all the rings) or on an outline (1 um). The nails are the ends of the kept edges.
//   eulerian_path: the outline nails of the triangulation, at `spacing_um` along each outline cycle
//     (every outer ring and every hole, every corner included), and no nail inside. Each side
//     between two consecutive nails of a cycle is an edge.
// Contract: pure and deterministic, the same input gives the same nails and edges in the same
// order. The rules V2 (the motif value against `min_distance_um`) and V4 (nothing fits the shape)
// are checked here. V1 (spool string diameter) and V3 (nail cap) need values this function does
// not get, so the caller checks them with check_string_diameter and check_nail_cap. A motif that
// would need more than 400000 nails is refused with `nail_cap_exceeded` before it is computed. An
// image without an outer ring, with an outer ring or a hole of fewer than 3 vertices, or with a
// coordinate beyond 1000000 mm is refused with `no_solid_shape`. Returns true and sets `out` on success. Returns false and sets `refusal` on
// failure, and leaves `out` unchanged.
bool place_motif(const SolidShape &shape, const Motif &motif, std::int64_t min_distance_um,
                 MotifPlacement &out, Refusal &refusal);

// The side of an image contour that a corner lies on: an outer ring (its nail is a boundary nail) or a hole (its nail is
// an exclusion_boundary nail).
enum class ContourSide {
    kOuter,
    kHole,
};

// A sharp corner of the image contours in integer micrometers of the layout frame (spec 010, corner nails).
struct CornerPoint {
    std::int64_t x_um;
    std::int64_t y_um;
    ContourSide side;
};

// Keeps the corners that are not nearer than `min_distance_um` to any hatching end in `ends` and to any corner kept
// before them. The result keeps the order of `corners`. A dropped corner is not in the result. A `min_distance_um` of 0
// or less keeps every corner. Pure and deterministic.
std::vector<CornerPoint> keep_corners(const std::vector<CornerPoint> &corners, const std::vector<Nail> &ends,
                                      std::int64_t min_distance_um);

// The values of a motif request: the motif object as JSON text and the sizes of the request. The
// checks and the run take it, whoever reads it: the method motif of loomora_placement_run, or the
// anchored rules of a String.
struct MotifRequest {
    MotifRequest()
        : min_distance_mm(0.0), has_string_diameter(false), string_diameter_mm(0.0),
          nail_diameter_mm(0.0), max_nails(0), photograph(false), support_edge_rule(true) {}
    std::string motif_json;    // the "motif" object, compact, as parse_motif reads it
    double min_distance_mm;    // the layout minimum distance, greater than 0, at most 1000 (V2)
    bool has_string_diameter;  // string_diameter_mm is given, so V1 is checked
    double string_diameter_mm; // the spool string diameter, greater than 0, at most 100 (V1)
    double nail_diameter_mm;   // the nail diameter, greater than 0, at most 100
    std::uint32_t
        max_nails;   // the maximum number of nails (V3), from 5 to 100000, 0 when there is none
    bool photograph; // the image is a photograph: refused with not_solid_shapes
    // true (the default): run_motif drops a nail or a corner closer than min_distance_mm to the
    // outline. False: nothing is dropped for the outline, and the minimum distance holds between
    // nails only (Params::support_edge_rule).
    bool support_edge_rule;
    // The support outline in mm (geometry.outline), the physical edge of the nails.
    std::vector<Point> outline;
};

// The checks of a motif request that need no nail, in the order of FR-020: the image is not a
// photograph, the parameter checks of parse_motif, V1 when the spool string diameter is given, then
// V2. Returns false with `refusal` set at the first check that fails. Returns true with `motif` set
// to the parsed motif.
bool check_motif_request(const MotifRequest &request, Motif &motif, Refusal &refusal);

// The result of a motif run: the motif, its nails and edges, the corner nails kept, and the count
// of the nails dropped for the minimum distance to the support outline (reason min_distance).
struct MotifRun {
    MotifRun() : dropped_min_distance(0) {}
    Motif motif;
    MotifPlacement placement;
    std::vector<CornerPoint> corners;
    std::size_t dropped_min_distance;
};

// One flag per nail of `nails`, true when the nail lies at least min_distance_um micrometers from
// the support outline (clear_of_outer_contour). The support edge rule of every placement: run_motif
// drops the nails with a false flag, and place_contour_candidates refuses them.
std::vector<bool> nails_clear_of_edge(const std::vector<Point> &outline,
                                      std::int64_t min_distance_um,
                                      const std::vector<Nail> &nails);

// Runs a motif request on an image of solid shapes, placed as one image (place_motif). The checks of
// check_motif_request come first, then V4 (place_motif). A nail of the pattern, with its edges, and a
// corner closer than request.min_distance_mm to the support outline (request.outline) is dropped and
// counted in dropped_min_distance, unless request.support_edge_rule is false. The other nails keep
// their order. `corners` are the candidate corner nails of the image contours: keep_corners keeps
// those away from the nails of the pattern. Then V3 counts the nails and the corners kept together.
// Returns false with `refusal` set at the first failure, and leaves `out` unchanged. An image with no
// outer ring is refused with no_solid_shape. Pure and deterministic.
bool run_motif(const MotifRequest &request, const SolidShape &image,
               const std::vector<CornerPoint> &corners, MotifRun &out, Refusal &refusal);

// ---- Parsing of the motif members (data-model.md section 2) ----

// Parses the text of a motif object, such as {"pattern":"hatching","hatching":{"step_mm":5}}, and
// checks it: the pattern token (`unknown_token`), the closed member list (a member that is neither
// `pattern` nor a pattern object gives `foreign_member`), every present pattern object (the one
// named by `pattern` is the one the run uses), the ranges (`parameter_out_of_range`), the
// number format (at most 3 decimals, else `too_many_decimals`) and the `shape` token
// (`unknown_token`). An absent member takes its default and the result always holds every member
// of its pattern. A length is converted from mm to integer micrometers by rounding to the nearest
// micrometer (research R-13). The lower bounds of V1 and V2 are not checked here, see the check
// functions below. Contract: pure, reads no file and never reads a `seed`. A text that is not a
// JSON object, or a member that is not a number where a number is expected, is refused with
// `parameter_out_of_range`. Returns true and sets `out` on success. Returns false and sets
// `refusal` on failure, and leaves `out` unchanged.
bool parse_motif(const std::string &json, Motif &out, Refusal &refusal);

// ---- Shared rule checks V1 to V6 (data-model.md section 3) ----
// Each check takes values or counts. It returns true when the rule holds and leaves `refusal`
// unchanged. It returns false when the rule is broken and sets `refusal` to the code and the
// English reason with the placeholders filled in.

// V1 `step_below_string_diameter`: the hatching step is below the spool string diameter (both in
// micrometers). A motif of another pattern has no step and passes.
bool check_string_diameter(const Motif &motif, std::int64_t diameter_um, Refusal &refusal);

// V2 `cell_below_min_distance`: the step (hatching), the spacing (triangulation) or the cell size
// (polygonal_patterns) is below the layout minimum distance (micrometers).
bool check_min_distance(const Motif &motif, std::int64_t min_distance_um, Refusal &refusal);

// V3 `nail_cap_exceeded` at Compute nails: the motif needs more nails than the cap of the layout
// (its Maximum number of nails). The reason starts with "the motif needs".
bool check_nail_cap(std::size_t nails, std::size_t cap, Refusal &refusal);

// V3 `nail_cap_exceeded` at the run: the layout plus the added nails is more than the cap. Same code
// as check_nail_cap, the reason starts with "the run needs".
bool check_run_nail_cap(std::size_t nails, std::size_t cap, Refusal &refusal);

// V4 `no_string_fits`, detail "no line of hatching crosses the shape at this step": fails when
// `lines` is 0.
bool check_hatching_lines(std::size_t lines, Refusal &refusal);

// V4 `no_string_fits`, detail "no lattice edge lies inside the shape": fails when `edges` is 0.
bool check_lattice_edges(std::size_t edges, Refusal &refusal);

// V4 `no_string_fits`, detail "triangulation needs at least 3 nails, found <n>": fails when `nails`
// is below 3.
bool check_triangulation_nails(std::size_t nails, Refusal &refusal);

// V4 `no_string_fits`, detail "an outline has fewer than 2 nails": fails when `nails` is below 2.
bool check_outline_nails(std::size_t nails, Refusal &refusal);

// V5 and V5b at the run: the run motif must equal the stored motif. A different pattern gives
// `motif_of_other_pattern` (V5b). The same pattern with a different parameter gives
// `parameter_mismatch` (V5), naming the first parameter that differs, in the order of the table of
// data-model.md section 2.
bool check_run_matches(const Motif &stored, const Motif &run, Refusal &refusal);

// V6 `start_nail_missing`: the start nail index is not below the number of nails of the layout.
bool check_start_nail(std::size_t start, std::size_t nail_count, Refusal &refusal);

} // namespace placement
} // namespace loomora

#endif
