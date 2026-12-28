// The US1 subset of the path computation C API (T049, FR-008, FR-009): create, free, advance, progress, step_count,
// read_steps, preview, thumbnail_png, settings and result_json, against contracts/c-api-path.md.
//
// The expected values are those of the contract text, of research D8, D10, D14 and D15, and of data-model.md (the
// stop conditions, the memory estimate, the request table), not of an implementation. Where a value is derived from
// one of these texts, the check says which one.
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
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
    "pixels_per_string", "opacity",       "contrast",       "string_diameter_mm", "line_limit",   "max_length_m",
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

// A request with the explicit ids of the reference project and the page parameters of the request
// table (data-model.md). Engine auto, strategy sequential, algorithm greedy, mode photo; error
// threshold 0 so that the line limit is the stop condition.
std::string request_json(const path_reference::Ids &ids, unsigned line_count) {
    return "{\"frame\":" + path_reference::uint_text(ids.frame) + ",\"layout\":" + path_reference::uint_text(ids.layout) +
           ",\"image\":" + path_reference::uint_text(ids.image) + ",\"spools\":[" +
           path_reference::uint_text(ids.spool) + "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":" +
           path_reference::uint_text(line_count) +
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,"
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

// Creates a job of `line_count` lines like create_job, on the CPU engine: the CPU run is tested whatever Auto takes.
int32_t create_cpu_job(const loomora_project *project, const path_reference::Ids &ids, unsigned line_count,
                       loomora_path_job **job) {
    std::string request = request_json(ids, line_count);
    const std::string from = "\"engine\":\"auto\"";
    request.replace(request.find(from), from.size(), "\"engine\":\"cpu\"");
    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    return loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide, kAvailableBytes,
                                   job);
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

// True when loomora_path_gpu_info reports the hardware GPU usable: the adapter that Auto reads by default.
bool gpu_report_usable() {
    const int64_t n = loomora_path_gpu_info(0, nullptr, 0);
    REQUIRE(n > 0);
    std::vector<char> buf(static_cast<std::size_t>(n) + 1u);
    REQUIRE(loomora_path_gpu_info(0, &buf[0], buf.size()) == n);
    REQUIRE(buf[static_cast<std::size_t>(n)] == '\0');
    rapidjson::Document report;
    report.Parse(&buf[0]);
    REQUIRE_FALSE(report.HasParseError());
    REQUIRE(report.IsObject());
    REQUIRE(report["usable"].IsBool());
    return report["usable"].GetBool();
}

} // namespace

