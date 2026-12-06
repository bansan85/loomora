// Path computation on the GPU (spec 009, research D6, D7): one group of 128 threads chooses the step. Among the valid
// candidates with a positive gain (2 sum - layer units x count, signed 64-bit), the best one that fits the string budget
// wins: larger gain, then smaller candidate index (smaller nail, then clockwise). The chosen step is appended and the
// state advances. With no fitting candidate the run is done with length_limit (a positive candidate exists) or with
// no_improvement (none does). Changes no state outside the phase run.
//
// Register table (layout.hlsli):
//   b0  constant words (GpuArgs)
//   t5  cand_info (written by geometry)
//   t6  cand_gain (written by gains)
//   u4  steps: uint32 per record, (nail << 1) | rotation. Index 0 is the start, written by the host.
//   u5  state: uint32[32]
// Entry point: main, [numthreads(128, 1, 1)], dispatch 1 group.
#include "layout.hlsli"
#include "int64.hlsli"

cbuffer GpuArgsBuffer : register(b0)
{
    GpuArgs args;
};
StructuredBuffer<uint4> cand_info : register(t5);
StructuredBuffer<uint4> cand_gain : register(t6);
RWStructuredBuffer<uint> steps : register(u4);
RWStructuredBuffer<uint> state : register(u5);

// Lane results, reduced by a tree: bit 0 of the flags is a fitting candidate, bit 1 a candidate with a positive gain.
groupshared uint gs_flags[kGroupLanes];
groupshared uint2 gs_gain[kGroupLanes];
groupshared uint gs_index[kGroupLanes];

// Gain of candidate k: 2 sum - layer units x count, signed 64-bit.
uint2 candidate_gain(uint k, uint layer_units)
{
    const uint4 row = cand_gain[k];
    return sub64(shl64(uint2(row.x, row.y), 1u), mul_u32_u64(row.z, layer_units));
}

// True when candidate (gain_a, index_a) is preferred to (gain_b, index_b): larger gain, then smaller index.
bool preferred(uint2 gain_a, uint index_a, uint2 gain_b, uint index_b)
{
    return lt_s64(gain_b, gain_a) || (all(gain_a == gain_b) && index_a < index_b);
}

// Appends the step of candidate k and advances the state. Called by lane 0 only.
void append_step(uint k, uint lines_before)
{
    const uint4 info = cand_info[k];
    const uint nail = k >> 1u;
    const uint rotation = k & 1u;
    const uint lines = lines_before + 1u;
    const uint2 total_length = add64(uint2(state[kStateLength], state[kStateLength + 1u]), uint2(info.x, 0u));
    steps[lines] = (nail << 1u) | rotation;
    state[kStateLines] = lines;
    state[kStateNail] = nail;
    state[kStateRotation] = rotation;
    state[kStateArrived] = 1u;
    state[kStateArrivalAngle] = info.z;
    state[kStateLength] = total_length.x;
    state[kStateLength + 1u] = total_length.y;
    state[kStateChosen] = k;
    state[kStateStep] = info.x;
}

// No early return before the barriers. A run that is not in the phase run has no candidates and changes no state.
[numthreads(128, 1, 1)]
void main(uint lane : SV_GroupIndex)
{
    const Params p = load_params(args);
    const bool running = state[kStatePhase] == kPhaseRun;
    const uint2 zero = uint2(0u, 0u);
    uint flags = 0u;
    uint2 best_gain = zero;
    uint best_index = 0u;
    const uint candidates = running ? 2u * p.nails : 0u;
    for (uint k = lane; k < candidates; k += kGroupLanes)
    {
        const uint4 info = cand_info[k];
        if ((info.y & kFlagValid) == 0u)
        {
            continue;
        }
        const uint2 gain = candidate_gain(k, p.layer_units);
        if (!lt_s64(zero, gain))
        {
            continue;
        }
        flags |= 2u;
        if ((info.y & kFlagFits) == 0u)
        {
            continue;
        }
        if ((flags & 1u) == 0u || preferred(gain, k, best_gain, best_index))
        {
            flags |= 1u;
            best_gain = gain;
            best_index = k;
        }
    }

    gs_flags[lane] = flags;
    gs_gain[lane] = best_gain;
    gs_index[lane] = best_index;
    GroupMemoryBarrierWithGroupSync();
    [loop]
    for (uint stride = kGroupLanes / 2u; stride > 0u; stride >>= 1u)
    {
        if (lane < stride)
        {
            const uint other = lane + stride;
            const bool mine_fits = (gs_flags[lane] & 1u) != 0u;
            const bool other_fits = (gs_flags[other] & 1u) != 0u;
            if (other_fits && (!mine_fits || preferred(gs_gain[other], gs_index[other], gs_gain[lane], gs_index[lane])))
            {
                gs_gain[lane] = gs_gain[other];
                gs_index[lane] = gs_index[other];
            }
            gs_flags[lane] = gs_flags[lane] | gs_flags[other];
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (lane != 0u || !running)
    {
        return;
    }
    const uint result = gs_flags[0];
    if ((result & 1u) == 0u)
    {
        state[kStatePhase] = kPhaseDone;
        state[kStateStop] = (result & 2u) != 0u ? kStopLengthLimit : kStopNoImprovement;
        return;
    }
    append_step(gs_index[0], state[kStateLines]);
}
