// Batch size rule of the GPU search (batch_policy.hpp): scales the next batch from the speed of the
// last one.
#include "path/gpu/batch_policy.hpp"

#include <cstddef>

namespace loomora {
namespace path {
namespace gpu {

std::size_t next_batch_lines(std::size_t lines_left, std::size_t previous_lines,
                             double previous_ms) {
    if (lines_left == 0) {
        return 0;
    }
    std::size_t lines = kFirstBatchLines;
    if (previous_lines != 0) {
        lines = kMaxBatchLines;
        if (previous_ms > 0.0) {
            const double scaled =
                static_cast<double>(previous_lines) * kTargetBatchMs / previous_ms;
            // Compare as double before the conversion: a tiny time gives a value too large for
            // std::size_t.
            if (scaled >= static_cast<double>(kMaxBatchLines)) {
                lines = kMaxBatchLines;
            } else if (scaled < 1.0) {
                lines = 1;
            } else {
                lines = static_cast<std::size_t>(scaled);
            }
        }
    }
    if (lines > lines_left) {
        lines = lines_left;
    }
    return lines;
}

} // namespace gpu
} // namespace path
} // namespace loomora
