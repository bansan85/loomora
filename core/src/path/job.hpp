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
#include "path/request.hpp"
#include "path/vector_route.hpp"
#include "placement/motif.hpp"
#include "placement/placement.hpp"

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
// A vector run (spec 010) records one step per string: `nail` is the nail the string reaches (identifier of the
// layout nail, or its index for a nail the run added), `rotation` is the winding, `type` is always 0 and `kind` tells
// the string of the pattern (0), the second draw of a pattern string (1) or a joining string (2). The start nail of
// the run is the `from` of the first string, which only the result object carries.
struct JobStep {
    std::uint32_t nail;        // identifier of the nail in its layout
    std::uint32_t spool_index; // position of the spool in the spools of the request (0 for a vector run)
    std::uint8_t rotation;
    std::uint8_t type;
    std::uint8_t level;        // always 0 (research D10)
    std::uint8_t kind;         // 0 pattern, 1 duplicated, 2 joining (a vector run), always 0 for a photographic run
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

// A nail that a vector run added to a contour layout (spec 010, FR-019 b): its index in the nails of the run and its
// centre in millimetres, the frame centre being the origin, X to the right and Y up.
struct JobAddedNail {
    std::size_t index;
    double x_mm;
    double y_mm;
};

// A nail that the anchored fill of a String placed (spec 014, research R1): its identifier (its index among the
// placed nails), its centre in millimetres (the frame centre is the origin), its diameter and its kind.
struct JobNail {
    std::uint32_t id;
    double x_mm;
    double y_mm;
    double diameter_mm;
    placement::NailKind kind;
    bool corner; // a corner nail of a motif (ADR 0043), written as "corner": true
};

// The project values the job copied at creation, for the settings and the preview.
struct JobSource {
    std::string spool_color;     // "#rrggbb" of the spool
    std::vector<std::string> spool_colors; // "#rrggbb" of each spool of the request, in request order
    double spool_diameter_mm;    // the spool's diameter_mm
    double min_distance_mm;      // compute.json, layouts.<lid>.min_distance_mm
    double string_diameter_mm;   // the diameter used by the computation
};

// The pairing of the doubled strings of a vector run (spec 010, FR-021, research R-09) is `Pairing` of
// path/vector_route.hpp: kGreedyLocal (token "greedy_local", the default) and kExact (token "exact", O-7). Only
// triangulation and polygonal_patterns read it.

// The vector-mode inputs a job carries from its request and its layout (spec 010, T020). They are set at creation and
// read by the vector run. They do not change the photographic run.
struct JobVector {
    JobVector() : has_motif(false), pairing(Pairing::kGreedyLocal) {}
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

    // An anchored String first runs its placement step, calling cb with (nails placed, max_nails) (spec 014,
    // research R1). Then it prepares the admissibility table in chunks, calling cb after each chunk with (0, line
    // limit), then runs at most max_lines lines, calling cb after each new line with (lines drawn, line limit).
    // It returns 0. It returns LOOMORA_ERR_CANCELLED when cb returns non-zero, during the placement, the
    // preparation or the run (the lines drawn stay and the job is stopped). It returns
    // LOOMORA_ERR_INVALID_ITEM when the placement places fewer than 2 nails. It returns LOOMORA_ERR_NO_MEMORY
    // when a step of the run does not fit the budget of create: the table, the search tables or a candidate heap.
    // The job then stops (phase stopped, stop reason 0), keeps the lines of the earlier calls, and placement_failure
    // names the step. A finished or stopped job, or max_lines 0, changes nothing and returns 0.
    std::int32_t advance(std::uint32_t max_lines, JobCallback cb, void *user);

    JobProgress progress() const;
    const JobSource &source() const;

    // The vector-mode inputs of the job (the layout motif and the pairing), valid from creation. A request that gives no
    // pairing reads greedy_local, and a layout with no motif reads has_motif false.
    const JobVector &vector_input() const;

    // The engine information of the job, as a copy. Valid from creation and never fails. Between two calls only
    // elapsed_ms and batches change, and only through advance.
    JobEngine engine() const;

    // Number of step records: 0 with no line, else lines + 1 for a photographic run (the start record comes first), and
    // lines for a vector run (one record per string).
    std::uint64_t step_count() const;
    // Copies the steps [first, first + count) into out and returns how many were copied.
    std::size_t read_steps(std::uint64_t first, std::size_t count, JobStep *out) const;
    // The index, in the nails of the run, of the nail that the string of step `step` reaches. The nails of the run
    // are the nails of the layout in table order, then the added nails (added_nails). Pre: a vector run and
    // step < step_count. Throws std::out_of_range when it does not hold.
    std::size_t step_nail_index(std::uint64_t step) const;
    // The nails that a vector run added to a contour layout, in index order, valid from creation. The nail at
    // position k has the index (layout nail count + k). Empty for a photographic run and for a motif layout.
    std::vector<JobAddedNail> added_nails() const;

