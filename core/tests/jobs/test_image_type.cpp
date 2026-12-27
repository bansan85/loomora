// The image type change (spec 014, FR-016, research R18, contracts/c-api.md section 7.2):
// loomora_jobs_set_image_type, through the public C API only. A placement the new type forbids
// becomes Edge on each anchored set of the image (ADR 0048, point 10), the fill objects of the set
// are kept, and the warning jobs.fill_reset is reported for each set. Tagged [string].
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

// The message (report text field 3) of the issue `index` of `report`.
std::string message_of(const loomora_report *report, std::size_t index) {
    const int64_t n = loomora_report_text(report, index, 3, nullptr, 0);
    REQUIRE(n > 0);
    std::string out(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_report_text(report, index, 3, reinterpret_cast<std::uint8_t *>(&out[0]),
                                out.size()) == n);
    return out;
}

// The record of an image of compute.json: its type only. Its anchored sets are the members of the
// object anchored (anchored_set).
std::string image_record(const char *type) {
    return std::string("{\"adjustments\":{\"type\":\"") + type + "\"}}";
}

// An anchored set `set` of the image `image` in compute.json, with the placement `placement` and
// its object `object` (a complete object of the placement, with its leading comma).
std::string anchored_set(const std::string &set, const std::string &image,
                         const std::string &placement, const std::string &object) {
    return "\"" + set + "\":{\"image\":" + image + ",\"placement\":\"" + placement +
           "\",\"max_nails\":200,\"seed\":\"0123456789abcdef\",\"min_distance_mm\":5,\"nail_"
           "diameter_mm\":2" +
           object + "}";
}

// The compute.json text of the photograph or solid shape image 1 with the anchored sets `sets`.
std::string compute_with(const char *type, const std::string &sets) {
    return "{\"version\":1,\"images\":{\"1\":" + image_record(type) + "},\"anchored\":{" + sets +
           "},\"next_anchored_id\":10}";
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
        compute_with("photograph", anchored_set("1", "1", "edge", kEdgeObject));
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
    // Density is a fill of the photograph only, so a solid shape sets the placement to edge with a
    // warning. The density object stays in the set with its values.
    const char kDensityObject[] = ",\"density\":{\"method\":\"blue_noise\",\"percent\":40}";
    const std::string compute =
        compute_with("photograph", anchored_set("1", "1", "density", kDensityObject));
    int64_t issues = 0;
    int32_t severity = 0;
    const std::string out = set_type(compute, 1, "solid_shapes", &issues, &severity);
    CHECK(out.find("\"type\":\"solid_shapes\"") != std::string::npos);
    CHECK(out.find("\"placement\":\"edge\"") != std::string::npos);
    CHECK(out.find(kEdgeObject) != std::string::npos);
    CHECK(out.find(kDensityObject) != std::string::npos);
    CHECK(issues == 1);
    CHECK(severity == 1); // a warning, not a refusal
}

TEST_CASE("image type: a placement the new type forbids becomes edge with the Edge defaults",
          "[string]") {
    // A motif is a fill of solid shapes: on a photograph the placement becomes edge, and the motif
    // object and the other rules of the set are kept.
    const std::string compute =
        compute_with("solid_shapes", anchored_set("1", "1", "motif", kMotifObject));
    int64_t issues = 0;
    int32_t severity = 0;
    const std::string out = set_type(compute, 1, "photograph", &issues, &severity);
    CHECK(out.find("\"type\":\"photograph\"") != std::string::npos);
    CHECK(out.find("\"placement\":\"edge\"") != std::string::npos);
    CHECK(out.find(kEdgeObject) != std::string::npos);
    CHECK(out.find(kMotifObject) != std::string::npos);
    CHECK(out.find("\"max_nails\":200") != std::string::npos);
    CHECK(out.find("\"seed\":\"0123456789abcdef\"") != std::string::npos);
    CHECK(out.find("\"min_distance_mm\":5") != std::string::npos);
    CHECK(out.find("\"nail_diameter_mm\":2") != std::string::npos);
    CHECK(issues == 1);
    CHECK(severity == 1); // a warning, not a refusal
}

TEST_CASE("image type: a placement the new type forbids is reset on each set of the image",
          "[string]") {
    // Sets 1 and 2 belong to image 1, which becomes a photograph: both motifs are reset, with one
    // warning each that names its set. Set 3 belongs to image 2 and keeps its motif.
    const std::string compute = "{\"version\":1,\"images\":{\"1\":" + image_record("solid_shapes") +
                                ",\"2\":" + image_record("solid_shapes") + "},\"anchored\":{" +
                                anchored_set("1", "1", "motif", kMotifObject) + "," +
                                anchored_set("2", "1", "motif", kMotifObject) + "," +
                                anchored_set("3", "2", "motif", kMotifObject) +
                                "},\"next_anchored_id\":4}";
    loomora_report *report = nullptr;
    const int64_t n =
        loomora_jobs_set_image_type(compute.c_str(), 1, "photograph", nullptr, 0, &report);
    REQUIRE(n > 0);
    std::string out(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_jobs_set_image_type(compute.c_str(), 1, "photograph",
                                        reinterpret_cast<std::uint8_t *>(&out[0]), out.size(),
                                        nullptr) == n);
    REQUIRE(report != nullptr);
    REQUIRE(loomora_report_count(report) == 2);
    CHECK(out.find("\"1\":{\"image\":1,\"placement\":\"edge\"") != std::string::npos);
    CHECK(out.find("\"2\":{\"image\":1,\"placement\":\"edge\"") != std::string::npos);
    CHECK(out.find("\"3\":{\"image\":2,\"placement\":\"motif\"") != std::string::npos);
    int32_t severity = 0;
    int32_t kind = 0;
    uint32_t id = 0;
    REQUIRE(loomora_report_issue(report, 0, &severity, &kind, &id) == 0);
    CHECK(severity == 1);
    CHECK(kind == LOOMORA_KIND_ANCHORED);
    CHECK(id == 1);
    CHECK(message_of(report, 0).find("anchored.1.placement") != std::string::npos);
    REQUIRE(loomora_report_issue(report, 1, &severity, &kind, &id) == 0);
    CHECK(severity == 1);
    CHECK(kind == LOOMORA_KIND_ANCHORED);
    CHECK(id == 2);
    CHECK(message_of(report, 1).find("anchored.2.placement") != std::string::npos);
    loomora_report_free(report);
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
