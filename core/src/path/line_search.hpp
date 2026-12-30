// Path computation, line search (spec 009, research D4): the records of the greedy string search,
// its stop reasons and its callback. The CPU search (greedy.hpp) and the GPU search
// (gpu/gpu_search.hpp) produce them, so a caller of one engine does not need the other.
// Offers: the records, the stop reasons and the LineSearch interface. Hides: the engines, which a
// caller reaches through a LineSearch pointer.
#ifndef LOOMORA_PATH_LINE_SEARCH_HPP
#define LOOMORA_PATH_LINE_SEARCH_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include "path/geometry.hpp"

namespace loomora {
namespace path {

enum StepKind { kStepStart = 0, kStepSegment = 1 };

// One step of the sequence (FR-003): the nail reached and its rotation. Each spool of the run starts with a start
// record at its first nail.
struct GreedyStep {
    StepKind kind;
    std::size_t nail;
    Rotation winding;
    std::size_t spool;      // the spool that draws the step: its index in the spools of the run
    std::int64_t length_um; // length of the segment, micrometers (0 for a start)
};

// Stop reasons, in the order of the stop conditions of data-model.md and the numbers of loomora_path.h.
enum StopReason {
    kStopNone = 0,
    kStopLineLimit,
    kStopLengthLimit,
    kStopErrorThreshold,
    kStopNoImprovement,
    kStopUser,
    kStopPatternComplete // 6: a vector run only, never kStopNoImprovement (spec 010 R-12)
};

// Called after each line with the lines drawn and the line limit. A non-zero return cancels the run
// (stop user). The lines drawn stay in the result.
typedef int (*GreedyCallback)(void *user, std::size_t lines, std::size_t max_lines);

// The greedy string search as its callers use it (spec 009, research D4): a resumable run that
// draws lines in calls, and the records and errors of the lines drawn so far. The Job holds one
// search through this interface, whatever the engine. The search owns its input. A search is used
// by one thread at a time.
class LineSearch {
  public:
    virtual ~LineSearch() {}
    LineSearch(const LineSearch &) = delete;
    LineSearch &operator=(const LineSearch &) = delete;

    // Draws lines until max_lines lines have been drawn in all, or the run stops. Returns
    // kStopLineLimit when the call stops at the limit and the run can go on. Any other stop is
    // final: every later call returns it. The callback reports the lines drawn in all and
    // max_lines. A non-zero return cancels the run.
    virtual StopReason run(std::size_t max_lines, GreedyCallback callback, void *user) = 0;

    // The records so far: a start for each spool that has drawn, then one per line. The reference
    // stays valid until the next call of run.
    virtual const std::vector<GreedyStep> &steps() const = 0;
    virtual std::size_t lines() const = 0;
    virtual double length_um() const = 0; // string used, micrometers
    virtual double
    error_percent() const = 0; // transmittance error, percent (GreedyResult::error_percent)

  protected:
    LineSearch() {}
};

} // namespace path
} // namespace loomora

#endif
