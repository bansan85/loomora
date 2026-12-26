// The fill check of the nails wizard (spec 011, tasks.md section G, ADR 0044, Q10), through the
// public C API: loomora_fill_check. The expected values come from the fill table of
// contracts/nails-format.md section 2, not from the implementation.
//
// The image types are "photograph", "solid_shapes" and "none". The fills are "outline", "interior",
// "edge", "density", "motif" and "mesh" (the mesh following the contours). The function returns 1
// when the fill is allowed, 0 when it is refused (the reason is written to the buffer), and -1 for
// a NULL argument or an unknown name.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstring>
#include <string>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"

namespace {

const char *const kImages[] = {"photograph", "solid_shapes", "none"};
const char *const kFills[] = {"outline", "interior", "edge", "density", "motif", "mesh"};

// Rows are the images of kImages, columns the fills of kFills. 1 when the fill is allowed, 0 when refused.
const int kExpected[3][6] = {
    {1, 1, 1, 1, 0, 0}, // photograph
    {1, 1, 1, 0, 1, 1}, // solid_shapes
    {1, 1, 0, 0, 0, 0}, // none
};

const char kSolidShapesReason[] = "needs solid shapes";
const char kPhotographReason[] = "needs a photograph";
const char kNoImageReason[] = "a fill needs an image";

} // namespace

TEST_CASE("c_api_fill: outline is allowed on every image", "[placement][c_api_fill]") {
    char reason[64] = {0};
    for (std::size_t p = 0; p < sizeof kImages / sizeof kImages[0]; ++p) {
        INFO("image " << kImages[p]);
        CHECK(loomora_fill_check(kImages[p], "outline", reason, sizeof reason) == 1);
    }
}

TEST_CASE("c_api_fill: the allowed fills of every image match the fill table", "[placement][c_api_fill]") {
    char reason[64] = {0};
    for (std::size_t p = 0; p < sizeof kImages / sizeof kImages[0]; ++p) {
        for (std::size_t f = 0; f < sizeof kFills / sizeof kFills[0]; ++f) {
            INFO("image " << kImages[p] << ", fill " << kFills[f]);
            CHECK(loomora_fill_check(kImages[p], kFills[f], reason, sizeof reason) == kExpected[p][f]);
        }
    }
}

TEST_CASE("c_api_fill: mesh is refused on a photograph with its reason", "[placement][c_api_fill]") {
    char reason[64] = {0};
    REQUIRE(loomora_fill_check("photograph", "mesh", reason, sizeof reason) == 0);
    CHECK(std::string(reason) == kSolidShapesReason);
}

TEST_CASE("c_api_fill: mesh is allowed on solid shapes", "[placement][c_api_fill]") {
    char reason[64] = {0};
    CHECK(loomora_fill_check("solid_shapes", "mesh", reason, sizeof reason) == 1);
}

TEST_CASE("c_api_fill: density is refused on solid shapes with its reason",
          "[placement][c_api_fill]") {
    char reason[64] = {0};
    REQUIRE(loomora_fill_check("solid_shapes", "density", reason, sizeof reason) == 0);
    CHECK(std::string(reason) == kPhotographReason);
}

TEST_CASE("c_api_fill: a dependent fill without an image gives 'a fill needs an image'",
          "[placement][c_api_fill]") {
    char reason[64] = {0};
    REQUIRE(loomora_fill_check("none", "edge", reason, sizeof reason) == 0);
    CHECK(std::string(reason) == kNoImageReason);
}

TEST_CASE("c_api_fill: a NULL argument gives -1", "[placement][c_api_fill]") {
    char reason[64] = {0};
    CHECK(loomora_fill_check(nullptr, "outline", reason, sizeof reason) == -1);
    CHECK(loomora_fill_check("photograph", nullptr, reason, sizeof reason) == -1);
    CHECK(loomora_fill_check("photograph", "mesh", nullptr, sizeof reason) == -1);
}

TEST_CASE("c_api_fill: an unknown or differently cased name gives -1", "[placement][c_api_fill]") {
    char reason[64] = {0};
    CHECK(loomora_fill_check("bitmap", "outline", reason, sizeof reason) == -1);
    CHECK(loomora_fill_check("photograph", "hatch", reason, sizeof reason) == -1);
    CHECK(loomora_fill_check("photograph", "Mesh", reason, sizeof reason) == -1);
    CHECK(loomora_fill_check("", "outline", reason, sizeof reason) == -1);
}

TEST_CASE("c_api_fill: grid, the former name of the interior fill, is an unknown fill",
          "[placement][c_api_fill]") {
    for (std::size_t p = 0; p < sizeof kImages / sizeof kImages[0]; ++p) {
        INFO("image " << kImages[p]);
        char reason[64];
        std::memset(reason, 'x', sizeof reason);
        CHECK(loomora_fill_check(kImages[p], "grid", reason, sizeof reason) == -1);
        CHECK(reason[0] == 'x');
    }
}

TEST_CASE("c_api_fill: a reason longer than reason_size is truncated and NUL-terminated",
          "[placement][c_api_fill]") {
    char buffer[16];
    std::memset(buffer, 'x', sizeof buffer);
    REQUIRE(loomora_fill_check("photograph", "mesh", buffer, 9) == 0);
    CHECK(std::string(buffer) == "needs so");
    CHECK(buffer[8] == '\0');
    CHECK(buffer[9] == 'x');
}

TEST_CASE("c_api_fill: a reason_size of 1 leaves an empty reason", "[placement][c_api_fill]") {
    char buffer[4];
    std::memset(buffer, 'x', sizeof buffer);
    REQUIRE(loomora_fill_check("photograph", "mesh", buffer, 1) == 0);
    CHECK(buffer[0] == '\0');
    CHECK(buffer[1] == 'x');
}

TEST_CASE("c_api_fill: a reason that fits reason_size exactly is not truncated", "[placement][c_api_fill]") {
    const std::string expected(kSolidShapesReason);
    char buffer[64];
    std::memset(buffer, 'x', sizeof buffer);
    REQUIRE(loomora_fill_check("photograph", "mesh", buffer, expected.size() + 1) == 0);
    CHECK(std::string(buffer) == expected);
}

TEST_CASE("c_api_fill: a reason_size of 0 writes nothing", "[placement][c_api_fill]") {
    char buffer[4];
    std::memset(buffer, 'x', sizeof buffer);
    CHECK(loomora_fill_check("photograph", "mesh", buffer, 0) == 0);
    CHECK(buffer[0] == 'x');
}
