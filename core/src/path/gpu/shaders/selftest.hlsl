// Path computation on the GPU (spec 009, research D5, D12): self test entry points, one per 64-bit helper, the group sum
// and the coverage test. Tests only: the engine never dispatches these kernels. Each case is independent, the entry
// points differ in the operation only, and the host compares the results with the CPU references bit for bit.
//
// Case layout: case c reads eight words at t0[2 c] (words 0 to 3) and t0[2 c + 1] (words 4 to 7). It writes its result
// words at u0[2 c] and u0[2 c + 1]. The 64-bit operands are word pairs (low, high): a at words 0 and 1, b at 2 and 3,
// c at 4 and 5, d at 6 and 7. The shifts and the divisor take one 32-bit word. The coverage test takes seven signed
// words: cx, cy, ax, ay, bx, by, e. test_group_sum64 takes one case per lane (group of 128) and writes the sum of its
// group at u0[2 g] (words 0 and 1).
//
// Register table:
//   t0  input cases: uint4
//   u0  results: uint4
// Entry points: test_add64, test_sub64, test_neg64, test_lt_u64, test_lt_s64, test_shl64, test_shr64, test_mul_u32_u64,
// test_mul_s32_s64, test_mul_u64_u128, test_div_u64_u32, test_covers, all with [numthreads(64, 1, 1)] and one group per
// 64 cases, and test_group_sum64 with [numthreads(128, 1, 1)].
#include "int64.hlsli"
#include "covers.hlsli"

StructuredBuffer<uint4> cases : register(t0);
RWStructuredBuffer<uint4> results : register(u0);

// Word w of case c, w in [0, 8).
uint input_word(uint c, uint w)
{
    return cases[2u * c + (w >> 2u)][w & 3u];
}

// 64-bit operand at word w (low word) and w + 1 (high word) of case c.
uint2 input64(uint c, uint w)
{
    return uint2(input_word(c, w), input_word(c, w + 1u));
}

// True when case c has its two input entries.
bool has_case(uint c)
{
    uint count;
    uint stride;
    cases.GetDimensions(count, stride);
    return 2u * c + 1u < count;
}

// Writes a 64-bit result to the words of case c.
void put64(uint c, uint2 value)
{
    results[2u * c] = uint4(value.x, value.y, 0u, 0u);
}

[numthreads(64, 1, 1)]
void test_add64(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        put64(c, add64(input64(c, 0u), input64(c, 2u)));
    }
}

[numthreads(64, 1, 1)]
void test_sub64(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        put64(c, sub64(input64(c, 0u), input64(c, 2u)));
    }
}

[numthreads(64, 1, 1)]
void test_neg64(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        put64(c, neg64(input64(c, 0u)));
    }
}

[numthreads(64, 1, 1)]
void test_lt_u64(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        results[2u * c] = uint4(lt_u64(input64(c, 0u), input64(c, 2u)) ? 1u : 0u, 0u, 0u, 0u);
    }
}

[numthreads(64, 1, 1)]
void test_lt_s64(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        results[2u * c] = uint4(lt_s64(input64(c, 0u), input64(c, 2u)) ? 1u : 0u, 0u, 0u, 0u);
    }
}

[numthreads(64, 1, 1)]
void test_shl64(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        put64(c, shl64(input64(c, 0u), input_word(c, 4u) & 63u));
    }
}

[numthreads(64, 1, 1)]
void test_shr64(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        put64(c, shr64(input64(c, 0u), input_word(c, 4u) & 63u));
    }
}

[numthreads(64, 1, 1)]
void test_mul_u32_u64(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        put64(c, mul_u32_u64(input_word(c, 0u), input_word(c, 2u)));
    }
}

[numthreads(64, 1, 1)]
void test_mul_s32_s64(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        put64(c, mul_s32_s64(asint(input_word(c, 0u)), asint(input_word(c, 2u))));
    }
}

[numthreads(64, 1, 1)]
void test_mul_u64_u128(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        results[2u * c] = mul_u64_u128(input64(c, 0u), input64(c, 2u));
    }
}

// The quotient and the remainder of the 64-bit word pair at 0 by the 32-bit word at 4.
[numthreads(64, 1, 1)]
void test_div_u64_u32(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        uint remainder;
        const uint2 quotient = div_u64_u32(input64(c, 0u), input_word(c, 4u), remainder);
        results[2u * c] = uint4(quotient.x, quotient.y, remainder, 0u);
    }
}

// The coverage test on the seven signed words of the case.
[numthreads(64, 1, 1)]
void test_covers(uint3 id : SV_DispatchThreadID)
{
    const uint c = id.x;
    if (has_case(c))
    {
        const bool inside = covers_test(
            asint(input_word(c, 0u)), asint(input_word(c, 1u)),
            asint(input_word(c, 2u)), asint(input_word(c, 3u)),
            asint(input_word(c, 4u)), asint(input_word(c, 5u)),
            asint(input_word(c, 6u)));
        results[2u * c] = uint4(inside ? 1u : 0u, 0u, 0u, 0u);
    }
}

// Sum of the signed 64-bit words of the case at lane of the group (missing cases count as zero).
[numthreads(128, 1, 1)]
void test_group_sum64(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const uint c = group.x * kGroupLanes + lane;
    const uint2 value = has_case(c) ? input64(c, 0u) : uint2(0u, 0u);
    const uint2 sum = group_sum64(lane, value);
    if (lane == 0u)
    {
        results[2u * group.x] = uint4(sum.x, sum.y, 0u, 0u);
    }
}
