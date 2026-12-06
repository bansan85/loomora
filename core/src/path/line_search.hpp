// Path computation, line search (spec 009, research D4): the records of the greedy string search, its stop reasons and
// its callback. The CPU search (greedy.hpp) produces them, and the GPU search will produce the same types, so a caller
// of one engine does not need the other.
#ifndef LOOMORA_PATH_LINE_SEARCH_HPP
#define LOOMORA_PATH_LINE_SEARCH_HPP

#include <cstddef>

#include "path/geometry.hpp"

namespace loomora {
namespace path {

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

// Called after each line with the lines drawn and the line limit. A non-zero return cancels the run (stop user);
// the lines drawn stay in the result.
typedef int (*GreedyCallback)(void *user, std::size_t lines, std::size_t max_lines);

} // namespace path
} // namespace loomora

#endif
