// Integer fixed-point maths of the path computation (spec 006, path/fixed_math.hpp): the Q32 product, the natural
// logarithm and the exponential of a decaying factor. They use integers only, so every expected value is a decimal
// constant with its source value in a comment. The tolerance is 2^-20 in real value, far above the error the
// functions reach (fixed_math.hpp). The round trip exp(-ln x) gives back x.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>

#include "path/fixed_math.hpp"

namespace lp = loomora::path;

namespace {

// Q32: the value x / 2^32, so 1.0 is 2^32.
const std::uint64_t kOne = static_cast<std::uint64_t>(1) << 32;

// ln 2 in Q32: 2^32 ln 2 = 2977044471.8196, rounded to 2977044472.
const std::uint64_t kLn2Q32 = 2977044472ULL;

// 2^-20, the tolerance of the real-valued comparisons.
const double kTolerance = 1.0 / 1048576.0;

// True when the raw Q32 value q32 (passed as a double, exact below 2^53) is within the tolerance of the real value
// expected.
bool within(double q32, double expected) {
    const double d = q32 / 4294967296.0 - expected;
    return d <= kTolerance && -d <= kTolerance;
}

} // namespace

TEST_CASE("fixed math: product of two Q32 values", "[path]") {
    SECTION("one half times one half is one quarter, exactly") {
        REQUIRE(lp::mul_q32(kOne / 2, kOne / 2) == kOne / 4);
    }
    SECTION("one is neutral, also for a value above one") {
        // 6000000000 is 1.3969838619 in Q32: its high half is used by the product.
        REQUIRE(lp::mul_q32(kOne, 6000000000ULL) == 6000000000ULL);
        REQUIRE(lp::mul_q32(6000000000ULL, kOne) == 6000000000ULL);
    }
    SECTION("rounds to the nearest unit, halves up") {
        // One unit times one half is half a unit: it rounds up to one unit. Just under one half it rounds down.
        REQUIRE(lp::mul_q32(1, kOne / 2) == 1);
        REQUIRE(lp::mul_q32(1, kOne / 2 - 1) == 0);
    }
}

TEST_CASE("fixed math: natural logarithm of a Q32 value", "[path]") {
    SECTION("ln 1 is 0") {
        REQUIRE(lp::ln_q32(kOne) == 0);
    }
    SECTION("ln 1/2 is minus ln 2") {
        // ln 2 = 0.693147180559945309417232121458176568
        REQUIRE(within(static_cast<double>(lp::ln_q32(kOne / 2)), -0.6931471805599453));
    }
    SECTION("ln 1/255 is minus 5.541263545158426") {
        // 1/255 in Q32 is 2^32 / 255 = 16843009.0039, rounded to 16843009.
        // ln 255 = ln 3 + ln 5 + ln 17 = 5.54126354515842614624...
        REQUIRE(within(static_cast<double>(lp::ln_q32(16843009ULL)), -5.541263545158426));
    }
    SECTION("zero is taken as the smallest positive value, 2^-32: minus 32 ln 2") {
        // 32 ln 2 = 22.18070977791824989...
        REQUIRE(lp::ln_q32(0) == lp::ln_q32(1));
        REQUIRE(within(static_cast<double>(lp::ln_q32(0)), -22.180709777918250));
    }
}

TEST_CASE("fixed math: exponential of a decaying Q32 factor", "[path]") {
    SECTION("exp of 0 is 1, exactly") {
        REQUIRE(lp::exp_neg_q32(0) == kOne);
    }
    SECTION("exp of minus 1 is 0.36787944117144233") {
        // e^-1 = 0.36787944117144232159...
        REQUIRE(within(static_cast<double>(lp::exp_neg_q32(kOne)), 0.36787944117144233));
    }
    SECTION("exp of minus ln 2 is 1/2") {
        REQUIRE(within(static_cast<double>(lp::exp_neg_q32(kLn2Q32)), 0.5));
    }
    SECTION("exp of minus 1/2 is 0.6065306597126334") {
        // e^-0.5 = 0.60653065971263342360...
        REQUIRE(within(static_cast<double>(lp::exp_neg_q32(kOne / 2)), 0.6065306597126334));
    }
    SECTION("exp of minus 40 is 0") {
        // e^-40 = 4.2e-18, below one unit of 2^-32.
        REQUIRE(lp::exp_neg_q32(40 * kOne) == 0);
    }
}

TEST_CASE("fixed math: exponential undoes the logarithm", "[path]") {
    // x in Q32, rounded: 1/255 is 16843009, 0.01 is 42949673, 1/2 is 2^31, 1 is 2^32. Each x is recovered as
    // exp(-ln x), within the tolerance.
    const std::uint64_t xs[] = {16843009ULL, 42949673ULL, kOne / 2, kOne};
    const double reals[] = {1.0 / 255.0, 0.01, 0.5, 1.0};
    for (std::size_t i = 0; i < 4; ++i) {
        INFO("case " << i);
        const std::uint64_t y = static_cast<std::uint64_t>(-lp::ln_q32(xs[i]));
        REQUIRE(within(static_cast<double>(lp::exp_neg_q32(y)), reals[i]));
    }
}
