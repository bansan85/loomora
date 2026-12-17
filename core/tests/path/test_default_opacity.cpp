// Path computation, the default spool opacity (spec 006, ADR 0040): a spool added without an opacity takes 0.1, and a
// photographic run with it draws a string on a grey picture. Public C API (loomora_path.h) only. The expected
// result comes from the behaviour the spec asks for (a picture with grey tones gets a path), not from the code.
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

const uint32_t kNails = 24;
const std::uint8_t kGrey = 60; // a flat dark grey
const uint32_t kLines = 12;
const uint32_t kPhaseFinished = 2;
const int kMaxCalls = 1000;
const uint64_t kAvailableBytes = 512ull * 1024ull * 1024ull; // the 2500 x 2500 canvas fits (D9)

// A 64 x 64 opaque RGBA8 target of one grey value.
std::vector<std::uint8_t> grey_pixels(std::uint8_t value) {
    const std::uint32_t side = 64;
    std::vector<std::uint8_t> rgba(side * side * 4);
    for (std::size_t p = 0; p < side * side; ++p) {
        rgba[4 * p] = value;
        rgba[4 * p + 1] = value;
        rgba[4 * p + 2] = value;
        rgba[4 * p + 3] = 255;
    }
    return rgba;
}

// The photographic request of data-model.md on the spool `spool`, on the CPU engine, the first nail of the layout.
std::string request_json(const fx::Ids &ids, uint32_t spool) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(spool) + "]," +
           "\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\",\"engine\":\"cpu\"," +
           "\"line_count\":" + fx::uint_text(kLines) + ",\"max_length_m\":300,\"error_threshold_pct\":1," +
           "\"contrast\":0,\"resolution\":\"standard\",\"start_nail\":null}";
}

// Runs the job until it finishes and returns the progress of the end of the run.
loomora_path_progress run_to_end(const loomora_project *project, const std::string &json) {
    const std::vector<std::uint8_t> target = grey_pixels(kGrey);
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, json.c_str(), &target[0], 64, 64, kAvailableBytes, &job) == 0);
    REQUIRE(job != nullptr);

    loomora_path_progress p = loomora_path_progress();
    for (int call = 0; call < kMaxCalls; ++call) {
        REQUIRE(loomora_path_job_advance(job, kLines, nullptr, nullptr) == 0);
        REQUIRE(loomora_path_job_progress(job, &p) == 0);
        if (p.phase >= kPhaseFinished)
            break;
    }
    loomora_path_job_free(job);
    return p;
}

} // namespace

TEST_CASE("path: a new spool draws a line on a grey picture", "[path]") {
    fstest::ScratchDir dir("path-default-opacity");
    loomora_editor *editor = nullptr;
    REQUIRE(loomora_editor_create(fx::project_random(), "Default opacity", fx::kCreatedAt, &editor) == 0);
    fx::Ids ids;
    REQUIRE(fx::add_items(editor, kNails, &ids) == 0);
    REQUIRE(fx::set_compute(editor, ids) == 0);

    // The spool has no opacity member: it takes the default.
    uint32_t spool = 0;
    REQUIRE(loomora_editor_add_spool(editor, "{\"name\":\"New spool\",\"color\":\"#000000\",\"diameter_mm\":0.2}",
                                     &spool) == 0);
    REQUIRE(fx::save_project(editor, dir.file("default.loomora").c_str()) == 0);
    loomora_editor_close(editor);

    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(dir.file("default.loomora").c_str(), nullptr, nullptr, &project,
                                                 &report);
    loomora_report_free(report);
    REQUIRE(rc == 0);
    REQUIRE(project != nullptr);

    const loomora_path_progress p = run_to_end(project, request_json(ids, spool));
    loomora_project_close(project);

    CHECK(p.phase == kPhaseFinished);
    CHECK(p.lines > 0u);
}
