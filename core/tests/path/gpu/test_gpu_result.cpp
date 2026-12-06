// GPU result, workshop, exports and reader (spec 009, FR-012, SC-003, US1): a result computed on
// the GPU (WARP, the request member gpu_adapter "software") is stored with the editor and saved.
// The workshop describes every step of it, every result export of spec 004 succeeds, and the saved
// project is read back by the reader with the engine members of settings.json (engine,
// engine_requested, gpu_adapter) present and not understood by the reader. Public C API only
// (loomora.h). The expected values come from the stored steps, the contracts of spec 004 and of
// contracts/c-api-path-gpu.md, not from the implementation. The CPU result of the same path is
// covered by test_result_workshop_export.cpp and test_result_round_trip.cpp.
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../../include/loomora.h"
#include "../../format/fs_test_util.hpp"
#include "../fixtures/reference_project.hpp"

namespace {

namespace fx = path_reference;

const std::uint32_t kTargetSide = 512;
const std::uint64_t kAvailableBytes =
    1024ull * 1024ull * 1024ull; // the standard level fits (spec 006 D9)
const unsigned kLineCount = 40;
const char kName[] = "GPU path";
const char kCreated[] = "2026-11-25T09:00:00Z";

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

// The compute_path request on the reference project with the GPU engine on WARP
// (contracts/c-api-path-gpu.md).
std::string gpu_request_json(const fx::Ids &ids, unsigned line_count) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) +
           "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":" +
           fx::uint_text(line_count) +
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,"
           "\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"gpu\",\"gpu_adapter\":"
           "\"software\","
           "\"strategy\":\"sequential\",\"start_nail\":null}";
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

// Parses a JSON object of the API. The test fails when the text is not a JSON object.
rapidjson::Document parse_object(const std::vector<char> &text) {
    rapidjson::Document doc;
    doc.Parse(std::string(text.begin(), text.end()).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.IsObject());
    return doc;
}

// The result of a GPU job, saved to a file of dir and reopened by the caller.
struct SavedGpuResult {
    std::string path;                // the saved project file
    uint32_t result_id;              // the result in the project
    std::vector<loomora_step> steps; // the steps of the job, as computed
    std::vector<char> settings;      // the settings object of the job, as stored in the result
};

