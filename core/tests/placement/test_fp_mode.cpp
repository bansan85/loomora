// The floating-point precision guard of the placement (spec 005, research R4; placement/fp_mode.hpp): the guard
// restores the precision field on every build, and inside the guard the field is 53-bit on a 32-bit x86 build
// without SSE2 (LOOMORA_FP_X87_53BIT), unchanged on the other builds. Tagged [fpmode].
#include <catch2/catch.hpp>

#include "placement/fp_mode.hpp"

namespace placement = loomora::placement;

TEST_CASE("the precision guard restores the precision field", "[fpmode]") {
    const unsigned int before = placement::fp_precision_bits();
    {
        placement::FpPrecisionGuard guard;
    }
    REQUIRE(placement::fp_precision_bits() == before);
}

TEST_CASE("the precision guard sets 53-bit precision only without SSE2 on 32-bit x86", "[fpmode]") {
    const unsigned int before = placement::fp_precision_bits();
    placement::FpPrecisionGuard guard;
    if (LOOMORA_FP_X87_53BIT)
        REQUIRE(placement::fp_precision_bits() == 0x0200u);
    else
        REQUIRE(placement::fp_precision_bits() == before);
}
