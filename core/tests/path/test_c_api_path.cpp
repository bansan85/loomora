// The US1 subset of the path computation C API (T049, FR-008, FR-009): create, free, advance, progress, step_count,
// read_steps, preview, thumbnail_png, settings and result_json, against contracts/c-api-path.md.
//
// The expected values are those of the contract text, of research D8, D10, D14 and D15, and of data-model.md (the
// stop conditions, the memory estimate, the request table), not of an implementation. Where a value is derived from
// one of these texts, the check says which one. Fails until T053 (the functions are declared in loomora_path.h but
// not yet implemented, so the link fails).
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../format/fs_test_util.hpp"
#include "fixtures/reference_project.hpp"

static_assert(sizeof(loomora_path_progress) == 48, "loomora_path_progress is 48 bytes (contract, Progress and output)");

namespace {

const std::uint32_t kTargetSide = 512;      // the target raster of the reference project (fixture, image)
const std::uint64_t kAvailableBytes = 1024ull * 1024ull * 1024ull; // the standard level fits (D9)
const std::uint32_t kCanvasSide = 2500;     // 500 mm at 0.2 mm per pixel, the standard level (data-model, memory)
const char kName[] = "Reference path";      // result_name of the reference compute.json (fixture)

// The keys of the settings object (research D14), in the order of the research.
const char *const kSettingsKeys[] = {
    "algorithm",     "algorithm_version", "mode",           "engine",           "resolution",     "resolution_used",
    "pixels_per_string", "transparency",  "contrast",       "string_diameter_mm", "line_limit",   "max_length_m",
    "error_threshold_pct", "min_step_mm", "start_nail",     "start_rotation",   "seed",           "stop_reason",
    "lines",         "length_mm",         "initial_error",  "final_error",      "clipper2_commit", "backend_version"};

// What the progress callback saw: done counts in call order, the total of the last call, and the done value at
// which the callback asks to stop (0: never).
struct CallLog {
    std::vector<std::uint64_t> done;
    std::uint64_t total;
    std::uint64_t cancel_at;
    CallLog() : total(0), cancel_at(0) {}
};

int32_t record_progress(void *user, std::uint64_t done, std::uint64_t total) {
    CallLog *log = static_cast<CallLog *>(user);
    log->done.push_back(done);
    log->total = total;
    return (log->cancel_at != 0 && done == log->cancel_at) ? 1 : 0;
}

// The gradient of the reference target as RGBA8, top row first: red from left to right, green from top to bottom,
// blue 128, alpha 255 (fixture, make_gradient_png).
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

// A request (the compute_path members of data-model.md, request table) on the reference project. Engine auto,
// strategy sequential, algorithm greedy, mode photo; error threshold 0 so that the line limit is the stop condition.
std::string request_json(const path_reference::Ids &ids, unsigned line_count) {
    return "{\"frame\":" + path_reference::uint_text(ids.frame) + ",\"layout\":" + path_reference::uint_text(ids.layout) +
           ",\"image\":" + path_reference::uint_text(ids.image) + ",\"spools\":[" +
           path_reference::uint_text(ids.spool) + "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":" +
           path_reference::uint_text(line_count) +
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"transparency\":0.6,\"string_diameter_mm\":0.2,"
           "\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"auto\",\"strategy\":\"sequential\","
           "\"start_nail\":null}";
}

// Builds the reference project with `nails` nails, saves it to `path` and opens it read-only.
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

// Creates a job of `line_count` lines on the project with the 512 px gradient as target and 1 GiB available.
int32_t create_job(const loomora_project *project, const path_reference::Ids &ids, unsigned line_count,
                   loomora_path_job **job) {
    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    return loomora_path_job_create(project, request_json(ids, line_count).c_str(), &target[0], kTargetSide,
                                   kTargetSide, kAvailableBytes, job);
}

loomora_path_progress progress_of(const loomora_path_job *job) {
    loomora_path_progress p;
    std::memset(&p, 0, sizeof p);
    REQUIRE(loomora_path_job_progress(job, &p) == 0);
    return p;
}

// Advances the job to its end (the stop condition), with a callback that never cancels.
void run_to_end(loomora_path_job *job) {
    CallLog log;
    REQUIRE(loomora_path_job_advance(job, 100000, record_progress, &log) == 0);
}

// The settings object text, by the two-call size query (NUL-terminated buffer).
std::string settings_text(const loomora_path_job *job) {
    const int64_t n = loomora_path_job_settings(job, nullptr, 0);
    REQUIRE(n > 0);
    std::vector<char> buf(static_cast<std::size_t>(n) + 1u);
    REQUIRE(loomora_path_job_settings(job, &buf[0], buf.size()) == n);
    REQUIRE(buf[static_cast<std::size_t>(n)] == '\0');
    return std::string(&buf[0], static_cast<std::size_t>(n));
}

// The result object text, by the two-call size query (NUL-terminated buffer).
std::string result_text(const loomora_path_job *job, const char *name, const char *created_at) {
    const int64_t n = loomora_path_job_result_json(job, name, created_at, nullptr, 0, nullptr, 0);
    REQUIRE(n > 0);
    std::vector<char> buf(static_cast<std::size_t>(n) + 1u);
    REQUIRE(loomora_path_job_result_json(job, name, created_at, &buf[0], buf.size(), nullptr, 0) == n);
    REQUIRE(buf[static_cast<std::size_t>(n)] == '\0');
    return std::string(&buf[0], static_cast<std::size_t>(n));
}

} // namespace

