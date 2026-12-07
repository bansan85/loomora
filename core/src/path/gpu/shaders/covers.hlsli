// Path computation on the GPU (spec 009, research D4, D5): the coverage test of greedy.cpp (covers) and the band of
// pixels that a segment can cover. Offers covers_test, segment_of, band_of, band_span, band_cell and doubled_centre.
// Hides the 64-bit products of the test and the float bounds of the band. The band is a superset of the covered
// pixels, so the exact test decides. Coordinates are doubled micrometres, as in the CPU test.
//
// COVERS_FLOAT_PREFILTER (0 by default) turns on a float decision of the middle case of covers_test. The exact test
// runs whenever the float bound cannot decide.
#ifndef LOOMORA_GPU_COVERS_HLSLI
#define LOOMORA_GPU_COVERS_HLSLI

#include "layout.hlsli"
#include "int64.hlsli"

#ifndef COVERS_FLOAT_PREFILTER
#define COVERS_FLOAT_PREFILTER 0
#endif

// A segment in micrometres, from the leave point (lx, ly) to the arrive point (ax, ay).
struct Segment
{
    int lx;
    int ly;
    int ax;
    int ay;
};

// The band of a segment. The lines are columns when the segment is flatter than steep (|dx| > |dy|), else rows. Each
// line holds a span of the other axis. first to last are the lines, span_first to span_last the bounding box of the
// spans, both clamped to the canvas. margin is the number of extra cells on each side of a span.
struct Band
{
    bool columns;
    int first;
    int last;
    int span_first;
    int span_last;
    int margin;
};

// Segment of a row of cand_geo.
Segment segment_of(int4 geo)
{
    Segment s;
    s.lx = geo.x;
    s.ly = geo.y;
    s.ax = geo.z;
    s.ay = geo.w;
    return s;
}

// Floor of n / d for d > 0, also for negative n.
int floor_div(int n, int d)
{
    const uint divisor = (uint)d;
    const uint quotient = n >= 0 ? (uint)n / divisor : ((uint)(-n) + divisor - 1u) / divisor;
    return n >= 0 ? (int)quotient : -(int)quotient;
}

// Doubled centre, in micrometres, of pixel index on an axis with the given origin and pixel size.
int doubled_centre(int origin_um, int pixel_um, int index)
{
    return 2 * origin_um + (2 * index + 1) * pixel_um;
}

// Squared norm of (x, y), exact in 64 bits.
uint2 squared_norm(int x, int y)
{
    return add64(mul_s32_s64(x, x), mul_s32_s64(y, y));
}

#if COVERS_FLOAT_PREFILTER
// Float decision of |cross| <= e |d| for the middle case of covers_test: 1 inside, 0 outside, -1 undecided. The
// operands and the products carry a relative error of about 2^-23 of the largest term, so the margin of 2^-20 of the
// terms bounds the error of the cross product, and the factor 1e-5 covers the bound side.
int cross_class_float(int px, int py, int dx, int dy, int e)
{
    const float fpx = (float)px;
    const float fpy = (float)py;
    const float fdx = (float)dx;
    const float fdy = (float)dy;
    const float term_x = abs(fpx * fdy);
    const float term_y = abs(fpy * fdx);
    const float cross = fpx * fdy - fpy * fdx;
    const float error = (term_x + term_y) / 1048576.0f;
    const float magnitude = abs(cross);
    const float upper = magnitude + error;
    const float lower = max(magnitude - error, 0.0f);
    const float fe = (float)e;
    const float bound = fe * fe * (fdx * fdx + fdy * fdy);
    int decided = -1;
    if (upper * upper <= bound * (1.0f - 0.00001f))
    {
        decided = 1;
    }
    else if (lower * lower > bound * (1.0f + 0.00001f))
    {
        decided = 0;
    }
    return decided;
}
#endif

