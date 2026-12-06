// Path computation, job stop (spec 006, T066, FR-005, FR-007, FR-017; data-model.md, "Stop conditions"): a callback
// that returns non-zero at line k cancels the run with LOOMORA_ERR_CANCELLED, keeps exactly the k lines drawn, and
// stops the job (phase stopped, stop reason user); a callback that always returns 0 runs to the line limit; a run
// that draws no line has no step record. A spool shorter than max_length_m stops the run at the spool's length.
// Public C API (loomora_path.h) only. Expected values come from the contract and the data model, not from the
// implementation. The callback runs after each preparation block, with 0 lines, and after each line
// (contracts/c-api-path.md), so a cancel can also come before the first line, during the preparation (FR-007).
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

// What the callback saw, and the line at which it returns non-zero (0: never).
struct CallLog {
    std::vector<std::uint64_t> done;
    std::vector<std::uint64_t> total;
    std::uint64_t cancel_at;
};

int32_t log_progress(void *user, uint64_t done, uint64_t total) {
    CallLog *log = static_cast<CallLog *>(user);
    log->done.push_back(done);
    log->total.push_back(total);
    return log->cancel_at != 0 && done == log->cancel_at ? 1 : 0;
}

// The reference project with 24 nails (or `nails`), saved to `path` and opened. When short_spool_mm is not 0, one
// more spool of that available length is added, and its id is returned in *spool (otherwise the reference spool).
loomora_project *open_project(const std::string &path, fx::Ids *ids, std::uint32_t short_spool_mm, uint32_t *spool,
                              std::uint32_t nails = fx::kSmallNailCount) {
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, nails, ids) == 0);
    *spool = ids->spool;
    if (short_spool_mm != 0) {
        const std::string json = "{\"name\":\"Short\",\"color\":\"#101010\",\"opacity\":0.6,\"diameter_mm\":0.2,"
                                 "\"available_length_mm\":" + std::to_string(short_spool_mm) + "}";
        REQUIRE(loomora_editor_add_spool(editor, json.c_str(), spool) == 0);
    }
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

// The request of data-model.md (request table) on the reference project, on the CPU engine (Auto takes the GPU
// when it is usable, spec 009), error threshold 0 so that only the line limit, the length or the safety stop can
// end the run.
std::string request_json(const fx::Ids &ids, uint32_t spool, uint32_t lines, uint32_t max_length_m) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(spool) + "]," +
           "\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\",\"engine\":\"cpu\"," +
           "\"line_count\":" + fx::uint_text(lines) + ",\"max_length_m\":" + fx::uint_text(max_length_m) +
           ",\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,\"contrast\":0," +
           "\"resolution\":\"standard\",\"start_nail\":null}";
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

loomora_path_job *create_job(const loomora_project *project, const std::string &json) {
    const std::vector<std::uint8_t> target = target_pixels();
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, json.c_str(), &target[0], 64, 64, kAvailableBytes, &job) == 0);
    REQUIRE(job != nullptr);
    return job;
}

loomora_path_progress progress_of(const loomora_path_job *job) {
    loomora_path_progress out = loomora_path_progress();
    REQUIRE(loomora_path_job_progress(job, &out) == 0);
    return out;
}

// The steps as the caller reads them: the count, then every record.
std::vector<loomora_step> steps_of(const loomora_path_job *job) {
    const int64_t count = loomora_path_job_step_count(job);
    REQUIRE(count >= 0);
    std::vector<loomora_step> out(static_cast<std::size_t>(count));
    if (count > 0)
        REQUIRE(loomora_path_job_read_steps(job, 0, out.size(), &out[0]) == count);
    return out;
}

// Returns 1 at every call: the first call, the preparation block with 0 lines, asks the job to stop.
int32_t stop_at_once(void *user, uint64_t done, uint64_t total) {
    CallLog *log = static_cast<CallLog *>(user);
    log->done.push_back(done);
    log->total.push_back(total);
    return 1;
}

// Returns 1 at the second call: with several preparation blocks, the second call is the second block (0 lines).
int32_t stop_at_second_call(void *user, uint64_t done, uint64_t total) {
    CallLog *log = static_cast<CallLog *>(user);
    log->done.push_back(done);
    log->total.push_back(total);
    return log->done.size() == 2 ? 1 : 0;
}

} // namespace