TEST_CASE("the path API version is 2", "[path]") {
    CHECK(loomora_path_api_version() == 2u);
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
    REQUIRE(create_cpu_job(project, ids, 10, &job) == 0);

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
    REQUIRE(create_cpu_job(project, ids, 10, &job) == 0);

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
    // Auto takes the GPU when the capability report says it is usable, and the CPU otherwise (spec 009, FR-004).
    CHECK(std::string(doc["engine"].GetString()) == (gpu_report_usable() ? "gpu" : "cpu"));
    CHECK(std::string(doc["resolution"].GetString()) == "standard");
    CHECK(std::fabs(doc["opacity"].GetDouble() - 0.6) < 1e-9);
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

// ---- String (spec 014, contracts/c-api.md section 1, contracts/compute-json.md section 1) ----
// The Strings are the members strings and next_string_id of compute.json, written here through the
// public editor and validation calls. A request names one by "string".

namespace {

// One String object (contracts/compute-json.md section 1.1) on the support, fixed nail set and
// image of `ids`. The placement is the whole image, unzoomed and centred on the support. The
// compute parameters are those of request_json with `line_count` lines and the error threshold 0,
// so that the line limit is the stop condition.
std::string string_object(const path_reference::Ids &ids, const std::string &name,
                          unsigned line_count) {
    return "{\"name\":\"" + name + "\",\"frame\":" + path_reference::uint_text(ids.frame) +
           ",\"layout\":" + path_reference::uint_text(ids.layout) +
           ",\"image\":" + path_reference::uint_text(ids.image) +
           ",\"placement\":{\"zoom\":100.0,\"pan\":{\"x\":0.0,\"y\":0.0},"
           "\"crop\":{\"left\":0.0,\"top\":0.0,\"width\":1.0,\"height\":1.0}},"
           "\"spools\":[" +
           path_reference::uint_text(ids.spool) +
           "],"
           "\"compute\":{\"mode\":\"photo\",\"algorithm\":\"greedy\",\"fill_pattern\":\"none\",\"line_count\":" +
           path_reference::uint_text(line_count) +
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,"
           "\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"auto\",\"strategy\":"
           "\"sequential\","
           "\"start_nail\":null,\"result_name\":\"" +
           std::string(kName) + "\"}}";
}

// compute.json of the reference project (path_reference::compute_json) with the Strings `objects`, numbered
// 1, 2 and so on in that order.
std::string compute_with(const path_reference::Ids &ids, const std::vector<std::string> &objects) {
    std::string map;
    for (std::size_t i = 0; i < objects.size(); ++i)
        map += std::string(i > 0 ? "," : "") + "\"" +
               path_reference::uint_text(static_cast<unsigned long>(i + 1)) + "\":" + objects[i];
    std::string json = path_reference::compute_json(ids);
    // compute_json ends with the closing brace of the root object: the members are inserted before it.
    json.insert(json.size() - 1,
                ",\"strings\":{" + map + "},\"next_string_id\":" +
                    path_reference::uint_text(static_cast<unsigned long>(objects.size() + 1)));
    return json;
}

// Validates `json` against the items of `e` and stores it, as path_reference::set_compute does for its own text.
int32_t store_compute(loomora_editor *e, const std::string &json) {
    loomora_report *report = nullptr;
    int64_t n = loomora_jobs_validate(json.c_str(), e, nullptr, 0, &report);
    loomora_report_free(report);
    if (n < 0)
        return static_cast<int32_t>(n);
    path_reference::Bytes normalised(static_cast<std::size_t>(n));
    report = nullptr;
    n = loomora_jobs_validate(json.c_str(), e, &normalised[0], normalised.size(), &report);
    loomora_report_free(report);
    if (n < 0)
        return static_cast<int32_t>(n);
    return loomora_editor_set_compute(e, &normalised[0], normalised.size());
}

// A new editor holding the reference items (path_reference::add_items, 24 nails) and the first set of ids.
int32_t new_editor(loomora_editor **editor, path_reference::Ids *ids) {
    *editor = nullptr;
    int32_t rc = loomora_editor_create(path_reference::project_random(), "Path reference", path_reference::kCreatedAt,
                                       editor);
    if (rc != 0)
        return rc;
    rc = path_reference::add_items(*editor, path_reference::kSmallNailCount, ids);
    if (rc != 0) {
        loomora_editor_close(*editor);
        *editor = nullptr;
    }
    return rc;
}

// A second layout of the frame of `ids` (three nails), so that a layout of the same frame can
// disagree with the String.
int32_t add_second_layout(loomora_editor *e, const path_reference::Ids &ids, uint32_t *layout) {
    std::vector<loomora_nail> nails(3);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const double a = 2.0 * path_reference::kPi * static_cast<double>(i) / 3.0;
        loomora_nail n = loomora_nail();
        n.id = static_cast<uint32_t>(i);
        n.kind = 1;
        n.x = path_reference::round3(100.0 * std::cos(a));
        n.y = path_reference::round3(100.0 * std::sin(a));
        n.diameter = 2.0;
        nails[i] = n;
    }
    return loomora_editor_add_layout(e, ids.frame, "{\"name\":\"Second layout\"}", &nails[0], nails.size(), layout);
}

// Saves `editor` to `path` and opens it read-only into *project.
bool save_and_open(loomora_editor *editor, const std::string &path, loomora_project **project) {
    *project = nullptr;
    if (path_reference::save_project(editor, path.c_str()) != 0)
        return false;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, project, &report);
    loomora_report_free(report);
    return rc == 0 && *project != nullptr;
}

// The members frame, layout and image of a request, as text ending with a comma.
std::string image_members(uint32_t frame, uint32_t layout, uint32_t image) {
    return "\"frame\":" + path_reference::uint_text(frame) + ",\"layout\":" + path_reference::uint_text(layout) +
           ",\"image\":" + path_reference::uint_text(image) + ",";
}

// A request that names the String `string_id`, with the members `members` ("" or image_members)
// before it. The compute parameters come from the String, so the request holds no other page
// parameter.
std::string string_request(const std::string &members, uint32_t string_id) {
    return "{" + members + "\"string\":" + path_reference::uint_text(string_id) + "}";
}

// Creates a job of `request` on `project`, with the 512 px gradient as target (as create_job does).
int32_t create_job_of(const loomora_project *project, const std::string &request, loomora_path_job **job) {
    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    return loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide, kAvailableBytes,
                                   job);
}

// The code of loomora_path_validate for `request`, and its message in *message ("<field>: <rule>").
int32_t validate_of(const loomora_project *project, const std::string &request, std::string *message) {
    char msg[256];
    msg[0] = '\0';
    const int32_t rc = loomora_path_validate(project, request.c_str(), kAvailableBytes, msg, sizeof msg);
    *message = msg;
    return rc;
}

