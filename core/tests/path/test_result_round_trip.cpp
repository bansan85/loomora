// Result round trip (T050, FR-008, FR-009, SC-002): a computation on the reference project (fixtures/reference_project.hpp,
// 24 nails), its result stored with loomora_editor_add_result (the result object, the steps, the thumbnail and the
// settings of the job), saved with loomora_editor_save_path, opened with loomora_project_open_path; the steps read back
// with loomora_result_read_steps are the steps of the job.
//
// Separate script steps, not part of this test (they check a saved .loomora file, given as argument):
//   python tools/check_path_sequence.py <saved.loomora> --result <result id>
//   python tools/check_loomora.py <saved.loomora>
// The test writes its file in a scratch directory that it removes at exit, so the script step runs on a copy kept by
// hand or on the file of the reference fixture (T045).
//
// The expected values are those of the contracts and of research D10 (spool 0, level 0, one start record, then one
// segment record per nail visit), not of an implementation. Fails until T053.
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../format/fs_test_util.hpp"
#include "../multi_project.hpp"
#include "fixtures/reference_project.hpp"

namespace {

// The settings entry of a project holds the same object as the job's settings, compacted by the writer: the bytes can
// differ (a whole double is written without its ".0") while the values are equal, so the objects are compared.
bool settings_equal(const loomora_project *p, const std::string &entry, const std::string &expected) {
    const int64_t n = loomora_project_entry_size(p, entry.c_str());
    if (n <= 0)
        return false;
    std::vector<uint8_t> bytes(static_cast<std::size_t>(n));
    if (loomora_project_read_entry(p, entry.c_str(), 0, &bytes[0], bytes.size()) != n)
        return false;
    rapidjson::Document stored;
    rapidjson::Document want;
    stored.Parse(std::string(bytes.begin(), bytes.end()).c_str());
    want.Parse(expected.c_str());
    return !stored.HasParseError() && !want.HasParseError() && stored == want;
}

const std::uint32_t kTargetSide = 512;
const std::uint64_t kAvailableBytes = 1024ull * 1024ull * 1024ull; // the standard level fits (D9)
const unsigned kLineCount = 20;                                    // a small case: 24 nails, 20 lines
const char kName[] = "Reference path";

// The gradient of the reference target as RGBA8, top row first (fixture, make_gradient_png).
std::vector<std::uint8_t> gradient_rgba(std::uint32_t w, std::uint32_t h) {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(w) * h * 4u);
    for (std::uint32_t y = 0; y < h; ++y)
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * w + x) * 4u;
            px[i] = static_cast<std::uint8_t>(x * 255u / (w - 1));
            px[i + 1] = static_cast<std::uint8_t>(y * 255u / (h - 1));
            px[i + 2] = 128;
            px[i + 3] = 255;
        }
    return px;
}

// The compute_path request on the reference project (data-model.md, request table).
std::string request_json(const path_reference::Ids &ids, unsigned line_count) {
    return "{\"frame\":" + path_reference::uint_text(ids.frame) + ",\"layout\":" + path_reference::uint_text(ids.layout) +
           ",\"image\":" + path_reference::uint_text(ids.image) + ",\"spools\":[" +
           path_reference::uint_text(ids.spool) + "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":" +
           path_reference::uint_text(line_count) +
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,"
           "\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"auto\",\"strategy\":\"sequential\","
           "\"start_nail\":null}";
}

// The progress callback of a run that never cancels.
int32_t keep_going(void *user, uint64_t done, uint64_t total) {
    (void)user;
    (void)done;
    (void)total;
    return 0;
}

} // namespace