TEST_CASE("path job stop: a callback returning 1 at line k keeps exactly the k lines drawn", "[path]") {
    fstest::ScratchDir dir("path-job-stop");
    fx::Ids ids;
    uint32_t spool = 0;
    loomora_project *project = open_project(dir.file("stop.loomora"), &ids, 0, &spool);
    const std::string json = request_json(ids, spool, kLines, 300);

    // k = 1 is the first line: the stop is not confused with the zero-line case.
    const uint64_t k = GENERATE(1u, 4u, 11u);
    INFO("stop at line " << k);
    loomora_path_job *job = create_job(project, json);

    CallLog log;
    log.cancel_at = k;
    CHECK(loomora_path_job_advance(job, kLines, log_progress, &log) == LOOMORA_ERR_CANCELLED);

    // k + 1 calls: the preparation block (one block for 24 nails, research D6) with 0 lines, then one per line,
    // with the line limit as total; the lines drawn stay.
    REQUIRE(log.done.size() == k + 1u);
    for (std::size_t i = 0; i < log.done.size(); ++i) {
        CHECK(log.done[i] == i);
        CHECK(log.total[i] == kLines);
    }
    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 3u);       // stopped
    CHECK(p.stop_reason == 5u); // user
    CHECK(p.lines == k);
    CHECK(p.length_mm > 0.0);

    // The steps are readable: a start record, then one segment per line.
    const std::vector<loomora_step> steps = steps_of(job);
    REQUIRE(steps.size() == k + 1u);
    CHECK(steps[0].type == 1);
    for (std::size_t i = 1; i < steps.size(); ++i)
        CHECK(steps[i].type == 0);

    // A stopped job is not resumed: advance returns 0, calls nothing and changes nothing.
    CHECK(loomora_path_job_advance(job, kLines, log_progress, &log) == 0);
    CHECK(log.done.size() == k + 1u);
    CHECK(progress_of(job).lines == k);
    CHECK(loomora_path_job_step_count(job) == static_cast<int64_t>(k + 1u));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job stop: a stop on the first preparation callback draws no line", "[path]") {
    fstest::ScratchDir dir("path-job-prepare-stop");
    fx::Ids ids;
    uint32_t spool = 0;
    loomora_project *project = open_project(dir.file("prepare.loomora"), &ids, 0, &spool);
    loomora_path_job *job = create_job(project, request_json(ids, spool, kLines, 300));

    // The 24 nails make 276 pairs, one preparation block: its callback (0 lines) is the first one and asks the
    // stop. The run (the greedy) is never reached, so no line callback is made.
    CallLog log;
    CHECK(loomora_path_job_advance(job, kLines, stop_at_once, &log) == LOOMORA_ERR_CANCELLED);
    REQUIRE(log.done.size() == 1u);
    CHECK(log.done[0] == 0u);
    CHECK(log.total[0] == kLines);

    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 3u);            // stopped
    CHECK(p.stop_reason == 5u);      // user
    CHECK(p.lines == 0u);            // no line drawn
    CHECK(p.length_mm == 0.0);
    CHECK(p.error_percent == 100.0); // E = E0 before any line
    CHECK(loomora_path_job_step_count(job) == 0);

    // A stopped job is not resumed: advance returns 0 and calls nothing.
    CHECK(loomora_path_job_advance(job, kLines, stop_at_once, &log) == 0);
    CHECK(log.done.size() == 1u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job stop: a callback that always returns 0 runs to the line limit", "[path]") {
    fstest::ScratchDir dir("path-job-run");
    fx::Ids ids;
    uint32_t spool = 0;
    loomora_project *project = open_project(dir.file("run.loomora"), &ids, 0, &spool);
    loomora_path_job *job = create_job(project, request_json(ids, spool, kLines, 300));

    CallLog log;
    log.cancel_at = 0;
    CHECK(loomora_path_job_advance(job, kLines, log_progress, &log) == 0);

    // The preparation block (0 lines) comes first, then the lines 1 to kLines.
    REQUIRE(log.done.size() == kLines + 1u);
    for (std::size_t i = 0; i < log.done.size(); ++i) {
        CHECK(log.done[i] == i);
        CHECK(log.total[i] == kLines);
    }
    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 2u);       // finished
    CHECK(p.stop_reason == 1u); // line_limit
    CHECK(p.lines == kLines);
    CHECK(steps_of(job).size() == kLines + 1u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job stop: a run that draws no line has no step record", "[path]") {
    fstest::ScratchDir dir("path-job-zero");
    fx::Ids ids;
    uint32_t spool = 0;
    loomora_project *project = open_project(dir.file("zero.loomora"), &ids, 0, &spool);
    loomora_path_job *job = create_job(project, request_json(ids, spool, kLines, 300));

    // Before any advance, and for an advance of zero lines, nothing is drawn and the callback is not called.
    CallLog log;
    log.cancel_at = 1;
    CHECK(loomora_path_job_step_count(job) == 0);
    CHECK(loomora_path_job_advance(job, 0, log_progress, &log) == 0);
    CHECK(log.done.empty());
    const loomora_path_progress p = progress_of(job);
    CHECK(p.lines == 0u);
    CHECK(p.length_mm == 0.0);
    CHECK(loomora_path_job_step_count(job) == 0);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job stop: a spool shorter than max_length_m stops at the spool's length", "[path]") {
    fstest::ScratchDir dir("path-job-spool");
    fx::Ids ids;
    uint32_t spool = 0;
    // A 1 m spool; the request allows 300 m, so the run is capped by the spool (FR-005, Assumptions).
    loomora_project *project = open_project(dir.file("spool.loomora"), &ids, 1000, &spool);
    loomora_path_job *job = create_job(project, request_json(ids, spool, 200, 300));

    CHECK(loomora_path_job_advance(job, 200, nullptr, nullptr) == 0);
    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 2u);       // finished
    CHECK(p.stop_reason == 2u); // length_limit
    CHECK(p.length_mm > 0.0);
    CHECK(p.length_mm <= 1000.0 + 1e-6);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job stop: a stop on the second preparation block of a multi-block preparation draws no line",
          "[path]") {
    fstest::ScratchDir dir("path-job-blocks");
    fx::Ids ids;
    uint32_t spool = 0;
    // 100 nails make 4950 unordered pairs, more than one block of 4096 pairs (job.cpp, kChunkPairs): two calls.
    loomora_project *project = open_project(dir.file("blocks.loomora"), &ids, 0, &spool, 100);
    const std::string json = request_json(ids, spool, kLines, 300);

    // No stop: one block is prepared per advance call, so the first call returns after the first block (0 lines)
    // and the second call prepares the last block (0 lines) and then draws the lines.
    loomora_path_job *job = create_job(project, json);
    CallLog log;
    log.cancel_at = 0;
    CHECK(loomora_path_job_advance(job, kLines, log_progress, &log) == 0);
    REQUIRE(log.done.size() == 1u);
    CHECK(log.done[0] == 0u);
    CHECK(progress_of(job).phase == 0u); // prepare
    CHECK(loomora_path_job_advance(job, kLines, log_progress, &log) == 0);
    REQUIRE(log.done.size() == kLines + 2u);
    CHECK(log.done[1] == 0u);
    CHECK(log.done[2] == 1u);
    CHECK(progress_of(job).lines == kLines);
    loomora_path_job_free(job);

    // A stop returned on the second preparation call: the run is never reached, no line is drawn.
    job = create_job(project, json);
    CallLog stop_log;
    CHECK(loomora_path_job_advance(job, kLines, stop_at_second_call, &stop_log) == 0);
    REQUIRE(stop_log.done.size() == 1u);
    CHECK(loomora_path_job_advance(job, kLines, stop_at_second_call, &stop_log) == LOOMORA_ERR_CANCELLED);
    REQUIRE(stop_log.done.size() == 2u);
    CHECK(stop_log.done[0] == 0u);
    CHECK(stop_log.done[1] == 0u);
    CHECK(stop_log.total[1] == kLines);

    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 3u);       // stopped
    CHECK(p.stop_reason == 5u); // user
    CHECK(p.lines == 0u);       // no line drawn
    CHECK(p.length_mm == 0.0);
    CHECK(loomora_path_job_step_count(job) == 0);

    loomora_path_job_free(job);
    loomora_project_close(project);
}
