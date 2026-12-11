// The nails member of the path request (spec 011, question Q5, task T013). Two levels: parse_request reads and refuses
// the member (the request table of data-model.md, spec 006, row nails), and the C API uses the nails of the member in
// place of the nails of the layout (loomora_path_validate and loomora_path_job_create).
//
// The expected values come from the request table, from the layout form of nails.json (project-format.md 4.3) and from
// the rule that a nail lies inside its support, not from the implementation.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../format/fs_test_util.hpp"
#include "fixtures/reference_project.hpp"
#include "format/model/layout.hpp"
#include "path/request.hpp"

namespace lp = loomora::path;
namespace model = loomora::format::model;

namespace {

const std::uint32_t kTargetSide = 512;                            // the target raster of the reference project
const std::uint64_t kAvailableBytes = 1024ull * 1024ull * 1024ull; // the standard level fits

// The request of parse_request: the four required members (frame 1, layout 2, image 3, spool 4), then `extra`.
std::string request_with(const std::string &extra) {
    return "{\"frame\":1,\"layout\":2,\"image\":3,\"spools\":[4]" + extra + "}";
}

// Parses `json`: returns the code, and the message of the buffer in `message`.
std::int32_t parse(const std::string &json, lp::Request &out, std::string &message) {
    char buffer[512];
    buffer[0] = '\0';
    const std::int32_t code = lp::parse_request(json.data(), json.size(), &out, buffer, sizeof buffer);
    message = buffer;
    return code;
}

// The request is refused with LOOMORA_ERR_INVALID_ITEM and a message that starts with "<field>: ". Returns the message.
std::string refused(const std::string &json, const char *field) {
    INFO(json);
    lp::Request out = {};
    std::string message;
    REQUIRE(parse(json, out, message) == LOOMORA_ERR_INVALID_ITEM);
    const std::string prefix = std::string(field) + ": ";
    REQUIRE(message.compare(0, prefix.size(), prefix) == 0);
    return message;
}

// One nail of the layout form: id, x, y, diameter 2 mm and kind boundary (nails.json, project-format 4.3).
std::string nail_text(std::uint32_t id, double x, double y) {
    return "{\"id\":" + path_reference::uint_text(id) + ",\"x\":" + path_reference::num_text(x) + ",\"y\":" +
           path_reference::num_text(y) + ",\"diameter\":2,\"kind\":\"boundary\"}";
}

// The JSON array of the texts `items`.
std::string array_of(const std::vector<std::string> &items) {
    std::string text = "[";
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0)
            text += ",";
        text += items[i];
    }
    return text + "]";
}

// ---- the request reader ----

TEST_CASE("path request: the nails member is absent when the request has none", "[path]") {
    lp::Request out = {};
    std::string message;
    REQUIRE(parse(request_with(""), out, message) == 0);
    CHECK_FALSE(out.has_nails);
    CHECK(out.nails.empty());
}

TEST_CASE("path request: the nails member is read as the nail objects it gives", "[path]") {
    const std::string nails = array_of({nail_text(100, 240.0, 0.0), nail_text(101, 0.0, 240.0)});
    lp::Request out = {};
    std::string message;
    REQUIRE(parse(request_with(",\"nails\":" + nails), out, message) == 0);
    REQUIRE(out.has_nails);
    REQUIRE(out.nails.size() == 2u);
    CHECK(out.nails[0].id == 100u);
    CHECK(out.nails[0].x == Approx(240.0));
    CHECK(out.nails[0].y == Approx(0.0));
    CHECK(out.nails[0].diameter == Approx(2.0));
    CHECK(out.nails[0].kind == model::kNailBoundary);
    CHECK(out.nails[1].id == 101u);
    CHECK(out.nails[1].y == Approx(240.0));
}

TEST_CASE("path request: an empty nails array is read, the nail count is checked by the project", "[path]") {
    lp::Request out = {};
    std::string message;
    REQUIRE(parse(request_with(",\"nails\":[]"), out, message) == 0);
    CHECK(out.has_nails);
    CHECK(out.nails.empty());
}

TEST_CASE("path request: a nails member that is not an array is refused with its field", "[path]") {
    refused(request_with(",\"nails\":5"), "nails");
    refused(request_with(",\"nails\":{}"), "nails");
    refused(request_with(",\"nails\":\"nails\""), "nails");
    refused(request_with(",\"nails\":null"), "nails");
}