TEST_CASE("a computed result is saved, reopened and reads back the same steps", "[path]") {
    fstest::ScratchDir dir("path-round-trip");
    const std::string reference_path = dir.file("reference.loomora");
    const std::string saved_path = dir.file("round-trip.loomora");

    // The reference project, saved and opened read-only: the job is created from the opened file.
    path_reference::Ids ids;
    loomora_editor *editor = nullptr;
    REQUIRE(path_reference::build_reference_project(&editor, path_reference::kSmallNailCount, &ids) == 0);
    REQUIRE(path_reference::save_project(editor, reference_path.c_str()) == 0);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(reference_path.c_str(), nullptr, nullptr, &project, &report) == 0);
    loomora_report_free(report);

    // The job: a run to its line limit.
    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, request_json(ids, kLineCount).c_str(), &target[0], kTargetSide,
                                    kTargetSide, kAvailableBytes, &job) == 0);
    loomora_project_close(project); // the job copies the project data it needs (contract, Conventions)
    project = nullptr;
    REQUIRE(loomora_path_job_advance(job, 100000, keep_going, nullptr) == 0);

    loomora_path_progress progress;
    std::memset(&progress, 0, sizeof progress);
    REQUIRE(loomora_path_job_progress(job, &progress) == 0);
    REQUIRE(progress.phase == 2u); // finished
    REQUIRE(progress.lines == kLineCount);
    const int64_t count = loomora_path_job_step_count(job);
    REQUIRE(count == static_cast<int64_t>(progress.lines) + 1); // lines + 1 (contract)
    std::vector<loomora_step> steps(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_read_steps(job, 0, steps.size(), &steps[0]) == count);

    // The result object, the thumbnail and the settings, from the backend.
    const char created_at[] = "2026-11-25T09:00:00Z";
    int64_t size = loomora_path_job_result_json(job, kName, created_at, nullptr, 0, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> result(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_result_json(job, kName, created_at, &result[0], result.size(), nullptr, 0) == size);

    size = loomora_path_job_thumbnail_png(job, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<std::uint8_t> thumb(static_cast<std::size_t>(size));
    REQUIRE(loomora_path_job_thumbnail_png(job, &thumb[0], thumb.size()) == size);

    size = loomora_path_job_settings(job, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> settings(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_settings(job, &settings[0], settings.size()) == size);

    // Stored in the editor (the items of the reference project are still in it), then saved and reopened.
    uint32_t result_id = 0;
    REQUIRE(loomora_editor_add_result(editor, &result[0], &steps[0], steps.size(), &thumb[0], thumb.size(),
                                      &settings[0], &result_id) == 0);
    loomora_path_job_free(job);
    REQUIRE(path_reference::save_project(editor, saved_path.c_str()) == 0);
    loomora_editor_close(editor);

    REQUIRE(loomora_project_open_path(saved_path.c_str(), nullptr, nullptr, &project, &report) == 0);
    REQUIRE(project != nullptr);
    CHECK((report == nullptr || loomora_report_error_count(report) == 0));
    loomora_report_free(report);
    CHECK(loomora_project_count(project, LOOMORA_KIND_RESULT) == 1);

    // The steps read back are the steps of the job, field by field (the reserved byte is not compared).
    REQUIRE(loomora_result_step_count(project, result_id) == count);
    std::vector<loomora_step> back(static_cast<std::size_t>(count));
    REQUIRE(loomora_result_read_steps(project, result_id, 0, back.size(), &back[0]) == count);
    for (std::size_t i = 0; i < steps.size(); ++i) {
        CHECK(back[i].nail == steps[i].nail);
        CHECK(back[i].spool_index == steps[i].spool_index);
        CHECK(back[i].rotation == steps[i].rotation);
        CHECK(back[i].type == steps[i].type);
        CHECK(back[i].level == steps[i].level);
    }
    CHECK(back[0].type == 1); // start record first (D10)

    // The settings of the result are kept in the full profile (D14, FR-016): the entry holds the settings object of
    // the job, copied at add_result (later edits of the compute parameters do not change it).
    const std::string settings_entry = "results/" + std::to_string(result_id) + "/settings.json";
    const std::string settings_text(&settings[0], static_cast<std::size_t>(size));
    const int64_t kept_size = loomora_project_entry_size(project, settings_entry.c_str());
    CHECK(settings_equal(project, settings_entry, settings_text));

    // A full export keeps the settings. A light export drops them (FR-016, the writer rule of spec 002) and keeps the
    // steps readable.
    const std::string full_path = dir.file("full.loomora");
    const std::string light_path = dir.file("light.loomora");
    REQUIRE(loomora_project_export_path(project, full_path.c_str(), LOOMORA_PROFILE_FULL, nullptr, 0, created_at, 0,
                                        nullptr, nullptr, &report) == 0);
    loomora_report_free(report);
    REQUIRE(loomora_project_export_path(project, light_path.c_str(), LOOMORA_PROFILE_LIGHT, nullptr, 0, created_at,
                                        0, nullptr, nullptr, &report) == 0);
    loomora_report_free(report);
    loomora_project_close(project);

    loomora_project *full = nullptr;
    REQUIRE(loomora_project_open_path(full_path.c_str(), nullptr, nullptr, &full, &report) == 0);
    loomora_report_free(report);
    CHECK(settings_equal(full, settings_entry, settings_text));
    loomora_project_close(full);

    loomora_project *light = nullptr;
    REQUIRE(loomora_project_open_path(light_path.c_str(), nullptr, nullptr, &light, &report) == 0);
    loomora_report_free(report);
    CHECK(loomora_project_entry_size(light, settings_entry.c_str()) < 0); // absent
    REQUIRE(loomora_result_step_count(light, result_id) == count);
    loomora_project_close(light);
}

namespace {

// Stores the result of a finished job (steps, thumbnail, settings, result object) in the editor.
void store_job(loomora_editor *editor, loomora_path_job *job, const char *name,
               uint32_t *result_id) {
    const int64_t count = loomora_path_job_step_count(job);
    REQUIRE(count > 0);
    std::vector<loomora_step> steps(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_read_steps(job, 0, steps.size(), &steps[0]) == count);
    int64_t size =
        loomora_path_job_result_json(job, name, "2026-11-25T09:00:00Z", nullptr, 0, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> result(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_result_json(job, name, "2026-11-25T09:00:00Z", &result[0],
                                         result.size(), nullptr, 0) == size);
    size = loomora_path_job_thumbnail_png(job, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<std::uint8_t> thumb(static_cast<std::size_t>(size));
    REQUIRE(loomora_path_job_thumbnail_png(job, &thumb[0], thumb.size()) == size);
    size = loomora_path_job_settings(job, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> settings(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_settings(job, &settings[0], settings.size()) == size);
    REQUIRE(loomora_editor_add_result(editor, &result[0], &steps[0], steps.size(), &thumb[0],
                                      thumb.size(), &settings[0], result_id) == 0);
}

} // namespace

namespace {

// compute.json of the String "Reference" on the fixed nail set of `ids`, as a run reads it: the minimum step of the
// layout (layouts.<id>.min_distance_mm, read when the job starts), the image record of the String and no error
// threshold, so that the run stops at its line limit.
std::string reference_compute(const path_reference::Ids &ids) {
    const std::string strings = multi_project::string_member(1, "Reference", ids.frame, ids.layout, ids.image,
                                                             ids.spool, kLineCount, 0);
    const std::string text =
        multi_project::compute_text(strings, 2, multi_project::photo_image_member(ids.image));
    const std::string head = "{\"version\":1,";
    return head + "\"layouts\":{\"" + std::to_string(ids.layout) +
           "\":{\"min_distance_mm\":1,\"nail_diameter_mm\":2}}," + text.substr(head.size());
}

} // namespace

// A run named by a String: the stored result keeps the String snapshot and the layout of the
// String, and holds no nails of its own (spec 014, contracts/c-api.md section 2 and data-model.md
// Result).
TEST_CASE("a result of a String run keeps the String snapshot and its layout, with no nails",
          "[path][result-nails]") {
    fstest::ScratchDir dir("path-string-round-trip");
    const std::string reference_path = dir.file("reference.loomora");
    const std::string saved_path = dir.file("string.loomora");

    path_reference::Ids ids;
    loomora_editor *editor = nullptr;
    REQUIRE(path_reference::build_reference_project(&editor, path_reference::kSmallNailCount,
                                                    &ids) == 0);
    REQUIRE(path_reference::set_compute_text(editor, reference_compute(ids)) == 0);
    REQUIRE(path_reference::save_project(editor, reference_path.c_str()) == 0);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(reference_path.c_str(), nullptr, nullptr, &project,
                                      &report) == 0);
    loomora_report_free(report);

    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, "{\"string\":1}", &target[0], kTargetSide, kTargetSide,
                                    kAvailableBytes, &job) == 0);
    loomora_project_close(project);
    REQUIRE(loomora_path_job_advance(job, 100000, keep_going, nullptr) == 0);
    uint32_t result_id = 0;
    store_job(editor, job, "String run", &result_id);
    loomora_path_job_free(job);
    REQUIRE(path_reference::save_project(editor, saved_path.c_str()) == 0);
    loomora_editor_close(editor);

    REQUIRE(loomora_project_open_path(saved_path.c_str(), nullptr, nullptr, &project, &report) ==
            0);
    loomora_report_free(report);
    const int64_t size =
        loomora_project_item_json(project, LOOMORA_KIND_RESULT, result_id, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> text(static_cast<std::size_t>(size));
    REQUIRE(loomora_project_item_json(project, LOOMORA_KIND_RESULT, result_id,
                                      reinterpret_cast<uint8_t *>(&text[0]), text.size()) == size);
    rapidjson::Document item;
    item.Parse(std::string(text.begin(), text.end()).c_str());
    REQUIRE_FALSE(item.HasParseError());
    REQUIRE(item.HasMember("string"));
    CHECK(item["string"]["id"].GetUint() == 1u);
    CHECK(std::string(item["string"]["name"].GetString()) == "Reference");
    CHECK(item["layout"].GetUint() == ids.layout);
    CHECK_FALSE(item.HasMember("nails"));
    CHECK(loomora_result_step_count(project, result_id) == static_cast<int64_t>(kLineCount) + 1);
    loomora_project_close(project);
}
