// Engine comparison report (spec 009, data-model.md "Engine comparison report"): the definitions of
// compare_report.hpp. Plain text output only, so the report reads the same on every host.
#include "compare_report.hpp"

#include <cstddef>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace loomora {
namespace path {
namespace gpu {
namespace compare {

namespace {

bool same_step(const GreedyStep &a, const GreedyStep &b) {
    return a.kind == b.kind && a.nail == b.nail && a.winding == b.winding;
}

// A difference at step with the records of both sequences. The flags tell whether each sequence has
// the step.
FirstDifference differ_at(std::size_t step, const GreedyStep &cpu, bool cpu_has,
                          const GreedyStep &gpu, bool gpu_has) {
    FirstDifference d = FirstDifference();
    d.found = true;
    d.step = step;
    d.cpu = cpu;
    d.cpu_has_step = cpu_has;
    d.gpu = gpu;
    d.gpu_has_step = gpu_has;
    return d;
}

const char *rotation_name(Rotation rotation) { return rotation == kClockwise ? "cw" : "ccw"; }

// "nail 7 cw" for a step that exists, "none" for one that does not.
std::string step_text(bool has_step, const GreedyStep &step) {
    if (!has_step)
        return "none";
    std::ostringstream out;
    out << "nail " << step.nail << " " << rotation_name(step.winding);
    return out.str();
}

// "cpu: lines=41 stop=line_limit length_um=1200 error=0.123456 ms=3.5" (no trailing space).
std::string engine_text(const char *engine, const EngineSummary &summary) {
    std::ostringstream out;
    out << engine << ": lines=" << summary.lines << " stop=" << stop_name(summary.stop)
        << " length_um=" << std::fixed << std::setprecision(0) << summary.length_um
        << " error=" << std::setprecision(6) << summary.error_percent
        << " ms=" << std::setprecision(1) << summary.ms;
    return out.str();
}

// "identical", or "differs at step 53 (cpu: nail 7 cw, gpu: nail 7 ccw), error difference
// +0.120000".
std::string result_text(const ProjectReport &project) {
    if (!project.difference.found)
        return "identical";
    std::ostringstream out;
    out << "differs at step " << project.difference.step
        << " (cpu: " << step_text(project.difference.cpu_has_step, project.difference.cpu)
        << ", gpu: " << step_text(project.difference.gpu_has_step, project.difference.gpu)
        << "), error difference " << std::showpos << std::fixed << std::setprecision(6)
        << (project.gpu.error_percent - project.cpu.error_percent);
    return out.str();
}

} // namespace

FirstDifference first_difference(const std::vector<GreedyStep> &cpu,
                                 const std::vector<GreedyStep> &gpu) {
    const std::size_t common = cpu.size() < gpu.size() ? cpu.size() : gpu.size();
    for (std::size_t k = 0; k < common; ++k) {
        if (!same_step(cpu[k], gpu[k]))
            return differ_at(k, cpu[k], true, gpu[k], true);
    }
    if (cpu.size() > gpu.size())
        return differ_at(common, cpu[common], true, GreedyStep(), false);
    if (gpu.size() > cpu.size())
        return differ_at(common, GreedyStep(), false, gpu[common], true);
    return FirstDifference();
}

std::string stop_name(StopReason reason) {
    switch (reason) {
    case kStopLineLimit:
        return "line_limit";
    case kStopLengthLimit:
        return "length_limit";
    case kStopErrorThreshold:
        return "error_threshold";
    case kStopNoImprovement:
        return "no_improvement";
    case kStopUser:
        return "user";
    case kStopNone:
        break;
    }
    return "none";
}

std::string report_line(const ProjectReport &project) {
    std::ostringstream out;
    out << project.project << " canvas=" << project.canvas_width << "x" << project.canvas_height
        << " nails=" << project.nails << " " << engine_text("cpu", project.cpu) << " "
        << engine_text("gpu", project.gpu) << " " << result_text(project);
    return out.str();
}

} // namespace compare
} // namespace gpu
} // namespace path
} // namespace loomora
