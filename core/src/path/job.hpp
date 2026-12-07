// Path computation, job (spec 006): the state of one computation (prepare, run, finished, stopped), created from a
// request and the project it names, advanced by the caller a bounded number of lines per call, with the progress, the
// steps and the result object (FR-001, FR-003, FR-004; research D2, D8, D9, D10, D11; data-model.md "Job"). The job
// copies everything it reads from the project at creation, so closing the project does not affect it. A job is used
// by one thread at a time. It also reports the engine it runs on (spec 009, JobEngine).
#ifndef LOOMORA_PATH_JOB_HPP
#define LOOMORA_PATH_JOB_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "path/gpu/engine_choice.hpp"
#include "placement/motif.hpp"
#include "path/request.hpp"

namespace loomora {
namespace format {
class ProjectReader;
}
namespace path {
namespace gpu {
class GpuRuntime;
}

// Phases of a job (data-model; loomora_path_progress.phase).
enum JobPhase { kJobPrepare = 0, kJobRun = 1, kJobFinished = 2, kJobStopped = 3 };

// Progress callback of advance, the signature of loomora_progress_fn: lines drawn and the line limit. A non-zero
// return cancels the run.
typedef int32_t (*JobCallback)(void *user, uint64_t done, uint64_t total);

// One record of the sequence (loomora_step): type 0 segment, 1 start; rotation 0 clockwise, 1 counter-clockwise.
struct JobStep {
    std::uint32_t nail;        // identifier of the nail in its layout
    std::uint32_t spool_index; // always 0 (one spool per computation)
    std::uint8_t rotation;
    std::uint8_t type;
    std::uint8_t level;        // always 0 (research D10)
};

// The progress of a job (loomora_path_progress). The stop reason uses the numbers of loomora_path.h: 0 none,
// 1 line_limit, 2 length_limit, 3 error_threshold, 4 no_improvement, 5 user,
// 6 pattern_complete (a vector run only, never 4).
struct JobProgress {
    std::uint32_t phase;
    std::uint32_t stop_reason;
    std::uint64_t lines;
    double length_mm;
    double error_percent;
    std::uint32_t level;       // 0 standard, 1 high_quality, 2 low_memory
    std::uint32_t canvas_w;
    std::uint32_t canvas_h;
};

// The project values the job copied at creation, for the settings and the preview.
struct JobSource {
    std::string spool_color;     // "#rrggbb" of the spool
    double spool_diameter_mm;    // the spool's diameter_mm
    double min_distance_mm;      // compute.json, layouts.<lid>.min_distance_mm
    double string_diameter_mm;   // the diameter used by the computation
};

// Pairing of the doubled strings of a vector run (spec 010, FR-021, research R-09): the closed list of the tokens of
// compute_path.pairing. Only triangulation and polygonal_patterns read it. The numbers are fixed, never renumbered.
enum Pairing {
    kPairingGreedyLocal = 0, // token "greedy_local" (default): greedy pairing by shortest pair, then local exchanges
    kPairingExact = 1        // token "exact": minimum-weight perfect matching by LEMON (O-7)
};

// The vector-mode inputs a job carries from its request and its layout (spec 010, T020). They are set at creation and
// read by the vector run. They do not change the photographic run.
struct JobVector {
    JobVector() : has_motif(false), pairing(kPairingGreedyLocal) {}
    bool has_motif;          // true when the layout of the job holds a motif (contracts/motif-layout.md)
    placement::Motif motif;  // the motif of the layout, meaningful only when has_motif
    Pairing pairing;         // the pairing of the request, greedy_local when the request has no pairing member
};

// The engine information of a job (data-model "Computation run"). Set at creation, except elapsed_ms and batches.
struct JobEngine {
    Engine requested;          // the engine of the request: auto, cpu or gpu
    EngineUsed used;           // the engine that runs the job
    std::string adapter;       // name of the adapter when used is the GPU, else empty
    GpuAdapter adapter_kind;   // gpu_adapter of the request: hardware or software
    std::string reason;        // one line: why this engine was used
    std::uint64_t elapsed_ms;  // preparation and run time, summed over the advance calls that run (0 at creation)
    std::uint64_t batches;     // number of CPU and GPU exchanges during the run: 0 on the CPU, 1 per GPU batch
};

class Job {
public:
    // Creates a job from the request (`len` bytes of JSON, research D8) and the RGBA8 target (target_w by target_h
    // pixels, straight alpha, rows from the top). Checks the request against the project (existence and kind of the
    // frame, layout, image and spool, at least 2 nails, the start nail, the image target), takes the part of the target
    // that has the frame box's proportions (frame_window, no stretch: any proportions are accepted), applies the image
    // adjustments of compute.json (research D2), and chooses the highest resolution level whose canvas fits
    // available_bytes (research D9). The level is the same for both engines. Then it resolves the engine used
    // (research D8, D10): a request other than cpu reads the capability report of its adapter kind (gpu_adapter),
    // which the runtime computes once per kind and then caches. A null runtime means that the process has no GPU: a
    // gpu request is refused and auto takes the CPU. Returns 0 and *out, or a LOOMORA_ERR_* code with
    // "<field>: <message>" written to msg (cap bytes, NUL-terminated). A refused gpu request gives
    // LOOMORA_ERR_INVALID_ITEM, or LOOMORA_ERR_NO_MEMORY for memory and size, with the message "engine: <reason>".
    // Pre: runtime is null or outlives the job, since the GPU search keeps it. Thread use: as advance, one thread
    // at a time.
    static std::int32_t create(const format::ProjectReader &project, const char *json, std::size_t len,
                               const std::uint8_t *target_rgba, std::uint32_t target_w, std::uint32_t target_h,
                               std::uint64_t available_bytes, std::unique_ptr<Job> *out, char *msg, std::size_t cap,
                               gpu::GpuRuntime *runtime = nullptr);
    ~Job();

