// Which adapters the GPU engine counts as software (spec 009, research D9): the Microsoft Basic
// Render Driver (WARP) is never chosen as a hardware adapter. The identifiers are those of the DXGI
// documentation: vendor 0x1414, device 0x8c.
#include <catch2/catch.hpp>

#include "path/gpu/gpu_runtime.hpp"

namespace gpu = loomora::path::gpu;

TEST_CASE("an adapter that DXGI flags as software is software", "[path][gpu]") {
    REQUIRE(gpu::is_software_adapter(true, 0x10de, 0x2786));
}

TEST_CASE("the Basic Render Driver without the flag is software", "[path][gpu]") {
    // The primary adapter of a machine with no display driver, such as a hosted runner.
    REQUIRE(gpu::is_software_adapter(false, 0x1414, 0x8c));
}

TEST_CASE("another adapter without the flag is hardware", "[path][gpu]") {
    REQUIRE_FALSE(gpu::is_software_adapter(false, 0x10de, 0x2786));
    // The virtual GPU of a virtual machine keeps the vendor of Microsoft.
    REQUIRE_FALSE(gpu::is_software_adapter(false, 0x1414, 0x8e));
    REQUIRE_FALSE(gpu::is_software_adapter(false, 0x10de, 0x8c));
}