// Checks that the request is refused with field string, by loomora_path_validate and by
// loomora_path_job_create. `what` names the member that disagrees, for the messages of the checks.
void expect_string_refusal(const loomora_project *project, const std::string &request,
                           const char *what) {
    INFO("disagreeing " << what << ": " << request);
    std::string message;
    CHECK(validate_of(project, request, &message) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(message.compare(0, 8, "string: ") == 0);
    loomora_path_job *job = nullptr;
    CHECK(create_job_of(project, request, &job) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(job == nullptr);
    loomora_path_job_free(job);
}

// The final error of a finished job (settings, final_error).
double final_error_of(const loomora_path_job *job) {
    const std::string text = settings_text(job);
    rapidjson::Document doc;
    doc.Parse(text.c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.HasMember("final_error"));
    return doc["final_error"].GetDouble();
}

} // namespace

TEST_CASE("string request: the String alone gives the job of its support, fixed nail set and image",
          "[path][string]") {
    fstest::ScratchDir dir("path-string-request");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    REQUIRE(store_compute(editor, compute_with(ids, {string_object(ids, "Test", 10)})) == 0);
    loomora_project *project = nullptr;
    REQUIRE(save_and_open(editor, dir.file("string.loomora"), &project));
    loomora_editor_close(editor);

    // No frame, layout or image in the request: the String gives them.
    loomora_path_job *job = nullptr;
    REQUIRE(create_job_of(project, string_request("", 1), &job) == 0);
    REQUIRE(job != nullptr);
    CHECK(progress_of(job).phase == 0u);
    run_to_end(job);
    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 2u);
    CHECK(p.lines == 10u);
    CHECK(loomora_path_job_step_count(job) == 11);
    // A fixed String uses the nails of its layout: 24 in the small reference project (FR-025).
    CHECK(loomora_path_job_nail_count(job) ==
          static_cast<int64_t>(path_reference::kSmallNailCount));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("string request: a frame, layout or image that disagrees with the String is refused with "
          "field string",
          "[path][string]") {
    fstest::ScratchDir dir("path-string-disagree");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    uint32_t second_layout = 0;
    REQUIRE(add_second_layout(editor, ids, &second_layout) == 0);
    // A second set of items (a frame, a layout, an image, a spool): each one exists, but is not the
    // String's.
    path_reference::Ids other;
    REQUIRE(path_reference::add_items(editor, path_reference::kSmallNailCount, &other) == 0);
    REQUIRE(store_compute(editor, compute_with(ids, {string_object(ids, "Test", 10)})) == 0);
    loomora_project *project = nullptr;
    REQUIRE(save_and_open(editor, dir.file("disagree.loomora"), &project));
    loomora_editor_close(editor);

    // The ids that agree with the String are accepted (the image rule of the request is met).
    std::string message;
    CHECK(validate_of(project, string_request(image_members(ids.frame, ids.layout, ids.image), 1),
                      &message) == 0);

    expect_string_refusal(
        project, string_request(image_members(other.frame, other.layout, ids.image), 1), "frame");
    expect_string_refusal(
        project, string_request(image_members(ids.frame, second_layout, ids.image), 1), "layout");
    expect_string_refusal(
        project, string_request(image_members(ids.frame, ids.layout, other.image), 1), "image");

    loomora_project_close(project);
}

TEST_CASE(
    "string request: the job reads the adjustments of the image of the String, not a copy of them",
    "[path][string]") {
    // The adjustments belong to the image (images.<id>.adjustments). The same String on the same
    // image brightened by 60 gives another error than on the image as it is.
    fstest::ScratchDir dir("path-string-adjustments");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    const std::string plain_text = compute_with(ids, {string_object(ids, "Test", 10)});
    std::string brightened_text = plain_text;
    const std::string brightness = "\"brightness\":0";
    REQUIRE(brightened_text.find(brightness) != std::string::npos);
    brightened_text.replace(brightened_text.find(brightness), brightness.size(),
                            "\"brightness\":60");

    REQUIRE(store_compute(editor, plain_text) == 0);
    loomora_project *plain = nullptr;
    REQUIRE(save_and_open(editor, dir.file("plain.loomora"), &plain));
    REQUIRE(store_compute(editor, brightened_text) == 0);
    loomora_project *brightened = nullptr;
    REQUIRE(save_and_open(editor, dir.file("brightened.loomora"), &brightened));
    loomora_editor_close(editor);

    loomora_path_job *plain_job = nullptr;
    loomora_path_job *brightened_job = nullptr;
    REQUIRE(create_job_of(plain, string_request("", 1), &plain_job) == 0);
    REQUIRE(create_job_of(brightened, string_request("", 1), &brightened_job) == 0);
    run_to_end(plain_job);
    run_to_end(brightened_job);
    CHECK(final_error_of(plain_job) != final_error_of(brightened_job));

    loomora_path_job_free(plain_job);
    loomora_path_job_free(brightened_job);
    loomora_project_close(brightened);
    loomora_project_close(plain);
}

TEST_CASE("string target: a free crop of any proportions is accepted and the job runs",
          "[path][string]") {
    fstest::ScratchDir dir("path-string-proportions");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    REQUIRE(store_compute(editor, compute_with(ids, {string_object(ids, "Test", 10)})) == 0);
    loomora_project *project = nullptr;
    REQUIRE(save_and_open(editor, dir.file("proportions.loomora"), &project));
    loomora_editor_close(editor);

    // The crop of a free String on a portrait image: 306 by 458 pixels, on the square support.
    // Neither the validation nor the job refuses it: the part that fits the support is taken
    // (frame_window).
    const std::vector<std::uint8_t> portrait = gradient_rgba(306, 458);
    const std::string request = string_request("", 1);
    std::string message;
    CHECK(validate_of(project, request, &message) == 0);
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, request.c_str(), &portrait[0], 306, 458, kAvailableBytes, &job) == 0);
    REQUIRE(job != nullptr);
    run_to_end(job);
    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 2u);
    CHECK(p.lines == 10u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("layout offset: an offset that moves a nail out of the support is refused",
          "[path][string]") {
    fstest::ScratchDir dir("path-string-offset");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    REQUIRE(store_compute(editor, compute_with(ids, {string_object(ids, "Test", 10)})) == 0);
    // The layout moves by 5 mm (nails stay inside the 250 mm support); moved by 15 mm, the nail at 0 degrees, 240 mm
    // from the centre, would be at 255 mm and leave the support. A layout has one offset, so each one is a project.
    REQUIRE(loomora_editor_layout_set_offset(editor, ids.layout, 5.0, 0.0) == 0);
    loomora_project *inside = nullptr;
    REQUIRE(save_and_open(editor, dir.file("offset-inside.loomora"), &inside));
    REQUIRE(loomora_editor_layout_set_offset(editor, ids.layout, 15.0, 0.0) == 0);
    loomora_project *outside = nullptr;
    REQUIRE(save_and_open(editor, dir.file("offset-outside.loomora"), &outside));
    loomora_editor_close(editor);

    std::string message;
    CHECK(validate_of(inside, string_request("", 1), &message) == 0);
    CHECK(validate_of(outside, string_request("", 1), &message) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(message.compare(0, 8, "offset: ") == 0);
    loomora_path_job *job = nullptr;
    CHECK(create_job_of(outside, string_request("", 1), &job) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(job == nullptr);

    loomora_path_job_free(job);
    loomora_project_close(outside);
    loomora_project_close(inside);
}

TEST_CASE("layout offset: a nail whose centre lies on the edge of the support is accepted",
          "[path][string]") {
    fstest::ScratchDir dir("path-string-edge");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    // The layout moves by 10 mm: the nail at 0 degrees, 240 mm from the centre, has its centre on the 250 mm edge and
    // its disc crosses it. A layout of the size of its support is placed like that at offset zero.
    REQUIRE(loomora_editor_layout_set_offset(editor, ids.layout, 10.0, 0.0) == 0);
    REQUIRE(store_compute(editor, compute_with(ids, {string_object(ids, "Test", 10)})) == 0);
    loomora_project *project = nullptr;
    REQUIRE(save_and_open(editor, dir.file("edge.loomora"), &project));
    loomora_editor_close(editor);

    std::string message;
    CHECK(validate_of(project, string_request("", 1), &message) == 0);
    loomora_path_job *job = nullptr;
    CHECK(create_job_of(project, string_request("", 1), &job) == 0);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("layout offset: the first string leaves the nail of the layout moved by the offset",
          "[path][string]") {
    fstest::ScratchDir dir("path-string-layout-offset");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    REQUIRE(loomora_editor_layout_set_offset(editor, ids.layout, 10.0, 0.0) == 0);
    REQUIRE(store_compute(editor, compute_with(ids, {string_object(ids, "Test", 10)})) == 0);
    loomora_project *project = nullptr;
    REQUIRE(save_and_open(editor, dir.file("layout-offset.loomora"), &project));
    loomora_editor_close(editor);

    // The first nail of the layout (start_nail null) is nail 0, at 240 mm on the x axis, moved by
    // 10 mm to 250 mm. The string leaves its effective circle (1.1 mm: 2 mm nail, 0.2 mm string) at
    // 250 mm, not at 240 mm.
    loomora_path_job *job = nullptr;
    REQUIRE(create_job_of(project, string_request("", 1), &job) == 0);
    run_to_end(job);
    const int64_t count = loomora_path_job_segments(job, nullptr, 0);
    REQUIRE(count == 10);
    std::vector<loomora_path_segment> segments(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_segments(job, &segments[0], segments.size()) == count);
    CHECK(std::fabs(std::hypot(segments[0].ax - 250.0, segments[0].ay) - 1.1) <= 0.01);
    CHECK(std::fabs(std::hypot(segments[0].ax - 240.0, segments[0].ay) - 1.1) > 1.0);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("string: an offset member of a String is never read", "[path][string]") {
    // An unknown member "offset" of the String is kept and never read. The layout has no offset, so
    // the first string leaves the nail at 240 mm; read as an offset, the 15 mm would give 255 mm.
    fstest::ScratchDir dir("path-string-legacy-offset");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    std::string legacy = string_object(ids, "Test", 10);
    legacy.insert(legacy.find("\"placement\":"), "\"offset\":{\"x\":15,\"y\":0},");
    REQUIRE(store_compute(editor, compute_with(ids, {legacy})) == 0);
    loomora_project *project = nullptr;
    REQUIRE(save_and_open(editor, dir.file("legacy-offset.loomora"), &project));
    loomora_editor_close(editor);

    std::string message;
    CHECK(validate_of(project, string_request("", 1), &message) == 0);
    loomora_path_job *job = nullptr;
    REQUIRE(create_job_of(project, string_request("", 1), &job) == 0);
    run_to_end(job);
    const int64_t count = loomora_path_job_segments(job, nullptr, 0);
    REQUIRE(count == 10);
    std::vector<loomora_path_segment> segments(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_segments(job, &segments[0], segments.size()) == count);
    CHECK(std::fabs(std::hypot(segments[0].ax - 240.0, segments[0].ay) - 1.1) <= 0.01);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("result_json: the String snapshot is unchanged after a later edit", "[path][string]") {
    fstest::ScratchDir dir("path-string-snapshot");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    REQUIRE(loomora_editor_layout_set_offset(editor, ids.layout, 2.0, -1.0) == 0);
    std::string brightened = compute_with(ids, {string_object(ids, "Test", 10)});
    const std::string brightness = "\"brightness\":0";
    brightened.replace(brightened.find(brightness), brightness.size(), "\"brightness\":10");
    REQUIRE(store_compute(editor, brightened) == 0);
    loomora_project *first = nullptr;
    REQUIRE(save_and_open(editor, dir.file("first.loomora"), &first));

    loomora_path_job *job = nullptr;
    REQUIRE(create_job_of(first, string_request("", 1), &job) == 0);
    run_to_end(job);
    const std::string before = result_text(job, kName, path_reference::kCreatedAt);

    // The snapshot holds the placement, the image geometry and adjustments the job was computed
    // with (spec 014, data-model.md, Result). It holds no offset: the offset of the layout is not a
    // member of the String.
    rapidjson::Document doc;
    doc.Parse(before.c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.HasMember("string"));
    const rapidjson::Value &snapshot = doc["string"];
    REQUIRE(snapshot.IsObject());
    CHECK(snapshot["id"].GetUint() == 1u);
    CHECK(std::string(snapshot["name"].GetString()) == "Test");
    CHECK(std::fabs(snapshot["placement"]["zoom"].GetDouble() - 100.0) < 1e-9);
    CHECK(std::fabs(snapshot["geometry"]["rotation"].GetDouble()) < 1e-9);
    CHECK(snapshot["adjustments"]["brightness"].GetInt() == 10);
    CHECK_FALSE(snapshot.HasMember("offset"));
    // A fixed String names its layout and stores no nail list.
    CHECK(doc.HasMember("layout"));
    CHECK_FALSE(doc.HasMember("nails"));

    // A later edit of the layout (other position) and of the image (brightness 0): the result of
    // the job does not change.
    REQUIRE(loomora_editor_layout_set_offset(editor, ids.layout, 7.0, 3.0) == 0);
    REQUIRE(store_compute(editor, compute_with(ids, {string_object(ids, "Test", 10)})) == 0);
    CHECK(result_text(job, kName, path_reference::kCreatedAt) == before);

    // A job computed after the edit carries the edited values.
    loomora_project *second = nullptr;
    REQUIRE(save_and_open(editor, dir.file("second.loomora"), &second));
    loomora_path_job *later = nullptr;
    REQUIRE(create_job_of(second, string_request("", 1), &later) == 0);
    run_to_end(later);
    rapidjson::Document edited;
    edited.Parse(result_text(later, kName, path_reference::kCreatedAt).c_str());
    REQUIRE_FALSE(edited.HasParseError());
    REQUIRE(edited.HasMember("string"));
    CHECK(edited["string"]["adjustments"]["brightness"].GetInt() == 0);

    loomora_path_job_free(later);
    loomora_project_close(second);
    loomora_path_job_free(job);
    loomora_project_close(first);
    loomora_editor_close(editor);
}

TEST_CASE("path job: the string diameter is the spool's, whatever the request says", "[path]") {
    // The reference spool is 0.2 mm: a request that names 0.5 mm is still range-checked, but the computation and the
    // settings take the diameter of the spool (research D15).
    fstest::ScratchDir dir("path-api-diameter");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    std::string request = request_json(ids, 10);
    const std::string from = "\"string_diameter_mm\":0.2";
    request.replace(request.find(from), from.size(), "\"string_diameter_mm\":0.5");
    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide, kAvailableBytes,
                                    &job) == 0);
    run_to_end(job);

    rapidjson::Document doc;
    doc.Parse(settings_text(job).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    CHECK(std::fabs(doc["string_diameter_mm"].GetDouble() - 0.2) < 1e-9);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job: the settings give the spool's opacity as opacity, and no transparency", "[path]") {
    // The reference spool has opacity 0.6, and the request has no transparency member: the opacity of the job is the
    // spool's, and the settings object has no transparency member.
    fstest::ScratchDir dir("path-api-opacity");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);

    rapidjson::Document doc;
    doc.Parse(settings_text(job).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    CHECK(std::fabs(doc["opacity"].GetDouble() - 0.6) < 1e-9);
    CHECK_FALSE(doc.HasMember("transparency"));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job: a String whose compute still holds a transparency does not change the opacity",
          "[path]") {
    // A String whose compute holds the member transparency 0.2 keeps it. The member is never read:
    // the job takes the opacity of its spool, 0.6.
    fstest::ScratchDir dir("path-api-old-compute");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(path_reference::build_reference_project(&editor, path_reference::kSmallNailCount, &ids) == 0);
    std::string compute = path_reference::compute_json(ids, true);
    const std::string line_count = "\"line_count\":3000,";
    REQUIRE(compute.find(line_count) != std::string::npos);
    compute.insert(compute.find(line_count) + line_count.size(), "\"transparency\":0.2,");
    REQUIRE(path_reference::set_compute_text(editor, compute) == 0);
    const std::string file = dir.file("reference.loomora");
    const int32_t saved = path_reference::save_project(editor, file.c_str());
    loomora_editor_close(editor);
    REQUIRE(saved == 0);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(file.c_str(), nullptr, nullptr, &project, &report);
    loomora_report_free(report);
    REQUIRE(rc == 0);
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);

    rapidjson::Document doc;
    doc.Parse(settings_text(job).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    CHECK(std::fabs(doc["opacity"].GetDouble() - 0.6) < 1e-9);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job: a transparency member of the request is not read", "[path]") {
    // A request with transparency 0.2 gives the same settings as the request without it: the opacity is the spool's.
    fstest::ScratchDir dir("path-api-request-transparency");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    std::string with_member = request_json(ids, 10);
    const std::string from = "\"max_length_m\":300,";
    REQUIRE(with_member.find(from) != std::string::npos);
    with_member.insert(with_member.find(from) + from.size(), "\"transparency\":0.2,");
    loomora_path_job *plain = nullptr;
    loomora_path_job *given = nullptr;
    REQUIRE(create_job(project, ids, 10, &plain) == 0);
    REQUIRE(create_job_of(project, with_member, &given) == 0);
    run_to_end(plain);
    run_to_end(given);
    CHECK(settings_text(given) == settings_text(plain));

    loomora_path_job_free(given);
    loomora_path_job_free(plain);
    loomora_project_close(project);
}

TEST_CASE("the error counts only the pixels inside the nail outline", "[path]") {
    // The frame is 500 mm square and the nails lie on a 200 mm circle, so the corners of the frame cannot be reached.
    // The image is white, with black corners only: no string is needed inside the nails, and the corners must not
    // count in the error.
    fstest::ScratchDir dir("path-api-outline");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));

    std::vector<std::uint8_t> target(static_cast<std::size_t>(kTargetSide) * kTargetSide * 4u, 255);
    const double half = kTargetSide / 2.0;
    for (std::uint32_t y = 0; y < kTargetSide; ++y)
        for (std::uint32_t x = 0; x < kTargetSide; ++x) {
            const double dx = x + 0.5 - half, dy = y + 0.5 - half;
            if (std::fabs(dx) > 0.4 * kTargetSide && std::fabs(dy) > 0.4 * kTargetSide) {
                const std::size_t i = (static_cast<std::size_t>(y) * kTargetSide + x) * 4u;
                target[i] = target[i + 1] = target[i + 2] = 0;
            }
        }

    std::string text = request_json(ids, 1000);
    const std::string threshold = "\"error_threshold_pct\":0";
    text.replace(text.find(threshold), threshold.size(), "\"error_threshold_pct\":1");
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, text.c_str(), &target[0], kTargetSide, kTargetSide, kAvailableBytes,
                                    &job) == 0);
    run_to_end(job);

    const loomora_path_progress p = progress_of(job);
    CHECK(p.stop_reason == 3u); // error_threshold: the error inside the nails is already below 1 %
    CHECK(p.lines == 0u);
    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("vector request: the solid-shapes type is read from the image of the String",
          "[path][string]") {
    // ADR 0037: the type is in images.<id>.adjustments.type. The String has no type member.
    fstest::ScratchDir dir("path-vector-string-type");
    loomora_editor *editor = nullptr;
    path_reference::Ids ids;
    REQUIRE(new_editor(&editor, &ids) == 0);
    std::string vector_string = string_object(ids, "Test", 10);
    const std::string none = "\"fill_pattern\":\"none\"";
    vector_string.replace(vector_string.find(none), none.size(), "\"fill_pattern\":\"hatching\"");
    const std::string photo = "\"mode\":\"photo\"";
    vector_string.replace(vector_string.find(photo), photo.size(),
                          "\"mode\":\"vector\"");
    std::string compute = compute_with(ids, {vector_string});
    const std::string photograph = "\"type\":\"photograph\"";
    SECTION("a photograph is refused with not_solid_shapes") {
        REQUIRE(store_compute(editor, compute) == 0);
        loomora_project *project = nullptr;
        REQUIRE(save_and_open(editor, dir.file("photograph.loomora"), &project));
        loomora_editor_close(editor);
        std::string message;
        CHECK(validate_of(project, string_request("", 1), &message) == LOOMORA_ERR_INVALID_ITEM);
        CHECK(message.find("not solid shapes") != std::string::npos);
        loomora_project_close(project);
    }
    SECTION("a solid-shapes image is read as solid: its String needs an anchored set") {
        compute.replace(compute.find(photograph), photograph.size(), "\"type\":\"solid_shapes\"");
        // loomora_jobs_validate refuses this String (string.solid_needs_anchored), so the text is
        // stored as it is: the path job reads a file that holds it.
        CHECK(store_compute(editor, compute) == LOOMORA_ERR_INVALID_ITEM);
        REQUIRE(loomora_editor_set_compute(editor,
                                           reinterpret_cast<const uint8_t *>(compute.data()),
                                           compute.size()) == 0);
        loomora_project *project = nullptr;
        REQUIRE(save_and_open(editor, dir.file("solid.loomora"), &project));
        loomora_editor_close(editor);
        std::string message;
        // The String names a layout and no anchored set: the solid rule refuses it before the type
        // check.
        CHECK(validate_of(project, string_request("", 1), &message) == LOOMORA_ERR_INVALID_ITEM);
        CHECK(message.find("anchored nail set") != std::string::npos);
        CHECK(message.find("not solid shapes") == std::string::npos);
        loomora_project_close(project);
    }
}

// ---- nails of the layout (spec 011, task T006, research R1) ----
// The path job reads the nails of its layout from the project (check.cpp, load_nails). The tests below give
// the job a layout of known nails and check which nails the job uses.

namespace {

const unsigned kListedNailCount = 24;

// A boundary nail of diameter 2 mm at (x, y) mm.
loomora_nail nail_at(uint32_t id, double x, double y) {
    loomora_nail n = loomora_nail();
    n.id = id;
    n.kind = 1;
    n.x = x;
    n.y = y;
    n.diameter = 2.0;
    return n;
}

// The nails of the listed layout, in ascending identifier order: identifier 2 * i + 1 at the angle of the
// i-th nail of the 240 mm circle of the reference project. The first nail is at (first_x_mm, 0) mm instead.
std::vector<loomora_nail> listed_nails(double first_x_mm) {
    std::vector<loomora_nail> nails;
    nails.push_back(nail_at(1u, first_x_mm, 0.0));
    for (unsigned i = 1; i < kListedNailCount; ++i) {
        const double a = 2.0 * path_reference::kPi * i / kListedNailCount;
        const double x = path_reference::round3(path_reference::kNailRadiusMm * std::cos(a));
        const double y = path_reference::round3(path_reference::kNailRadiusMm * std::sin(a));
        nails.push_back(nail_at(2u * i + 1u, x, y));
    }
    return nails;
}

// Builds the reference project, adds a layout of `nails` on its frame and sets the compute.json of
// the project on that layout. Saves the project to `path` and opens it read-only into *project.
// *ids holds the job identifiers.
bool open_with_listed_nails(const std::string &path, const std::vector<loomora_nail> &nails,
                            path_reference::Ids *ids, loomora_project **project) {
    *project = nullptr;
    loomora_editor *editor = nullptr;
    if (path_reference::build_reference_project(&editor, path_reference::kSmallNailCount, ids) != 0)
        return false;
    const bool added = loomora_editor_add_layout(editor, ids->frame, "{\"name\":\"Listed nails\"}", &nails[0],
                                                 nails.size(), &ids->layout) == 0;
    const bool built = added && path_reference::set_compute(editor, *ids) == 0;
    const bool saved = built && path_reference::save_project(editor, path.c_str()) == 0;
    loomora_editor_close(editor);
    if (!saved)
        return false;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, project, &report);
    loomora_report_free(report);
    return rc == 0 && *project != nullptr;
}

} // namespace

TEST_CASE("path job: the start nail and every step are nails of the layout", "[path][nails]") {
    fstest::ScratchDir dir("path-api-listed-nails");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_with_listed_nails(dir.file("listed.loomora"), listed_nails(240.0), &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);

    // The start nail is null in the request: the first nail of the layout, which is identifier 1.
    rapidjson::Document settings;
    settings.Parse(settings_text(job).c_str());
    REQUIRE_FALSE(settings.HasParseError());
    CHECK(settings["start_nail"].GetUint() == 1u);

    std::set<uint32_t> listed;
    for (unsigned i = 0; i < kListedNailCount; ++i)
        listed.insert(2u * i + 1u);
    const int64_t n = loomora_path_job_step_count(job);
    REQUIRE(n == 11);
    std::vector<loomora_step> steps(static_cast<std::size_t>(n));
    REQUIRE(loomora_path_job_read_steps(job, 0, steps.size(), &steps[0]) == n);
    CHECK(steps[0].nail == 1u);
    for (std::size_t i = 0; i < steps.size(); ++i)
        CHECK(listed.count(steps[i].nail) == 1u); // even identifiers belong to the fixture layout

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job: a nail list that differs in one nail gives a different job", "[path][nails]") {
    fstest::ScratchDir dir("path-api-listed-differs");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_with_listed_nails(dir.file("listed.loomora"), listed_nails(240.0), &ids, &project));
    loomora_path_job *first = nullptr;
    loomora_path_job *second = nullptr;
    REQUIRE(create_job(project, ids, 10, &first) == 0);
    REQUIRE(create_job(project, ids, 10, &second) == 0);
    run_to_end(first);
    run_to_end(second);
    const std::string text = result_text(first, kName, path_reference::kCreatedAt);
    CHECK(result_text(second, kName, path_reference::kCreatedAt) == text); // same list, same job
    loomora_path_job_free(first);
    loomora_path_job_free(second);
    loomora_project_close(project);

    // The same list with its first nail moved from 240 mm to 200 mm on the x axis.
    path_reference::Ids moved_ids;
    loomora_project *moved = nullptr;
    REQUIRE(open_with_listed_nails(dir.file("moved.loomora"), listed_nails(200.0), &moved_ids, &moved));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(moved, moved_ids, 10, &job) == 0);
    run_to_end(job);
    CHECK(result_text(job, kName, path_reference::kCreatedAt) != text);
    loomora_path_job_free(job);
    loomora_project_close(moved);
}

