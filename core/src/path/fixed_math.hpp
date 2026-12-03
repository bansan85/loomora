// Path computation, fixed-point maths (spec 006): the integer functions of the layer counts, so that every platform
// computes the same bits. No double, no libm and no 128-bit type. A Q32 value is an unsigned 64-bit integer x that
// stands for x / 2^32 (1.0 is 2^32, the unit is 2^-32). The definitions are in fixed_math.cpp.
//
// Error bounds (reasoned from the rounding of each step, not measured), in Q32 units (2^-32):
// - mul_q32: the exact product rounded to the nearest unit: at most 0.5 unit.
// - ln_q32: kLnSeriesTerms = 10 odd powers of the atanh series (z^1 to z^19), the truncation below 0.05 unit. Ln 2 is
//   the Q32 constant 2977044472 (2^32 ln 2 = 2977044471.82, error 0.18 unit), multiplied by e <= 32. Twenty rounded
//   steps (the z quotient, z^2, nine products and nine quotients), about 10 units in the series. Worst case about 27
//   units; the bound is 32 units = 2^-27.
// - exp_neg_q32: kExpTaylorTerms = 12 Horner steps (terms r^0 to r^12 of exp(-r)), the truncation below 0.01 unit.
//   Each step rounds once or twice; the rounding errors add up to at most e^r < 2 units. The floor of the shift adds
//   below 1 unit, and the constant of ln 2 below 0.1 unit. The bound is 4 units = 2^-30.
//
// The tests (core/tests/path/test_fixed_math.cpp) check the values against the decimal constants, with a tolerance
// of 2^-20.
#ifndef LOOMORA_PATH_FIXED_MATH_HPP
#define LOOMORA_PATH_FIXED_MATH_HPP

#include <cstdint>

namespace loomora {
namespace path {

// Product of two Q32 values, rounded to the nearest Q32 value (halves up): round(a b / 2^32). The inputs must be below
// 2.0 (a, b < 2^33): the product is then computed from 32-bit halves, so that no 128-bit type is needed. Exact for
// 1/2 times 1/2 (1/4) and for 1.0 times any value.
std::uint64_t mul_q32(std::uint64_t a, std::uint64_t b);

// Natural logarithm of x in Q32: the signed Q32 value of ln(x / 2^32), for x in (0, 2^32] (x at most 1.0, so the result
// is zero or negative). The method: normalise x = m 2^-e with m in [1, 2), so that ln x = ln m - e ln 2, and
// ln m = 2 atanh z with z = (m - 1) / (m + 1) in [0, 1/3]. The series atanh z = z + z^3/3 + z^5/5 + ... is summed over
// kLnSeriesTerms = 10 odd powers, z^1 to z^19. A zero x is taken as the smallest positive value, 2^-32: the result is
// then -32 ln 2, about -22.18 in Q32.
std::int64_t ln_q32(std::uint64_t x_q32);

// exp(-y) in Q32 for y in [0, 32) given in Q32, the result in [0, 2^32]. The method: y = n ln 2 + r with
// n = floor(y / ln 2) and r in [0, ln 2) (both integers, r exact), so that exp(-y) = exp(-r) 2^-n. exp(-r) is the
// Taylor series up to r^12 / 12! (kExpTaylorTerms = 12 Horner steps), and the shift by n is a floor: a result below
// one unit is 0. For n >= 64 the value is below 2^-64, so the result is 0 (the shift would be undefined).
std::uint64_t exp_neg_q32(std::uint64_t y_q32);

} // namespace path
} // namespace loomora

#endif
