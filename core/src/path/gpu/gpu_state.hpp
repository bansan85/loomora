// State record of the GPU search (spec 009, data-model.md "State record", research D6). The kernels keep 32 words in one
// buffer, and the CPU reads a copy after each batch. Header only: it holds the layout and no function. It has no
// Direct3D dependency, so it compiles on every target. The GPU search reads and writes the words through these indices.
#ifndef LOOMORA_PATH_GPU_GPU_STATE_HPP
#define LOOMORA_PATH_GPU_GPU_STATE_HPP

#include <cstddef>

#include "path/greedy.hpp"

namespace loomora {
namespace path {
namespace gpu {

// Number of 32-bit words of the state buffer.
const std::size_t kStateWords = 32;

// Index of each word. Words 13 to 31 are reserved and stay zero.
enum StateWord {
    kWordPhase = 0,          // GpuPhase
    kWordStopReason = 1,     // StopReason, the numbers of loomora_path.h
    kWordLinesDrawn = 2,
    kWordCurrentNail = 3,
    kWordCurrentRotation = 4,
    kWordArrived = 5,        // 0 or 1
    kWordArrivalAngle = 6,   // float bits
    kWordLengthLow = 7,      // string length drawn in micrometres, a u64 with the low word first
    kWordLengthHigh = 8,
    kWordErrorLow = 9,       // error sum in Q32 units, a u64 with the low word first
    kWordErrorHigh = 10,
    kWordChosenCandidate = 11,
    kWordChosenLength = 12   // step length of the chosen candidate, micrometres
};

// Value of the phase word: run, paused at the batch limit, or done with a stop reason.
enum GpuPhase {
    kPhaseRun = 0,
    kPhasePaused = 1,
    kPhaseDone = 2
};

// The stop reason word holds a StopReason. These numbers are the ones of loomora_path.h.
static_assert(kStopUser == 5, "the stop reason numbers are the ones of loomora_path.h");
static_assert(static_cast<std::size_t>(kWordChosenLength) < kStateWords, "every word index is inside the buffer");

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
