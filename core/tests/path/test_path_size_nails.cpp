// The size estimate of a path job with the `nails` member of the request (spec 011, Q33, task T021). The estimate is
// loomora_path_canvas_bytes. It counts the nails of the job: the member when the request gives one, else the nails of
// the layout. The expected values are the estimates of a project whose layout holds the same nails, so they do not
// depend on the memory formula.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../format/fs_test_util.hpp"
#include "fixtures/reference_project.hpp"

namespace {

const std::uint32_t kFourNails = 4;  // the nail count of the member of the first test and of its layout
const double kNailRingMm = 240.0;    // the nails of a member lie on this circle, inside the 250 mm frame
const double kPi = std::acos(-1.0);

// One boundary nail of the layout form at (x, y) mm, diameter 2 mm (nails.json, project-format 4.3).
std::string nail_text(std::uint32_t id, double x, double y) {
    return "{\"id\":" + path_reference::uint_text(id) + ",\"x\":" + path_reference::num_text(x) +
           ",\"y\":" + path_reference::num_text(y) + ",\"diameter\":2,\"kind\":\"boundary\"}";
}

// The JSON array of `count` nails spread on the ring, with the ids from 100.
std::string ring_nails(std::uint32_t count) {
    std::string text = "[";
    for (std::uint32_t k = 0; k < count; ++k) {
        const double angle = 2.0 * kPi * static_cast<double>(k) / static_cast<double>(count);
        if (k > 0)
            text += ",";
        text += nail_text(100u + k, kNailRingMm * std::cos(angle), kNailRingMm * std::sin(angle));
    }
    return text + "]";
}

// Builds the reference project with `nails` layout nails, saves it to `path` and opens it read-only.
bool open_project(const std::string &path, std::uint32_t nails, path_reference::Ids *ids,
                  loomora_project **project) {
    *project = nullptr;
    loomora_editor *editor = nullptr;
    if (path_reference::build_reference_project(&editor, nails, ids) != 0)
        return false;
    const int32_t saved = path_reference::save_project(editor, path.c_str());
    loomora_editor_close(editor);
    if (saved != 0)
        return false;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, project, &report);
    loomora_report_free(report);
    return rc == 0 && *project != nullptr;
}

// A photographic CPU request on the reference project. `extra` is appended after the members of the request, and
// starts with a comma (the nails member).
std::string request_text(const path_reference::Ids &ids, const std::string &extra) {
    return "{\"frame\":" + path_reference::uint_text(ids.frame) +
           ",\"layout\":" + path_reference::uint_text(ids.layout) +
           ",\"image\":" + path_reference::uint_text(ids.image) + ",\"spools\":[" +
           path_reference::uint_text(ids.spool) +
           "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":10"
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,"
           "\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"cpu\",\"strategy\":\"sequential\"" +
           extra + "}";
}

// The estimate of `request` at each level (0 to 2) of the project, in level order. Every estimate is positive.
std::vector<int64_t> estimates(const loomora_project *project, const std::string &request) {
    std::vector<int64_t> bytes;
    for (int32_t level = 0; level < 3; ++level) {
        bytes.push_back(loomora_path_canvas_bytes(project, request.c_str(), level));
        REQUIRE(bytes.back() > 0);
    }
    return bytes;
}

TEST_CASE("path size: the estimate with the nails member counts the member nails", "[path][nails]") {
    fstest::ScratchDir dir("path-size-member");
    path_reference::Ids ids;
    loomora_project *layout_24 = nullptr;
    REQUIRE(open_project(dir.file("layout-24.loomora"), path_reference::kSmallNailCount, &ids, &layout_24));
    path_reference::Ids ids_4;
    loomora_project *layout_4 = nullptr;
    REQUIRE(open_project(dir.file("layout-4.loomora"), kFourNails, &ids_4, &layout_4));

    // The member has four nails, so the job is sized as a layout of four nails, whatever the 24 layout nails are.
    const std::string member = ring_nails(kFourNails);
    CHECK(estimates(layout_24, request_text(ids, ",\"nails\":" + member)) ==
          estimates(layout_4, request_text(ids_4, "")));

    loomora_project_close(layout_24);
    loomora_project_close(layout_4);
}

TEST_CASE("path size: without the member the estimate counts the nails of the layout", "[path][nails]") {
    fstest::ScratchDir dir("path-size-layout");
    path_reference::Ids ids;
    loomora_project *layout_24 = nullptr;
    REQUIRE(open_project(dir.file("layout-24.loomora"), path_reference::kSmallNailCount, &ids, &layout_24));

    // A member of 24 nails gives the same estimate as the 24-nail layout without a member.
    const std::string member = ring_nails(path_reference::kSmallNailCount);
    CHECK(estimates(layout_24, request_text(ids, ",\"nails\":" + member)) ==
          estimates(layout_24, request_text(ids, "")));

    loomora_project_close(layout_24);
}

} // namespace
