// Outline placement, "Evenly along the outline" (spec 005, T034 to T036; research R5; data-model.md
// sections 3 and 4): the nails are spaced by equal arc length along the outline, and shared between the
// selected contours (the outer contour, then each exclusion polygon) in proportion to their length. The
// edge placement (spec 005, T055 and T056; research R6) uses the same contours and the same sharing, with
// the mass of each contour instead of its length, and places the nails at equal-mass quantiles: the mass
// is higher where the strong edges of the picture reach the contour. The positions are integer micrometres
// (ADR 0034). The methods are place_outline and place_edge, plugged into method_of() in placement.cpp.
// Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_OUTLINE_HPP
#define LOOMORA_PLACEMENT_OUTLINE_HPP

#include <cstdint>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/placement.hpp"

namespace loomora {
namespace placement {

// The n nails of one closed polygon, evenly spaced by arc length (research R5): nail k sits at arc length
// (k + 0.5) L / n from the first vertex, where L is the length of the polygon, so no nail sits on the
// first vertex. Each position is a linear interpolation on the segment that holds it, rounded to the
// micrometre (ties away from zero). The nails are returned in order k = 0 .. n-1. The result is empty when
// n is 0 or the polygon has no length.
std::vector<PointUm> place_on_contour(const std::vector<Point> &polygon, std::uint32_t n);

// Shares n nails between contours of the given lengths in micrometres (research R5): contour i gets
// floor(n L_i / T) nails, where T is the sum of the lengths, and the leftover nails go to the largest
// remainders, ties to the smaller index. A contour of zero length gets no nail. The sum of the result is n
// when T is positive; when T is zero, every contour gets zero.
std::vector<std::uint32_t> allocate_by_length(std::uint32_t n,
                                              const std::vector<std::int64_t> &lengths_um);

// The selected contours in generation order (research R5): the outer contour (targets.outer), then the
// exclusion polygons by index (targets.exclusions), with the kind of nail each one carries. Shared by the
// outline, edge and density placements.
void selected_contours(const Params &params, const Geometry &geometry,
                       std::vector<const std::vector<Point> *> &contours,
                       std::vector<std::uint32_t> &kinds);

// The outline placement (a MethodFn, data-model.md section 4). The selected contours are the outer contour
// (targets.outer) and each exclusion polygon (targets.exclusions), in generation order: the outer contour
// first, then the exclusion polygons by index. The nails are shared by length, each contour gets at most
// floor(L / d_min) nails (the count above is dropped), and each nail is kept only when the minimum distance
// holds against every nail accepted before it. Reason: no_zone when no selected contour has a length,
// min_distance when fewer nails than requested were placed, none otherwise.
Reason place_outline(Context &ctx);

// The sampling step of the edge weight, in micrometres (research R6): min(d_min, nail diameter) / 10 in whole
// micrometres (at least 1). When length / step exceeds 1,000,000 samples, the step is raised to
// ceil(length / 1,000,000).
std::int64_t sample_step_um(std::int64_t length_um, std::int64_t d_min_um, std::int64_t diameter_um);

// The edge weight w of each sample of a contour (research R6): sample j sits at arc length j * step from the
// first vertex, and its weight is the largest edge value (0 to 255) within Euclidean distance 2 px of the
// pixel of its point. The pixel of a point is taken on the bounding box of `outline` (the frame), row 0 at
// the top edge, clamped to the picture; the pixels outside the picture are not counted. `edges` holds
// width times height values, row-major. The result has ceil(length / step) weights, empty when the contour
// has no length.
std::vector<std::uint32_t> sample_weights(const std::vector<Point> &contour, const std::vector<Point> &outline,
                                          std::int64_t step_um, const std::vector<std::uint8_t> &edges,
                                          std::uint32_t width, std::uint32_t height);

// The n nails of a contour at the equal-mass quantiles (research R6): sample j has the mass density
// rho_j = (51 + 2 w_j) / 510 on [j step, (j + 1) step), the last sample ending at the perimeter, and nail k
// sits at the mass (2k + 1) / (2n) of the total. Exact integer arithmetic, rounded to the micrometre (ties
// away from zero). The nails are returned in order k = 0 .. n-1; empty when n is 0 or there is no sample.
std::vector<PointUm> place_on_quantiles(const std::vector<Point> &contour, std::uint32_t n, std::int64_t step_um,
                                        const std::vector<std::uint32_t> &weights);

// The edge placement (a MethodFn, data-model.md section 4; research R6). The contours are those of the outline
// placement; each contour's mass is the sum of its samples' masses, and the nails are shared between the
// contours by mass with the caps of place_outline. Each contour gets its nails at its equal-mass quantiles.
// The edge map is that of the detector (edge_map, edges.hpp). Reason: no_zone when no selected contour has a
// length, no_edge when no selected sample has an edge (no nail is placed), min_distance when fewer nails than
// requested were placed, none otherwise.
Reason place_edge(Context &ctx);

} // namespace placement
} // namespace loomora

#endif
