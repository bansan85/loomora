// Adaptive grid of the mesh placement (spec 005, T060; research R8): a square grid of spacing s on the frame's
// bounding box, one refinement level (four cells of spacing s/2) where the mean edge strength m of a cell's
// pixels is above 16, and the cell corners as nodes, deduplicated and kept when they lie inside the support
// and outside the exclusion zones. Positions are integer micrometers (ADR 0034), rounded to the micrometer
// before any distance check. The nodes are emitted in row-major order, row 0 at the top of the frame. The
// method is plugged in through method_of() in placement.cpp (T064). Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_MESH_HPP
#define LOOMORA_PLACEMENT_MESH_HPP

#include <cstdint>
#include <functional>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/outline.hpp"
#include "placement/placement.hpp"

namespace loomora {
namespace placement {

// A cell is refined once when the mean edge strength of its pixels is above this value (research R8).
constexpr std::uint32_t kMeshRefineMean = 16;

// Largest number of coarse cells on a side of the adaptive grid (decision D4 of tasks.md): a larger grid is
// refused with std::invalid_argument, "grid_spacing_mm: ...", before any cell is visited.
constexpr std::int64_t kMeshMaxCellsSide = 4096;

// The edge strengths of an image for the adaptive grid: the floored strength m of each pixel (0 to 255: the
// Sobel strength of the blurred image, kept where it is 16 or more and 0 below, as in the outline weight of
// research R6; decision D3 of tasks.md), width times height values, row-major, row 0 at the top of the frame.
struct EdgeStrength {
    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::uint8_t> values;
};

// The callbacks of the adaptive grid, with the roles of Context::accepts, Context::add_nail and Context::attempt.
struct MeshHooks {
    // True when the node at (x_um, y_um) may take a nail: at least d_min away from every nail of the run.
    std::function<bool(const PointUm &)> accepts;
    // Keeps a node as a nail, in generation order. The kind of each nail is its contour kind (boundary, exclusion
    // boundary or interior, layout_kind).
    std::function<void(const PlacedNail &)> add;
    // Counts one candidate node. False stops the grid at once (cancel).
    std::function<bool()> attempt;
};

// How the adaptive grid ended.
struct MeshRun {
    bool cancelled;                     // attempt() asked to stop
    std::uint64_t placed;               // nodes given to add()
    std::uint64_t dropped_min_distance; // nodes closer than d_min to a node of this grid already kept
};

// The adaptive grid of the frame: the outline of the geometry is the support, its exclusion polygons are the
// zones, and width_mm by height_mm, centered on (centre_x_mm, centre_y_mm), is the bounding box the lattice covers
// (its top-left corner is the first node of the lattice). spacing_um is the spacing s and min_distance_um the
// minimum distance d_min, both in micrometers.
// A node is kept when it is inside the support, outside the zones, at least d_min away from the nodes kept
// before it, and accepted by hooks.accepts. The grid is refined where the mean edge strength of the pixels of a
// cell is above kMeshRefineMean. Throws std::invalid_argument when the spacing is below 2 micrometers or when
// the edge map does not hold width times height values.
MeshRun adaptive_grid(const Geometry &geometry, const EdgeStrength &edges, std::int64_t spacing_um,
                      std::int64_t min_distance_um, const MeshHooks &hooks);

// The nodes of one loop of the solid shape for the adaptive grid (ADR 0036). A closed loop is
// walked from its first vertex, with a node every spacing_um of its length, so its nodes lie on
// its outline. An open chain has n = max(1, round(L / spacing_um)) nodes at the places of
// place_on_open_arc, where L is its length. Positions are in micrometers. The result is empty below
// two vertices or for a spacing below 1 micrometer.
std::vector<PointUm> loop_samples(const ShapeLoop &shape_loop, std::int64_t spacing_um);

// The cap of the adaptive grid (decision D4), counted on the coarse cells of spacing_um before any of them
// is visited: a grid of more than kMeshMaxCellsSide cells on a side throws std::invalid_argument,
// "grid_spacing_mm: ...". Nothing is refused when the bounding box is less than a micrometer wide or high,
// since adaptive_grid then visits no node. spacing_um is at least 1.
void check_grid_cap(const Geometry &geometry, std::int64_t spacing_um);

// The refusals of a mesh placement before its computation, as mesh_placement meets them at spacing_um (the
// requested spacing): the cap of the adaptive grid, or the checks of the Delaunay refinement on the input
// the run builds (delaunay_validate). Throws std::invalid_argument, "<field>: <reason>", for a refused
// input; the callers map it to LOOMORA_ERR_INVALID_ITEM. Nothing is computed beyond the checks.
void check_mesh_input(const Params &params, const Geometry &geometry, std::int64_t spacing_um);

// The spacing of the next try of the count cap (Clarifications, Q5): 2 % larger, rounded up to the micrometer,
// and at least 1 micrometer larger.
std::int64_t grown_spacing_um(std::int64_t spacing_um);

// The nodes of the mesh placement of a run after the count cap (T063 and T064): the nodes of the mesh method
// (params.mesh_method) at the spacing, which grows by grown_spacing_um while there are more nodes than the
// requested count. The Delaunay mode sizes its triangles, and the radii of its initial points, by
// the density field at 100 % (research R8, rule R7).
struct MeshPlacement {
    bool cancelled;                 // attempt() asked to stop; no node is returned
    std::int64_t spacing_um;        // the effective spacing, in micrometers
    std::vector<PlacedNail> nails;  // the nodes kept, in generation order, each of its contour kind
    // The nodes dropped for being closer than the minimum distance to the outer contour of the
    // support (every node of the mesh, outline nodes included, unless params.support_edge_rule is
    // false), or to a node kept before.
    // The Delaunay mode also counts its own drops at the spacing. Zero means no node was lost
    // to the distance.
    std::uint64_t dropped_min_distance;
    // The sides of the solid shape that the Delaunay mode could not keep as constraints, touching a side or closer than 1
    // micrometer to one (ADR 0036, the contour mode); zero for the adaptive grid and without contours.
    std::uint64_t dropped_constraint_sides;
};

// The mesh placement of a run. spacing_um is the requested spacing and min_distance_um the minimum distance, both
// in micrometers (at least 1). attempt() is called once per candidate node of the adaptive grid, and once per
// spacing of the Delaunay mode; false cancels. Throws std::invalid_argument for a refused input, with the message
// "<field>: <reason>": the grid of more than 4096 cells on a side (decision D4) and the checks of the Delaunay
// refinement (C1 to C6).
MeshPlacement mesh_placement(const Params &params, const Geometry &geometry, std::int64_t spacing_um,
                             std::int64_t min_distance_um, const std::function<bool()> &attempt);

} // namespace placement
} // namespace loomora

#endif
