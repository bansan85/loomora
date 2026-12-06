// Path computation on the GPU (spec 009, research D3, D5, D6): one thread per candidate of the current state. Candidate
// k is nail k / 2 with rotation k % 2 (the arrival). Writes the rounded leave and arrive points, and the step length
// with the flags valid and fits. The admissibility bit is read from the table. Hides the float tangent, the exact
// squared tangent length and the sweep rule of the arc. Runs only in the phase run.
//
// Register table (layout.hlsli):
//   b0  constant words (GpuArgs)
//   t2  nails: int4 per nail, centre x, centre y, radius, padding (micrometres)
//   t3  admissible bits: uint32 words, bit ((i * 2 + ri) * N + j) * 2 + rj is bit (index & 31) of word (index >> 5)
//   u1  cand_geo: int4 per candidate, leave x, leave y, arrive x, arrive y (micrometres)
//   u2  cand_info: uint4 per candidate, step length (micrometres), flags, arrival angle (float bits), 0
//   u5  state: uint32[32]
// Entry point: main, [numthreads(64, 1, 1)], dispatch ceil(2 N / 64) groups.
#include "layout.hlsli"
#include "int64.hlsli"

cbuffer GpuArgsBuffer : register(b0)
{
    GpuArgs args;
};
StructuredBuffer<int4> nails : register(t2);
StructuredBuffer<uint> admissible : register(t3);
RWStructuredBuffer<int4> cand_geo : register(u1);
RWStructuredBuffer<uint4> cand_info : register(u2);
RWStructuredBuffer<uint> state : register(u5);

// The angle 2 pi as float.
static const float kTwoPi = 6.2831855f;

// The float value of 1e-9 of the CPU sweep rule cannot be represented near 2 pi, so the tolerance is about two float
// steps there.
static const float kSweepTolerance = 0.000001f;

// A nail as the tangent sees it: centre, and the doubled effective radius 2 R + e (micrometres, doubled).
struct Circle
{
    int cx;
    int cy;
    uint doubled_radius;
};

// The tangent between two circles: leave and arrive points (rounded to whole micrometres), the tangent length in
// micrometres, and the angles of the normals at the departure and at the arrival.
struct Tangent
{
    int2 leave;
    int2 arrive;
    float length_um;
    float leave_angle;
    float arrive_angle;
};

// The string as it leaves the current state.
struct Motion
{
    Circle nail;
    uint rotation;
    bool arrived;
    float arrival_angle;
};

// Rounds half away from zero.
int round_half_away(float v)
{
    return v < 0.0f ? -(int)floor(0.5f - v) : (int)floor(v + 0.5f);
}

// Circle of a nail with the effective radius R + e / 2, doubled.
Circle make_circle(int4 nail, int string_diameter)
{
    Circle c;
    c.cx = nail.x;
    c.cy = nail.y;
    c.doubled_radius = (uint)(2 * nail.z + string_diameter);
    return c;
}

// Tangent from circle a with rotation ra to circle b with rotation rb (rotation 0 is clockwise). Returns false when
// the pair has no tangent, which is when the squared length is not above zero, and then the fields of t are not
// defined. The squared length is exact in 64 bits in doubled units. The unit normal is float. The arrival normal
// equals the departure normal for an external tangent (equal rotations) and is its opposite for an internal one.
bool tangent_between(Circle a, uint ra, Circle b, uint rb, out Tangent t)
{
    const int dx2 = 2 * (b.cx - a.cx);
    const int dy2 = 2 * (b.cy - a.cy);
    const bool external = ra == rb;
    const int span2 = external ? (int)a.doubled_radius - (int)b.doubled_radius
                               : (int)(a.doubled_radius + b.doubled_radius);
    const uint2 d2 = add64(mul_s32_s64(dx2, dx2), mul_s32_s64(dy2, dy2));
    const uint2 len2 = sub64(d2, mul_s32_s64(span2, span2));
    const bool has_tangent = lt_s64(uint2(0u, 0u), len2);

    // The divisions are safe without a tangent: dist is then the distance of the centres, which may be zero.
    const float dist = has_tangent ? sqrt(u64_to_float(d2)) : 1.0f;
    const float a_n = (float)span2 / dist;
    const float ux = (float)dx2 / dist;
    const float uy = (float)dy2 / dist;
    const float side = sqrt(max(0.0f, 1.0f - a_n * a_n));
    const float b_n = ra == 0u ? side : -side;
    const float mx = a_n * ux - b_n * uy;
    const float my = a_n * uy + b_n * ux;
    const float orient = external ? 1.0f : -1.0f;
    const float radius_a = 0.5f * (float)a.doubled_radius;
    const float radius_b = 0.5f * (float)b.doubled_radius;

    t.leave = int2(a.cx + round_half_away(radius_a * mx), a.cy + round_half_away(radius_a * my));
    t.arrive = int2(b.cx + round_half_away(orient * radius_b * mx), b.cy + round_half_away(orient * radius_b * my));
    t.length_um = 0.5f * sqrt(s64_to_float(len2));
    t.leave_angle = atan2(my, mx);
    t.arrive_angle = atan2(orient * my, orient * mx);
    return has_tangent;
}

// Step length in whole micrometres from the current state (research D5, sweep rule of greedy.cpp): the arc around the
// current nail from the arrival normal to the departure normal, in the current rotation, then the tangent.
int step_length_um(Motion m, Tangent t)
{
    float arc = 0.0f;
    if (m.arrived)
    {
        const float direction = m.rotation == 0u ? -1.0f : 1.0f;
        float sweep = fmod(direction * (t.leave_angle - m.arrival_angle), kTwoPi);
        if (sweep < 0.0f)
        {
            sweep += kTwoPi;
        }
        if (sweep > kTwoPi - kSweepTolerance)
        {
            sweep = 0.0f;
        }
        arc = 0.5f * (float)m.nail.doubled_radius * sweep;
    }
    return round_half_away(arc + t.length_um);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const Params p = load_params(args);
    if (state[kStatePhase] != kPhaseRun)
    {
        return;
    }
    const uint k = id.x;
    if (k >= 2u * p.nails)
    {
        return;
    }
    const uint i = state[kStateNail];
    const uint ri = state[kStateRotation];
    const uint j = k >> 1u;
    const uint rj = k & 1u;
    const uint bit = ((i * 2u + ri) * p.nails + j) * 2u + rj;
    const bool admitted = ((admissible[bit >> 5u] >> (bit & 31u)) & 1u) != 0u;

    int4 geo = int4(0, 0, 0, 0);
    uint4 info = uint4(0u, 0u, 0u, 0u);
    if (admitted)
    {
        Motion m;
        m.nail = make_circle(nails[i], p.canvas.string_diameter);
        m.rotation = ri;
        m.arrived = state[kStateArrived] != 0u;
        m.arrival_angle = asfloat(state[kStateArrivalAngle]);
        Tangent t;
        if (tangent_between(m.nail, ri, make_circle(nails[j], p.canvas.string_diameter), rj, t))
        {
            const uint step_um = (uint)step_length_um(m, t);
            const uint2 total = add64(uint2(state[kStateLength], state[kStateLength + 1u]), uint2(step_um, 0u));
            const uint flags = kFlagValid | (le_u64(total, p.max_length) ? kFlagFits : 0u);
            geo = int4(t.leave, t.arrive);
            info = uint4(step_um, flags, asuint(t.arrive_angle), 0u);
        }
    }
    cand_geo[k] = geo;
    cand_info[k] = info;
}
