// Result, workshop and exports (spec 006, T085, SC-003; spec 004 contracts): a computed result, saved and reopened
// (as T050), is read by the workshop (loomora_workshop_describe, one step at a time) and by the machine export
// (loomora_export_machine, machine JSON: an array, element k is step k+1). Each step described and each element of the
// export is a step of the stored sequence. loomora_export_instructions must succeed on the same result.
// loomora_export_pdf_template takes the nails of a layout, not a result, so it is not checked against the steps here.
// Public C API only. The expected values come from the stored steps, not from the implementation.
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../format/fs_test_util.hpp"
#include "../multi_project.hpp"
#include "fixtures/reference_project.hpp"

namespace {

namespace fx = path_reference;

const std::uint32_t kTargetSide = 512;
const std::uint64_t kAvailableBytes = 1024ull * 1024ull * 1024ull; // the standard level fits (D9)
const unsigned kLineCount = 20;
const char kName[] = "Workshop path";
const char kCreated[] = "2026-11-25T09:00:00Z";

// The gradient of the reference target as RGBA8, top row first.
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

std::string request_json(const fx::Ids &ids, unsigned line_count) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) +
           "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":" + fx::uint_text(line_count) +
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,"
           "\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"auto\",\"strategy\":\"sequential\","
           "\"start_nail\":null}";
}

int32_t keep_going(void *user, uint64_t done, uint64_t total) {
    (void)user;
    (void)done;
    (void)total;
    return 0;
}

int32_t collect(void *user, const uint8_t *data, size_t len) {
    std::vector<char> *out = static_cast<std::vector<char> *>(user);
    out->insert(out->end(), data, data + len);
    return 0;
}

} // namespace

