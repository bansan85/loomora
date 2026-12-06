// Batch size of the GPU search (spec 009, research D6). One batch is one command submission of
// lines. The size of each batch follows the time of the batch before it, so that a batch takes
// about 100 ms (FR-006). The rule takes the time as a number from the caller, so it holds no clock
// and no state.
#ifndef LOOMORA_PATH_GPU_BATCH_POLICY_HPP
#define LOOMORA_PATH_GPU_BATCH_POLICY_HPP

#include <cstddef>

namespace loomora {
namespace path {
namespace gpu {

// Lines of the first batch of a run, used when no batch has run yet.
const std::size_t kFirstBatchLines = 16;
// Largest batch. It bounds the work of one submission, so Stop takes effect within about a second.
const std::size_t kMaxBatchLines = 4096;
// Time that a batch aims for, in milliseconds.
const double kTargetBatchMs = 100.0;

// Number of lines of the next batch. previous_lines is the number of lines the last batch drew, or
// 0 when no batch ran before. previous_ms is the time that batch took, in milliseconds. A value of
// zero or less counts as the fastest batch, and NaN is not a valid value. The result is 0 when
// lines_left is 0. Otherwise it is at least 1 and at most the smaller of lines_left and
// kMaxBatchLines. It is kFirstBatchLines when no batch ran before, else the number of lines that
// takes kTargetBatchMs at the speed of the last batch, truncated. Never fails.
std::size_t next_batch_lines(std::size_t lines_left, std::size_t previous_lines,
                             double previous_ms);

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