// Runs a GPU job on WARP to its line limit, stores the result in the editor, and saves the project
// to dir.
SavedGpuResult save_gpu_result(const fstest::ScratchDir &dir) {
    SavedGpuResult saved;
    saved.path = dir.file("gpu-result.loomora");
    const std::string reference_path = dir.file("reference.loomora");

    fx::Ids ids;
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, fx::kSmallNailCount, &ids) == 0);
    REQUIRE(fx::save_project(editor, reference_path.c_str()) == 0);
    loomora_project *reference = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(reference_path.c_str(), nullptr, nullptr, &reference,
                                      &report) == 0);
    loomora_report_free(report);

    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(reference, gpu_request_json(ids, kLineCount).c_str(),
                                    &target[0], kTargetSide, kTargetSide, kAvailableBytes,
                                    &job) == 0);
    loomora_project_close(reference);
    REQUIRE(loomora_path_job_advance(job, 100000, keep_going, nullptr) == 0);

    // The engine of the job: the GPU, requested and used, on the adapter of the request.
    std::vector<char> engine(4096);
    const int64_t engine_size = loomora_path_job_engine(job, &engine[0], engine.size());
    REQUIRE(engine_size > 0);
    engine.resize(static_cast<std::size_t>(engine_size));
    const rapidjson::Document engine_doc = parse_object(engine);
    REQUIRE(engine_doc.HasMember("requested"));
    REQUIRE(engine_doc.HasMember("used"));
    CHECK(std::string(engine_doc["requested"].GetString()) == "gpu");
    CHECK(std::string(engine_doc["used"].GetString()) == "gpu");
    CHECK(engine_doc["batches"].GetUint64() >= 1u);

    loomora_path_progress progress;
    std::memset(&progress, 0, sizeof progress);
    REQUIRE(loomora_path_job_progress(job, &progress) == 0);
    REQUIRE(progress.phase == 2u); // finished
    REQUIRE(progress.lines == kLineCount);
    const int64_t count = loomora_path_job_step_count(job);
    REQUIRE(count == static_cast<int64_t>(kLineCount) + 1);
    saved.steps.resize(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_read_steps(job, 0, saved.steps.size(), &saved.steps[0]) == count);

    int64_t size = loomora_path_job_result_json(job, kName, kCreated, nullptr, 0, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> result(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_result_json(job, kName, kCreated, &result[0], result.size(), nullptr,
                                         0) == size);
    size = loomora_path_job_thumbnail_png(job, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<uint8_t> thumb(static_cast<std::size_t>(size));
    REQUIRE(loomora_path_job_thumbnail_png(job, &thumb[0], thumb.size()) == size);
    size = loomora_path_job_settings(job, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> settings(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_settings(job, &settings[0], settings.size()) == size);

    // The settings object names the engine used, the engine requested and the adapter (research
    // D14).
    const rapidjson::Document settings_doc =
        parse_object(std::vector<char>(settings.begin(), settings.begin() + size));
    CHECK(std::string(settings_doc["engine"].GetString()) == "gpu");
    CHECK(std::string(settings_doc["engine_requested"].GetString()) == "gpu");
    CHECK(std::string(settings_doc["gpu_adapter"].GetString()) == "software");
    saved.settings.assign(settings.begin(), settings.begin() + size);

    REQUIRE(loomora_editor_add_result(editor, &result[0], &saved.steps[0], saved.steps.size(),
                                      &thumb[0], thumb.size(), &settings[0],
                                      &saved.result_id) == 0);
    loomora_path_job_free(job);
    REQUIRE(fx::save_project(editor, saved.path.c_str()) == 0);
    loomora_editor_close(editor);
    return saved;
}

} // namespace

TEST_CASE("a GPU result opens in the workshop and every result export succeeds (SC-003)",
          "[gpu-result]") {
    fstest::ScratchDir dir("gpu-result-export");
    const SavedGpuResult saved = save_gpu_result(dir);
    const int64_t count = static_cast<int64_t>(saved.steps.size());

    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(saved.path.c_str(), nullptr, nullptr, &project, &report) ==
            0);
    loomora_report_free(report);
    REQUIRE(loomora_result_step_count(project, saved.result_id) == count);

    // The workshop describes each step of the stored sequence: its nail, the next nail, its
    // rotation and spool.
    loomora_workshop *ws = nullptr;
    REQUIRE(loomora_workshop_open(project, saved.result_id, &ws) == 0);
    for (uint64_t s = 1; s <= static_cast<uint64_t>(count); ++s) {
        INFO("workshop step " << s);
        loomora_workshop_step out;
        std::memset(&out, 0, sizeof out);
        char line[512];
        REQUIRE(loomora_workshop_describe(ws, s, LOOMORA_WINDING_TECHNICAL_CW, &out, line,
                                          sizeof line) == 0);
        const loomora_step &st = saved.steps[static_cast<std::size_t>(s - 1)];
        CHECK(out.step == s);
        CHECK(out.steps == static_cast<uint64_t>(count));
        CHECK(out.nail == st.nail);
        CHECK(out.next_nail == (s < static_cast<uint64_t>(count)
                                    ? saved.steps[static_cast<std::size_t>(s)].nail
                                    : 0u));
        CHECK(out.rotation == st.rotation);
        CHECK(out.spool_index == st.spool_index);
        CHECK(out.line_len > 0u);
    }
    loomora_workshop_close(ws);

    // The machine formats of spec 004: G-code, SVG, machine JSON and machine CSV, each written
    // without error.
    const int32_t machine_formats[] = {LOOMORA_MACHINE_GCODE, LOOMORA_MACHINE_SVG,
                                       LOOMORA_MACHINE_JSON, LOOMORA_MACHINE_CSV};
    for (std::size_t f = 0; f < sizeof machine_formats / sizeof machine_formats[0]; ++f) {
        INFO("machine format " << machine_formats[f]);
        std::vector<char> out;
        CHECK(loomora_export_machine(project, saved.result_id, machine_formats[f], "{}", collect,
                                     &out, nullptr) == 0);
        CHECK_FALSE(out.empty());
    }

    // The machine JSON: an array with one element per step. Element k is step k+1, to the stored
    // nail of that step.
    std::vector<char> machine;
    REQUIRE(loomora_export_machine(project, saved.result_id, LOOMORA_MACHINE_JSON, "{}", collect,
                                   &machine, nullptr) == 0);
    rapidjson::Document doc;
    doc.Parse(std::string(machine.begin(), machine.end()).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.IsArray());
    REQUIRE(doc.Size() == static_cast<rapidjson::SizeType>(count));
    for (rapidjson::SizeType k = 0; k < doc.Size(); ++k) {
        INFO("machine element " << k);
        const rapidjson::Value &e = doc[k];
        CHECK(e["step"].GetUint64() == static_cast<uint64_t>(k) + 1u);
        CHECK(e["to_nail"].GetUint() == saved.steps[k].nail);
        if (k == 0)
            CHECK(e["from_nail"].IsNull());
        else
            CHECK(e["from_nail"].GetUint() == saved.steps[k - 1].nail);
    }

    // The instruction formats of spec 004: text list, CSV list and the illustrated data sheet.
    const int32_t instruction_formats[] = {
        LOOMORA_INSTRUCTIONS_TEXT_LIST, LOOMORA_INSTRUCTIONS_CSV_LIST, LOOMORA_INSTRUCTIONS_SHEET};
    for (std::size_t f = 0; f < sizeof instruction_formats / sizeof instruction_formats[0]; ++f) {
        INFO("instruction format " << instruction_formats[f]);
        std::vector<char> out;
        CHECK(loomora_export_instructions(project, saved.result_id, instruction_formats[f], "{}",
                                          collect, &out, nullptr) == 0);
        CHECK_FALSE(out.empty());
    }

    loomora_project_close(project);
}