    // Prepares the admissibility table in chunks, calling cb after each chunk with (0, line limit), then runs at most
    // max_lines lines, calling cb after each new line with (lines drawn, line limit). Returns 0;
    // LOOMORA_ERR_CANCELLED when cb returns non-zero, during the preparation or the run (the lines drawn stay and the
    // job is stopped). A finished or stopped job, or max_lines 0, changes nothing and returns 0.
    std::int32_t advance(std::uint32_t max_lines, JobCallback cb, void *user);

    JobProgress progress() const;
    const JobSource &source() const;

    // The vector-mode inputs of the job (the layout motif and the pairing), valid from creation. A request that gives no
    // pairing reads greedy_local, and a layout with no motif reads has_motif false.
    const JobVector &vector_input() const;

    // The engine information of the job, as a copy. Valid from creation and never fails. Between two calls only
    // elapsed_ms and batches change, and only through advance.
    JobEngine engine() const;

    // Number of step records: 0 with no line, else lines + 1.
    std::uint64_t step_count() const;
    // Copies the steps [first, first + count) into out and returns how many were copied.
    std::size_t read_steps(std::uint64_t first, std::size_t count, JobStep *out) const;

    // The result object (data-model "Result object") as JSON text. name: 1 to 256 bytes; the job must be finished or
    // stopped with at least one line. Returns 0 and fills *out, or LOOMORA_ERR_INVALID_ITEM with msg.
    std::int32_t result_json(const std::string &name, const std::string &created_at, std::string *out, char *msg,
                             std::size_t cap) const;

    // Estimate in bytes of a computation with a canvas of nx by ny pixels and nails nails (data-model "Memory estimate").
    static std::uint64_t estimate_bytes(std::uint64_t nx, std::uint64_t ny, std::uint64_t nails);

    // The resolution level a job runs at (research D9): the highest level, not above `requested`, whose canvas of a
    // frame of width_um by height_um micrometres and a string of e_um micrometres fits `available` bytes with nails
    // nails (estimate_bytes). Returns false when no level fits. Otherwise fills *level (the Resolution value) and *size
    // (its canvas). create and the GPU check of the C API use it, so both size the request alike.
    static bool choose_level(Resolution requested, std::int64_t width_um, std::int64_t height_um, std::int64_t e_um,
                             std::uint64_t nails, std::uint64_t available, std::uint32_t *level, CanvasSize *size);

private:
    Job();
    Job(const Job &);
    Job &operator=(const Job &);
    // Creates the line search of the engine used (research D4) from the run input, once the admissibility table is
    // complete. Throws gpu::GpuError when the GPU search cannot create its device or buffers.
    void start_search();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace path
} // namespace loomora

#endif