TEST_CASE("path request: a nail without a required member is refused with the field nails", "[path]") {
    const std::string no_kind = "{\"id\":1,\"x\":0,\"y\":0,\"diameter\":2}";
    refused(request_with(",\"nails\":" + array_of({no_kind, nail_text(2, 0.0, 240.0)})), "nails");
}

TEST_CASE("path request: a nail with a diameter of 0 is refused, the message names the diameter", "[path]") {
    const std::string zero = "{\"id\":1,\"x\":0,\"y\":0,\"diameter\":0,\"kind\":\"boundary\"}";
    const std::string message = refused(request_with(",\"nails\":" + array_of({zero})), "nails");
    CHECK(message.find("diameter") != std::string::npos);
}

TEST_CASE("path request: a nail with a kind out of the list is refused", "[path]") {
    const std::string wall = "{\"id\":1,\"x\":0,\"y\":0,\"diameter\":2,\"kind\":\"wall\"}";
    refused(request_with(",\"nails\":" + array_of({wall})), "nails");
}

TEST_CASE("path request: two nails of the member with one id are refused", "[path]") {
    const std::string nails = array_of({nail_text(7, 240.0, 0.0), nail_text(7, 0.0, 240.0)});
    refused(request_with(",\"nails\":" + nails), "nails");
}

TEST_CASE("path request: a repeated id of the member has the member message, not the layout one", "[path]") {
    const std::string nails = array_of({nail_text(7, 240.0, 0.0), nail_text(7, 0.0, 240.0)});
    const std::string message = refused(request_with(",\"nails\":" + nails), "nails");
    CHECK(message == "nails: nail 7: identifier used twice in the nails");
    CHECK(message.find("layout") == std::string::npos);
}

// ---- the C API: the job uses the nails of the member ----

// Builds the reference project with `nails` layout nails, saves it to `path` and opens it read-only.
bool open_reference(const std::string &path, std::uint32_t nails, path_reference::Ids *ids, loomora_project **project) {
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

// A photographic CPU run of `line_count` lines on the reference project. `extra` is appended after the members of the
// run, and starts with a comma (the nails member, the start nail).
std::string request_text(const path_reference::Ids &ids, unsigned line_count, const std::string &extra) {
    return "{\"frame\":" + path_reference::uint_text(ids.frame) +
           ",\"layout\":" + path_reference::uint_text(ids.layout) +
           ",\"image\":" + path_reference::uint_text(ids.image) + ",\"spools\":[" +
           path_reference::uint_text(ids.spool) + "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":" +
           path_reference::uint_text(line_count) +
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,"
           "\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"cpu\",\"strategy\":\"sequential\"" + extra + "}";
}

// The target of the runs: the 512 px RGBA8 gradient of the reference project (red from left to right, green from top
// to bottom, blue 128, alpha 255).
std::vector<std::uint8_t> target_rgba() {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(kTargetSide) * kTargetSide * 4u);
    for (std::uint32_t y = 0; y < kTargetSide; ++y)
        for (std::uint32_t x = 0; x < kTargetSide; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * kTargetSide + x) * 4u;
            px[i] = static_cast<std::uint8_t>(x * 255u / (kTargetSide - 1));
            px[i + 1] = static_cast<std::uint8_t>(y * 255u / (kTargetSide - 1));
            px[i + 2] = 128;
            px[i + 3] = 255;
        }
    return px;
}

// loomora_path_validate of `request` on the project: returns the code, and the message of the buffer in `message`.
int32_t validate(const loomora_project *project, const std::string &request, std::string &message) {
    char buffer[256];
    buffer[0] = '\0';
    const int32_t rc = loomora_path_validate(project, request.c_str(), kAvailableBytes, buffer, sizeof buffer);
    message = buffer;
    return rc;
}

int32_t create_job(const loomora_project *project, const std::string &request, loomora_path_job **job) {
    const std::vector<std::uint8_t> target = target_rgba();
    return loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide, kAvailableBytes,
                                   job);
}

// The progress callback of a run that is not cancelled.
int32_t ignore_progress(void *user, std::uint64_t done, std::uint64_t total) {
    (void)user;
    (void)done;
    (void)total;
    return 0;
}

