// Path computation on the GPU (spec 009, research D4, D6): one group of 128 threads draws the chosen segment. Subtracts
// one layer from each masked pixel that the segment covers, and adds to the error sum the change of the transmittance
// gap of each such pixel (gap of the new residual minus gap of the old one). Changes nothing outside the phase run.
//
// Register table (layout.hlsli):
//   b0  constant words (GpuArgs)
//   t0  target mask (as in gains)
//   t1  transmit: uint2 (Q32) per layer count k in [0, K - 1], T[k] = exp(-c k / 256), uploaded by the host
//   t4  cand_geo (the chosen candidate, state word kStateChosen)
//   u0  residual: int32 per pixel, written here
//   u5  state: uint32[32], the error words kStateError and kStateError + 1 are written
// Entry point: main, [numthreads(128, 1, 1)], dispatch 1 group.
#include "layout.hlsli"
#include "int64.hlsli"
#include "covers.hlsli"

cbuffer GpuArgsBuffer : register(b0)
{
    GpuArgs args;
};
StructuredBuffer<uint> target_mask : register(t0);
StructuredBuffer<uint2> transmit : register(t1);
StructuredBuffer<int4> cand_geo : register(t4);
RWStructuredBuffer<int> residual : register(u0);
RWStructuredBuffer<uint> state : register(u5);

// Transmittance gap of a pixel, |T[target] - T[placed]| in Q32 (Search::gap of greedy.cpp). The target layers are not
// negative. The placed layers are the target minus the residual, and both counts are clamped to [0, max_layers].
uint2 pixel_gap(uint target, int residual_value, uint max_layers)
{
    const uint target_count = min(target, max_layers);
    const int placed = clamp((int)target - residual_value, 0, (int)max_layers);
    const uint2 a = transmit[target_count];
    const uint2 b = transmit[(uint)placed];
    return lt_u64(a, b) ? sub64(b, a) : sub64(a, b);
}

// No early return: the group sum is a barrier, which must be reached by every lane. A run that is not in the phase run
// gets an empty band, so it changes nothing.
[numthreads(128, 1, 1)]
void main(uint lane : SV_GroupIndex)
{
    const Params p = load_params(args);
    const bool running = state[kStatePhase] == kPhaseRun;
    const Segment seg = segment_of(cand_geo[state[kStateChosen]]);
    const Band band = band_of(p.canvas, seg);
    const int last = running ? band.last : band.first - 1;
    uint2 change = uint2(0u, 0u);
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
            const uint target = target_mask[idx] & 0xFFFFFFu;
            const int old_residual = residual[idx];
            const int new_residual = old_residual - (int)p.layer_units;
            residual[idx] = new_residual;
            change = add64(change, sub64(pixel_gap(target, new_residual, p.max_layers),
                                         pixel_gap(target, old_residual, p.max_layers)));
        }
    }

    const uint2 total = group_sum64(lane, change);
    if (lane == 0u && running)
    {
        const uint2 error = add64(uint2(state[kStateError], state[kStateError + 1u]), total);
        state[kStateError] = error.x;
        state[kStateError + 1u] = error.y;
    }
}
