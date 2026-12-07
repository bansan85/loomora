// GPU arithmetic and kernel tests of the path computation (spec 009, T015, research D3, D5, D12
// layers 1 to 3). On WARP, through the runtime: the entry points of shaders/selftest.hlsl against
// 32-bit limb references, bit for bit, on edge values and on a fixed pseudo-random set. The gains
// kernel is checked against segment_gain, and the geometry kernel against candidate_geometry and
// step_length_um within 1 micrometre. The references are CPU code. The random values come from
// placement::Prng with the fixed seed kSeed, so every run tests the same cases.
#include <catch2/catch.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "gpu_test_device.hpp"
#include "path/gpu/gpu_state.hpp"
#include "path/greedy_internal.hpp"
#include "placement/prng.hpp"

namespace lg = loomora::path::gpu;
namespace lgt = loomora::path::gpu::testing;
namespace lp = loomora::path;
namespace lpd = loomora::path::detail;
namespace pl = loomora::placement;

namespace {

// Seed of every random set of this file.
const std::uint64_t kSeed = 0x4C4F4F4D47505531ULL;

// Random cases per entry point in the helper tests, and in the 100,000-case test.
const std::size_t kQuickCases = 1000;
const std::size_t kFullCases = 100000;

// Canvases of the gains test, and states of the geometry test.
const std::size_t kGainTrials = 200;
const std::size_t kGeometryTrials = 200;

// One layer in Q8 units, the constant of the gains kernel and of segment_gain.
const std::uint32_t kLayerWord = 256u;
const std::int64_t kLayer = 256;

// Largest string length of the geometry test (the budget word of GpuArgs), in micrometres.
const std::uint64_t kMaxLength = std::uint64_t(1) << 40;

// One case of the selftest kernels: eight words, read by the entry point as two uint4
// (selftest.hlsl). An operand is a word pair, low word first.
typedef std::array<std::uint32_t, 8> Case;

// The first uint4 of the result of a case.
typedef std::array<std::uint32_t, 4> Result;

// A 128-bit value, least significant limb first.
typedef std::array<std::uint32_t, 4> U128;

// A 64-bit value as two 32-bit limbs, least significant first.
struct Limbs {
    std::uint32_t lo;
    std::uint32_t hi;
};

// Edge values of 64-bit operands, of 32-bit operands, of divisors and of shift counts.
const std::uint64_t kEdge64[] = {
    0x0000000000000000ULL, 0x0000000000000001ULL, 0x0000000000000002ULL, 0x000000007FFFFFFFULL,
    0x0000000080000000ULL, 0x00000000FFFFFFFFULL, 0x0000000100000000ULL, 0x00000001FFFFFFFFULL,
    0x00000000FFFFFFFEULL, 0x7FFFFFFFFFFFFFFFULL, 0x8000000000000000ULL, 0x8000000000000001ULL,
    0xFFFFFFFF00000000ULL, 0xFFFFFFFFFFFFFFFEULL, 0xFFFFFFFFFFFFFFFFULL, 0x0000FFFF0000FFFFULL};
const std::size_t kEdge64Count = sizeof(kEdge64) / sizeof(kEdge64[0]);

const std::uint32_t kEdge32[] = {0x0u,        0x1u,        0x2u,       0x3u,        0x7FFFu,
                                 0x8000u,     0xFFFFu,     0x10000u,   0x7FFFFFFFu, 0x80000000u,
                                 0x80000001u, 0xFFFFFFFEu, 0xFFFFFFFFu};
const std::size_t kEdge32Count = sizeof(kEdge32) / sizeof(kEdge32[0]);

// Divisors are never zero: the division kernel requires a positive divisor.
const std::uint32_t kDivisors[] = {0x1u,        0x2u,        0x3u,        0x10000u,    0xFFFFu,
                                   0x7FFFFFFFu, 0x80000000u, 0x80000001u, 0xFFFFFFFEu, 0xFFFFFFFFu};
const std::size_t kDivisorCount = sizeof(kDivisors) / sizeof(kDivisors[0]);

// Shift counts. The kernel keeps the low six bits, so 64 and 65 act as 0 and 1.
const std::uint32_t kShiftCounts[] = {0u,  1u,  2u,  31u, 32u,  33u,
                                      63u, 64u, 65u, 96u, 127u, 0xFFFFFFFFu};
const std::size_t kShiftCount = sizeof(kShiftCounts) / sizeof(kShiftCounts[0]);

// Low and high 32-bit words of a 64-bit value, and the 64-bit value of a word pair.
std::uint32_t lo32(std::uint64_t value) { return static_cast<std::uint32_t>(value); }
std::uint32_t hi32(std::uint64_t value) { return static_cast<std::uint32_t>(value >> 32); }
std::uint64_t join64(std::uint32_t lo, std::uint32_t hi) {
    return (static_cast<std::uint64_t>(hi) << 32) | lo;
}

// The two's complement word of a signed value. The conversion is modular, so it is defined.
std::uint32_t word_of(std::int64_t value) { return static_cast<std::uint32_t>(value); }

// The signed 32-bit value of a word, without an implementation-defined conversion.
std::int32_t signed32(std::uint32_t word) {
    return word < 0x80000000u ? static_cast<std::int32_t>(word)
                              : -static_cast<std::int32_t>(~word) - 1;
}

// The signed 64-bit value of a word pair, without an implementation-defined conversion.
std::int64_t signed64(std::uint64_t value) {
    return (value >> 63) != 0u ? -static_cast<std::int64_t>(~value) - 1
                               : static_cast<std::int64_t>(value);
}

// Bit pattern of a float, for the state words that hold a float.
std::uint32_t float_bits(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

// Integer in [lo, hi].
std::int64_t draw_range(pl::Prng &rng, std::int64_t lo, std::int64_t hi) {
    const std::uint64_t span = static_cast<std::uint64_t>(hi - lo) + 1u;
    return lo + static_cast<std::int64_t>(rng.next_u64() % span);
}

// ---- 32-bit limb references (CPU)
// ----------------------------------------------------------------------------------

// Limbs of the case word pair that starts at word w.
Limbs limbs_at(const Case &c, std::size_t w) {
    Limbs v = {c[w], c[w + 1]};
    return v;
}

Limbs ref_add(Limbs a, Limbs b) {
    const std::uint64_t lo = static_cast<std::uint64_t>(a.lo) + b.lo;
    const std::uint64_t hi = static_cast<std::uint64_t>(a.hi) + b.hi + (lo >> 32);
    Limbs r = {lo32(lo), lo32(hi)};
    return r;
}

Limbs ref_sub(Limbs a, Limbs b) {
    const std::uint64_t borrow = a.lo < b.lo ? 1u : 0u;
    const std::uint64_t lo = static_cast<std::uint64_t>(a.lo) - b.lo;
    const std::uint64_t hi = static_cast<std::uint64_t>(a.hi) - b.hi - borrow;
    Limbs r = {lo32(lo), lo32(hi)};
    return r;
}

// Unsigned less than, comparing the high limb first.
bool ref_lt_u(Limbs a, Limbs b) { return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo); }

// Signed less than: flipping the sign bit of the high limbs turns the signed order into the
// unsigned one.
bool ref_lt_s(Limbs a, Limbs b) {
    const std::uint32_t high_a = a.hi ^ 0x80000000u;
    const std::uint32_t high_b = b.hi ^ 0x80000000u;
    return high_a < high_b || (high_a == high_b && a.lo < b.lo);
}

// Left shift by n, 0 <= n < 64, moving the bits between the limbs.
Limbs ref_shl(Limbs a, std::uint32_t n) {
    Limbs r = {0u, 0u};
    if (n == 0u) {
        r = a;
    } else if (n < 32u) {
        r.lo = a.lo << n;
        r.hi = (a.hi << n) | (a.lo >> (32u - n));
    } else {
        r.hi = a.lo << (n - 32u);
    }
    return r;
}

// Logical right shift by n, 0 <= n < 64.
Limbs ref_shr(Limbs a, std::uint32_t n) {
    Limbs r = {0u, 0u};
    if (n == 0u) {
        r = a;
    } else if (n < 32u) {
        r.lo = (a.lo >> n) | (a.hi << (32u - n));
        r.hi = a.hi >> n;
    } else {
        r.lo = a.hi >> (n - 32u);
    }
    return r;
}

// Product of two unsigned 32-bit values, exact in 64 bits.
Limbs ref_mul_u32(std::uint32_t a, std::uint32_t b) {
    const std::uint64_t product = static_cast<std::uint64_t>(a) * b;
    Limbs r = {lo32(product), hi32(product)};
    return r;
}

// Product of two signed 32-bit values, exact in 64 bits: the magnitudes multiply, then the sign is
// applied in unsigned arithmetic, which wraps.
Limbs ref_mul_s32(std::uint32_t a, std::uint32_t b) {
    const bool negative = (a >= 0x80000000u) != (b >= 0x80000000u);
    const std::uint32_t magnitude_a = a >= 0x80000000u ? 0u - a : a;
    const std::uint32_t magnitude_b = b >= 0x80000000u ? 0u - b : b;
    const std::uint64_t magnitude = static_cast<std::uint64_t>(magnitude_a) * magnitude_b;
    const std::uint64_t value = negative ? 0u - magnitude : magnitude;
    Limbs r = {lo32(value), hi32(value)};
    return r;
}

// Adds x at limb k of r, the carries running into the higher limbs. A product of two limbs at k and
// k + 1 is the only use, so the carry out of limb 3 is zero and dropped.
void add_shifted(U128 &r, std::size_t k, std::uint64_t x) {
    std::uint64_t carry = 0;
    for (std::size_t m = k; m < 4; ++m) {
        std::uint64_t part = 0;
        if (m == k) {
            part = lo32(x);
        } else if (m == k + 1) {
            part = hi32(x);
        }
        const std::uint64_t sum = static_cast<std::uint64_t>(r[m]) + part + carry;
        r[m] = lo32(sum);
        carry = sum >> 32;
    }
}

// Product of two unsigned 64-bit values, exact in 128 bits: the four products of 32-bit limbs, each
// added at its place.
U128 ref_mul_u64(std::uint64_t a, std::uint64_t b) {
    const std::uint32_t limbs_a[2] = {lo32(a), hi32(a)};
    const std::uint32_t limbs_b[2] = {lo32(b), hi32(b)};
    U128 r = {{0u, 0u, 0u, 0u}};
    for (std::size_t i = 0; i < 2; ++i) {
        for (std::size_t j = 0; j < 2; ++j) {
            add_shifted(r, i + j, static_cast<std::uint64_t>(limbs_a[i]) * limbs_b[j]);
        }
    }
    return r;
}

// a <= b for 128-bit values, the most significant limb deciding first.
bool ref_le_u128(const U128 &a, const U128 &b) {
    for (std::size_t m = 4; m > 0; --m) {
        if (a[m - 1] != b[m - 1]) {
            return a[m - 1] < b[m - 1];
        }
    }
    return true;
}

// Quotient and remainder of a 64-bit value by a 32-bit one. The high limb divides first. Then the
// remainder of that division and the low limb form a 64-bit value below d * 2^32, whose quotient
// fits 32 bits.
struct DivResult {
    Limbs quotient;
    std::uint32_t remainder;
};

DivResult ref_div(Limbs n, std::uint32_t d) {
    DivResult r;
    r.quotient.hi = n.hi / d;
    const std::uint64_t middle = (static_cast<std::uint64_t>(n.hi % d) << 32) | n.lo;
    r.quotient.lo = lo32(middle / d);
    r.remainder = lo32(middle % d);
    return r;
}

// The coverage test (covers_pixel, research D4) on the signed words of the case. The operands are
// 32-bit values, so their products fit 64 bits. The 128-bit products of the middle case are built
// from 32-bit limbs.
bool ref_covers(const Case &c) {
    const std::int64_t cx = signed32(c[0]), cy = signed32(c[1]);
    const std::int64_t ax = signed32(c[2]), ay = signed32(c[3]);
    const std::int64_t bx = signed32(c[4]), by = signed32(c[5]);
    const std::int64_t e = signed32(c[6]);
    const std::int64_t px = cx - ax, py = cy - ay;
    const std::int64_t dx = bx - ax, dy = by - ay;
    const std::int64_t dot = px * dx + py * dy;
    const std::int64_t len2 = dx * dx + dy * dy;
    const std::int64_t e2 = e * e;
    if (dot <= 0) {
        return px * px + py * py <= e2;
    }
    if (dot >= len2) {
        const std::int64_t qx = cx - bx, qy = cy - by;
        return qx * qx + qy * qy <= e2;
    }
    const std::int64_t cross = px * dy - py * dx;
    const std::uint64_t magnitude =
        cross < 0 ? static_cast<std::uint64_t>(-cross) : static_cast<std::uint64_t>(cross);
    return ref_le_u128(
        ref_mul_u64(magnitude, magnitude),
        ref_mul_u64(static_cast<std::uint64_t>(e2), static_cast<std::uint64_t>(len2)));
}

// ---- cases: edge sets and random draws
// ------------------------------------------------------------------------------

// Case with every word zero.
Case zero_case() {
    Case c;
    c.fill(0u);
    return c;
}

// Case with eight random words. The words that an entry point ignores are random too.
Case draw_words(pl::Prng &rng) {
    Case c;
    for (std::size_t w = 0; w < c.size(); ++w) {
        c[w] = hi32(rng.next_u64());
    }
    return c;
}

void put_u64(Case &c, std::size_t w, std::uint64_t value) {
    c[w] = lo32(value);
    c[w + 1] = hi32(value);
}

// A 64-bit operand: an edge value one time in four, else random bits.
std::uint64_t draw_u64(pl::Prng &rng) {
    const std::uint64_t r = rng.next_u64();
    if ((r & 3u) == 0u) {
        return kEdge64[static_cast<std::size_t>((r >> 2) % kEdge64Count)];
    }
    return rng.next_u64();
}

// A 32-bit operand: an edge value one time in four, else random bits.
std::uint32_t draw_u32(pl::Prng &rng) {
    const std::uint64_t r = rng.next_u64();
    if ((r & 3u) == 0u) {
        return kEdge32[static_cast<std::size_t>((r >> 2) % kEdge32Count)];
    }
    return hi32(rng.next_u64());
}

// Two 64-bit operands at words 0 and 2.
Case draw_pair64(pl::Prng &rng) {
    Case c = draw_words(rng);
    put_u64(c, 0, draw_u64(rng));
    put_u64(c, 2, draw_u64(rng));
    return c;
}

// One 64-bit operand at word 0.
Case draw_unary64(pl::Prng &rng) {
    Case c = draw_words(rng);
    put_u64(c, 0, draw_u64(rng));
    return c;
}

// A 64-bit operand at word 0 and a shift count at word 4 (any 32-bit value, the kernel keeps six
// bits).
Case draw_shift(pl::Prng &rng) {
    Case c = draw_words(rng);
    put_u64(c, 0, draw_u64(rng));
    c[4] = draw_u32(rng);
    return c;
}

// Two 32-bit operands at words 0 and 2.
Case draw_mul32(pl::Prng &rng) {
    Case c = draw_words(rng);
    c[0] = draw_u32(rng);
    c[2] = draw_u32(rng);
    return c;
}

// A 64-bit dividend at word 0 and a positive 32-bit divisor at word 4.
Case draw_div(pl::Prng &rng) {
    Case c = draw_words(rng);
    put_u64(c, 0, draw_u64(rng));
    const std::uint32_t divisor = draw_u32(rng);
    c[4] = divisor == 0u ? 1u : divisor;
    return c;
}

// A coverage case: centre, segment ends and diameter, all within 2^29 so that every difference fits
// 32 bits. Half of the cases put the centre near the segment, where the middle case of the test
// decides. One case in eight has a segment of zero length.
Case draw_covers(pl::Prng &rng) {
    Case c = draw_words(rng);
    const std::int64_t bound = std::int64_t(1) << 28;
    const std::int64_t e = draw_range(rng, 0, std::int64_t(1) << 20);
    std::int64_t ax = draw_range(rng, -bound, bound);
    std::int64_t ay = draw_range(rng, -bound, bound);
    std::int64_t bx = draw_range(rng, -bound, bound);
    std::int64_t by = draw_range(rng, -bound, bound);
    if (draw_range(rng, 0, 7) == 0) {
        bx = ax;
        by = ay;
    }
    std::int64_t cx = 0;
    std::int64_t cy = 0;
    if (draw_range(rng, 0, 1) == 0) {
        const std::int64_t t = draw_range(rng, 0, 1024);
        cx = ax + (bx - ax) * t / 1024 + draw_range(rng, -2 * e, 2 * e);
        cy = ay + (by - ay) * t / 1024 + draw_range(rng, -2 * e, 2 * e);
    } else {
        cx = draw_range(rng, -bound, bound);
        cy = draw_range(rng, -bound, bound);
    }
    c[0] = word_of(cx);
    c[1] = word_of(cy);
    c[2] = word_of(ax);
    c[3] = word_of(ay);
    c[4] = word_of(bx);
    c[5] = word_of(by);
    c[6] = word_of(e);
    return c;
}

// Every pair of edge values.
std::vector<Case> edges_pair64() {
    std::vector<Case> out;
    for (std::size_t a = 0; a < kEdge64Count; ++a) {
        for (std::size_t b = 0; b < kEdge64Count; ++b) {
            Case c = zero_case();
            put_u64(c, 0, kEdge64[a]);
            put_u64(c, 2, kEdge64[b]);
            out.push_back(c);
        }
    }
    return out;
}

std::vector<Case> edges_unary64() {
    std::vector<Case> out;
    for (std::size_t a = 0; a < kEdge64Count; ++a) {
        Case c = zero_case();
        put_u64(c, 0, kEdge64[a]);
        out.push_back(c);
    }
    return out;
}

// Every edge value with every shift count.
std::vector<Case> edges_shift() {
    std::vector<Case> out;
    for (std::size_t a = 0; a < kEdge64Count; ++a) {
        for (std::size_t n = 0; n < kShiftCount; ++n) {
            Case c = zero_case();
            put_u64(c, 0, kEdge64[a]);
            c[4] = kShiftCounts[n];
            out.push_back(c);
        }
    }
    return out;
}

// Every pair of 32-bit edge values.
std::vector<Case> edges_mul32() {
    std::vector<Case> out;
    for (std::size_t a = 0; a < kEdge32Count; ++a) {
        for (std::size_t b = 0; b < kEdge32Count; ++b) {
            Case c = zero_case();
            c[0] = kEdge32[a];
            c[2] = kEdge32[b];
            out.push_back(c);
        }
    }
    return out;
}

// Every edge dividend with every divisor.
std::vector<Case> edges_div() {
    std::vector<Case> out;
    for (std::size_t a = 0; a < kEdge64Count; ++a) {
        for (std::size_t d = 0; d < kDivisorCount; ++d) {
            Case c = zero_case();
            put_u64(c, 0, kEdge64[a]);
            c[4] = kDivisors[d];
            out.push_back(c);
        }
    }
    return out;
}

// Coverage rows (cx, cy, ax, ay, bx, by, e), each with the case it checks in the comment.
std::vector<Case> edges_covers() {
    const std::int64_t rows[][7] = {
        {0, 0, -1000, 0, 1000, 0, 0},    // on the segment, no diameter
        {0, 1, -1000, 0, 1000, 0, 0},    // one unit off the segment, no diameter
        {500, 100, 0, 0, 1000, 0, 100},  // on the boundary of the middle case
        {500, 101, 0, 0, 1000, 0, 100},  // just outside the boundary
        {500, -100, 0, 0, 1000, 0, 100}, // on the boundary, other side
        {1005, 0, 0, 0, 1000, 0, 5},     // beyond the end, on the boundary of the end region
        {1006, 0, 0, 0, 1000, 0, 5},     // beyond the end, just outside
        {-5, 0, 0, 0, 1000, 0, 5},       // before the start, on the boundary
        {-6, 0, 0, 0, 1000, 0, 5},       // before the start, just outside
        {3, 4, 0, 0, 0, 0, 5},           // zero length segment, on the boundary
        {3, 4, 0, 0, 0, 0, 4},           // zero length segment, just outside
        {0, 0, 0, 0, 0, 0, 0},           // zero length, zero diameter, the same point
        {1, 0, 0, 0, 0, 0, 0},           // zero length, zero diameter, one unit away
        {0, 0, -536870912, -536870912, 536870912, 536870912,
         1048576}, // through the segment, bound 2^29
        {536870912, -536870912, -536870912, -536870912, 536870912, 536870912, 1048576},
        {-536870912, 536870912, -536870912, -536870912, 536870912, 536870912, 0},
        {0, 0, 0, 0, 536870912, 1, 0}, // a nearly degenerate segment
    };
    std::vector<Case> out;
    for (std::size_t r = 0; r < sizeof(rows) / sizeof(rows[0]); ++r) {
        Case c = zero_case();
        for (std::size_t w = 0; w < 7; ++w) {
            c[w] = word_of(rows[r][w]);
        }
        out.push_back(c);
    }
    return out;
}

// ---- references of the entry points, as the expected first uint4 of a case
// ------------------------------------------

Result words4(Limbs v) {
    Result r = {{v.lo, v.hi, 0u, 0u}};
    return r;
}

Result flag4(bool value) {
    Result r = {{value ? 1u : 0u, 0u, 0u, 0u}};
    return r;
}

Result expect_add64(const Case &c) { return words4(ref_add(limbs_at(c, 0), limbs_at(c, 2))); }

Result expect_sub64(const Case &c) { return words4(ref_sub(limbs_at(c, 0), limbs_at(c, 2))); }

Result expect_neg64(const Case &c) {
    const Limbs zero = {0u, 0u};
    return words4(ref_sub(zero, limbs_at(c, 0)));
}

Result expect_lt_u64(const Case &c) { return flag4(ref_lt_u(limbs_at(c, 0), limbs_at(c, 2))); }

Result expect_lt_s64(const Case &c) { return flag4(ref_lt_s(limbs_at(c, 0), limbs_at(c, 2))); }

Result expect_shl64(const Case &c) { return words4(ref_shl(limbs_at(c, 0), c[4] & 63u)); }

Result expect_shr64(const Case &c) { return words4(ref_shr(limbs_at(c, 0), c[4] & 63u)); }

Result expect_mul_u32_u64(const Case &c) { return words4(ref_mul_u32(c[0], c[2])); }

Result expect_mul_s32_s64(const Case &c) { return words4(ref_mul_s32(c[0], c[2])); }

Result expect_mul_u64_u128(const Case &c) {
    const U128 product = ref_mul_u64(join64(c[0], c[1]), join64(c[2], c[3]));
    Result r = {{product[0], product[1], product[2], product[3]}};
    return r;
}

Result expect_div_u64_u32(const Case &c) {
    const DivResult d = ref_div(limbs_at(c, 0), c[4]);
    Result r = {{d.quotient.lo, d.quotient.hi, d.remainder, 0u}};
    return r;
}

Result expect_covers(const Case &c) { return flag4(ref_covers(c)); }

// ---- running the entry points
// ---------------------------------------------------------------------------------------

// Words of the cases, in the order of the input buffer (eight words per case).
std::vector<std::uint32_t> flatten(const std::vector<Case> &cases) {
    std::vector<std::uint32_t> words;
    words.reserve(cases.size() * 8);
    for (std::size_t i = 0; i < cases.size(); ++i) {
        words.insert(words.end(), cases[i].begin(), cases[i].end());
    }
    return words;
}

// Runs one case entry point of selftest.hlsl over the cases (64 per group) and returns the first
// uint4 of each case.
std::vector<Result> run_cases(lgt::WarpTestDevice &gpu, lg::KernelId kernel,
                              const std::vector<Case> &cases) {
    const std::vector<std::uint32_t> input = flatten(cases);
    const lg::BufferId in = gpu.create_words(input.size(), lg::BufferKind::kUpload);
    gpu.write_words(in, input);
    const lg::BufferId out = gpu.create_words(input.size(), lg::BufferKind::kStorage);
    gpu.dispatch(kernel, lgt::groups_for(cases.size(), 64), {{0, in, lg::ElementBytes::k16}},
                 {{0, out, lg::ElementBytes::k16}});
    const std::vector<std::uint32_t> words = gpu.read_words(out, 0, input.size());
    gpu.release(in);
    gpu.release(out);
    std::vector<Result> results(cases.size());
    for (std::size_t c = 0; c < cases.size(); ++c) {
        for (std::size_t w = 0; w < 4; ++w) {
            results[c][w] = words[8 * c + w];
        }
    }
    return results;
}

// Hexadecimal text of words, for a failure message.
std::string describe_words(const std::uint32_t *words, std::size_t count) {
    std::ostringstream out;
    out << std::hex;
    for (std::size_t w = 0; w < count; ++w) {
        out << (w == 0 ? "" : " ") << "0x" << words[w];
    }
    return out.str();
}

std::string describe_mismatch(const char *entry, std::size_t index, const Case &c,
                              const Result &got, const Result &want) {
    return std::string(entry) + " case " + std::to_string(index) + ": input " +
           describe_words(c.data(), 8) + ", got " + describe_words(got.data(), 4) + ", want " +
           describe_words(want.data(), 4);
}

// One selftest entry point with its case generators and its reference.
struct Op {
    const char *entry;
    Case (*draw)(pl::Prng &rng);
    std::vector<Case> (*edges)();
    Result (*expect)(const Case &c);
};

const Op kAdd64 = {"test_add64", draw_pair64, edges_pair64, expect_add64};
const Op kSub64 = {"test_sub64", draw_pair64, edges_pair64, expect_sub64};
const Op kNeg64 = {"test_neg64", draw_unary64, edges_unary64, expect_neg64};
const Op kLtU64 = {"test_lt_u64", draw_pair64, edges_pair64, expect_lt_u64};
const Op kLtS64 = {"test_lt_s64", draw_pair64, edges_pair64, expect_lt_s64};
const Op kShl64 = {"test_shl64", draw_shift, edges_shift, expect_shl64};
const Op kShr64 = {"test_shr64", draw_shift, edges_shift, expect_shr64};
const Op kMulU32 = {"test_mul_u32_u64", draw_mul32, edges_mul32, expect_mul_u32_u64};
const Op kMulS32 = {"test_mul_s32_s64", draw_mul32, edges_mul32, expect_mul_s32_s64};
const Op kMulU128 = {"test_mul_u64_u128", draw_pair64, edges_pair64, expect_mul_u64_u128};
const Op kDiv = {"test_div_u64_u32", draw_div, edges_div, expect_div_u64_u32};
const Op kCovers = {"test_covers", draw_covers, edges_covers, expect_covers};

const Op *const kAllOps[] = {&kAdd64, &kSub64,  &kNeg64,  &kLtU64,   &kLtS64, &kShl64,
                             &kShr64, &kMulU32, &kMulS32, &kMulU128, &kDiv,   &kCovers};

// Runs the entry point on cases and returns the first mismatch, or an empty text when every case
// matches bit for bit.
std::string first_mismatch(lgt::WarpTestDevice &gpu, const Op &op, const std::vector<Case> &cases) {
    const lg::KernelId kernel = gpu.load_kernel("selftest.hlsl", op.entry);
    const std::vector<Result> got = run_cases(gpu, kernel, cases);
    for (std::size_t c = 0; c < cases.size(); ++c) {
        const Result want = op.expect(cases[c]);
        if (got[c] != want) {
            return describe_mismatch(op.entry, c, cases[c], got[c], want);
        }
    }
    return std::string();
}

// Checks one entry point on its edge cases and on kQuickCases random cases.
void check_entry(lgt::WarpTestDevice &gpu, const Op &op) {
    std::vector<Case> cases = op.edges();
    pl::Prng rng(kSeed);
    for (std::size_t i = 0; i < kQuickCases; ++i) {
        cases.push_back(op.draw(rng));
    }
    const std::string bad = first_mismatch(gpu, op, cases);
    INFO(bad);
    REQUIRE(bad.empty());
}

// The group sum (test_group_sum64): lane c of group g is case 128 g + lane, and the sum of group g
// is at word 8 g.
std::vector<Result> run_group_sums(lgt::WarpTestDevice &gpu, lg::KernelId kernel,
                                   const std::vector<Case> &lanes) {
    const std::vector<std::uint32_t> input = flatten(lanes);
    const std::uint32_t groups = lgt::groups_for(lanes.size(), 128);
    const std::size_t words = 8 * static_cast<std::size_t>(groups);
    const lg::BufferId in = gpu.create_words(input.size(), lg::BufferKind::kUpload);
    gpu.write_words(in, input);
    const lg::BufferId out = gpu.create_words(words, lg::BufferKind::kStorage);
    gpu.dispatch(kernel, groups, {{0, in, lg::ElementBytes::k16}},
                 {{0, out, lg::ElementBytes::k16}});
    const std::vector<std::uint32_t> got = gpu.read_words(out, 0, words);
    gpu.release(in);
    gpu.release(out);
    std::vector<Result> sums(groups);
    for (std::size_t g = 0; g < groups; ++g) {
        for (std::size_t w = 0; w < 4; ++w) {
            sums[g][w] = got[8 * g + w];
        }
    }
    return sums;
}

// Returns the first group whose sum differs from the limb reference, or an empty text.
std::string first_group_mismatch(lgt::WarpTestDevice &gpu, lg::KernelId kernel,
                                 const std::vector<Case> &lanes) {
    const std::vector<Result> got = run_group_sums(gpu, kernel, lanes);
    for (std::size_t g = 0; g < got.size(); ++g) {
        Limbs sum = {0u, 0u};
        const std::size_t end = std::min(lanes.size(), (g + 1) * 128);
        for (std::size_t lane = g * 128; lane < end; ++lane) {
            sum = ref_add(sum, limbs_at(lanes[lane], 0));
        }
        const Result want = words4(sum);
        if (got[g] != want) {
            return "group " + std::to_string(g) + ": got " + describe_words(got[g].data(), 2) +
                   ", want " + describe_words(want.data(), 2);
        }
    }
    return std::string();
}

// Edge lanes: the edge values in turn, sixteen times, so that every group holds every edge value.
std::vector<Case> edge_lanes() {
    std::vector<Case> lanes;
    for (std::size_t r = 0; r < 16; ++r) {
        const std::vector<Case> edges = edges_unary64();
        lanes.insert(lanes.end(), edges.begin(), edges.end());
    }
    return lanes;
}

// ---- gains kernel and segment_gain
// -----------------------------------------------------------------------------------

// One candidate of the gains test: its segment, and whether the kernel reads it as valid.
struct GainSlot {
    lpd::Candidate candidate;
    bool valid;
};

// One canvas of the gains test, with its candidates. target holds the target_mask words: bit 31 is
// the mask.
struct GainTrial {
    lp::GreedyCanvas canvas;
    std::int64_t diameter;
    std::vector<std::uint32_t> target;
    std::vector<GainSlot> slots;
};

GainTrial draw_gain_trial(pl::Prng &rng) {
    GainTrial trial;
    trial.canvas.width = draw_range(rng, 8, 40);
    trial.canvas.height = draw_range(rng, 8, 40);
    trial.canvas.pixel_um = draw_range(rng, 100, 550);
    trial.canvas.origin_x = draw_range(rng, -5000, 5000);
    trial.canvas.origin_y = draw_range(rng, -5000, 5000);
    trial.diameter = draw_range(rng, 0, 1000);
    // One canvas in four has the full residual range of the design (research D10), the others small
    // residuals.
    const bool full_range = draw_range(rng, 0, 3) == 0;
    const std::size_t pixels = static_cast<std::size_t>(trial.canvas.width * trial.canvas.height);
    trial.canvas.residual.resize(pixels);
    trial.canvas.mask.resize(pixels);
    trial.target.resize(pixels);
    for (std::size_t p = 0; p < pixels; ++p) {
        trial.canvas.residual[p] =
            full_range ? draw_range(rng, -25600000, 1418000) : draw_range(rng, -4096, 4096);
        const bool masked = draw_range(rng, 0, 9) < 7;
        trial.canvas.mask[p] = static_cast<std::uint8_t>(masked ? 1 : 0);
        trial.target[p] =
            (masked ? 0x80000000u : 0u) | static_cast<std::uint32_t>(draw_range(rng, 0, 0xFFFFFF));
    }
    const std::int64_t x_lo = trial.canvas.origin_x - trial.diameter;
    const std::int64_t x_hi =
        trial.canvas.origin_x + trial.canvas.width * trial.canvas.pixel_um + trial.diameter;
    const std::int64_t y_lo = trial.canvas.origin_y - trial.diameter;
    const std::int64_t y_hi =
        trial.canvas.origin_y + trial.canvas.height * trial.canvas.pixel_um + trial.diameter;
    trial.slots.resize(static_cast<std::size_t>(draw_range(rng, 4, 24)));
    for (std::size_t k = 0; k < trial.slots.size(); ++k) {
        GainSlot &slot = trial.slots[k];
        slot.candidate.leave.x = draw_range(rng, x_lo, x_hi);
        slot.candidate.leave.y = draw_range(rng, y_lo, y_hi);
        slot.candidate.arrive.x = draw_range(rng, x_lo, x_hi);
        slot.candidate.arrive.y = draw_range(rng, y_lo, y_hi);
        // Horizontal, vertical and zero-length segments, one in four, one in four and one in eight.
        const std::int64_t shape = draw_range(rng, 0, 7);
        if (shape == 0) {
            slot.candidate.arrive.y = slot.candidate.leave.y;
        } else if (shape == 1) {
            slot.candidate.arrive.x = slot.candidate.leave.x;
        } else if (shape == 2) {
            slot.candidate.arrive = slot.candidate.leave;
        }
        slot.valid = draw_range(rng, 0, 7) != 0;
    }
    return trial;
}

// Gain of each candidate as the gains kernel reports it: the sum and the count of the covered
// masked pixels, combined as segment_gain combines them. An invalid candidate has no pixels and
// gains zero.
std::vector<std::int64_t> run_gains(lgt::WarpTestDevice &gpu, lg::KernelId kernel,
                                    const GainTrial &trial) {
    const std::size_t pixels = trial.canvas.residual.size();
    const std::size_t count = trial.slots.size();
    std::vector<std::uint32_t> args(lgt::kArgWords, 0u);
    args[lgt::kArgWidth] = static_cast<std::uint32_t>(trial.canvas.width);
    args[lgt::kArgHeight] = static_cast<std::uint32_t>(trial.canvas.height);
    args[lgt::kArgPixel] = word_of(trial.canvas.pixel_um);
    args[lgt::kArgOriginX] = word_of(trial.canvas.origin_x);
    args[lgt::kArgOriginY] = word_of(trial.canvas.origin_y);
    args[lgt::kArgDiameter] = word_of(trial.diameter);
    args[lgt::kArgLayerUnits] = kLayerWord;
    std::vector<std::uint32_t> residual(pixels);
    for (std::size_t p = 0; p < pixels; ++p) {
        residual[p] = word_of(trial.canvas.residual[p]);
    }
    std::vector<std::uint32_t> geometry(4 * count, 0u);
    std::vector<std::uint32_t> info(4 * count, 0u);
    for (std::size_t k = 0; k < count; ++k) {
        const GainSlot &slot = trial.slots[k];
        geometry[4 * k] = word_of(slot.candidate.leave.x);
        geometry[4 * k + 1] = word_of(slot.candidate.leave.y);
        geometry[4 * k + 2] = word_of(slot.candidate.arrive.x);
        geometry[4 * k + 3] = word_of(slot.candidate.arrive.y);
        info[4 * k + 1] = slot.valid ? lgt::kFlagValidBit : 0u;
    }
    std::vector<std::uint32_t> state(lg::kStateWords, 0u);
    state[lg::kWordPhase] = static_cast<std::uint32_t>(lg::kPhaseRun);

    const lg::BufferId target_buf = gpu.create_words(pixels, lg::BufferKind::kUpload);
    gpu.write_words(target_buf, trial.target);
    const lg::BufferId geometry_buf = gpu.create_words(geometry.size(), lg::BufferKind::kUpload);
    gpu.write_words(geometry_buf, geometry);
    const lg::BufferId info_buf = gpu.create_words(info.size(), lg::BufferKind::kUpload);
    gpu.write_words(info_buf, info);
    const lg::BufferId residual_buf = gpu.create_words(pixels, lg::BufferKind::kStorage);
    gpu.write_words(residual_buf, residual);
    const lg::BufferId gain_buf = gpu.create_words(4 * count, lg::BufferKind::kStorage);
    const lg::BufferId state_buf = gpu.create_words(state.size(), lg::BufferKind::kStorage);
    gpu.write_words(state_buf, state);
    const lg::BufferId args_buf = gpu.create_words(args.size(), lg::BufferKind::kUpload);
    gpu.write_words(args_buf, args);
    gpu.dispatch(kernel, static_cast<std::uint32_t>(count),
                 {{0, target_buf, lg::ElementBytes::k4},
                  {4, geometry_buf, lg::ElementBytes::k16},
                  {5, info_buf, lg::ElementBytes::k16}},
                 {{0, residual_buf, lg::ElementBytes::k4},
                  {3, gain_buf, lg::ElementBytes::k16},
                  {5, state_buf, lg::ElementBytes::k4}},
                 args_buf);
    const std::vector<std::uint32_t> words = gpu.read_words(gain_buf, 0, 4 * count);
    gpu.release(target_buf);
    gpu.release(geometry_buf);
    gpu.release(info_buf);
    gpu.release(residual_buf);
    gpu.release(gain_buf);
    gpu.release(state_buf);
    gpu.release(args_buf);

    std::vector<std::int64_t> gains(count);
    for (std::size_t k = 0; k < count; ++k) {
        const std::int64_t sum = signed64(join64(words[4 * k], words[4 * k + 1]));
        const std::int64_t covered = static_cast<std::int64_t>(words[4 * k + 2]);
        gains[k] = kLayer * (2 * sum - covered * kLayer);
    }
    return gains;
}

// ---- geometry kernel, candidate_geometry and step_length_um
// ----------------------------------------------------------

// The nails and the string state of one geometry trial, and the admissible bits of its table.
struct GeometryTrial {
    lp::GreedyInput input;
    std::size_t nail;
    lp::Rotation rotation;
    bool arrived;
    float arrival_angle;
    std::uint64_t length;
    std::vector<std::uint32_t> admissible;
};

// Bit of the admissible table for (i, ri, j, rj): data-model.md, the layout of the GPU buffer
// admissible.
std::size_t admissible_bit(std::size_t nails, std::size_t i, lp::Rotation ri, std::size_t j,
                           lp::Rotation rj) {
    return ((i * 2 + static_cast<std::size_t>(ri)) * nails + j) * 2 + static_cast<std::size_t>(rj);
}

bool is_admitted(const GeometryTrial &trial, std::size_t bit) {
    return ((trial.admissible[bit / 32] >> (bit % 32)) & 1u) != 0u;
}

GeometryTrial draw_geometry_trial(pl::Prng &rng) {
    GeometryTrial trial;
    trial.input = lp::GreedyInput();
    const std::size_t nails = static_cast<std::size_t>(draw_range(rng, 2, 12));
    trial.input.string_diameter = draw_range(rng, 0, 800);
    trial.input.nails.resize(nails);
    for (std::size_t i = 0; i < nails; ++i) {
        trial.input.nails[i].centre.x = draw_range(rng, -60000, 60000);
        trial.input.nails[i].centre.y = draw_range(rng, -60000, 60000);
        trial.input.nails[i].radius = draw_range(rng, 100, 2500);
    }
    trial.nail = static_cast<std::size_t>(draw_range(rng, 0, static_cast<std::int64_t>(nails) - 1));
    trial.rotation = draw_range(rng, 0, 1) == 0 ? lp::kClockwise : lp::kCounterClockwise;
    trial.arrived = draw_range(rng, 0, 1) == 1;
    trial.arrival_angle = static_cast<float>(rng.next_uniform() * 6.283185307179586);
    trial.length = rng.next_u64() % 1000000000ULL;
    const std::size_t bits = 4 * nails * nails;
    trial.admissible.assign((bits + 31) / 32, 0u);
    for (std::size_t b = 0; b < bits; ++b) {
        if (draw_range(rng, 0, 1) == 1) {
            trial.admissible[b / 32] |= 1u << (b % 32);
        }
    }
    return trial;
}

struct GeometryOutput {
    std::vector<std::uint32_t> geometry; // leave x, leave y, arrive x, arrive y, per candidate
    std::vector<std::uint32_t> info;     // step length, flags, arrival angle, 0, per candidate
};

GeometryOutput run_geometry(lgt::WarpTestDevice &gpu, lg::KernelId kernel,
                            const GeometryTrial &trial) {
    const std::size_t nails = trial.input.nails.size();
    const std::size_t candidates = 2 * nails;
    std::vector<std::uint32_t> nail_words(4 * nails, 0u);
    for (std::size_t i = 0; i < nails; ++i) {
        nail_words[4 * i] = word_of(trial.input.nails[i].centre.x);
        nail_words[4 * i + 1] = word_of(trial.input.nails[i].centre.y);
        nail_words[4 * i + 2] = word_of(trial.input.nails[i].radius);
    }
    std::vector<std::uint32_t> args(lgt::kArgWords, 0u);
    args[lgt::kArgDiameter] = word_of(trial.input.string_diameter);
    args[lgt::kArgMaxLength] = lo32(kMaxLength);
    args[static_cast<std::size_t>(lgt::kArgMaxLength) + 1] = hi32(kMaxLength);
    args[lgt::kArgNails] = static_cast<std::uint32_t>(nails);
    std::vector<std::uint32_t> state(lg::kStateWords, 0u);
    state[lg::kWordPhase] = static_cast<std::uint32_t>(lg::kPhaseRun);
    state[lg::kWordCurrentNail] = static_cast<std::uint32_t>(trial.nail);
    state[lg::kWordCurrentRotation] = static_cast<std::uint32_t>(trial.rotation);
    state[lg::kWordArrived] = trial.arrived ? 1u : 0u;
    state[lg::kWordArrivalAngle] = float_bits(trial.arrival_angle);
    state[lg::kWordLengthLow] = lo32(trial.length);
    state[lg::kWordLengthHigh] = hi32(trial.length);

    const lg::BufferId nails_buf = gpu.create_words(nail_words.size(), lg::BufferKind::kUpload);
    gpu.write_words(nails_buf, nail_words);
    const lg::BufferId admissible_buf =
        gpu.create_words(trial.admissible.size(), lg::BufferKind::kUpload);
    gpu.write_words(admissible_buf, trial.admissible);
    const lg::BufferId geometry_buf = gpu.create_words(4 * candidates, lg::BufferKind::kStorage);
    const lg::BufferId info_buf = gpu.create_words(4 * candidates, lg::BufferKind::kStorage);
    const lg::BufferId state_buf = gpu.create_words(state.size(), lg::BufferKind::kStorage);
    gpu.write_words(state_buf, state);
    const lg::BufferId args_buf = gpu.create_words(args.size(), lg::BufferKind::kUpload);
    gpu.write_words(args_buf, args);
    gpu.dispatch(kernel, lgt::groups_for(candidates, 64),
                 {{2, nails_buf, lg::ElementBytes::k16}, {3, admissible_buf, lg::ElementBytes::k4}},
                 {{1, geometry_buf, lg::ElementBytes::k16},
                  {2, info_buf, lg::ElementBytes::k16},
                  {5, state_buf, lg::ElementBytes::k4}},
                 args_buf);
    GeometryOutput out;
    out.geometry = gpu.read_words(geometry_buf, 0, 4 * candidates);
    out.info = gpu.read_words(info_buf, 0, 4 * candidates);
    gpu.release(nails_buf);
    gpu.release(admissible_buf);
    gpu.release(geometry_buf);
    gpu.release(info_buf);
    gpu.release(state_buf);
    gpu.release(args_buf);
    return out;
}

// ---- test cases
// ------------------------------------------------------------------------------------------------------

TEST_CASE("gpu 64-bit add, subtract and negate match the limb reference", "[path][gpu-arith]") {
    lgt::WarpTestDevice gpu;
    check_entry(gpu, kAdd64);
    check_entry(gpu, kSub64);
    check_entry(gpu, kNeg64);
}

TEST_CASE("gpu compares and shifts match the limb reference", "[path][gpu-arith]") {
    lgt::WarpTestDevice gpu;
    check_entry(gpu, kLtU64);
    check_entry(gpu, kLtS64);
    check_entry(gpu, kShl64);
    check_entry(gpu, kShr64);
}

TEST_CASE("gpu multiplies match the limb reference", "[path][gpu-arith]") {
    lgt::WarpTestDevice gpu;
    check_entry(gpu, kMulU32);
    check_entry(gpu, kMulS32);
    check_entry(gpu, kMulU128);
}

TEST_CASE("gpu division and coverage test match the limb reference", "[path][gpu-arith]") {
    lgt::WarpTestDevice gpu;
    check_entry(gpu, kDiv);
    check_entry(gpu, kCovers);
}

TEST_CASE("gpu group sum matches the limb reference", "[path][gpu-arith]") {
    lgt::WarpTestDevice gpu;
    const lg::KernelId kernel = gpu.load_kernel("selftest.hlsl", "test_group_sum64");
    std::vector<Case> lanes = edge_lanes();
    pl::Prng rng(kSeed);
    for (std::size_t i = 0; i < kQuickCases; ++i) {
        lanes.push_back(draw_unary64(rng));
    }
    const std::string bad = first_group_mismatch(gpu, kernel, lanes);
    INFO(bad);
    REQUIRE(bad.empty());
}

TEST_CASE("gpu arithmetic: 100,000 random cases of every helper", "[path][gpu-arith]") {
    lgt::WarpTestDevice gpu;
    pl::Prng rng(kSeed);
    for (std::size_t o = 0; o < sizeof(kAllOps) / sizeof(kAllOps[0]); ++o) {
        const Op &op = *kAllOps[o];
        std::vector<Case> cases = op.edges();
        for (std::size_t i = 0; i < kFullCases; ++i) {
            cases.push_back(op.draw(rng));
        }
        const std::string bad = first_mismatch(gpu, op, cases);
        INFO(bad);
        REQUIRE(bad.empty());
    }
    std::vector<Case> lanes;
    for (std::size_t i = 0; i < kFullCases; ++i) {
        lanes.push_back(draw_unary64(rng));
    }
    const lg::KernelId kernel = gpu.load_kernel("selftest.hlsl", "test_group_sum64");
    const std::string bad = first_group_mismatch(gpu, kernel, lanes);
    INFO(bad);
    REQUIRE(bad.empty());
}

TEST_CASE("gpu gains equal segment_gain for random canvases and candidates", "[path][gpu-arith]") {
    lgt::WarpTestDevice gpu;
    const lg::KernelId kernel = gpu.load_kernel("gains.hlsl", "main");
    pl::Prng rng(kSeed);
    std::size_t compared = 0;
    std::size_t mismatches = 0;
    std::string first;
    for (std::size_t t = 0; t < kGainTrials; ++t) {
        const GainTrial trial = draw_gain_trial(rng);
        const std::vector<std::int64_t> got = run_gains(gpu, kernel, trial);
        for (std::size_t k = 0; k < trial.slots.size(); ++k) {
            const GainSlot &slot = trial.slots[k];
            const std::int64_t want =
                slot.valid ? lpd::segment_gain(trial.canvas, trial.diameter, slot.candidate) : 0;
            ++compared;
            if (got[k] != want) {
                if (mismatches == 0) {
                    first = "trial " + std::to_string(t) + " candidate " + std::to_string(k) +
                            ": got " + std::to_string(got[k]) + ", want " + std::to_string(want);
                }
                ++mismatches;
            }
        }
    }
    INFO(first);
    REQUIRE(compared > 0);
    REQUIRE(mismatches == 0);
}

TEST_CASE("gpu geometry agrees with candidate_geometry and step_length_um within 1 micrometre",
          "[path][gpu-arith]") {
    lgt::WarpTestDevice gpu;
    const lg::KernelId kernel = gpu.load_kernel("geometry.hlsl", "main");
    pl::Prng rng(kSeed);
    std::size_t total = 0;
    std::size_t exact = 0;
    std::size_t failures = 0;
    std::string first;
    for (std::size_t t = 0; t < kGeometryTrials; ++t) {
        const GeometryTrial trial = draw_geometry_trial(rng);
        const GeometryOutput out = run_geometry(gpu, kernel, trial);
        const std::size_t nails = trial.input.nails.size();
        for (std::size_t k = 0; k < 2 * nails; ++k) {
            const std::size_t j = k / 2;
            const lp::Rotation rj = k % 2 == 0 ? lp::kClockwise : lp::kCounterClockwise;
            const bool admitted =
                is_admitted(trial, admissible_bit(nails, trial.nail, trial.rotation, j, rj));
            lpd::Candidate cand = lpd::Candidate();
            const bool has_tangent =
                lpd::candidate_geometry(trial.input, trial.nail, trial.rotation, j, rj, cand);
            const std::size_t g = 4 * k;
            if (!admitted || !has_tangent) {
                // The kernel writes zeros for a candidate that is not admitted or has no tangent.
                const bool zero = out.geometry[g] == 0u && out.geometry[g + 1] == 0u &&
                                  out.geometry[g + 2] == 0u && out.geometry[g + 3] == 0u &&
                                  out.info[g] == 0u && out.info[g + 1] == 0u &&
                                  out.info[g + 2] == 0u && out.info[g + 3] == 0u;
                if (!zero) {
                    ++failures;
                    if (first.empty()) {
                        first = "trial " + std::to_string(t) + " candidate " + std::to_string(k) +
                                " has no tangent or no admitted bit, but the kernel wrote values";
                    }
                }
                continue;
            }
            ++total;
            if ((out.info[g + 1] & lgt::kFlagValidBit) == 0u) {
                ++failures;
                if (first.empty()) {
                    first = "trial " + std::to_string(t) + " candidate " + std::to_string(k) +
                            " has a tangent but is not valid";
                }
                continue;
            }
            lpd::StringState state = {trial.nail, trial.rotation, trial.arrived,
                                      static_cast<double>(trial.arrival_angle)};
            const std::int64_t cpu_step = lpd::step_length_um(trial.input, state, cand);
            const std::int64_t diff[5] = {
                static_cast<std::int64_t>(signed32(out.geometry[g])) - cand.leave.x,
                static_cast<std::int64_t>(signed32(out.geometry[g + 1])) - cand.leave.y,
                static_cast<std::int64_t>(signed32(out.geometry[g + 2])) - cand.arrive.x,
                static_cast<std::int64_t>(signed32(out.geometry[g + 3])) - cand.arrive.y,
                static_cast<std::int64_t>(out.info[g]) - cpu_step};
            bool is_exact = true;
            bool is_within = true;
            for (std::size_t d = 0; d < 5; ++d) {
                is_exact = is_exact && diff[d] == 0;
                is_within = is_within && diff[d] >= -1 && diff[d] <= 1;
            }
            if (is_exact) {
                ++exact;
            }
            if (!is_within) {
                ++failures;
                if (first.empty()) {
                    first = "trial " + std::to_string(t) + " candidate " + std::to_string(k) +
                            ": differences " + std::to_string(diff[0]) + " " +
                            std::to_string(diff[1]) + " " + std::to_string(diff[2]) + " " +
                            std::to_string(diff[3]) + " " + std::to_string(diff[4]) +
                            " (leave x, leave y, arrive x, arrive y, step)";
                }
            }
        }
    }
    std::printf(
        "gpu geometry: %zu of %zu candidates match candidate_geometry and step_length_um exactly\n",
        exact, total);
    INFO(first);
    REQUIRE(total > 0);
    REQUIRE(failures == 0);
}

TEST_CASE("gpu test device releases every GPU object on finish", "[path][gpu-arith]") {
    lgt::WarpTestDevice gpu;
    const lg::KernelId kernel = gpu.load_kernel("selftest.hlsl", "test_add64");
    const Case c = zero_case();
    const std::vector<std::uint32_t> input = flatten(std::vector<Case>(1, c));
    const lg::BufferId in = gpu.create_words(input.size(), lg::BufferKind::kUpload);
    gpu.write_words(in, input);
    const lg::BufferId out = gpu.create_words(input.size(), lg::BufferKind::kStorage);
    gpu.dispatch(kernel, 1, {{0, in, lg::ElementBytes::k16}}, {{0, out, lg::ElementBytes::k16}});
    REQUIRE(gpu.live_gpu_objects() > 0);
    REQUIRE(gpu.finish() == 0);
}

} // namespace
