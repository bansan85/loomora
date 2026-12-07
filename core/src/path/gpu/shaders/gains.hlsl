// Path computation on the GPU (spec 009, research D4, D6): one group of 128 threads per candidate. Sums the residual
// and counts the masked pixels that the candidate segment covers, and writes both to cand_gain (zeros for a candidate
// without the flag valid). The output is read only in the phase run.
//
// Register table (layout.hlsli):
//   b0  constant words (GpuArgs)
//   t0  target mask: uint32 per pixel, bit 31 is the mask, bits 0 to 23 the target layers
//   t4  cand_geo (written by geometry)
//   t5  cand_info (written by geometry)
//   u0  residual: int32 per pixel, read here, written by apply
//   u3  cand_gain: uint4 per candidate, sum low word, sum high word (signed 64-bit), count, 0
//   u5  state: uint32[32]
// Entry point: main, [numthreads(128, 1, 1)], dispatch 2 N groups.
#include "layout.hlsli"
#include "int64.hlsli"
#include "covers.hlsli"

cbuffer GpuArgsBuffer : register(b0)
{
    GpuArgs args;
};
StructuredBuffer<uint> target_mask : register(t0);
StructuredBuffer<int4> cand_geo : register(t4);
StructuredBuffer<uint4> cand_info : register(t5);
RWStructuredBuffer<int> residual : register(u0);
RWStructuredBuffer<uint4> cand_gain : register(u3);
RWStructuredBuffer<uint> state : register(u5);

// No early return: the group sums are barriers, which must be reached by every lane. An invalid candidate, or a run
// that is not in the phase run, gets an empty band (last below first), so its lanes do no pixel work.
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const Params p = load_params(args);
    const uint k = group.x;
    const bool running = state[kStatePhase] == kPhaseRun;
    const bool active = running && (cand_info[k].y & kFlagValid) != 0u;

    const Segment seg = segment_of(cand_geo[k]);
    const Band band = band_of(p.canvas, seg);
    const int last = active ? band.last : band.first - 1;
    uint2 total = uint2(0u, 0u);
    uint count = 0u;
    for (int t = band.first + (int)lane; t <= last; t += (int)kGroupLanes)
    {
        int u0;
        int u1;
        if (!band_span(p.canvas, seg, band, t, u0, u1))
        {
            continue;
        }
        for (int u = u0; u <= u1; ++u)
        {
            int ix;
            int iy;
            band_cell(band, t, u, ix, iy);
            const uint idx = (uint)iy * p.canvas.width + (uint)ix;
            if ((target_mask[idx] & 0x80000000u) == 0u)
            {
                continue;
            }
            const bool covered = covers_test(
                doubled_centre(p.canvas.origin_x, p.canvas.pixel_um, ix),
                doubled_centre(p.canvas.origin_y, p.canvas.pixel_um, iy),
                2 * seg.lx, 2 * seg.ly, 2 * seg.ax, 2 * seg.ay, p.canvas.string_diameter);
            if (!covered)
            {
                continue;
            }
            total = add64(total, s32_to_s64(residual[idx]));
            ++count;
        }
    }

    const uint2 sum = group_sum64(lane, total);
    const uint2 pixels = group_sum64(lane, uint2(count, 0u));
    if (lane == 0u)
    {
        cand_gain[k] = uint4(sum.x, sum.y, pixels.x, 0u);
    }
}
