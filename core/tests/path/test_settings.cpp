// Path computation, settings (spec 006, T071, FR-011, FR-013; research D14): the settings object of a result reports
// the level used and the stop reason exactly as the progress does, for a run that uses a lower level (memory case);
// its keys are those of research D14, in that order, and nothing else (the key list of core/src/c_api_path.cpp).
// Public C API (loomora_path.h) and the settings object as JSON text. Expected values come from research D14 and
// data-model.md, not from the implementation.
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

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
const std::uint64_t kLowBytes = 32ull * 1024ull * 1024ull; // the standard canvas (about 56 MB) does not fit

// The keys of the settings object (research D14), in the order of the research.
const char *const kSettingsKeys[] = {
    "algorithm",        "algorithm_version", "mode",         "engine", "engine_requested", "resolution",    "resolution_used",
    "pixels_per_string", "opacity",          "contrast",    "string_diameter_mm", "line_limit", "max_length_m",
    "error_threshold_pct", "min_step_mm",    "start_nail",  "start_rotation", "seed",          "stop_reason",
    "lines",            "length_mm",         "initial_error", "final_error",  "clipper2_commit", "backend_version"};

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

// The request of data-model.md on the reference project, on the CPU engine (Auto takes the GPU when it is usable,
// spec 009).
std::string request_json(const fx::Ids &ids, uint32_t lines) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) + "]," +
           "\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\",\"engine\":\"cpu\"," +
           "\"line_count\":" + fx::uint_text(lines) + ",\"max_length_m\":300,\"error_threshold_pct\":0," +
           "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\"," +
           "\"start_nail\":null}";
}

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

} // namespace

TEST_CASE("path settings: a run at a lower level reports the level used and the stop reason as the progress does",
          "[path]") {
    fstest::ScratchDir dir("path-settings-memory");
    fx::Ids ids;
    loomora_project *project = open_project(dir.file("settings.loomora"), &ids);

    const std::vector<std::uint8_t> target = target_pixels();
    loomora_path_job *job = nullptr;
    const std::string json = request_json(ids, kLines);
    REQUIRE(loomora_path_job_create(project, json.c_str(), &target[0], 64, 64, kLowBytes, &job) == 0);
    REQUIRE(job != nullptr);
    REQUIRE(loomora_path_job_advance(job, kLines, nullptr, nullptr) == 0);

    loomora_path_progress progress = loomora_path_progress();
    REQUIRE(loomora_path_job_progress(job, &progress) == 0);
    REQUIRE(progress.level == 2u);       // low_memory, the requested level being standard
    REQUIRE(progress.stop_reason == 1u); // line_limit
    REQUIRE(progress.lines == kLines);

    // The settings object: a size query, then the copy.
    const int64_t size = loomora_path_job_settings(job, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> buf(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_settings(job, &buf[0], buf.size()) == size);

    rapidjson::Document doc;
    doc.Parse(&buf[0]);
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.IsObject());

    // The keys of research D14, and no others.
    const std::size_t key_count = sizeof kSettingsKeys / sizeof kSettingsKeys[0];
    CHECK(doc.MemberCount() == key_count);
    for (std::size_t i = 0; i < key_count; ++i) {
        INFO("key " << kSettingsKeys[i]);
        CHECK(doc.HasMember(kSettingsKeys[i]));
    }

    // The level and the stop reason, as the progress gives them.
    CHECK(std::string(doc["resolution"].GetString()) == "standard");      // requested
    CHECK(std::string(doc["resolution_used"].GetString()) == "low_memory"); // used (memory case)
    CHECK(doc["pixels_per_string"].GetDouble() == 0.5);
    CHECK(std::string(doc["stop_reason"].GetString()) == "line_limit");
    CHECK(doc["lines"].GetUint64() == progress.lines);
    CHECK(doc["line_limit"].GetUint() == kLines);

    loomora_path_job_free(job);
    loomora_project_close(project);
}
