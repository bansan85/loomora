// The image type change (spec 014, FR-016, research R18, contracts/c-api.md section 7.2):
// loomora_jobs_set_image_type, through the public C API only. A placement the new type forbids
// becomes Edge with the Edge defaults, and the warning jobs.fill_reset is reported. Tagged
// [string].
#include <catch2/catch.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"

namespace {

// The new compute.json text of `compute` with the image `image` set to `type`, and the report count
// in `warnings`.
std::string set_type(const std::string &compute, uint32_t image, const char *type, int64_t *issues,
                     int32_t *severity) {
    loomora_report *report = nullptr;
    const int64_t n =
        loomora_jobs_set_image_type(compute.c_str(), image, type, nullptr, 0, &report);
    REQUIRE(n > 0);
    std::string out(static_cast<std::size_t>(n), '\0');
    loomora_report *again = nullptr;
    REQUIRE(loomora_jobs_set_image_type(compute.c_str(), image, type,
                                        reinterpret_cast<std::uint8_t *>(&out[0]), out.size(),
                                        &again) == n);
    *issues = report == nullptr ? 0 : loomora_report_count(report);
    *severity = 0;
    if (report != nullptr && *issues > 0) {
        int32_t kind = 0;
        std::uint32_t id = 0;
        REQUIRE(loomora_report_issue(report, 0, severity, &kind, &id) == 0);
    }
    if (report != nullptr)
        loomora_report_free(report);
    if (again != nullptr)
        loomora_report_free(again);
    return out;
}

// An image record of compute.json with the anchored rules `placement_object` (a complete object of
// the placement).
std::string anchored_image(const char *type, const std::string &placement,
                           const std::string &object) {
    return std::string("{\"adjustments\":{\"type\":\"") + type +
           "\"},\"anchored\":{\"placement\":\"" + placement +
           "\",\"max_nails\":200,\"seed\":\"0123456789abcdef\",\"min_distance_mm\":5,\"nail_"
           "diameter_mm\":2" +
           object + "}}";
}

const char kEdgeObject[] =
    ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}";
const char kMotifObject[] =
    ",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5}}";

} // namespace

TEST_CASE("image type: a placement the new type still allows is kept, with no warning",
          "[string]") {
    // An edge placement is allowed on a photograph and on a solid shape.
    const std::string compute =
        "{\"version\":1,\"images\":{\"1\":" + anchored_image("photograph", "edge", kEdgeObject) +
        "}}";
    int64_t issues = 0;
    int32_t severity = 0;
    const std::string out = set_type(compute, 1, "solid_shapes", &issues, &severity);
    CHECK(out.find("\"type\":\"solid_shapes\"") != std::string::npos);
    CHECK(out.find("\"placement\":\"edge\"") != std::string::npos);
    CHECK(out.find(kEdgeObject) != std::string::npos);
    CHECK(issues == 0);
}

TEST_CASE("image type: a density placement becomes edge when the image becomes solid shapes",
          "[string]") {
    // Density is a fill of the photograph only, so a solid shape resets it to edge with a warning.
    const std::string compute =
        "{\"version\":1,\"images\":{\"1\":" +
        anchored_image("photograph", "density",
                       ",\"density\":{\"method\":\"blue_noise\",\"percent\":40}") +
        "}}";
    int64_t issues = 0;
    int32_t severity = 0;
    const std::string out = set_type(compute, 1, "solid_shapes", &issues, &severity);
    CHECK(out.find("\"type\":\"solid_shapes\"") != std::string::npos);
    CHECK(out.find("\"placement\":\"edge\"") != std::string::npos);
    CHECK(out.find(kEdgeObject) != std::string::npos);
    CHECK(out.find("\"density\"") == std::string::npos);
    CHECK(issues == 1);
    CHECK(severity == 1); // a warning, not a refusal
}

TEST_CASE("image type: a placement the new type forbids becomes edge with the Edge defaults",
          "[string]") {
    // A motif is a fill of solid shapes: on a photograph it becomes edge, and the rules of the
    // image are kept.
    const std::string compute = "{\"version\":1,\"images\":{\"1\":" +
                                anchored_image("solid_shapes", "motif", kMotifObject) + "}}";
    int64_t issues = 0;
    int32_t severity = 0;
    const std::string out = set_type(compute, 1, "photograph", &issues, &severity);
    CHECK(out.find("\"type\":\"photograph\"") != std::string::npos);
    CHECK(out.find("\"placement\":\"edge\"") != std::string::npos);
    CHECK(out.find(kEdgeObject) != std::string::npos);
    CHECK(out.find("\"motif\"") == std::string::npos);
    CHECK(out.find("\"max_nails\":200") != std::string::npos);
    CHECK(out.find("\"seed\":\"0123456789abcdef\"") != std::string::npos);
    CHECK(out.find("\"min_distance_mm\":5") != std::string::npos);
    CHECK(out.find("\"nail_diameter_mm\":2") != std::string::npos);
    CHECK(issues == 1);
    CHECK(severity == 1); // a warning, not a refusal
}

TEST_CASE("image type: an image with no anchored rules gets only its type", "[string]") {
    const std::string compute =
        "{\"version\":1,\"images\":{\"1\":{\"adjustments\":{\"type\":\"solid_shapes\"}}}}";
    int64_t issues = 0;
    int32_t severity = 0;
    const std::string out = set_type(compute, 1, "photograph", &issues, &severity);
    CHECK(out.find("\"type\":\"photograph\"") != std::string::npos);
    CHECK(out.find("\"anchored\"") == std::string::npos);
    CHECK(issues == 0);
}

TEST_CASE("image type: a missing image record is created with its type", "[string]") {
    int64_t issues = 0;
    int32_t severity = 0;
    const std::string out = set_type("{\"version\":1}", 7, "photograph", &issues, &severity);
    CHECK(out.find("\"images\":{\"7\":{\"adjustments\":{\"type\":\"photograph\"}}}") !=
          std::string::npos);
    CHECK(issues == 0);
}

TEST_CASE("image type: an unknown type and text that is not an object are refused", "[string]") {
    const std::string compute = "{\"version\":1}";
    CHECK(loomora_jobs_set_image_type(compute.c_str(), 1, "photo", nullptr, 0, nullptr) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_jobs_set_image_type(compute.c_str(), 1, "Photograph", nullptr, 0, nullptr) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_jobs_set_image_type("[]", 1, "photograph", nullptr, 0, nullptr) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_jobs_set_image_type("not json", 1, "photograph", nullptr, 0, nullptr) ==
          LOOMORA_ERR_INVALID_ITEM);
}

TEST_CASE("image type: a buffer that is too small gets the length and nothing is written",
          "[string]") {
    const std::string compute = "{\"version\":1}";
    const int64_t n =
        loomora_jobs_set_image_type(compute.c_str(), 3, "solid_shapes", nullptr, 0, nullptr);
    REQUIRE(n > 1);
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(n), 0xAA);
    CHECK(loomora_jobs_set_image_type(compute.c_str(), 3, "solid_shapes", buf.data(),
                                      static_cast<std::size_t>(n) - 1, nullptr) == n);
    CHECK(buf[0] == 0xAA);
}