    // The number of nails of the job (spec 014, FR-025): the layout nails of a fixed String, the nails the anchored
    // fill placed once its placement step has ended, else 0.
    std::size_t nail_count() const;
    // The nails the anchored fill placed, in id order. Empty for a fixed String and before the placement step ends.
    const std::vector<JobNail> &placed_nails() const;
    // The refusal of the job: "string: <reason>" when the placement step placed fewer than 2 nails, or
    // "memory: <reason>" when a step of the run did not fit the budget (advance). Empty when there is none.
    const std::string &placement_failure() const;

    // The result object (data-model "Result object") as JSON text. name: 1 to 256 bytes. The job
    // must be finished or stopped with at least one line. A job whose placement step failed refuses
    // with placement_failure in msg. Returns 0 and fills *out, or LOOMORA_ERR_INVALID_ITEM with
    // msg. A vector run adds the members of contracts/vector-run.md section 3 (mode, line_count,
    // string_length_m, residual_error_pct, stop_reason, duplicated_strings, added_strings,
    // left_out_strings, added_nails and steps).
    std::int32_t result_json(const std::string &name, const std::string &created_at, std::string *out, char *msg,
                             std::size_t cap) const;

    // Worst-case estimate in bytes of a computation with a canvas of nx by ny pixels and nails nails (data-model
    // "Memory estimate"): fixed_bytes plus the tables of the nails. The canvas estimate of the C API reads it. Create
    // and validate do not refuse on it: they check fixed_bytes, and the run charges its tables (MemoryBudget).
    static std::uint64_t estimate_bytes(std::uint64_t nx, std::uint64_t ny, std::uint64_t nails);

    // Bytes of a computation known at creation, before any nail is placed: the canvas (residual, target copy and mask)
    // and the grid base of a canvas of nx by ny pixels. Create and validate check it against the budget.
    static std::uint64_t fixed_bytes(std::uint64_t nx, std::uint64_t ny);

    // The resolution level a job runs at (research D9): the highest level, not above `requested`, whose canvas of a
    // frame of width_um by height_um micrometres and a string of e_um micrometres has fixed_bytes within `available`
    // bytes. Returns false when no level fits. Otherwise fills *level (the Resolution value) and *size (its canvas).
    // create and the GPU check of the C API use it, so both size the request alike.
    static bool choose_level(Resolution requested, std::int64_t width_um, std::int64_t height_um, std::int64_t e_um,
                             std::uint64_t available, std::uint32_t *level, CanvasSize *size);

    // The nails of an anchored String that the job is sized for (the GPU size): the smaller of max_nails and
    // the most nails that the frame box of width_um by height_um micrometres holds at
    // min_distance_mm between centres. The bound is Oler's inequality for a convex region: points
    // at least d apart in a convex region of area A and perimeter P number at most 2A / (sqrt(3)
    // d^2) + P / (2d) + 1. The first term is one hexagonal cell per nail, the second counts the
    // nails along the edge of the box. The box is convex and holds every nail of the placement.
    // Rounded up. The distance is rounded as the placement rounds it, and is at least 1 micrometre.
    static std::uint64_t placeable_nails(std::uint64_t max_nails, std::int64_t width_um,
                                         std::int64_t height_um, double min_distance_mm);

private:
    Job();
    Job(const Job &);
    Job &operator=(const Job &);
    // Creates the line search of the engine used (research D4) from the run input, once the admissibility table is
    // complete. Throws gpu::GpuError when the GPU search cannot create its device or buffers.
    void start_search();
    // The vector run (spec 010, T040), used by advance once the admissibility table is complete. The first call plans
    // the route of the fill pattern (plan_vector), then each call draws at most max_lines strings, one step per string,
    // and checks after each string, in this order: user stop (5), pattern complete (6), error threshold (3), line
    // limit (1), length limit (2) (research R-12). Returns what advance returns.
    std::int32_t run_vector(std::uint32_t max_lines, JobCallback cb, void *user);
    // Computes the strings and the route of the fill pattern on the nails of the layout (research R-05, R-09, R-10).
    void plan_vector();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace path
} // namespace loomora

#endif