TEST_CASE("the path API version is 1", "[path]") {
    CHECK(loomora_path_api_version() == 1u);
}

TEST_CASE("the progress struct is 48 bytes", "[path]") {
    CHECK(sizeof(loomora_path_progress) == 48);
}

TEST_CASE("NULL pointers give LOOMORA_ERR_INVALID", "[path]") {
    fstest::ScratchDir dir("path-api-null");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    const std::string request = request_json(ids, 10);
    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    const char created[] = "2026-11-25T09:00:00Z";

    loomora_path_job *job = nullptr;
    CHECK(loomora_path_job_create(nullptr, request.c_str(), &target[0], kTargetSide, kTargetSide, kAvailableBytes,
                                  &job) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_create(project, nullptr, &target[0], kTargetSide, kTargetSide, kAvailableBytes, &job) ==
          LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_create(project, request.c_str(), nullptr, kTargetSide, kTargetSide, kAvailableBytes,
                                  &job) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide, kAvailableBytes,
                                  nullptr) == LOOMORA_ERR_INVALID);

    REQUIRE(create_job(project, ids, 10, &job) == 0);
    REQUIRE(job != nullptr);
    CallLog log;
    loomora_path_progress progress;
    loomora_step step;
    uint32_t w = 0, h = 0;
    CHECK(loomora_path_job_advance(nullptr, 1, record_progress, &log) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_progress(nullptr, &progress) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_progress(job, nullptr) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_step_count(nullptr) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_read_steps(nullptr, 0, 1, &step) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_preview(nullptr, 256, nullptr, 0, &w, &h) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_thumbnail_png(nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_settings(nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_result_json(nullptr, kName, created, nullptr, 0, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_result_json(job, nullptr, created, nullptr, 0, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_path_job_result_json(job, kName, nullptr, nullptr, 0, nullptr, 0) == LOOMORA_ERR_INVALID);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("a job copies the project: the project can be closed after create", "[path]") {
    fstest::ScratchDir dir("path-api-copy");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    loomora_project_close(project);

    run_to_end(job);
    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 2u);
    CHECK(loomora_path_job_step_count(job) == 11);
    loomora_path_job_free(job);
}

TEST_CASE("a new job is in the prepare phase, with no steps, at the standard level", "[path]") {
    fstest::ScratchDir dir("path-api-new");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    REQUIRE(job != nullptr);

    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 0u);          // prepare (data-model, state machine)
    CHECK(p.stop_reason == 0u);    // none
    CHECK(p.lines == 0u);
    CHECK(p.level == 0u);          // standard: the requested level fits 1 GiB (D9)
    CHECK(p.canvas_w == kCanvasSide); // 500 mm / 0.2 mm (data-model, memory estimate)
    CHECK(p.canvas_h == kCanvasSide);
    CHECK(loomora_path_job_step_count(job) == 0); // lines + 1 when a line exists, else 0 (contract)
    CHECK(loomora_path_job_read_steps(job, 0, 16, nullptr) == 0);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("advance runs at most max_lines lines, then the line limit finishes the job", "[path]") {
    fstest::ScratchDir dir("path-api-advance");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);

    CallLog log;
    REQUIRE(loomora_path_job_advance(job, 3, record_progress, &log) == 0);
    loomora_path_progress p = progress_of(job);
    CHECK(p.lines <= 3u);
    CHECK(p.phase != 2u); // not finished yet: the line limit is 10

    REQUIRE(loomora_path_job_advance(job, 100, record_progress, &log) == 0);
    p = progress_of(job);
    CHECK(p.phase == 2u);       // finished
    CHECK(p.stop_reason == 1u); // line_limit (data-model, stop conditions, first in order)
    CHECK(p.lines == 10u);
    CHECK(loomora_path_job_step_count(job) == 11); // lines + 1
    CHECK(p.length_mm > 0.0);
    CHECK(p.error_percent >= 0.0);
    CHECK(p.error_percent <= 100.0);

    // cb is called after each preparation block (with 0 lines), then after each line (contract). The 24 nails of the
    // reference project make 276 pairs, which fit in one block of 4096 pairs (research D6): the first call has done 0,
    // then done counts 1 to 10 in order. The total is the line count.
    REQUIRE(log.done.size() == 11u);
    for (std::size_t i = 0; i < log.done.size(); ++i)
        CHECK(log.done[i] == i);
    CHECK(log.total == 10u);

    // Advancing a finished job returns 0 and does nothing (contract).
    REQUIRE(loomora_path_job_advance(job, 100, record_progress, &log) == 0);
    CHECK(progress_of(job).lines == 10u);
    CHECK(log.done.size() == 11u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("a cancelled advance returns LOOMORA_ERR_CANCELLED and keeps the lines", "[path]") {
    fstest::ScratchDir dir("path-api-cancel");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);

    CallLog log;
    log.cancel_at = 3; // the callback returns non-zero after the third line
    CHECK(loomora_path_job_advance(job, 100, record_progress, &log) == LOOMORA_ERR_CANCELLED);
    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 3u);       // stopped
    CHECK(p.stop_reason == 5u); // user
    CHECK(p.lines == 3u);       // the lines drawn stay
    CHECK(loomora_path_job_step_count(job) == 4);

    // A stopped job is not resumed: advance returns 0 and does nothing (contract).
    CHECK(loomora_path_job_advance(job, 100, record_progress, &log) == 0);
    CHECK(progress_of(job).lines == 3u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("read_steps: a start record, then the segments, on spool 0 and level 0", "[path]") {
    fstest::ScratchDir dir("path-api-steps");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);

    const int64_t n = loomora_path_job_step_count(job);
    REQUIRE(n == 11);
    CHECK(loomora_path_job_read_steps(job, 0, static_cast<std::size_t>(n), nullptr) == n); // size query
    std::vector<loomora_step> steps(static_cast<std::size_t>(n));
    REQUIRE(loomora_path_job_read_steps(job, 0, steps.size(), &steps[0]) == n);
    CHECK(steps[0].type == 1); // start
    for (std::size_t i = 0; i < steps.size(); ++i) {
        if (i > 0)
            CHECK(steps[i].type == 0); // segment
        CHECK(steps[i].spool_index == 0u); // D10: spool 0
        CHECK(steps[i].level == 0u);       // D10: level 0
        CHECK(steps[i].rotation <= 1u);    // 0 CW, 1 CCW
        CHECK(steps[i].nail < path_reference::kSmallNailCount); // nail ids of the layout (fixture: ids 0 to 23)
    }

    // A window from `first`, at most `count` steps.
    std::vector<loomora_step> window(4);
    REQUIRE(loomora_path_job_read_steps(job, 5, 4, &window[0]) == 4);
    for (std::size_t i = 0; i < window.size(); ++i) {
        CHECK(window[i].nail == steps[5 + i].nail);
        CHECK(window[i].rotation == steps[5 + i].rotation);
        CHECK(window[i].type == steps[5 + i].type);
    }
    CHECK(loomora_path_job_read_steps(job, 9, 100, &window[0]) == 2); // steps 9 and 10 only
    CHECK(loomora_path_job_read_steps(job, 11, 4, &window[0]) == 0); // past the end

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("preview: RGBA8 on white, the longer side at most max_side", "[path]") {
    fstest::ScratchDir dir("path-api-preview");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);

    uint32_t w = 0, h = 0;
    const int64_t n = loomora_path_job_preview(job, 256, nullptr, 0, &w, &h); // size query: count and size
    REQUIRE(n > 0);
    CHECK(n == static_cast<int64_t>(4u * w * h));
    CHECK(w > 0u);
    CHECK(h > 0u);
    CHECK((w > h ? w : h) <= 256u);
    CHECK(w == h); // the frame is square (500 mm by 500 mm)

    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(n));
    uint32_t w2 = 0, h2 = 0;
    REQUIRE(loomora_path_job_preview(job, 256, &rgba[0], rgba.size(), &w2, &h2) == n);
    CHECK(w2 == w);
    CHECK(h2 == h);
    bool opaque = true; // drawn on white: every pixel is opaque
    for (std::size_t i = 3; i < rgba.size(); i += 4)
        opaque = opaque && rgba[i] == 255u;
    CHECK(opaque);

    CHECK(loomora_path_job_preview(job, 256, &rgba[0], rgba.size() - 1u, &w2, &h2) == LOOMORA_ERR_CAPACITY);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("thumbnail_png: a PNG of at most 64 KiB, the same bytes on each call", "[path]") {
    fstest::ScratchDir dir("path-api-thumb");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);

    const int64_t n = loomora_path_job_thumbnail_png(job, nullptr, 0); // size query
    REQUIRE(n > 0);
    CHECK(n <= 65536); // the thumbnail rule of the project format (spec 002): 64 KiB at most
    std::vector<std::uint8_t> png(static_cast<std::size_t>(n));
    REQUIRE(loomora_path_job_thumbnail_png(job, &png[0], png.size()) == n);

    static const std::uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    REQUIRE(png.size() >= 24u);
    CHECK(std::memcmp(&png[0], kSignature, 8) == 0);
    // IHDR width and height (big endian, bytes 16 to 23): drawn at 256, 128 or 64 px, square (contract).
    const std::uint32_t width = (static_cast<std::uint32_t>(png[16]) << 24) | (static_cast<std::uint32_t>(png[17]) << 16) |
                                (static_cast<std::uint32_t>(png[18]) << 8) | static_cast<std::uint32_t>(png[19]);
    const std::uint32_t height = (static_cast<std::uint32_t>(png[20]) << 24) | (static_cast<std::uint32_t>(png[21]) << 16) |
                                 (static_cast<std::uint32_t>(png[22]) << 8) | static_cast<std::uint32_t>(png[23]);
    CHECK((width == 256u || width == 128u || width == 64u));
    CHECK(height == width);

    // The same job gives the same bytes (contract, Ordering and determinism; D10).
    std::vector<std::uint8_t> again(png.size());
    REQUIRE(loomora_path_job_thumbnail_png(job, &again[0], again.size()) == n);
    CHECK(again == png);

    CHECK(loomora_path_job_thumbnail_png(job, &again[0], png.size() - 1u) == LOOMORA_ERR_CAPACITY);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("settings: every key of research D14, seed null, a NUL-terminated size query", "[path]") {
    fstest::ScratchDir dir("path-api-settings");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);

    const std::string text = settings_text(job);
    rapidjson::Document doc;
    doc.Parse(text.c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.IsObject());
    for (std::size_t i = 0; i < sizeof kSettingsKeys / sizeof kSettingsKeys[0]; ++i)
        CHECK(doc.HasMember(kSettingsKeys[i]));

    REQUIRE(doc.HasMember("seed"));
    CHECK(doc["seed"].IsNull()); // greedy is deterministic (D14)
    // Values fixed by the request, the reference project or the decisions of D14 and D15.
    CHECK(std::string(doc["algorithm"].GetString()) == "greedy-line-search");
    CHECK(doc["algorithm_version"].GetInt() == 1);
    CHECK(std::string(doc["mode"].GetString()) == "photo");
    CHECK(std::string(doc["engine"].GetString()) == "cpu"); // engine auto runs on the CPU (D15), recorded as cpu (D14)
    CHECK(std::string(doc["resolution"].GetString()) == "standard");
    CHECK(std::fabs(doc["transparency"].GetDouble() - 0.6) < 1e-9);
    CHECK(std::fabs(doc["string_diameter_mm"].GetDouble() - 0.2) < 1e-9);
    CHECK(doc["contrast"].GetDouble() == 0.0);
    CHECK(doc["line_limit"].GetInt() == 10);
    CHECK(doc["max_length_m"].GetDouble() == 300.0);
    CHECK(doc["error_threshold_pct"].GetDouble() == 0.0);
    CHECK(doc["min_step_mm"].GetDouble() == 1.0); // min_distance_mm of the layout in the fixture's compute.json
    CHECK(std::string(doc["stop_reason"].GetString()) == "line_limit");
    CHECK(doc["lines"].GetInt() == 10);
    CHECK(doc["length_mm"].IsNumber());

    // The size query: a buffer one byte short of the text plus its NUL is LOOMORA_ERR_CAPACITY.
    const int64_t n = loomora_path_job_settings(job, nullptr, 0);
    REQUIRE(n == static_cast<int64_t>(text.size()));
    std::vector<char> small(static_cast<std::size_t>(n));
    CHECK(loomora_path_job_settings(job, &small[0], small.size()) == LOOMORA_ERR_CAPACITY);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("result_json: levels false, length_mm rounded up, the name checked", "[path]") {
    fstest::ScratchDir dir("path-api-result");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);
    const loomora_path_progress p = progress_of(job);

    const std::string text = result_text(job, kName, path_reference::kCreatedAt);
    rapidjson::Document doc;
    doc.Parse(text.c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.IsObject());
    REQUIRE(doc.HasMember("name"));
    CHECK(std::string(doc["name"].GetString()) == kName);
    CHECK(std::string(doc["created_at"].GetString()) == path_reference::kCreatedAt);
    CHECK(doc["frame"].GetUint() == ids.frame);
    CHECK(doc["layout"].GetUint() == ids.layout);
    REQUIRE(doc["images"].IsArray());
    REQUIRE(doc["images"].Size() == 1u);
    CHECK(doc["images"][0]["image"].GetUint() == ids.image);
    REQUIRE(doc["spools"].IsArray());
    REQUIRE(doc["spools"].Size() == 1u);
    CHECK(doc["spools"][0]["spool"].GetUint() == ids.spool);
    const double length = doc["spools"][0]["length_mm"].GetDouble();
    CHECK(length == std::ceil(p.length_mm)); // rounded up to the millimetre by the backend (D10)
    CHECK(length >= p.length_mm);
    CHECK(length - p.length_mm < 1.0);
    REQUIRE(doc.HasMember("levels"));
    CHECK(doc["levels"].IsFalse());

    // The name: 1 to 256 bytes are accepted; an empty name or one longer than 256 bytes is LOOMORA_ERR_INVALID_ITEM,
    // and the message buffer gets "name: <reason>" (contract, result_json). A NULL message buffer is allowed.
    std::vector<char> buf(4096);
    std::vector<char> msg(320, '\0');
    const std::string name256(256, 'a');
    const std::string name257(257, 'a');
    CHECK(loomora_path_job_result_json(job, name256.c_str(), path_reference::kCreatedAt, &buf[0], buf.size(), &msg[0],
                                       msg.size()) >= 0);
    CHECK(loomora_path_job_result_json(job, name257.c_str(), path_reference::kCreatedAt, &buf[0], buf.size(), &msg[0],
                                       msg.size()) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(std::string(&msg[0]).compare(0, 6, "name: ") == 0);
    msg[0] = '\0';
    CHECK(loomora_path_job_result_json(job, "", path_reference::kCreatedAt, &buf[0], buf.size(), &msg[0], msg.size()) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(std::string(&msg[0]).compare(0, 6, "name: ") == 0);
    CHECK(loomora_path_job_result_json(job, "", path_reference::kCreatedAt, &buf[0], buf.size(), nullptr, 0) ==
          LOOMORA_ERR_INVALID_ITEM);

    // The size query: a buffer without the NUL is LOOMORA_ERR_CAPACITY.
    const int64_t n = loomora_path_job_result_json(job, kName, path_reference::kCreatedAt, nullptr, 0, nullptr, 0);
    REQUIRE(n == static_cast<int64_t>(text.size()));
    std::vector<char> small(static_cast<std::size_t>(n));
    CHECK(loomora_path_job_result_json(job, kName, path_reference::kCreatedAt, &small[0], small.size(), nullptr, 0) ==
          LOOMORA_ERR_CAPACITY);

    loomora_path_job_free(job);
    loomora_project_close(project);
}
