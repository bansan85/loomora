// Path computation, fixed-point maths (spec 006): see fixed_math.hpp.
#include "path/fixed_math.hpp"

#include <cstdint>

namespace loomora {
namespace path {

namespace {

// Q32: 1.0 is 2^32.
const std::uint64_t kOneQ32 = static_cast<std::uint64_t>(1) << 32;

// Ln 2 in Q32: 2^32 ln 2 = 2977044471.8196, rounded (ln 2 = 0.693147180559945309417232121458).
const std::uint64_t kLn2Q32 = 2977044472u;

// Odd powers of the atanh series of ln m: z^1, z^3, ..., z^19 (fixed_math.hpp).
const std::uint64_t kLnSeriesTerms = 10;

// Horner steps of the Taylor series of exp(-r): the terms r^0 to r^12 (fixed_math.hpp).
const std::uint64_t kExpTaylorTerms = 12;

// a / d rounded to the nearest integer, halves up, for d > 0. a + d / 2 cannot overflow for the values used here.
std::uint64_t div_round(std::uint64_t a, std::uint64_t d) {
    return (a + d / 2) / d;
}

} // namespace

std::uint64_t mul_q32(std::uint64_t a, std::uint64_t b) {
    // a = ah 2^32 + al and b = bh 2^32 + bl. For a, b below 2^33, ah and bh are 0 or 1.
    const std::uint64_t ah = a >> 32;
    const std::uint64_t al = a & (kOneQ32 - 1);
    const std::uint64_t bh = b >> 32;
    const std::uint64_t bl = b & (kOneQ32 - 1);
    // a b = ah bh 2^64 + (ah bl + al bh) 2^32 + al bl. Adding half a unit (2^31) and keeping the bits from 2^32 up
    // gives the rounded product: the first two terms are multiples of 2^32, so only al bl carries into them.
    const std::uint64_t cross = ah * bl + al * bh; // below 2^33
    const std::uint64_t low = al * bl + kOneQ32 / 2; // (2^32 - 1)^2 + 2^31 is below 2^64
    return ((ah * bh) << 32) + cross + (low >> 32);
}

std::int64_t ln_q32(std::uint64_t x_q32) {
    // A zero is taken as the smallest positive value, 2^-32.
    if (x_q32 == 0)
        x_q32 = 1;
    // Normalise: m = x 2^e in [1, 2), so that m in Q32 (x_q32 << e) lies in [2^32, 2^33). e is at most 32.
    std::uint64_t m = x_q32;
    std::uint64_t e = 0;
    while (m < kOneQ32) {
        m <<= 1;
        ++e;
    }
    // z = (m - 1) / (m + 1) in Q32, rounded to the nearest unit. The numerator is below 2^32, so shifting it by 32 bits
    // stays below 2^64. The remainder is doubled for the comparison with half a divisor (below 2^35).
    const std::uint64_t num = m - kOneQ32;
    const std::uint64_t den = m + kOneQ32;
    const std::uint64_t shifted = num << 32;
    std::uint64_t z = shifted / den;
    if ((shifted % den) * 2 >= den)
        ++z;
    // ln m = 2 atanh z = 2 (z + z^3 / 3 + z^5 / 5 + ...), kLnSeriesTerms odd powers, each product and quotient rounded.
    const std::uint64_t z2 = mul_q32(z, z);
    std::uint64_t power = z;
    std::uint64_t series = z;
    for (std::uint64_t k = 1; k < kLnSeriesTerms; ++k) {
        power = mul_q32(power, z2);
        series += div_round(power, 2 * k + 1);
    }
    const std::int64_t ln_m = static_cast<std::int64_t>(2 * series);
    return ln_m - static_cast<std::int64_t>(e * kLn2Q32);
}

std::uint64_t exp_neg_q32(std::uint64_t y_q32) {
    // y = n ln 2 + r, with n = floor(y / ln 2) and r in [0, ln 2). Both are integers: r = y - n ln 2 is exact.
    const std::uint64_t n = y_q32 / kLn2Q32;
    // For n >= 64, exp(-y) < 2^-64: the result is 0 in Q32, and the shift below would be undefined.
    if (n >= 64)
        return 0;
    const std::uint64_t r = y_q32 - n * kLn2Q32;
    // exp(-r) = 1 - r (1 - r/2 (1 - r/3 (... (1 - r/12)))), by Horner's rule from the innermost step. Each partial
    // value stays in [0, 1], so the unsigned arithmetic never wraps.
    std::uint64_t q = kOneQ32;
    for (std::uint64_t k = kExpTaylorTerms; k >= 1; --k)
        q = kOneQ32 - div_round(mul_q32(r, q), k);
    // exp(-y) = exp(-r) 2^-n, the floor in Q32.
    return q >> n;
}

} // namespace path
} // namespace loomora
