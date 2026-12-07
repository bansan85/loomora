// Engine choice of one computation (spec 009, data-model.md "Resolution of the engine used",
// research D8 and D10). A pure function: it takes the engine requested, the capability report and
// the size of the computation, and it gives the engine used, the reason in one line and the refusal
// kind. It holds no state and touches no GPU, clock or environment. It hides the memory estimate,
// the single-buffer limits and the memory reason text.
#ifndef LOOMORA_PATH_GPU_ENGINE_CHOICE_HPP
#define LOOMORA_PATH_GPU_ENGINE_CHOICE_HPP

#include <cstdint>
#include <string>

#include "path/gpu/gpu_capability.hpp"
#include "path/request.hpp"

namespace loomora {
namespace path {

// Engine that runs a job (the "used" member of loomora_path_job_engine). Never auto. The numbers
// are those of the C API: 0 cpu, 1 gpu.
enum EngineUsed { kEngineUsedCpu = 0, kEngineUsedGpu = 1 };

namespace gpu {

// Refusal of a request. kUnavailable maps to LOOMORA_ERR_INVALID_ITEM with the reason of the
// report. kNoMemory maps to LOOMORA_ERR_NO_MEMORY with the memory reason. kNone means the request
// is not refused.
enum class Refusal { kNone, kUnavailable, kNoMemory };

// Size of a computation: canvas pixels width x height, nails, line limit, and layers K =
// max_layers_q8 + 1.
struct JobSize {
    std::uint64_t width;
    std::uint64_t height;
    std::uint64_t nails;
    std::uint64_t lines;
    std::uint64_t layers;
};

// Input of choose_engine.
struct EngineQuery {
    Engine requested;
    CapabilityReport report;
    JobSize size;
    // "Worth using" threshold of Auto: Auto takes the GPU only with at least this many nails. Zero,
    // the default, means the GPU whenever the report is usable and the job fits. gpu and cpu
    // requests do not read it.
    std::uint64_t auto_min_nails;
};

// Answer of choose_engine.
struct EngineChoice {
    EngineUsed used; // kEngineUsedCpu when the request is refused
    Refusal refusal;
    std::string reason; // one line: why this engine is used, or why the request is refused
};

// GPU memory estimate in bytes: 8 W H + 8 K + N^2 / 2 + 112 N + 4 (L + 1) + 1 MiB (data-model.md,
// Memory estimate). Pre: the sizes are within the single-buffer limits of research D10, so that no
// term overflows 64 bits.
std::uint64_t gpu_bytes_of(const JobSize &size);

// Resolves the engine as the table of data-model.md does. A gpu request is refused, with the
// reason, when the GPU cannot run the job. An auto request is never refused: it takes the CPU and
// gives the reason. Never fails. Post: used is kEngineUsedGpu only when the report is usable, the
// job fits the single-buffer limits and the memory budget, and (for auto) the nail count reaches
// auto_min_nails.
EngineChoice choose_engine(const EngineQuery &query);

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
