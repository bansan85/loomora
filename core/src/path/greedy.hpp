// Path computation, greedy search (spec 006): the internal run of the greedy string over the states
// (nail, rotation), with the candidate selection, the residual update, the string budget and the stop
// conditions (research D4, D5, D7, FR-001, FR-003). The implementation is added with T044; these declarations
// are the interface its tests (T042, T043) are written against.
#ifndef LOOMORA_PATH_GREEDY_HPP
#define LOOMORA_PATH_GREEDY_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "admissibility.hpp"

namespace loomora {
namespace path {

// Canvas of one computation (research D2, D3): pixel size and position of pixel (0, 0) in micrometres, the initial
// residual (the target string layers of each pixel, Q8: 1 layer = 256 units) and the mask (1 inside the outline and
// outside every exclusion). Both arrays are row by row, width * height entries. A segment takes one layer, 256 units,
// from each masked pixel it crosses; its gain counts every covered pixel, so a pixel whose residual is 0 or below
// lowers the gain of a segment that crosses it.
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
    double transparency;             // a of one layer: clamped to [0.001, 0.999] and converted once to Q32 by the search
    std::size_t start_nail;
    std::int64_t max_length;         // string budget, micrometres
    double error_threshold_percent;  // stop when the transmittance error (GreedyResult) falls below it, converted once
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
    double error_percent;           // transmittance error: 100 times the mean over the mask of |T_target - T_reached|
};

// Called after each line with the lines drawn and the line limit. A non-zero return cancels the run (stop user);
// the lines drawn stay in the result.
typedef int (*GreedyCallback)(void *user, std::size_t lines, std::size_t max_lines);

// Exact lazy greedy selection (research D7), at most max_lines lines.
GreedyResult run_greedy(const GreedyInput &input, std::size_t max_lines, GreedyCallback callback, void *user);

// The same run, resumable: the state of the run (nail, rotation, residual, length, transmittance error, candidate
// heaps) is kept between calls, so run(m) after run(n) draws the lines n + 1 .. m that run_greedy(input, m) would
// draw. The search owns its input: the canvas residual and mask are moved in, so a caller that moves its input pays
// no copy. One thread at a time.
class GreedySearch {
public:
    explicit GreedySearch(GreedyInput input);
    ~GreedySearch();
    GreedySearch(const GreedySearch &) = delete;
    GreedySearch &operator=(const GreedySearch &) = delete;

    // Draws lines until max_lines lines have been drawn in all, or the run stops. Returns kStopLineLimit when the call
    // stops at the limit and the run can go on; any other stop is final and is returned by every later call. The
    // callback is called after each line with the lines drawn in all and max_lines (non-zero cancels the run).
    StopReason run(std::size_t max_lines, GreedyCallback callback, void *user);

    // The records so far: the start first, then one per line (lines() + 1 records).
    const std::vector<GreedyStep> &steps() const;
    std::size_t lines() const;
    double length_um() const;      // string used, micrometres
    double error_percent() const;  // transmittance error, percent (GreedyResult::error_percent)

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace path
} // namespace loomora

#endif