TEST_CASE("workshop and machine export of a saved result give the steps of the stored sequence", "[path]") {
    fstest::ScratchDir dir("path-workshop-export");
    const std::string reference_path = dir.file("reference.loomora");
    const std::string saved_path = dir.file("workshop.loomora");

    // The computation on the reference project, its result stored in the editor (as T050).
    fx::Ids ids;
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, fx::kSmallNailCount, &ids) == 0);
    REQUIRE(fx::save_project(editor, reference_path.c_str()) == 0);
    loomora_project *reference = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(reference_path.c_str(), nullptr, nullptr, &reference, &report) == 0);
    loomora_report_free(report);

    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(reference, request_json(ids, kLineCount).c_str(), &target[0], kTargetSide,
                                    kTargetSide, kAvailableBytes, &job) == 0);
    loomora_project_close(reference);
    REQUIRE(loomora_path_job_advance(job, 100000, keep_going, nullptr) == 0);

    const int64_t count = loomora_path_job_step_count(job);
    REQUIRE(count == static_cast<int64_t>(kLineCount) + 1);
    std::vector<loomora_step> steps(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_read_steps(job, 0, steps.size(), &steps[0]) == count);

    int64_t size = loomora_path_job_result_json(job, kName, kCreated, nullptr, 0, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> result(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_result_json(job, kName, kCreated, &result[0], result.size(), nullptr, 0) == size);
    size = loomora_path_job_thumbnail_png(job, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<std::uint8_t> thumb(static_cast<std::size_t>(size));
    REQUIRE(loomora_path_job_thumbnail_png(job, &thumb[0], thumb.size()) == size);
    size = loomora_path_job_settings(job, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> settings(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_settings(job, &settings[0], settings.size()) == size);

    uint32_t result_id = 0;
    REQUIRE(loomora_editor_add_result(editor, &result[0], &steps[0], steps.size(), &thumb[0], thumb.size(),
                                      &settings[0], &result_id) == 0);
    loomora_path_job_free(job);
    REQUIRE(fx::save_project(editor, saved_path.c_str()) == 0);
    loomora_editor_close(editor);

    loomora_project *project = nullptr;
    REQUIRE(loomora_project_open_path(saved_path.c_str(), nullptr, nullptr, &project, &report) == 0);
    loomora_report_free(report);
    REQUIRE(loomora_result_step_count(project, result_id) == count);

    // The workshop describes each step of the stored sequence: its nail, the next nail, its rotation and spool.
    loomora_workshop *ws = nullptr;
    REQUIRE(loomora_workshop_open(project, result_id, &ws) == 0);
    for (uint64_t s = 1; s <= static_cast<uint64_t>(count); ++s) {
        INFO("workshop step " << s);
        loomora_workshop_step out;
        std::memset(&out, 0, sizeof out);
        char line[512];
        REQUIRE(loomora_workshop_describe(ws, s, LOOMORA_WINDING_TECHNICAL_CW, &out, line, sizeof line) == 0);
        const loomora_step &st = steps[static_cast<std::size_t>(s - 1)];
        CHECK(out.step == s);
        CHECK(out.steps == static_cast<uint64_t>(count));
        CHECK(out.nail == st.nail);
        CHECK(out.next_nail == (s < static_cast<uint64_t>(count) ? steps[static_cast<std::size_t>(s)].nail : 0u));
        CHECK(out.rotation == st.rotation);
        CHECK(out.spool_index == st.spool_index);
        CHECK(out.line_len > 0u);
    }
    loomora_workshop_close(ws);

    // The machine JSON: an array with one element per step; element k is step k+1, to the stored nail of that step.
    std::vector<char> machine;
    REQUIRE(loomora_export_machine(project, result_id, LOOMORA_MACHINE_JSON, "{}", collect, &machine, nullptr) == 0);
    const std::string machine_text(machine.begin(), machine.end());
    rapidjson::Document doc;
    doc.Parse(machine_text.c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.IsArray());
    REQUIRE(doc.Size() == static_cast<rapidjson::SizeType>(count));
    for (rapidjson::SizeType k = 0; k < doc.Size(); ++k) {
        INFO("machine element " << k);
        const rapidjson::Value &e = doc[k];
        CHECK(e["step"].GetUint64() == static_cast<uint64_t>(k) + 1u);
        CHECK(e["to_nail"].GetUint() == steps[k].nail);
        if (k == 0)
            CHECK(e["from_nail"].IsNull()); // the first record of the spool
        else
            CHECK(e["from_nail"].GetUint() == steps[k - 1].nail);
    }

    // The instructions (text list) are produced for the same result.
    std::vector<char> instructions;
    REQUIRE(loomora_export_instructions(project, result_id, LOOMORA_INSTRUCTIONS_TEXT_LIST, "{}", collect,
                                        &instructions, nullptr) == 0);
    CHECK_FALSE(instructions.empty());

    loomora_project_close(project);
}

namespace {

// Stores the result of a finished job (steps, thumbnail, settings, result object) in the editor.
void store_job(loomora_editor *editor, loomora_path_job *job, const char *name,
               uint32_t *result_id) {
    const int64_t count = loomora_path_job_step_count(job);
    REQUIRE(count > 0);
    std::vector<loomora_step> steps(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_read_steps(job, 0, steps.size(), &steps[0]) == count);
    int64_t size = loomora_path_job_result_json(job, name, kCreated, nullptr, 0, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> result(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_result_json(job, name, kCreated, &result[0], result.size(), nullptr,
                                         0) == size);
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

// An anchored run: the String has no layout and uses the anchored set 1 of its image (an Edge
// fill), and the job places the nails. The result stores them: the workshop and the machine export
// name only those nails (spec 014, contracts/c-api.md sections 2 and 5; ADR 0048).
TEST_CASE("workshop and machine export of an anchored result read its stored nails",
          "[path][result-nails]") {
    fstest::ScratchDir dir("path-anchored-workshop");
    const std::string reference_path = dir.file("reference.loomora");
    const std::string saved_path = dir.file("anchored.loomora");

    fx::Ids ids;
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, fx::kSmallNailCount, &ids) == 0);
    REQUIRE(loomora_editor_remove_item(editor, LOOMORA_KIND_LAYOUT, ids.layout, 0) == 0);
    REQUIRE(multi_project::add_anchored_set(editor, ids.image, 1) == 0);
    REQUIRE(fx::set_compute_text(
                editor, multi_project::compute_text(
                            multi_project::string_member(1, "Anchored", ids.frame, 0, ids.image,
                                                         ids.spool, kLineCount, 0, 1),
                            2, multi_project::photo_image_member(ids.image),
                            multi_project::anchored_set_member(1, ids.image), 2)) == 0);
    REQUIRE(fx::save_project(editor, reference_path.c_str()) == 0);
    loomora_project *reference = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(reference_path.c_str(), nullptr, nullptr, &reference,
                                      &report) == 0);
    loomora_report_free(report);

    // A disk gives the Edge placement its nails (a gradient has no edge).
    const std::vector<std::uint8_t> target = fx::disk_rgba(kTargetSide);
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(reference, "{\"string\":1}", &target[0], kTargetSide,
                                    kTargetSide, kAvailableBytes, &job) == 0);
    loomora_project_close(reference);
    // The anchored placement takes advance calls of its own: run until the job is in phase 2 (as run_to_end does).
    for (int i = 0; i < 100000; ++i) {
        loomora_path_progress progress;
        std::memset(&progress, 0, sizeof progress);
        REQUIRE(loomora_path_job_progress(job, &progress) == 0);
        if (progress.phase >= 2u)
            break;
        REQUIRE(loomora_path_job_advance(job, 100000, keep_going, nullptr) == 0);
    }
    const int64_t placed = loomora_path_job_nail_count(job);
    REQUIRE(placed >= 2);

    uint32_t result_id = 0;
    store_job(editor, job, "Anchored run", &result_id);
    loomora_path_job_free(job);
    REQUIRE(fx::save_project(editor, saved_path.c_str()) == 0);
    loomora_editor_close(editor);

    loomora_project *project = nullptr;
    REQUIRE(loomora_project_open_path(saved_path.c_str(), nullptr, nullptr, &project, &report) ==
            0);
    loomora_report_free(report);
    REQUIRE(loomora_result_nail_count(project, result_id) == placed);
    std::vector<loomora_nail> stored(static_cast<std::size_t>(placed));
    REQUIRE(loomora_result_read_nails(project, result_id, 0, stored.size(), &stored[0]) == placed);
    std::set<uint32_t> stored_ids;
    for (std::size_t i = 0; i < stored.size(); ++i)
        stored_ids.insert(stored[i].id);

    const int64_t count = loomora_result_step_count(project, result_id);
    REQUIRE(count > 0);
    std::vector<loomora_step> steps(static_cast<std::size_t>(count));
    REQUIRE(loomora_result_read_steps(project, result_id, 0, steps.size(), &steps[0]) == count);
    for (std::size_t i = 0; i < steps.size(); ++i) {
        INFO("step " << i);
        CHECK(stored_ids.count(steps[i].nail) == 1u);
    }

    loomora_workshop *ws = nullptr;
    REQUIRE(loomora_workshop_open(project, result_id, &ws) == 0);
    char line[512];
    for (uint64_t s = 1; s <= static_cast<uint64_t>(count); ++s) {
        INFO("workshop step " << s);
        loomora_workshop_step out;
        std::memset(&out, 0, sizeof out);
        REQUIRE(loomora_workshop_describe(ws, s, LOOMORA_WINDING_TECHNICAL_CW, &out, line,
                                          sizeof line) == 0);
        CHECK(out.nail == steps[static_cast<std::size_t>(s - 1)].nail);
    }
    loomora_workshop_close(ws);

    std::vector<char> machine;
    REQUIRE(loomora_export_machine(project, result_id, LOOMORA_MACHINE_JSON, "{}", collect,
                                   &machine, nullptr) == 0);
    const std::string machine_text(machine.begin(), machine.end());
    rapidjson::Document doc;
    doc.Parse(machine_text.c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.IsArray());
    REQUIRE(doc.Size() == static_cast<rapidjson::SizeType>(count));
    for (rapidjson::SizeType k = 0; k < doc.Size(); ++k) {
        INFO("machine element " << k);
        CHECK(doc[k]["to_nail"].GetUint() == steps[k].nail);
    }
    loomora_project_close(project);
}
