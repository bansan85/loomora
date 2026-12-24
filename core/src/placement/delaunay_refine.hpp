// Delaunay refinement of the mesh placement (spec 005, research R8 and R15; decisions D4 to D6 of tasks.md):
// a wrapper of Triangle 1.6 (third_party/triangle). The initial points are drawn by Poisson disk
// outside the exclusion zones, at the variable radius of rule R7 (the density field at 100 %);
// their Delaunay triangulation is refined by Triangle
// (circumcentre insertion, minimum angle 20 degrees, a size criterion given by the caller); the vertices of
// the refined triangulation that lie inside the support and outside the zones are the nails, and a vertex
// closer than s to a kept nail is dropped. The triangulation is an intermediate: it is never stored.
// All the positions are integer micrometres (research R4, rule 4); the caller gives the frame and the
// outline in millimetres, converted here. The input is checked before Triangle is called (checks C1 to
// C6 of tasks.md, decision D5), so that the exit() of Triangle is not reached for an accepted input.
// Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_DELAUNAY_REFINE_HPP
#define LOOMORA_PLACEMENT_DELAUNAY_REFINE_HPP

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "placement/density.hpp"
#include "placement/geometry.hpp"
#include "placement/prng.hpp"

namespace loomora {
namespace placement {

// The input of the refinement. The frame is the bounding box of the frame, in millimetres, centred on its centre
// (the origin, as for the density placement). The outline is a closed polygon and
// the exclusions are closed polygons inside it (the frame validator of spec 002 checks it; the checks here repeat
// what Triangle needs).
struct DelaunayInput {
    FrameBox frame;
    std::vector<Point> outline;
    std::vector<std::vector<Point>> exclusions;
    // The spacing s, in micrometres: the minimum distance between two nails, the base radius of
    // the initial Poisson disk (rule R7), and the smallest edge of the refined triangulation
    // (research R8). At least 2.
    std::int64_t spacing_um;
    // The density field at 100 % (rule R7) on the working grid of the image. The initial points
    // get the radius s * clamp(sqrt(rho_max / rho), 1, 4) and are drawn where rho > 0. NULL gives
    // the constant radius s and a uniform sampling of the frame. The field must outlive the call.
    const DensityField *density = NULL;
    // The squared target edge length h(p)^2 at a point, in square micrometres (research R8: h = s / sqrt(rho),
    // capped at 4 s, so h^2 = min(s^2 / rho, 16 s^2)). Called on the centroid of each triangle that Triangle
    // examines. Must return a finite value of at least s^2 on the initial points (checked).
    std::function<double(double x_um, double y_um)> target_squared_um2;
    // Contour mode (ADR 0036): when contour_domain is set, the nails lie in the solid shape.
    // shape_loops are the outlines of the shape, in micrometres, in the frame of this input (the
    // outer contours and the holes, in any order), each one closed or an open chain. shape_inside
    // tells whether a point lies in the shape (required then). The sides of the loops that lie in
    // the layout and keep their distance from the layout and from each other are constraint
    // segments of the triangulation. An open chain has no side from its last point back to its
    // first. The other sides are not constraints, and the nails stay in the shape all the same
    // (delaunay_refine.cpp).
    bool contour_domain = false;
    std::vector<ShapeLoop> shape_loops;
    std::function<bool(const PointUm &)> shape_inside;
    // Outline member (interior fill): false drops the vertices on the outer ring from the nails,
    // within 1 micrometre. They still constrain the triangulation, so the interior keeps its
    // triangles, and they take no place in the minimum distance either. Only the outer ring: the
    // contours of the exclusion zones stay nails.
    bool outline_nails = true;
    // Node rule (minimum distance to the outer contour): true when a vertex may be a nail.
    // A refused vertex is dropped before the spacing check, so it blocks no other vertex.
    // Empty accepts every vertex.
    std::function<bool(const PointUm &)> node_accepts;
};

// The result of the refinement. nails are the vertices kept, in the order Triangle gives them (the same
// input gives the same order). dropped_min_distance counts the vertices refused by node_accepts and
// the vertices closer than s to a vertex already kept (research R8, reason min_distance).
struct DelaunayResult {
    std::vector<PointUm> nails;
    std::uint32_t dropped_min_distance;
    // The sides of the solid shape (contour mode, ADR 0036) that lie in the layout and that were not kept as constraints
    // (they touch a kept side or come within 1 micrometre of it). Zero without the contour mode.
    std::uint64_t dropped_constraint_sides;
};

// The checks of the input (C1 to C3, C5 and C6; there is no angle rule, check C4 of tasks.md was dropped on
// 2026-11-26 after the measurements on Triangle). Returns true when the input is accepted. When it is refused, field
// receives the JSON name of the member (outline, exclusions, grid_spacing_mm) and reason its explanation in
// English, as the messages of loomora_placement_check.
bool delaunay_check(const DelaunayInput &in, std::string *field, std::string *reason);

// The refusals of delaunay_refine before its computation: delaunay_check, then one interior point of each
// exclusion zone (the hole of Triangle). Returns true when the input is accepted. Otherwise as
// delaunay_check, and for a zone with no such point, field "exclusions" and reason "no interior point of an
// exclusion zone was found". No Poisson draw and no Triangle call: the checks of delaunay_refine, without its
// computation.
bool delaunay_validate(const DelaunayInput &in, std::string *field, std::string *reason);

// Runs the refinement. Throws std::invalid_argument with the message "<field>: <reason>" when the input is
// refused by delaunay_check; the caller maps it to LOOMORA_ERR_INVALID_ITEM. Draws the initial points from
// prng (the seed of the run, FR-013). Only out of memory ends the process, through Triangle's exit()
// (decision D5, documented in ADR 0032).
DelaunayResult delaunay_refine(const DelaunayInput &in, Prng &prng);

// The constraint sides that the contour mode of delaunay_refine takes from in: the sides of its
// shape loops that keep their distance, in the order of the loops and of their sides, each as its
// two ends. A closed loop has a side from its last vertex back to its first one, and an open chain
// has none. Used by the tests only. in must pass delaunay_check.
std::vector<std::pair<PointUm, PointUm> > contour_constraint_sides(const DelaunayInput &in);

} // namespace placement
} // namespace loomora

#endif // LOOMORA_PLACEMENT_DELAUNAY_REFINE_HPP
