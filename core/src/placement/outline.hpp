// Outline placement, "Evenly along the outline" (spec 005, T034 to T036; research R5; data-model.md
// sections 3 and 4): the nails are spaced by equal arc length along the outline, and shared between the
// selected contours (the outer contour, then each exclusion polygon) in proportion to their length. The
// positions are integer micrometres (ADR 0031). The method is place_outline, plugged into method_of() in
// placement.cpp. Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_OUTLINE_HPP
#define LOOMORA_PLACEMENT_OUTLINE_HPP

#include <cstdint>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/placement.hpp"

namespace loomora {
namespace placement {

// A position in integer micrometres, frame convention (research R9).
struct PointUm {
    std::int64_t x;
    std::int64_t y;
};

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

// The outline placement (a MethodFn, data-model.md section 4). The selected contours are the outer contour
// (targets.outer) and each exclusion polygon (targets.exclusions), in generation order: the outer contour
// first, then the exclusion polygons by index. The nails are shared by length, each contour gets at most
// floor(L / d_min) nails (the count above is dropped), and each nail is kept only when the minimum distance
// holds against every nail accepted before it. Reason: no_zone when no selected contour has a length,
// min_distance when fewer nails than requested were placed, none otherwise.
Reason place_outline(Context &ctx);

} // namespace placement
} // namespace loomora

#endif
