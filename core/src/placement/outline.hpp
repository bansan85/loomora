// Outline placement, "Evenly along the outline" (spec 005, T034 to T036; research R5; data-model.md
// sections 3 and 4): the nails sit on the sharp corners first and the others are spaced by equal arc length
// between them (the rule of place_outline), and they are shared between the selected contours (the outer
// contour, then each exclusion polygon) in proportion to their length. The positions are integer micrometres
// (ADR 0034). The method is place_outline, plugged into method_of() in
// placement.cpp. The edge weights and quantiles below are used by the tests only.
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

// The n nails of one open chain, from its first vertex to its last one (the chain has no closing segment). Nail k
// sits at arc length (k + 0.5) L / n from the first vertex, where L is the length of the chain (open_arc_length),
// so each end has half a step of margin and no nail lies on the chord between the ends. The positions are rounded
// as in place_on_contour, and the result is empty when n is 0 or the chain has no length.
std::vector<PointUm> place_on_open_arc(const std::vector<Point> &chain, std::uint32_t n);

// The n nails of one open chain of the outline fill that no placed nail blocks (FR-007a). The count
// is capped at floor(L / min_um), where L is the open length of the chain rounded to the
// micrometre, as place_outline rounds its closed lengths. The nails are those of place_on_open_arc.
// The caller drops the nails outside the layout. min_um is at least 1.
std::vector<PointUm> place_on_open_chain(const std::vector<Point> &chain, std::uint32_t n,
                                         std::int64_t min_um);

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

// The outline placement (a MethodFn, data-model.md section 4). The selected contours are the outer
// contour (targets.outer) and each exclusion polygon (targets.exclusions), in generation order: the
// outer contour first, then the exclusion polygons by index. The nails are shared by length, and
// each contour gets at most floor(L / d_min) nails (the count above is dropped). On each contour,
// the sharp corners come first: a vertex where the contour turns by more than 30 degrees, tested as
// singular.cpp does, on the contour as it is placed (after the nailing area clip, so a corner made
// by the clip counts). Each corner takes a nail. When there are more
// corners than nails, the strongest corners keep the nails (strength -dot of the two segments, ties
// to the first along the contour) and the contour gets no other nail. Otherwise the nails left
// after the corners are shared between the stretches from a corner to the next one, by length
// (allocate_by_length), and each stretch takes its share at the half steps of place_on_contour,
// strictly inside it. A contour without a corner is spaced as place_on_contour does. A corner
// refused by the minimum distance is dropped. Each nail is kept only when the minimum distance
// holds against every nail accepted before it and against the support edge. The nails of a contour
// are generated in position order along it. Reason: no_nailing_area when no selected contour has a
// length, min_distance when fewer nails than requested were placed, none otherwise.
Reason place_outline(Context &ctx);

// The sampling step of the edge weight, in micrometres (research R6): min(d_min, nail diameter) / 10 in whole
// micrometres (at least 1). When length / step exceeds 1,000,000 samples, the step is raised to
// ceil(length / 1,000,000).
std::int64_t sample_step_um(std::int64_t length_um, std::int64_t d_min_um, std::int64_t diameter_um);

// The edge weight w of each sample of a contour (research R6): sample j sits at arc length j * step from the
// first vertex, and its weight is the largest edge value (0 to 255) within Euclidean distance 2 px of the
// pixel of its point. The pixel of a point is taken on the bounding box of `outline` (the frame), row 0 at
// the top edge, clamped to the image; the pixels outside the image are not counted. `edges` holds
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

} // namespace placement
} // namespace loomora

#endif