namespace {

// A point in millimetres.
struct PointMm {
    double x;
    double y;
};

// The centre of nail `id` of the reference layout of `count` nails: the fixture places nail i at the angle 2 pi i / count
// on the 240 mm circle, rounded to 1 um.
PointMm reference_nail(std::uint32_t id, std::uint32_t count) {
    const double a = 2.0 * path_reference::kPi * id / count;
    PointMm p;
    p.x = path_reference::round3(path_reference::kNailRadiusMm * std::cos(a));
    p.y = path_reference::round3(path_reference::kNailRadiusMm * std::sin(a));
    return p;
}

} // namespace

TEST_CASE("segments: one segment per pair of steps, each end on the effective circle of its nail", "[path]") {
    fstest::ScratchDir dir("path-api-segments");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);

    // Eleven steps give ten segments.
    const int64_t count = loomora_path_job_segments(job, nullptr, 0);
    REQUIRE(count == 10);
    REQUIRE(loomora_path_job_step_count(job) == count + 1);
    std::vector<loomora_step> steps(static_cast<std::size_t>(count + 1));
    REQUIRE(loomora_path_job_read_steps(job, 0, steps.size(), &steps[0]) == count + 1);
    std::vector<loomora_path_segment> segments(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_segments(job, &segments[0], segments.size()) == count);

    // The nails are 2 mm in diameter and the spool string is 0.2 mm: each end lies 1 mm + 0.1 mm from its nail centre.
    const double reach_mm = 1.0 + 0.1;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const PointMm from = reference_nail(steps[i].nail, path_reference::kSmallNailCount);
        const PointMm to = reference_nail(steps[i + 1].nail, path_reference::kSmallNailCount);
        INFO("segment " << i);
        CHECK(std::fabs(std::hypot(segments[i].ax - from.x, segments[i].ay - from.y) - reach_mm) <= 0.001);
        CHECK(std::fabs(std::hypot(segments[i].bx - to.x, segments[i].by - to.y) - reach_mm) <= 0.001);
    }

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("segments: a NULL job is refused", "[path]") {
    CHECK(loomora_path_job_segments(nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
}

TEST_CASE("segments: the size query, the capacity, and no segment before two steps", "[path]") {
    fstest::ScratchDir dir("path-api-segments-size");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids, &project));

    // A new job has no step, so no segment: the count is 0 and a zero capacity is enough.
    loomora_path_job *fresh = nullptr;
    REQUIRE(create_job(project, ids, 10, &fresh) == 0);
    std::vector<loomora_path_segment> unused(1);
    CHECK(loomora_path_job_segments(fresh, nullptr, 0) == 0);
    CHECK(loomora_path_job_segments(fresh, &unused[0], 0) == 0);
    loomora_path_job_free(fresh);

    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, &job) == 0);
    run_to_end(job);
    const int64_t count = loomora_path_job_segments(job, nullptr, 0);
    REQUIRE(count == 10);
    std::vector<loomora_path_segment> segments(static_cast<std::size_t>(count));
    CHECK(loomora_path_job_segments(job, &segments[0], segments.size() - 1) == LOOMORA_ERR_CAPACITY);
    CHECK(loomora_path_job_segments(job, &segments[0], segments.size()) == count);

    loomora_path_job_free(job);
    loomora_project_close(project);
}