// The nail id of each step of the finished job, in order.
std::vector<std::uint32_t> step_nails(const loomora_path_job *job) {
    const int64_t n = loomora_path_job_step_count(job);
    REQUIRE(n > 1);
    std::vector<loomora_step> steps(static_cast<std::size_t>(n));
    REQUIRE(loomora_path_job_read_steps(job, 0, steps.size(), &steps[0]) == n);
    std::vector<std::uint32_t> nails;
    for (std::size_t i = 0; i < steps.size(); ++i)
        nails.push_back(steps[i].nail);
    return nails;
}

} // namespace

TEST_CASE("path job: the nails member replaces the nails of the layout", "[path][nails]") {
    fstest::ScratchDir dir("path-nails-member");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    // Four nails with ids that the layout does not have (the layout has ids 0 to 23).
    const std::string nails = array_of({nail_text(100, 240.0, 0.0), nail_text(101, 0.0, 240.0),
                                        nail_text(102, -240.0, 0.0), nail_text(103, 0.0, -240.0)});
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, request_text(ids, 10, ",\"nails\":" + nails), &job) == 0);
    REQUIRE(loomora_path_job_advance(job, 100000, ignore_progress, nullptr) == 0);

    const std::vector<std::uint32_t> used = step_nails(job);
    for (std::size_t i = 0; i < used.size(); ++i) {
        CHECK(used[i] >= 100u); // only the ids of the member
        CHECK(used[i] <= 103u);
    }
    CHECK(used[0] == 100u); // no start nail: the first nail of the member starts the run

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job: the start nail is taken among the nails of the member", "[path][nails]") {
    fstest::ScratchDir dir("path-nails-start");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    const std::string nails = array_of({nail_text(100, 240.0, 0.0), nail_text(101, 0.0, 240.0),
                                        nail_text(102, -240.0, 0.0), nail_text(103, 0.0, -240.0)});
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, request_text(ids, 10, ",\"nails\":" + nails + ",\"start_nail\":102"), &job) == 0);
    REQUIRE(loomora_path_job_advance(job, 100000, ignore_progress, nullptr) == 0);

    CHECK(step_nails(job)[0] == 102u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job: without the member the nails of the layout are used", "[path][nails]") {
    fstest::ScratchDir dir("path-nails-absent");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, request_text(ids, 10, ""), &job) == 0);
    REQUIRE(loomora_path_job_advance(job, 100000, ignore_progress, nullptr) == 0);

    const std::vector<std::uint32_t> used = step_nails(job);
    for (std::size_t i = 0; i < used.size(); ++i)
        CHECK(used[i] < path_reference::kSmallNailCount); // the layout has ids 0 to 23 (fixture)

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job: a nail of the member outside the frame is refused by the validation", "[path][nails]") {
    fstest::ScratchDir dir("path-nails-outside");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    // The frame has a radius of 250 mm: the nail at 400 mm lies outside it.
    const std::string nails = array_of({nail_text(100, 240.0, 0.0), nail_text(101, 400.0, 0.0)});
    std::string message;
    CHECK(validate(project, request_text(ids, 10, ",\"nails\":" + nails), message) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(message.compare(0, 7, "nails: ") == 0);

    loomora_project_close(project);
}

TEST_CASE("path job: a member of fewer than two nails is refused by the validation", "[path][nails]") {
    fstest::ScratchDir dir("path-nails-one");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    const std::string nails = array_of({nail_text(100, 240.0, 0.0)});
    std::string message;
    CHECK(validate(project, request_text(ids, 10, ",\"nails\":" + nails), message) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(message.compare(0, 7, "nails: ") == 0);

    loomora_project_close(project);
}

TEST_CASE("path job: a start nail that is not one of the member is refused by the validation", "[path][nails]") {
    fstest::ScratchDir dir("path-nails-start-unknown");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    // Nail 5 is a nail of the layout, not of the member: the start nail is looked up among the member's nails.
    const std::string nails = array_of({nail_text(100, 240.0, 0.0), nail_text(101, 0.0, 240.0)});
    std::string message;
    CHECK(validate(project, request_text(ids, 10, ",\"nails\":" + nails + ",\"start_nail\":5"), message) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(message.compare(0, 12, "start_nail: ") == 0);

    loomora_project_close(project);
}
