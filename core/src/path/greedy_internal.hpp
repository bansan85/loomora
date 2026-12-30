// Path computation, greedy internals (spec 009, research D4, D5): the CPU building blocks of the
// greedy search (greedy.cpp) that the GPU tests compare with. They are declared in
// loomora::path::detail and are not part of the public API of the module: GreedySearch and
// run_greedy are the interface of the search. Only the greedy code and its tests include this
// header.
#ifndef LOOMORA_PATH_GREEDY_INTERNAL_HPP
#define LOOMORA_PATH_GREEDY_INTERNAL_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include "path/geometry.hpp"
#include "path/greedy.hpp"

namespace loomora {
namespace path {
namespace detail {

// A candidate segment from the state that owns it, with its geometry. The gain is an upper bound of
// the gain on the current residual (exact right after an evaluation).
struct Candidate {
    std::int64_t gain;
    std::size_t nail;    // arrival nail
    Rotation rotation;   // arrival rotation
    Point leave;         // rounded departure point, on the owning nail
    Point arrive;        // rounded arrival point
    double length;       // unrounded tangent length, micrometres
    double leave_angle;  // angle of the departure normal
    double arrive_angle; // angle of the arrival normal
};

// The string at the start of a line: the nail it is on and its rotation. arrived tells whether a
// segment has been drawn. If so, arrival_angle is the arrival normal angle of the last segment.
struct StringState {
    std::size_t nail;
    Rotation rotation;
    bool arrived;
    double arrival_angle;
};

// The error sum of a canvas at one moment: sum is the sum over the mask of |T_target - T_reached|
// in Q32, and count is the number of masked pixels.
struct ErrorSum {
    std::uint64_t sum;
    std::uint64_t count;
};

// True when the centre (cx, cy) lies within e / 2 of the segment (ax, ay)-(bx, by) (research D4).
// All four points and the centre are doubled micrometres, so the centre of a pixel is a whole
// number. e is the string diameter in micrometres. Exact in integers. Pure.
bool covers_pixel(std::int64_t cx, std::int64_t cy, std::int64_t ax, std::int64_t ay,
                  std::int64_t bx, std::int64_t by, std::int64_t e);

// Geometry of the segment from nail i with rotation ri to nail j with rotation rj (research D5),
// written to out. Returns false when there is no tangent: the nails are at the same point, or the
// circles overlap. Indices i and j must be below input.nails.size(). The rounded points and the
// step length use input.string_diameter. Pure. out.gain is not set.
bool candidate_geometry(const GreedyInput &input, std::size_t i, Rotation ri, std::size_t j,
                        Rotation rj, Candidate &out);

// Length of the step from the string state to the candidate, in whole micrometres (research D5):
// the arc around the current nail from the arrival point to the departure point, then the tangent.
// Pure.
std::int64_t step_length_um(const GreedyInput &input, const StringState &state, const Candidate &c);

// Gain of the candidate on the residual of the canvas: the decrease of the sum of squared residuals
// when one layer is taken from each masked pixel the segment covers (research D1, D4), in units of
// (1/256 layer)^2. The canvas holds width * height entries in residual and mask, and
// string_diameter is in micrometres. Pure.
std::int64_t segment_gain(const GreedyCanvas &canvas, std::int64_t string_diameter,
                          const Candidate &c);

// |exp(-target) - exp(-placed)| in Q32 for one channel of a pixel, with placed = target - residual:
// the transmittance gap of the colour model (colour separation). Both absorbances are clamped to
// [0, 32] first, the range of exp_neg_q32. Pure.
std::uint64_t colour_gap_q32(std::int64_t target, std::int64_t residual);

// 100 times sum / count in Q32 percent, rounded to the nearest unit. Precondition: count >= 1 and
// count <= 2^31. Pure.
std::uint64_t percent_q32(std::uint64_t sum, std::uint64_t count);

// Transmittance of `units` layers (Q8) in Q32: exp(-coefficient units / 256), the argument rounded
// half up (ADR 0039). coefficient is the layer coefficient in Q32 (layer_coefficient_q32). Pure.
std::uint64_t transmittance_q32(std::uint64_t coefficient, std::int64_t units);

// |T_target - T_reached| in Q32 for a pixel whose target layer count is target (Q8, not clamped)
// and whose residual is residual. Both counts are clamped to [0, max_layers] first (max_layers_q8).
// Pure.
std::uint64_t gap_q32(std::uint64_t coefficient, std::int64_t max_layers, std::int64_t target,
                      std::int64_t residual);

// Transmittance table of the layer model at transparency a: entry k is transmittance_q32 of k
// layers (Q8 units), for k from 0 to max_layers_q8(a). The table has max_layers_q8(a) + 1 entries,
// and entry 0 is 2^32 (no layer). The transparency is clamped by layer_transparency, as in the
// search. Pure.
std::vector<std::uint64_t> build_transmittance_table(double transparency);

// The error sum of the canvas with no layer placed: its residual is the target, so each masked
// pixel contributes gap_q32 of its target with itself (no layer placed, the placed count is 0).
// Returns the sum and the number of masked pixels. The transparency is clamped by
// layer_transparency, as in the search. Precondition: canvas.residual and canvas.mask have width *
// height entries. Pure.
ErrorSum initial_error_sum(const GreedyCanvas &canvas, double transparency);

} // namespace detail
} // namespace path
} // namespace loomora

#endif
