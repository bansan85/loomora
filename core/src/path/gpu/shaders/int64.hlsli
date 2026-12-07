// Path computation on the GPU (spec 009, research D5): 64-bit integers on uint2, x is the low word and y the high word.
// Offers add, subtract, negate, comparisons, shifts, products of two 32-bit values into 64 bits (unsigned and signed),
// the unsigned product of two 64-bit values into 128 bits, division of a 64-bit value by a 32-bit one, and the sum of
// one signed 64-bit value per lane over a group of kGroupLanes lanes. Hides the carries, the 16-bit limbs and the
// group barriers. Arithmetic wraps modulo 2^64 unless a comment says otherwise.
#ifndef LOOMORA_GPU_INT64_HLSLI
#define LOOMORA_GPU_INT64_HLSLI

// Lanes of a group that calls group_sum64.
static const uint kGroupLanes = 128u;

// Scratch memory of group_sum64.
groupshared uint2 gs_sum64[kGroupLanes];

// Sum modulo 2^64.
uint2 add64(uint2 a, uint2 b)
{
    const uint low = a.x + b.x;
    const uint carry = low < a.x ? 1u : 0u;
    return uint2(low, a.y + b.y + carry);
}

// Difference modulo 2^64.
uint2 sub64(uint2 a, uint2 b)
{
    const uint borrow = a.x < b.x ? 1u : 0u;
    return uint2(a.x - b.x, a.y - b.y - borrow);
}

// Negation modulo 2^64.
uint2 neg64(uint2 a)
{
    return sub64(uint2(0u, 0u), a);
}

// Unsigned a < b.
bool lt_u64(uint2 a, uint2 b)
{
    return a.y < b.y || (a.y == b.y && a.x < b.x);
}

// Unsigned a <= b.
bool le_u64(uint2 a, uint2 b)
{
    return !lt_u64(b, a);
}

// Signed a < b.
bool lt_s64(uint2 a, uint2 b)
{
    const int high_a = asint(a.y);
    const int high_b = asint(b.y);
    return high_a < high_b || (high_a == high_b && a.x < b.x);
}

// Signed a <= b.
bool le_s64(uint2 a, uint2 b)
{
    return !lt_s64(b, a);
}

// True when the signed value is below zero.
bool is_negative_s64(uint2 a)
{
    return asint(a.y) < 0;
}

// Signed 64-bit value of a 32-bit integer.
uint2 s32_to_s64(int v)
{
    return uint2((uint)v, v < 0 ? 0xFFFFFFFFu : 0u);
}

// Left shift, 0 <= n < 64. The shifts use m = n mod 32, so no shift count reaches 32.
uint2 shl64(uint2 a, uint n)
{
    const uint m = n & 31u;
    const uint carry = m == 0u ? 0u : a.x >> (32u - m);
    return n < 32u ? uint2(a.x << m, (a.y << m) | carry) : uint2(0u, a.x << m);
}

// Logical right shift, 0 <= n < 64.
uint2 shr64(uint2 a, uint n)
{
    const uint m = n & 31u;
    const uint carry = m == 0u ? 0u : a.y << (32u - m);
    return n < 32u ? uint2((a.x >> m) | carry, a.y >> m) : uint2(a.y >> m, 0u);
}

// Unsigned a <= b for 128-bit values, words least significant first. Each more significant word that differs decides.
bool le_u128(uint4 a, uint4 b)
{
    bool result = a.x <= b.x;
    result = a.y != b.y ? a.y < b.y : result;
    result = a.z != b.z ? a.z < b.z : result;
    result = a.w != b.w ? a.w < b.w : result;
    return result;
}

