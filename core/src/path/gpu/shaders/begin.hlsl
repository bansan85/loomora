// Path computation on the GPU (spec 009, research D6): the start of each iteration, in the order of the CPU run loop
// (Search::run of greedy.cpp). Pauses at the batch line limit, then checks the error threshold, then the string budget.
// Sets the phase and the stop reason. A done search stays done. Runs on one thread.
//
// Register table (layout.hlsli):
//   b0  constant words (GpuArgs)
//   u5  state: uint32[32]
// Entry point: main, [numthreads(1, 1, 1)], dispatch 1 group.
#include "layout.hlsli"
#include "int64.hlsli"

cbuffer GpuArgsBuffer : register(b0)
{
    GpuArgs args;
};
RWStructuredBuffer<uint> state : register(u5);

// Transmittance error in Q32 percent (percent_q32 of greedy.cpp): 100 q + (100 r + c / 2) / c with sum = q c + r, for
// a count c above zero.
uint2 percent_q32(uint2 sum, uint count)
{
    uint r;
    const uint2 q = div_u64_u32(sum, count, r);
    uint rounding_remainder;
    const uint2 rounded = div_u64_u32(add64(mul_u32_u64(100u, r), uint2(count / 2u, 0u)), count, rounding_remainder);
    return add64(add64(mul_u32_u64(100u, q.x), uint2(0u, 100u * q.y)), rounded);
}

// Ends the run with the stop reason.
void finish(uint reason)
{
    state[kStatePhase] = kPhaseDone;
    state[kStateStop] = reason;
}

[numthreads(1, 1, 1)]
void main()
{
    const Params p = load_params(args);
    if (state[kStatePhase] == kPhaseDone)
    {
        return;
    }
    if (state[kStateLines] >= p.batch_lines)
    {
        state[kStatePhase] = kPhasePaused;
        state[kStateStop] = kStopLineLimit;
        return;
    }
    state[kStatePhase] = kPhaseRun;
    state[kStateStop] = 0u;

    const uint2 error_sum = uint2(state[kStateError], state[kStateError + 1u]);
    if (p.masked > 0u && lt_u64(percent_q32(error_sum, p.masked), p.threshold))
    {
        finish(kStopErrorThreshold);
        return;
    }
    const uint2 total_length = uint2(state[kStateLength], state[kStateLength + 1u]);
    if (le_u64(p.max_length, total_length))
    {
        finish(kStopLengthLimit);
    }
}
