#include "placement/prng.hpp"

#include <cstddef>

namespace loomora {
namespace placement {

namespace {

// SplitMix64 increment: 2^64 divided by the golden ratio, rounded to an odd integer.
const std::uint64_t kGamma = 0x9E3779B97F4A7C15ULL;

// 2^53 is an exact power of two, so the division below is exact too.
const double kTwoToMinus53 = 1.0 / 9007199254740992.0;

std::uint64_t rotl(std::uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }

} // namespace

std::uint64_t splitmix64_next(std::uint64_t &state) {
    state += kGamma;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

Prng::Prng(std::uint64_t seed) {
    std::uint64_t sm = seed;
    for (std::size_t i = 0; i < s_.size(); ++i)
        s_[i] = splitmix64_next(sm);
}

std::uint64_t Prng::next_u64() {
    const std::uint64_t result = rotl(s_[1] * 5, 7) * 9;
    const std::uint64_t t = s_[1] << 17;
    s_[2] ^= s_[0];
    s_[3] ^= s_[1];
    s_[1] ^= s_[2];
    s_[0] ^= s_[3];
    s_[2] ^= t;
    s_[3] = rotl(s_[3], 45);
    return result;
}

std::uint64_t Prng::next_u53() { return next_u64() >> 11; }

double Prng::next_uniform() { return static_cast<double>(next_u53()) * kTwoToMinus53; }

} // namespace placement
} // namespace loomora
