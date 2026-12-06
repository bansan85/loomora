// Engine comparison report (spec 009, data-model.md "Engine comparison report", US4): the line
// writer and the first-difference finder of the comparison battery (test_gpu_compare.cpp). Test
// code only. It holds no engine, no clock and no file: the caller gives the summaries, the times
// and the step sequences. Offers: first_difference() and report_line(), with stop_name() for the
// stop text. Hides: the text layout of the line and the number formats. The step index counts the
// start record as step 0, and the record of line k as step k, as GreedyResult::steps does.
#ifndef LOOMORA_TESTS_PATH_GPU_COMPARE_REPORT_HPP
#define LOOMORA_TESTS_PATH_GPU_COMPARE_REPORT_HPP

#include <cstddef>
#include <string>
#include <vector>

#include "path/line_search.hpp"

namespace loomora {
namespace path {
namespace gpu {
namespace compare {

// What one engine produced for one project. ms is the run time measured by the caller, in
// milliseconds.
struct EngineSummary {
    std::size_t lines;
    StopReason stop;
    double length_um;
    double error_percent;
    double ms;
};

// The first position where two step sequences differ. found is false when the sequences are equal.
// A sequence that ends before the other one differs at its end: its has_step flag is false there.
struct FirstDifference {
    bool found;
    std::size_t step;
    bool cpu_has_step;
    bool gpu_has_step;
    GreedyStep cpu;
    GreedyStep gpu;
};

// One line of the report: the project, its canvas and nails, and both engines.
struct ProjectReport {
    std::string project;
    std::size_t nails;
    std::size_t canvas_width;
    std::size_t canvas_height;
    EngineSummary cpu;
    EngineSummary gpu;
    FirstDifference difference;
};

// Finds the first step where the sequences differ in kind, nail or rotation. Pre: none. Never
// fails.
FirstDifference first_difference(const std::vector<GreedyStep> &cpu,
                                 const std::vector<GreedyStep> &gpu);

// The name of a stop reason in the report: line_limit, length_limit, error_threshold,
// no_improvement, user or none. Never fails.
std::string stop_name(StopReason reason);

// The report line of a project, without a line break. It has the project, the canvas, the nails,
// the summary of each engine, then "identical", or the first differing step with the nail and
// rotation of both engines and the difference of the final errors (gpu minus cpu). Never fails.
std::string report_line(const ProjectReport &project);

} // namespace compare
} // namespace gpu
} // namespace path
} // namespace loomora

#endif