TEST_CASE("the reader opens a project saved after a GPU run and ignores the engine members",
          "[gpu-result]") {
    fstest::ScratchDir dir("gpu-result-reader");
    const SavedGpuResult saved = save_gpu_result(dir);
    const std::string settings_entry =
        "results/" + std::to_string(saved.result_id) + "/settings.json";

    // The reader opens the file and reports no error (FR-012): the engine members are free-form
    // settings it keeps as they are, so the steps read back are the steps of the job.
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(saved.path.c_str(), nullptr, nullptr, &project, &report) ==
            0);
    CHECK((report == nullptr || loomora_report_error_count(report) == 0));
    loomora_report_free(report);

    const int64_t count = static_cast<int64_t>(saved.steps.size());
    REQUIRE(loomora_result_step_count(project, saved.result_id) == count);
    std::vector<loomora_step> back(saved.steps.size());
    REQUIRE(loomora_result_read_steps(project, saved.result_id, 0, back.size(), &back[0]) == count);
    for (std::size_t i = 0; i < saved.steps.size(); ++i) {
        INFO("step " << i);
        CHECK(back[i].nail == saved.steps[i].nail);
        CHECK(back[i].spool_index == saved.steps[i].spool_index);
        CHECK(back[i].rotation == saved.steps[i].rotation);
        CHECK(back[i].type == saved.steps[i].type);
        CHECK(back[i].level == saved.steps[i].level);
    }

    // The settings entry keeps the three engine members of the GPU run, unchanged by the reader.
    const int64_t entry_size = loomora_project_entry_size(project, settings_entry.c_str());
    REQUIRE(entry_size > 0);
    std::vector<uint8_t> bytes(static_cast<std::size_t>(entry_size));
    REQUIRE(loomora_project_read_entry(project, settings_entry.c_str(), 0, &bytes[0],
                                       bytes.size()) == entry_size);
    const rapidjson::Document stored_doc =
        parse_object(std::vector<char>(bytes.begin(), bytes.end()));
    CHECK(std::string(stored_doc["engine"].GetString()) == "gpu");
    CHECK(std::string(stored_doc["engine_requested"].GetString()) == "gpu");
    CHECK(std::string(stored_doc["gpu_adapter"].GetString()) == "software");

    loomora_project_close(project);
}

TEST_CASE("a light copy of a GPU result keeps its steps and has no settings object", "[gpu-result]") {
    fstest::ScratchDir dir("gpu-result-light");
    const SavedGpuResult saved = save_gpu_result(dir);
    const std::string settings_entry = "results/" + std::to_string(saved.result_id) + "/settings.json";
    const std::string light_path = dir.file("gpu-result-light.loomora");

    // The light profile drops the settings object, as it does for a CPU result, and keeps the steps (FR-010).
    loomora_project *full = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(saved.path.c_str(), nullptr, nullptr, &full, &report) == 0);
    loomora_report_free(report);
    REQUIRE(loomora_project_export_path(full, light_path.c_str(), LOOMORA_PROFILE_LIGHT, nullptr, 0, kCreated, 0,
                                        nullptr, nullptr, &report) == 0);
    loomora_report_free(report);
    loomora_project_close(full);

    loomora_project *light = nullptr;
    REQUIRE(loomora_project_open_path(light_path.c_str(), nullptr, nullptr, &light, &report) == 0);
    loomora_report_free(report);
    const int64_t count = static_cast<int64_t>(saved.steps.size());
    REQUIRE(loomora_result_step_count(light, saved.result_id) == count);
    std::vector<loomora_step> back(saved.steps.size());
    REQUIRE(loomora_result_read_steps(light, saved.result_id, 0, back.size(), &back[0]) == count);
    for (std::size_t i = 0; i < saved.steps.size(); ++i) {
        INFO("step " << i);
        CHECK(back[i].nail == saved.steps[i].nail);
        CHECK(back[i].rotation == saved.steps[i].rotation);
    }
    CHECK(loomora_project_entry_size(light, settings_entry.c_str()) < 0);

    loomora_project_close(light);
}
