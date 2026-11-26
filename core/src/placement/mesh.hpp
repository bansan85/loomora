// Adaptive grid of the mesh placement (spec 005, T060; research R8): a square grid of spacing s on the frame's
// bounding box, one refinement level (four cells of spacing s/2) where the mean edge strength m of a cell's
// pixels is above 16, and the cell corners as nodes, deduplicated and kept when they lie inside the support
// and outside the exclusion zones. Positions are integer micrometres (ADR 0031), rounded to the micrometre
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

// The edge strengths of a picture for the adaptive grid: the floored strength m of each pixel (0 to 255: the
// Sobel strength of the blurred picture, kept where it is 16 or more and 0 below, as in the outline weight of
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
    // Keeps a node as a nail, in generation order. The kind of every nail is kKindInterior.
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
// zones, and width_mm by height_mm is the bounding box the lattice covers (its top-left corner is the origin of
// the lattice). spacing_um is the spacing s and min_distance_um the minimum distance d_min, both in micrometres.
// A node is kept when it is inside the support, outside the zones, at least d_min away from the nodes kept
// before it, and accepted by hooks.accepts. The grid is refined where the mean edge strength of the pixels of a
// cell is above kMeshRefineMean. Throws std::invalid_argument when the spacing is below 2 micrometres or when
// the edge map does not hold width times height values.
MeshRun adaptive_grid(const Geometry &geometry, const EdgeStrength &edges, std::int64_t spacing_um,
                      std::int64_t min_distance_um, const MeshHooks &hooks);

} // namespace placement
} // namespace loomora

#endif
