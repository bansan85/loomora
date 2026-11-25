// Path computation, greedy search (spec 006): the internal run of the greedy string over the states
// (nail, rotation), with the candidate selection, the residual update, the string budget and the stop
// conditions (research D4, D5, D7, FR-001, FR-003). The implementation is added with T044; these declarations
// are the interface its tests (T042, T043) are written against.
#ifndef LOOMORA_PATH_GREEDY_HPP
#define LOOMORA_PATH_GREEDY_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include "admissibility.hpp"

namespace loomora {
namespace path {

// Canvas of one computation (research D2, D3): pixel size and position of pixel (0, 0) in micrometres, the
// initial residual (target darkness in Q16, 1.0 = 65536) and the mask (1 inside the outline and outside every
// exclusion). Both arrays are row by row, width * height entries.
struct GreedyCanvas {
    std::int64_t width;
    std::int64_t height;
    std::int64_t pixel_um;
    std::int64_t origin_x;
    std::int64_t origin_y;
    std::vector<std::int64_t> residual;
    std::vector<std::uint8_t> mask;
};

// Input of run_greedy: the canvas, the admissibility table built for the same nails in the same order, and the
// string. The start state is (start_nail, kClockwise).
struct GreedyInput {
    GreedyCanvas canvas;
    const AdmissibilityTable *admissibility;
    std::vector<NailGeometry> nails;
    std::int64_t string_diameter;    // e, micrometres
    std::int64_t transparency;       // page transparency, Q16: the coverage of every covered pixel
    std::size_t start_nail;
    std::int64_t max_length;         // string budget, micrometres
    double error_threshold_percent;  // stop when 100 * sqrt(E / E0) falls below it
};

enum StepKind {
    kStepStart = 0,
    kStepSegment = 1
};

// One step of the sequence (FR-003): the nail reached and its rotation. The first step is the start.
struct GreedyStep {
    StepKind kind;
    std::size_t nail;
    Rotation winding;
};

// Stop reasons, in the order of the stop conditions of data-model.md.
enum StopReason {
    kStopNone = 0,
    kStopLineLimit,
    kStopLengthLimit,
    kStopErrorThreshold,
    kStopNoImprovement,
    kStopUser
};

struct GreedyResult {
    std::vector<GreedyStep> steps;  // lines = steps.size() - 1
    StopReason stop;
    std::size_t lines;
    double length_um;               // string used, micrometres
    double error_percent;           // 100 * sqrt(E / E0)
};

// Called after each line with the lines drawn and the line limit. A non-zero return cancels the run (stop user);
// the lines drawn stay in the result.
typedef int (*GreedyCallback)(void *user, std::size_t lines, std::size_t max_lines);

// Exact lazy greedy selection (research D7), at most max_lines lines.
GreedyResult run_greedy(const GreedyInput &input, std::size_t max_lines, GreedyCallback callback, void *user);

} // namespace path
} // namespace loomora

#endif
