// Path computation, greedy search (spec 006): the run of the greedy string over the states (nail, rotation), with
// the candidate selection, the residual update, the string budget and the stop conditions (research D4, D5, D7,
// FR-001, FR-003). GreedySearch is the CPU engine of LineSearch (line_search.hpp).
#ifndef LOOMORA_PATH_GREEDY_HPP
#define LOOMORA_PATH_GREEDY_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "admissibility.hpp"
#include "line_search.hpp"

namespace loomora {
namespace path {

// The memory a run may use, in bytes (spec 014). The job charges its canvas and its admissibility table, and the
// search charges its tables and the candidate heap of each state it builds. A charge that would pass the limit is
// refused and leaves the total unchanged. Charges are never refunded: the memory stays allocated until the job ends.
// A charge estimates the bytes a step keeps, from the sizes of its containers, not from the allocator's exact use.
// The job owns the budget, and a search keeps a pointer to it, so the budget must outlive the search.
class MemoryBudget {
public:
    explicit MemoryBudget(std::uint64_t limit_bytes) : limit_(limit_bytes), charged_(0) {}
    // Adds bytes to the total. Returns false, with the total unchanged, when the total would pass the limit.
    bool charge(std::uint64_t bytes) {
        if (bytes > limit_ - charged_)
            return false;
        charged_ += bytes;
        return true;
    }
    std::uint64_t limit() const { return limit_; }
    std::uint64_t charged() const { return charged_; }

private:
    std::uint64_t limit_;
    std::uint64_t charged_;
};

// A charge of a MemoryBudget that does not fit. step() names the step of the run that did not fit, for the message of
// the job. It is a std::bad_alloc, so a caller that does not read the step still reports LOOMORA_ERR_NO_MEMORY.
class MemoryBudgetExceeded : public std::bad_alloc {
public:
    explicit MemoryBudgetExceeded(std::string step) : step_(std::move(step)) {}
    const std::string &step() const { return step_; }
    const char *what() const noexcept override { return "memory budget exceeded"; }

private:
    std::string step_;
};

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
    // Colour model only (GreedyInput::inks): the target absorbance of each pixel in each channel, Q32, row by row. The
    // residual of each channel starts from it. Empty for the luma model, where residual holds the layers.
    std::vector<std::int64_t> target_absorbance[3];
};

// The ink of one spool in the colour model (colour separation): its absorbance per layer in each channel, Q32
// (ink_absorbance_q32, canvas.hpp). A segment of the ink takes it from each masked pixel it crosses, in each channel.
struct Ink {
    std::uint64_t absorbance[3];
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
    // String budget of each spool, micrometres, in weaving order (one spool each). Empty: one spool with max_length.
    std::vector<std::int64_t> spool_max_length;
    // Colour model: the ink of each spool, in weaving order, one per spool. Empty: the luma layer model.
    // shortcut: the GPU engine takes the luma model only, the job runs several spools on the CPU, upgrade when the GPU
    // weaves spools.
    std::vector<Ink> inks;
};

// How the spools of a run are woven. kWeaveSequential weaves each spool until its budget is used, then the next one
// starts. kWeaveInterleaved draws, at each line, the candidate of largest gain among the spools that have length left.
enum Weaving { kWeaveSequential, kWeaveInterleaved };

struct GreedyResult {
    std::vector<GreedyStep> steps;  // a start for each spool drawn, then one record per line
    StopReason stop;
    std::size_t lines;
    double length_um;               // string used, micrometres
    double error_percent;           // transmittance error: 100 times the mean over the mask of |T_target - T_reached|
};

// Exact lazy greedy selection (research D7), at most max_lines lines.
GreedyResult run_greedy(const GreedyInput &input, std::size_t max_lines, GreedyCallback callback, void *user);

// The same run, resumable: the state of the run (nail, rotation, residual, length, transmittance error, candidate
// heaps) is kept between calls, so run(m) after run(n) draws the lines n + 1 .. m that run_greedy(input, m) would
// draw. The search owns its input: the canvas residual and mask are moved in, so a caller that moves its input pays
// no copy. The CPU engine calls the callback after each line. One thread at a time.
class GreedySearch : public LineSearch {
public:
    // `budget` is charged with the tables of the search and with the candidate heap of each state the run builds. Null
    // means no limit. A charge that does not fit throws MemoryBudgetExceeded from the constructor or from run, and the
    // search must not run again after that. `weaving` orders the spools of input.spool_max_length. Pre: the budget
    // outlives the search. With input.inks, the colour model runs: one ink per spool, and the target planes of the
    // canvas hold width * height entries each. The constructor charges the 32 bytes per pixel that the three residual
    // and three target planes add to the 16 bytes per pixel of the job, and throws std::invalid_argument when the inks
    // or the planes do not match the spools or the canvas, and throws MemoryBudgetExceeded for a canvas of more than
    // 2^26 pixels.
    explicit GreedySearch(GreedyInput input, MemoryBudget *budget = nullptr,
                          Weaving weaving = kWeaveSequential);
    ~GreedySearch() override;
    GreedySearch(const GreedySearch &) = delete;
    GreedySearch &operator=(const GreedySearch &) = delete;

    StopReason run(std::size_t max_lines, GreedyCallback callback, void *user) override;
    const std::vector<GreedyStep> &steps() const override;
    std::size_t lines() const override;
    double length_um() const override;
    double error_percent() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace path
} // namespace loomora

#endif