// Coverage test on doubled coordinates (covers of greedy.cpp, research D4). True when the centre (cx, cy) lies within
// e of the segment from (ax, ay) to (bx, by), the distance in doubled units, so e / 2 micrometres. Preconditions: e is
// not negative, and each coordinate and each difference of two of them fits 32 bits (layout.hlsli bounds).
bool covers_test(int cx, int cy, int ax, int ay, int bx, int by, int e)
{
    const uint2 zero = uint2(0u, 0u);
    const uint2 e2 = mul_u32_u64((uint)e, (uint)e);
    const int dx = bx - ax;
    const int dy = by - ay;
    const int px = cx - ax;
    const int py = cy - ay;
    const uint2 dot = add64(mul_s32_s64(px, dx), mul_s32_s64(py, dy));
    const uint2 len2 = squared_norm(dx, dy);
    const uint2 to_b = squared_norm(cx - bx, cy - by);
    const uint2 to_a = squared_norm(px, py);
    const uint2 cross = sub64(mul_s32_s64(px, dy), mul_s32_s64(py, dx));
    const uint2 magnitude = is_negative_s64(cross) ? neg64(cross) : cross;
    int decided = -1;
#if COVERS_FLOAT_PREFILTER
    decided = cross_class_float(px, py, dx, dy, e);
#endif
    bool inside = false;
    if (le_s64(dot, zero))
    {
        inside = le_u64(to_a, e2);
    }
    else if (le_s64(len2, dot))
    {
        inside = le_u64(to_b, e2);
    }
    else if (decided >= 0)
    {
        inside = decided == 1;
    }
    else
    {
        inside = le_u128(mul_u64_u128(magnitude, magnitude), mul_u64_u128(e2, len2));
    }
    return inside;
}

// The band of segment s on canvas c (research D4): the bounding box of the pixel centres within e of the segment,
// widened by one pixel. The margin covers the float error of band_span.
Band band_of(Canvas c, Segment s)
{
    const int e = c.string_diameter;
    const int dx = s.ax - s.lx;
    const int dy = s.ay - s.ly;
    const int x_first = max(0, floor_div(min(s.lx, s.ax) - e - c.origin_x, c.pixel_um) - 1);
    const int x_last = min((int)c.width - 1, floor_div(max(s.lx, s.ax) + e - c.origin_x, c.pixel_um) + 1);
    const int y_first = max(0, floor_div(min(s.ly, s.ay) - e - c.origin_y, c.pixel_um) - 1);
    const int y_last = min((int)c.height - 1, floor_div(max(s.ly, s.ay) + e - c.origin_y, c.pixel_um) + 1);
    Band b;
    b.columns = abs(dx) > abs(dy);
    b.first = b.columns ? x_first : y_first;
    b.last = b.columns ? x_last : y_last;
    b.span_first = b.columns ? y_first : x_first;
    b.span_last = b.columns ? y_last : x_last;
    b.margin = 2 + (int)(max(c.width, c.height) >> 20u);
    return b;
}

// The span of line t of band b for segment s (research D4): the first and last index u of the other axis that can
// hold a covered centre. Returns false when the line has no such index. Let d_dom be the segment component along the
// line axis (the larger one) and d_min the other one, p the doubled offset of the line from the leave point and w the
// doubled offset of a span centre from the leave point. A covered centre satisfies |w d_dom - p d_min| <= e |d|, which
// gives the float bounds below. The float error stays below 2^-22 of the canvas extent in pixels, so the margin holds.
bool band_span(Canvas c, Segment s, Band b, int t, out int u0, out int u1)
{
    const int dx = s.ax - s.lx;
    const int dy = s.ay - s.ly;
    const int d_dom = b.columns ? dx : dy;
    const int d_min = b.columns ? dy : dx;
    const int line_origin = b.columns ? c.origin_x : c.origin_y;
    const int line_leave = b.columns ? s.lx : s.ly;
    const int span_origin = b.columns ? c.origin_y : c.origin_x;
    const int span_leave = b.columns ? s.ly : s.lx;
    const float pixel = (float)c.pixel_um;
    const float reach = (float)c.string_diameter * sqrt((float)dx * (float)dx + (float)dy * (float)dy);
    const float offset_times_min = (float)(doubled_centre(line_origin, c.pixel_um, t) - 2 * line_leave) * (float)d_min;
    const float q1 = d_dom == 0 ? 0.0f : (offset_times_min - reach) / (float)d_dom;
    const float q2 = d_dom == 0 ? 0.0f : (offset_times_min + reach) / (float)d_dom;
    const float base = (float)(2 * (span_leave - span_origin)) / pixel;
    const float margin = (float)b.margin;
    const float lo = d_dom == 0 ? -1.0e9f : floor((base + min(q1, q2) / pixel - 1.0f) * 0.5f) - margin;
    const float hi = d_dom == 0 ? 1.0e9f : ceil((base + max(q1, q2) / pixel - 1.0f) * 0.5f) + margin;
    const float first = (float)b.span_first;
    const float last = (float)b.span_last;
    const bool reaches = hi >= first && lo <= last;
    u0 = reaches ? (int)clamp(lo, first, last) : b.span_first;
    u1 = reaches ? (int)clamp(hi, first, last) : b.span_first - 1;
    return reaches && u0 <= u1;
}

// Pixel (ix, iy) of index u on line t of band b.
void band_cell(Band b, int t, int u, out int ix, out int iy)
{
    ix = b.columns ? t : u;
    iy = b.columns ? u : t;
}

#endif
