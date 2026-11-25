// Target size of the mesh placement (spec 005, T061; research R8): h(p) = s / sqrt(rho(p)), capped at 4 s, where
// rho is the density field floored at 0.02. Only sqrt and the four arithmetic operations are used (ADR 0031).
// The Delaunay refinement (T062) reads the size through this function. Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_SIZING_HPP
#define LOOMORA_PLACEMENT_SIZING_HPP

#include <cstdint>

namespace loomora {
namespace placement {

// The floor of rho in the target size (research R8). It has the value of kDensityFloor of the density placement.
constexpr double kSizingRhoFloor = 0.02;

// The cap of the target size, in multiples of the spacing (research R8).
constexpr double kSizingCapFactor = 4.0;

// The target size in micrometres at the point of density rho (rho 1 gives the spacing, rho 0 the cap): the spacing
// s, in micrometres, over the square root of max(rho, 0.02), and at most 4 s. The floor only matters for rho at
// or below zero: below 1/16 the cap is reached first.
double target_size_um(double rho, std::int64_t spacing_um);

} // namespace placement
} // namespace loomora

#endif
