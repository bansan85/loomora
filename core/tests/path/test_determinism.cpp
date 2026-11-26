// Path computation, determinism (spec 006, T070, FR-013, FR-014, SC-004; contracts/c-api-path.md, "Ordering and
// determinism guarantees"): the same request gives the same steps and progress, in two jobs of one process; the chunk
// size of the advance calls does not change the result; with less memory than the requested level needs, the job
// uses a lower level, reports it, and its steps equal a run requested at that level (research D9). The settings
// carry no seed (research D14: seed null). Not covered here: the image adjustments (FR-001), which need a project
// with adjustments other than the reference ones.
// Public C API (loomora_path.h) only. Expected values come from the contract and the data model, not from the
// implementation.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../format/fs_test_util.hpp"
#include "fixtures/reference_project.hpp"

namespace {

namespace fx = path_reference;

const std::uint32_t kLines = 12;
const std::uint64_t kAvailableBytes = 512ull * 1024ull * 1024ull; // the 2500 x 2500 canvas fits (D9)
const std::uint64_t kLowBytes = 32ull * 1024ull * 1024ull;        // the standard canvas (about 56 MB) does not fit

// The reference project with 24 nails, saved to `path` and opened.
loomora_project *open_project(const std::string &path, fx::Ids *ids) {
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, fx::kSmallNailCount, ids) == 0);
    const int32_t saved = fx::save_project(editor, path.c_str());
    loomora_editor_close(editor);
    REQUIRE(saved == 0);

    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, &project, &report);
    loomora_report_free(report);
    REQUIRE(rc == 0);
    REQUIRE(project != nullptr);
    return project;
}

// The request of data-model.md (request table): error threshold 0, so that the line limit ends the run.
std::string request_json(const fx::Ids &ids, const char *resolution, uint32_t lines) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) + "]," +
           "\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\",\"engine\":\"auto\"," +
           "\"line_count\":" + fx::uint_text(lines) + ",\"max_length_m\":300,\"error_threshold_pct\":0," +
           "\"transparency\":0.6,\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"" + resolution +
           "\",\"start_nail\":null}";
}

// A 64 x 64 opaque RGBA8 target: a grey gradient.
std::vector<std::uint8_t> target_pixels() {
    const std::uint32_t side = 64;
    std::vector<std::uint8_t> rgba(side * side * 4);
    for (std::uint32_t y = 0; y < side; ++y) {
        for (std::uint32_t x = 0; x < side; ++x) {
            const std::uint8_t v = static_cast<std::uint8_t>((x + y) * 255 / (2 * (side - 1)));
            std::uint8_t *p = &rgba[(y * side + x) * 4];
            p[0] = v;
            p[1] = v;
            p[2] = v;
            p[3] = 255;
        }
    }
    return rgba;
}

loomora_path_job *create_job(const loomora_project *project, const std::string &json, uint64_t available) {
    const std::vector<std::uint8_t> target = target_pixels();
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, json.c_str(), &target[0], 64, 64, available, &job) == 0);
    REQUIRE(job != nullptr);
    return job;
}

loomora_path_progress progress_of(const loomora_path_job *job) {
    loomora_path_progress out = loomora_path_progress();
    REQUIRE(loomora_path_job_progress(job, &out) == 0);
    return out;
}

std::vector<loomora_step> steps_of(const loomora_path_job *job) {
    const int64_t count = loomora_path_job_step_count(job);
    REQUIRE(count >= 0);
    std::vector<loomora_step> out(static_cast<std::size_t>(count));
    if (count > 0)
        REQUIRE(loomora_path_job_read_steps(job, 0, out.size(), &out[0]) == count);
    return out;
}

void same_progress(const loomora_path_progress &a, const loomora_path_progress &b) {
    REQUIRE(a.phase == b.phase);
    REQUIRE(a.stop_reason == b.stop_reason);
    REQUIRE(a.lines == b.lines);
    REQUIRE(a.length_mm == b.length_mm);
    REQUIRE(a.error_percent == b.error_percent);
    REQUIRE(a.level == b.level);
    REQUIRE(a.canvas_w == b.canvas_w);
    REQUIRE(a.canvas_h == b.canvas_h);
}

