// Engine choice (engine_choice.hpp): the resolution table of data-model.md, with the fit checks of
// research D10.
#include "path/gpu/engine_choice.hpp"

#include <cmath>
#include <cstdint>
#include <string>

#include "internal/decimal.hpp"

namespace loomora {
namespace path {
namespace gpu {

namespace {

const std::uint64_t kMiB = 1024 * 1024;
// Bytes per canvas pixel: the residual (int32) and the target mask (uint32), research D10.
const std::uint64_t kCanvasBytesPerPixel = 4;

const char kReasonCpuRequested[] = "CPU requested.";
const char kReasonGpuUsable[] = "GPU usable";
const char kReasonTooLarge[] = "This computation is larger than the GPU engine can handle.";
const char kReasonTooSmallForAuto[] = "The computation is too small for the GPU engine.";

// Outcome of the fit checks. The reason is "GPU usable" when the GPU can run the job.
struct Fit {
    Refusal refusal;
    std::string reason;
};

// Largest n with n * n <= value. Pre: value is below 2^62.
std::uint64_t integer_sqrt(std::uint64_t value) {
    std::uint64_t root = static_cast<std::uint64_t>(std::sqrt(static_cast<double>(value)));
    while (root * root > value) {
        --root;
    }
    while ((root + 1) * (root + 1) <= value) {
        ++root;
    }
    return root;
}

// True when width x height pixels are at most max_pixels. Computed as a division, so it cannot
// overflow.
bool pixels_fit(std::uint64_t width, std::uint64_t height, std::uint64_t max_pixels) {
    return height == 0 || width <= max_pixels / height;
}

// "Not enough video memory: needs N MB, M MB free." with N rounded up to whole megabytes (research
// D8).
std::string memory_reason(std::uint64_t needed_bytes, std::uint64_t budget_mb) {
    const std::uint64_t needed_mb = (needed_bytes + kMiB - 1) / kMiB;
    return "Not enough video memory: needs " + internal::decimal(needed_mb) + " MB, " +
           internal::decimal(budget_mb) + " MB free.";
}

// Fit checks of the GPU, in the order of research D10: the usable report, the single-buffer limits,
// then the memory budget. A failed check gives the refusal kind and its reason of research D8.
Fit gpu_fit(const EngineQuery &query) {
    const CapabilityReport &report = query.report;
    if (!report.usable) {
        return Fit{Refusal::kUnavailable, report.reason};
    }
    const std::uint64_t max_buffer_bytes = report.max_buffer_mb * kMiB;
    const std::uint64_t max_pixels = max_buffer_bytes / kCanvasBytesPerPixel;
    // The admissibility buffer of N nails holds N * N / 2 bytes, so N is limited by N * N <= 2 *
    // max_buffer_bytes.
    const std::uint64_t max_nails = integer_sqrt(2 * max_buffer_bytes);
    if (!pixels_fit(query.size.width, query.size.height, max_pixels) ||
        query.size.nails > max_nails) {
        return Fit{Refusal::kNoMemory, kReasonTooLarge};
    }
    const std::uint64_t needed_bytes = gpu_bytes_of(query.size);
    const std::uint64_t budget_bytes = report.budget_mb * kMiB;
    if (needed_bytes > budget_bytes) {
        return Fit{Refusal::kNoMemory, memory_reason(needed_bytes, report.budget_mb)};
    }
    return Fit{Refusal::kNone, kReasonGpuUsable};
}

EngineChoice cpu_choice(const std::string &reason) {
    return EngineChoice{kEngineUsedCpu, Refusal::kNone, reason};
}

EngineChoice gpu_choice() { return EngineChoice{kEngineUsedGpu, Refusal::kNone, kReasonGpuUsable}; }

EngineChoice refused_choice(const Fit &fit) {
    return EngineChoice{kEngineUsedCpu, fit.refusal, fit.reason};
}

} // namespace

std::uint64_t gpu_bytes_of(const JobSize &size) {
    const std::uint64_t canvas_bytes = 8 * size.width * size.height;
    const std::uint64_t layer_bytes = 8 * size.layers;
    const std::uint64_t admissible_bytes = size.nails * size.nails / 2;
    const std::uint64_t nail_bytes = 112 * size.nails;
    const std::uint64_t step_bytes = 4 * (size.lines + 1);
    return canvas_bytes + layer_bytes + admissible_bytes + nail_bytes + step_bytes + kMiB;
}

EngineChoice choose_engine(const EngineQuery &query) {
    if (query.requested == kEngineCpu) {
        return cpu_choice(kReasonCpuRequested);
    }
    const Fit fit = gpu_fit(query);
    if (query.requested == kEngineGpu) {
        return fit.refusal == Refusal::kNone ? gpu_choice() : refused_choice(fit);
    }
    // Auto: the CPU takes every computation the GPU does not take, with the reason.
    if (fit.refusal != Refusal::kNone) {
        return cpu_choice(fit.reason);
    }
    if (query.size.nails < query.auto_min_nails) {
        return cpu_choice(kReasonTooSmallForAuto);
    }
    return gpu_choice();
}

} // namespace gpu
} // namespace path
} // namespace loomora
