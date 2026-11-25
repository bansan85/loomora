// Random numbers of the placement (spec 005, research R4, rule 3): SplitMix64 turns a 64-bit seed into
// the four words of the state of xoshiro256** (Blackman and Vigna), and a uniform double is built from
// the top 53 bits of an output, (x >> 11) * 2^-53, which is exact. The generator is our own: the
// distributions of <random> are implementation-defined and would change the nails between toolchains.
// Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_PRNG_HPP
#define LOOMORA_PLACEMENT_PRNG_HPP

#include <array>
#include <cstdint>

namespace loomora {
namespace placement {

// SplitMix64: advances the state by the golden-ratio gamma and returns the mixed output.
std::uint64_t splitmix64_next(std::uint64_t &state);

class Prng {
public:
    // The four words of the state are the first four SplitMix64 outputs of the seed.
    explicit Prng(std::uint64_t seed);

    // Next 64-bit output of xoshiro256**.
    std::uint64_t next_u64();

    // Next output shifted right by 11: an integer in [0, 2^53).
    std::uint64_t next_u53();

    // Next output as a double in [0, 1): next_u53() times 2^-53, exact.
    double next_uniform();

    // The four words of the state.
    const std::array<std::uint64_t, 4> &state() const { return s_; }

private:
    std::array<std::uint64_t, 4> s_;
};

} // namespace placement
} // namespace loomora

#endif