void same_steps(const std::vector<loomora_step> &a, const std::vector<loomora_step> &b) {
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("step " << i);
        REQUIRE(a[i].nail == b[i].nail);
        REQUIRE(a[i].spool_index == b[i].spool_index);
        REQUIRE(a[i].rotation == b[i].rotation);
        REQUIRE(a[i].type == b[i].type);
        REQUIRE(a[i].level == b[i].level);
    }
}

} // namespace

TEST_CASE("path determinism: the same request twice gives the same steps and progress", "[path]") {
    fstest::ScratchDir dir("path-determinism-twice");
    fx::Ids ids;
    loomora_project *project = open_project(dir.file("twice.loomora"), &ids);
    const std::string json = request_json(ids, "standard", kLines);

    loomora_path_job *first = create_job(project, json, kAvailableBytes);
    loomora_path_job *second = create_job(project, json, kAvailableBytes);
    REQUIRE(loomora_path_job_advance(first, kLines, nullptr, nullptr) == 0);
    REQUIRE(loomora_path_job_advance(second, kLines, nullptr, nullptr) == 0);

    same_progress(progress_of(first), progress_of(second));
    same_steps(steps_of(first), steps_of(second));
    CHECK(progress_of(first).lines == kLines);

    loomora_path_job_free(first);
    loomora_path_job_free(second);
    loomora_project_close(project);
}

TEST_CASE("path determinism: the chunk size of the advance calls does not change the result", "[path]") {
    fstest::ScratchDir dir("path-determinism-chunks");
    fx::Ids ids;
    loomora_project *project = open_project(dir.file("chunks.loomora"), &ids);
    const std::string json = request_json(ids, "standard", kLines);

    // One call for all the lines.
    loomora_path_job *whole = create_job(project, json, kAvailableBytes);
    REQUIRE(loomora_path_job_advance(whole, kLines, nullptr, nullptr) == 0);

    // Chunks of 5 lines, until the job is finished (bounded: the line limit is reached in a few calls).
    loomora_path_job *chunked = create_job(project, json, kAvailableBytes);
    for (int calls = 0; calls < 100 && progress_of(chunked).phase != 2u; ++calls)
        REQUIRE(loomora_path_job_advance(chunked, 5, nullptr, nullptr) == 0);

    same_progress(progress_of(whole), progress_of(chunked));
    same_steps(steps_of(whole), steps_of(chunked));

    loomora_path_job_free(whole);
    loomora_path_job_free(chunked);
    loomora_project_close(project);
}

TEST_CASE("path determinism: a lower level under a memory limit gives the steps of a run at that level", "[path]") {
    fstest::ScratchDir dir("path-determinism-memory");
    fx::Ids ids;
    loomora_project *project = open_project(dir.file("memory.loomora"), &ids);

    // Requested at standard, with memory for the low memory canvas only: the job uses low_memory (level 2).
    loomora_path_job *limited = create_job(project, request_json(ids, "standard", kLines), kLowBytes);
    REQUIRE(loomora_path_job_advance(limited, kLines, nullptr, nullptr) == 0);
    const loomora_path_progress used = progress_of(limited);
    CHECK(used.level == 2u);
    CHECK(used.canvas_w < 2500u);

    // Requested directly at low_memory, with ample memory.
    loomora_path_job *direct = create_job(project, request_json(ids, "low_memory", kLines), kAvailableBytes);
    REQUIRE(loomora_path_job_advance(direct, kLines, nullptr, nullptr) == 0);

    same_progress(used, progress_of(direct));
    same_steps(steps_of(limited), steps_of(direct));

    loomora_path_job_free(limited);
    loomora_path_job_free(direct);
    loomora_project_close(project);
}