// Unsigned product of two 32-bit values, exact in 64 bits. The partial products use 16-bit limbs, so every
// intermediate sum stays below 2^32.
uint2 mul_u32_u64(uint a, uint b)
{
    const uint a0 = a & 0xFFFFu;
    const uint a1 = a >> 16u;
    const uint b0 = b & 0xFFFFu;
    const uint b1 = b >> 16u;
    const uint p00 = a0 * b0;
    const uint p01 = a0 * b1;
    const uint p10 = a1 * b0;
    const uint p11 = a1 * b1;
    const uint mid = (p00 >> 16u) + (p01 & 0xFFFFu) + (p10 & 0xFFFFu);
    return uint2((mid << 16u) | (p00 & 0xFFFFu), p11 + (p01 >> 16u) + (p10 >> 16u) + (mid >> 16u));
}

// Signed product of two 32-bit values, exact in 64 bits.
uint2 mul_s32_s64(int a, int b)
{
    const uint magnitude_a = a < 0 ? 0u - (uint)a : (uint)a;
    const uint magnitude_b = b < 0 ? 0u - (uint)b : (uint)b;
    const uint2 product = mul_u32_u64(magnitude_a, magnitude_b);
    return (a < 0) != (b < 0) ? neg64(product) : product;
}

// Unsigned product of two 64-bit values, exact in 128 bits, words least significant first.
uint4 mul_u64_u128(uint2 a, uint2 b)
{
    const uint2 p00 = mul_u32_u64(a.x, b.x);
    const uint2 p01 = mul_u32_u64(a.x, b.y);
    const uint2 p10 = mul_u32_u64(a.y, b.x);
    const uint2 p11 = mul_u32_u64(a.y, b.y);
    const uint2 word1 = add64(add64(uint2(p00.y, 0u), uint2(p01.x, 0u)), uint2(p10.x, 0u));
    const uint2 word2 = add64(add64(uint2(p01.y, 0u), uint2(p10.y, 0u)),
                              add64(uint2(p11.x, 0u), uint2(word1.y, 0u)));
    return uint4(p00.x, word1.x, word2.x, p11.y + word2.y);
}

// Unsigned n / d for d > 0. Returns the quotient and writes the remainder to rem. Restoring division over the 64 bits
// of n. The caller guarantees d > 0.
uint2 div_u64_u32(uint2 n, uint d, out uint rem)
{
    uint2 quotient = uint2(0u, 0u);
    uint2 remainder = uint2(0u, 0u);
    const uint2 divisor = uint2(d, 0u);
    [loop]
    for (int i = 63; i >= 0; --i)
    {
        const uint bit = i >= 32 ? (n.y >> (uint)(i - 32)) & 1u : (n.x >> (uint)i) & 1u;
        remainder = shl64(remainder, 1u);
        remainder.x |= bit;
        if (!lt_u64(remainder, divisor))
        {
            remainder = sub64(remainder, divisor);
            if (i >= 32)
            {
                quotient.y |= 1u << (uint)(i - 32);
            }
            else
            {
                quotient.x |= 1u << (uint)i;
            }
        }
    }
    rem = remainder.x;
    return quotient;
}

// Unsigned 64-bit value as float, with the rounding of the float conversion of each word.
float u64_to_float(uint2 a)
{
    return (float)a.y * 4294967296.0f + (float)a.x;
}

// Signed 64-bit value as float.
float s64_to_float(uint2 a)
{
    return (float)asint(a.y) * 4294967296.0f + (float)a.x;
}

// Sum of one value per lane over the kGroupLanes lanes of the group, modulo 2^64, so a signed sum reads as signed.
// Every lane of the group calls it with lane in [0, kGroupLanes), and every lane gets the sum.
uint2 group_sum64(uint lane, uint2 value)
{
    GroupMemoryBarrierWithGroupSync();
    gs_sum64[lane] = value;
    GroupMemoryBarrierWithGroupSync();
    [loop]
    for (uint stride = kGroupLanes / 2u; stride > 0u; stride >>= 1u)
    {
        if (lane < stride)
        {
            gs_sum64[lane] = add64(gs_sum64[lane], gs_sum64[lane + stride]);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    return gs_sum64[0];
}

#endif
