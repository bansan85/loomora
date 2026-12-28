// C API of the GPU engine (spec 009, contracts/c-api-path-gpu.md): the capability report, the
// engine of a job, the engine members of the result settings, the engine of a request in validate
// and create, and Stop of a job that runs on the GPU. The tests use the system loader and the
// system clock, so they cannot inject fakes. The checks that need a device use the software adapter
// (WARP). The checks that depend on the report of this machine read the report first and expect the
// answer it gives. No check reads the wall clock.
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../../include/loomora.h"
#include "../../format/fs_test_util.hpp"
#include "../fixtures/reference_project.hpp"

namespace {

const std::uint32_t kTargetSide = 512; // the target raster of the reference project
const std::uint64_t kAvailableBytes =
    1024ull * 1024ull * 1024ull; // the standard level fits (research D9)

// The admissibility table of a job is built in blocks of this many nail pairs, one block per
// advance call (core/src/path/job.cpp). The blocks of a project of `nails` nails, plus a margin.
const std::uint64_t kPrepareChunkPairs = 4096;
const std::uint64_t kPrepareMarginCalls = 4;

std::uint64_t prepare_call_bound(std::uint64_t nails) {
    const std::uint64_t pairs = nails * (nails - 1u) / 2u;
    return (pairs + kPrepareChunkPairs - 1u) / kPrepareChunkPairs + kPrepareMarginCalls;
}

// The engine members of a request: engine, and gpu_adapter when adapter is not null (else the
// member is absent).
struct EngineRequest {
    const char *engine;
    const char *adapter;
};

const EngineRequest kAuto = {"auto", nullptr};
const EngineRequest kCpu = {"cpu", nullptr};
const EngineRequest kGpuHardware = {"gpu", "hardware"};
const EngineRequest kGpuSoftware = {"gpu", "software"};

// What the progress callback saw: the done value of each call, and the done value from which it
// asks to stop (0: never).
struct Probe {
    std::vector<std::uint64_t> done;
    std::uint64_t stop_at;
    Probe() : stop_at(0) {}
};

int32_t probe_progress(void *user, std::uint64_t done, std::uint64_t total) {
    (void)total;
    Probe *probe = static_cast<Probe *>(user);
    probe->done.push_back(done);
    return (probe->stop_at != 0 && done >= probe->stop_at) ? 1 : 0;
}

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

// A request on the reference project with the engine members given. The error threshold is 0, so
// the line limit (or a callback) is the only stop condition.
std::string request_json(const path_reference::Ids &ids, unsigned line_count,
                         const EngineRequest &engine) {
    std::string json =
        "{\"frame\":" + path_reference::uint_text(ids.frame) +
        ",\"layout\":" + path_reference::uint_text(ids.layout) +
        ",\"image\":" + path_reference::uint_text(ids.image) + ",\"spools\":[" +
        path_reference::uint_text(ids.spool) + "],\"mode\":\"photo\",\"algorithm\":\"greedy\"," +
        "\"line_count\":" + path_reference::uint_text(line_count) +
        ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2," +
        "\"contrast\":0,\"resolution\":\"standard\",\"strategy\":\"sequential\",\"start_nail\":"
        "null," +
        "\"engine\":\"" + engine.engine + "\"";
    if (engine.adapter != nullptr)
        json += std::string(",\"gpu_adapter\":\"") + engine.adapter + "\"";
    return json + "}";
}

// Builds the reference project with `nails` nails, saves it to `path` and opens it read-only.
bool open_reference(const std::string &path, std::uint32_t nails, path_reference::Ids *ids,
                    loomora_project **project, double frame_side_mm = 500.0) {
    *project = nullptr;
    loomora_editor *editor = nullptr;
    if (path_reference::build_reference_project(&editor, nails, ids, "Path reference", false,
                                                frame_side_mm) != 0)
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

// Creates a job of `line_count` lines on the project, with the 512 px gradient as target and 1 GiB
// available.
int32_t create_job(const loomora_project *project, const path_reference::Ids &ids,
                   unsigned line_count, const EngineRequest &engine, loomora_path_job **job) {
    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    return loomora_path_job_create(project, request_json(ids, line_count, engine).c_str(),
                                   &target[0], kTargetSide, kTargetSide, kAvailableBytes, job);
}

// Parses a JSON object into *doc, failing the test when the text is not an object.
void parse_object(const std::string &text, rapidjson::Document *doc) {
    doc->Parse(text.c_str());
    REQUIRE_FALSE(doc->HasParseError());
    REQUIRE(doc->IsObject());
}

// The capability report, by the two-call size query. The first call may compute the report, the
// second one reads the cache, so both return the same text. refresh is passed to the first call
// only.
std::string gpu_info_text(int32_t refresh) {
    const int64_t n = loomora_path_gpu_info(refresh, nullptr, 0);
    REQUIRE(n > 0);
    std::vector<char> buf(static_cast<std::size_t>(n) + 1u);
    REQUIRE(loomora_path_gpu_info(0, &buf[0], buf.size()) == n);
    REQUIRE(buf[static_cast<std::size_t>(n)] == '\0');
    return std::string(&buf[0], static_cast<std::size_t>(n));
}

// The engine information of a job, parsed. Its size query is NUL-terminated.
void engine_of(const loomora_path_job *job, rapidjson::Document *doc) {
    const int64_t n = loomora_path_job_engine(job, nullptr, 0);
    REQUIRE(n > 0);
    std::vector<char> buf(static_cast<std::size_t>(n) + 1u);
    REQUIRE(loomora_path_job_engine(job, &buf[0], buf.size()) == n);
    REQUIRE(buf[static_cast<std::size_t>(n)] == '\0');
    parse_object(std::string(&buf[0], static_cast<std::size_t>(n)), doc);
}

// The settings object of a job, parsed (size query, then copy).
void settings_of(const loomora_path_job *job, rapidjson::Document *doc) {
    const int64_t n = loomora_path_job_settings(job, nullptr, 0);
    REQUIRE(n > 0);
    std::vector<char> buf(static_cast<std::size_t>(n) + 1u);
    REQUIRE(loomora_path_job_settings(job, &buf[0], buf.size()) == n);
    parse_object(std::string(&buf[0], static_cast<std::size_t>(n)), doc);
}

// Advances a job to its end: the line limit, or the error threshold, finishes it.
void run_to_end(loomora_path_job *job) {
    Probe probe;
    REQUIRE(loomora_path_job_advance(job, 100000, probe_progress, &probe) == 0);
}

// True when the report says the GPU can run a job on this machine.
bool report_is_usable(const rapidjson::Document &report) { return report["usable"].GetBool(); }

} // namespace

TEST_CASE("the GPU API version is 2", "[path][gpu-c-api]") {
    CHECK(loomora_path_api_version() == 2u);
}

TEST_CASE("gpu_info: a NULL buffer gives the length of the report, which is a NUL-terminated copy",
          "[path][gpu-c-api]") {
    const int64_t n = loomora_path_gpu_info(0, nullptr, 0);
    REQUIRE(n > 0);
    std::vector<char> buf(static_cast<std::size_t>(n) + 1u, 'x');
    CHECK(loomora_path_gpu_info(0, &buf[0], buf.size()) == n);
    CHECK(buf[static_cast<std::size_t>(n)] == '\0');
}

TEST_CASE("gpu_info: a buffer one byte short gives LOOMORA_ERR_CAPACITY", "[path][gpu-c-api]") {
    const int64_t n = loomora_path_gpu_info(0, nullptr, 0);
    REQUIRE(n > 0);
    std::vector<char> small(static_cast<std::size_t>(n));
    CHECK(loomora_path_gpu_info(0, &small[0], small.size()) == LOOMORA_ERR_CAPACITY);
}

TEST_CASE("gpu_info: the report has the members of the contract, and a reason only when unusable",
          "[path][gpu-c-api]") {
    rapidjson::Document report;
    parse_object(gpu_info_text(0), &report);
    const char *const keys[] = {"usable",       "adapter",   "software",      "feature_level",
                                "dedicated_mb", "budget_mb", "max_buffer_mb", "reason"};
    for (std::size_t i = 0; i < sizeof keys / sizeof keys[0]; ++i)
        CHECK(report.HasMember(keys[i]));
    REQUIRE(report["usable"].IsBool());
    REQUIRE(report["reason"].IsString());
    REQUIRE(report["software"].IsBool());
    CHECK_FALSE(report["software"]
                    .GetBool()); // the report describes the hardware adapter (contract, Version)

    if (report_is_usable(report)) {
        CHECK(std::string(report["reason"].GetString()).empty());
        CHECK_FALSE(std::string(report["adapter"].GetString()).empty());
        CHECK_FALSE(std::string(report["feature_level"].GetString()).empty());
        // max_buffer_mb is min(max(128, dedicated_mb / 4), 2048) (research D10).
        const std::uint64_t dedicated = report["dedicated_mb"].GetUint64();
        std::uint64_t expected = dedicated / 4 > 128 ? dedicated / 4 : 128;
        expected = expected < 2048 ? expected : 2048;
        CHECK(report["max_buffer_mb"].GetUint64() == expected);
    } else {
        CHECK_FALSE(std::string(report["reason"].GetString()).empty());
    }
}

TEST_CASE(
    "gpu_info: a second call returns the cached report, and a refresh gives the same usable answer",
    "[path][gpu-c-api]") {
    const std::string first = gpu_info_text(0);
    const std::string second = gpu_info_text(0);
    CHECK(first == second);

    rapidjson::Document cached;
    rapidjson::Document refreshed;
    parse_object(first, &cached);
    parse_object(gpu_info_text(1), &refreshed);
    CHECK(refreshed["usable"].GetBool() == cached["usable"].GetBool());
    CHECK(std::string(refreshed["adapter"].GetString()) ==
          std::string(cached["adapter"].GetString()));
}

TEST_CASE("a request with engine gpu and gpu_adapter software creates a job", "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-warp");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, kGpuSoftware, &job) == 0);
    REQUIRE(job != nullptr);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

// gpu_info caches the hardware report. A software request is decided by its own report, so a
// hardware report that is unusable (a machine without a hardware GPU) must not refuse it.
TEST_CASE("a software request creates a job after gpu_info has cached the hardware report",
          "[path][gpu-c-api]") {
    gpu_info_text(0);
    fstest::ScratchDir dir("gpu-api-cached");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, kGpuSoftware, &job) == 0);
    REQUIRE(job != nullptr);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("job engine: a GPU job names gpu as requested and used, its adapter and reason, and no "
          "batch yet",
          "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-engine");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, kGpuSoftware, &job) == 0);

    rapidjson::Document engine;
    engine_of(job, &engine);
    REQUIRE(engine["requested"].IsString());
    CHECK(std::string(engine["requested"].GetString()) == "gpu");
    CHECK(std::string(engine["used"].GetString()) == "gpu");
    CHECK_FALSE(std::string(engine["adapter"].GetString()).empty());
    CHECK(engine["reason"].IsString());
    CHECK(engine["elapsed_ms"].IsUint64());
    CHECK(engine["batches"].GetUint64() == 0u); // no exchange before the first advance

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("job engine: batches and elapsed_ms do not fall between advance calls, and batches rise",
          "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-batches");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 100, kGpuSoftware, &job) == 0);

    Probe probe;
    REQUIRE(loomora_path_job_advance(job, 16, probe_progress, &probe) == 0);
    rapidjson::Document first;
    engine_of(job, &first);
    REQUIRE(first["batches"].GetUint64() >= 1u);

    REQUIRE(loomora_path_job_advance(job, 16, probe_progress, &probe) == 0);
    rapidjson::Document second;
    engine_of(job, &second);
    CHECK(second["batches"].GetUint64() > first["batches"].GetUint64());
    CHECK(second["elapsed_ms"].GetUint64() >= first["elapsed_ms"].GetUint64());

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("job engine: a CPU job names cpu as requested and used, with no adapter",
          "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-cpu");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, kCpu, &job) == 0);

    rapidjson::Document engine;
    engine_of(job, &engine);
    CHECK(std::string(engine["requested"].GetString()) == "cpu");
    CHECK(std::string(engine["used"].GetString()) == "cpu");
    CHECK(std::string(engine["adapter"].GetString()).empty());
    CHECK(engine["batches"].GetUint64() == 0u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE(
    "job engine: an auto job names the engine it used, and an adapter only when that is the GPU",
    "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-auto");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, kAuto, &job) == 0);

    rapidjson::Document engine;
    engine_of(job, &engine);
    CHECK(std::string(engine["requested"].GetString()) == "auto");
    const std::string used = engine["used"].GetString();
    REQUIRE((used == "cpu" || used == "gpu"));
    CHECK((used == "gpu") == !std::string(engine["adapter"].GetString()).empty());

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("settings: a CPU job records engine cpu, engine_requested cpu and no gpu_adapter",
          "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-settings-cpu");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, kCpu, &job) == 0);
    run_to_end(job);

    rapidjson::Document settings;
    settings_of(job, &settings);
    CHECK(std::string(settings["engine"].GetString()) == "cpu");
    CHECK(std::string(settings["engine_requested"].GetString()) == "cpu");
    CHECK_FALSE(settings.HasMember("gpu_adapter")); // present only when the GPU ran

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("settings: a GPU job records engine gpu, engine_requested gpu and the adapter it ran on",
          "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-settings-gpu");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 10, kGpuSoftware, &job) == 0);
    run_to_end(job);

    rapidjson::Document settings;
    settings_of(job, &settings);
    CHECK(std::string(settings["engine"].GetString()) == "gpu");
    CHECK(std::string(settings["engine_requested"].GetString()) == "gpu");
    REQUIRE(settings.HasMember("gpu_adapter"));
    rapidjson::Document engine;
    engine_of(job, &engine);
    CHECK_FALSE(std::string(settings["gpu_adapter"].GetString()).empty());
    CHECK(std::string(settings["gpu_adapter"].GetString()) == "software");
    CHECK_FALSE(std::string(engine["adapter"].GetString()).empty());
    CHECK(std::string(engine["adapter"].GetString()) != "software");

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE(
    "a GPU job stopped by its callback keeps exactly the lines it reports, and reads them back",
    "[path][gpu-c-api][gpu-stop]") {
    fstest::ScratchDir dir("gpu-api-stop");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kReferenceNailCount, &ids,
                           &project));
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, ids, 1000, kGpuSoftware, &job) == 0);

    // The callback asks to stop from 500 lines. Stop takes effect after the batch that reaches them
    // (spec 009, FR-006).
    Probe probe;
    probe.stop_at = 500;
    // The first calls build the admissibility table, one block each. The call that completes it
    // draws the lines and reaches the stop.
    const std::uint64_t bound = prepare_call_bound(path_reference::kReferenceNailCount);
    int32_t result = 0;
    std::uint64_t calls = 0;
    while (result == 0 && calls < bound) {
        result = loomora_path_job_advance(job, 1000, probe_progress, &probe);
        ++calls;
    }
    REQUIRE(result != 0); // the prepare phase ended within the bound
    CHECK(result == LOOMORA_ERR_CANCELLED);
    REQUIRE_FALSE(probe.done.empty());

    loomora_path_progress progress;
    REQUIRE(loomora_path_job_progress(job, &progress) == 0);
    CHECK(progress.phase == 3u);                // stopped
    CHECK(progress.stop_reason == 5u);          // user
    CHECK(progress.lines == probe.done.back()); // the last callback reports the lines drawn
    CHECK(progress.lines >= 500u);
    CHECK(progress.lines <= 1000u);

    // The steps are the start and one record per line: exactly the lines reported.
    CHECK(loomora_path_job_step_count(job) == static_cast<int64_t>(progress.lines + 1u));
    std::vector<loomora_step> steps(static_cast<std::size_t>(progress.lines + 1u));
    REQUIRE(loomora_path_job_read_steps(job, 0, steps.size(), &steps[0]) ==
            static_cast<int64_t>(steps.size()));
    CHECK(steps[0].type == 1); // start
    for (std::size_t i = 1; i < steps.size(); ++i)
        CHECK(steps[i].type == 0); // segment

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("validate: an engine other than auto, cpu or gpu is refused with the contract message",
          "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-engine-value");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));

    const EngineRequest other = {"other", nullptr};
    char msg[256];
    std::memset(msg, 0, sizeof msg);
    CHECK(loomora_path_validate(project, request_json(ids, 10, other).c_str(), kAvailableBytes, msg,
                                sizeof msg) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(std::string(msg) == "engine: must be auto, cpu or gpu");

    loomora_project_close(project);
}

TEST_CASE(
    "validate: a gpu_adapter other than hardware or software is refused with the contract message",
    "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-adapter-value");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));

    const EngineRequest bad_adapter = {"gpu", "other"};
    char msg[256];
    std::memset(msg, 0, sizeof msg);
    CHECK(loomora_path_validate(project, request_json(ids, 10, bad_adapter).c_str(),
                                kAvailableBytes, msg, sizeof msg) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(std::string(msg) == "gpu_adapter: must be hardware or software");

    loomora_project_close(project);
}

TEST_CASE("validate: engine auto is never refused because of the GPU", "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-auto-validate");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));

    char msg[256];
    std::memset(msg, 0, sizeof msg);
    CHECK(loomora_path_validate(project, request_json(ids, 10, kAuto).c_str(), kAvailableBytes, msg,
                                sizeof msg) == 0);

    loomora_project_close(project);
}

TEST_CASE("validate: engine gpu follows the cached report, accepted when usable and refused with "
          "the reason when not",
          "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-validate-report");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));

    // The report is cached by gpu_info, which validate reads and never computes.
    rapidjson::Document report;
    parse_object(gpu_info_text(0), &report);
    char msg[512];
    std::memset(msg, 0, sizeof msg);
    const int32_t rc = loomora_path_validate(project, request_json(ids, 10, kGpuHardware).c_str(),
                                             kAvailableBytes, msg, sizeof msg);
    if (report_is_usable(report)) {
        CHECK(rc == 0);
    } else {
        CHECK(rc == LOOMORA_ERR_INVALID_ITEM);
        CHECK(std::string(msg) == "engine: " + std::string(report["reason"].GetString()));
    }

    loomora_project_close(project);
}

// gpu_info does not cache the report of the software adapter: the refused creation does.
TEST_CASE("validate: gives the reason of a software request that create refused",
          "[path][gpu-c-api]") {
    // A standard canvas above the largest single buffer of any adapter (2048 MB, research D10).
    const double frame_side_mm = 4700.0;
    fstest::ScratchDir dir("gpu-api-refused-software");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project, frame_side_mm));

    const std::uint64_t plenty = 1ull << 40;
    const std::string request = request_json(ids, 10, kGpuSoftware);
    const std::vector<std::uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);
    loomora_path_job *job = nullptr;
    CHECK(loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide,
                                  plenty, &job) == LOOMORA_ERR_NO_MEMORY);
    CHECK(job == nullptr);

    char msg[512];
    std::memset(msg, 0, sizeof msg);
    CHECK(loomora_path_validate(project, request.c_str(), plenty, msg, sizeof msg) ==
          LOOMORA_ERR_NO_MEMORY);
    CHECK(std::string(msg) == "engine: This computation is larger than the GPU engine can handle.");

    loomora_project_close(project);
}

TEST_CASE("validate: a gpu request is refused at the level of the request, not the lowest level",
          "[path][gpu-c-api]") {
    rapidjson::Document report;
    parse_object(gpu_info_text(0), &report);
    if (!report_is_usable(report)) {
        WARN("the GPU is not usable on this machine: no fit to refuse");
        return;
    }
    // A standard canvas just above the single-buffer limit of the report (4 bytes per pixel, research D10): the
    // lowest level fits it.
    const double max_pixels =
        static_cast<double>(report["max_buffer_mb"].GetUint64()) * 1024.0 * 1024.0 / 4.0;
    const double side_px = std::ceil(std::sqrt(max_pixels)) + 50.0;
    const double frame_side_mm = side_px / 5.0;

    fstest::ScratchDir dir("gpu-api-validate-level");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project, frame_side_mm));

    char msg[512];
    std::memset(msg, 0, sizeof msg);
    const std::uint64_t plenty = 1ull << 40;
    CHECK(loomora_path_validate(project, request_json(ids, 10, kGpuHardware).c_str(), plenty, msg,
                                sizeof msg) == LOOMORA_ERR_NO_MEMORY);
    CHECK(std::string(msg) == "engine: This computation is larger than the GPU engine can handle.");

    loomora_project_close(project);
}

TEST_CASE("validate: a gpu request is checked at the level that the memory leaves to the job",
          "[path][gpu-c-api]") {
    rapidjson::Document report;
    parse_object(gpu_info_text(0), &report);
    if (!report_is_usable(report)) {
        WARN("the GPU is not usable on this machine: no fit to check");
        return;
    }
    // The same project as above: the standard canvas is just above the single-buffer limit of the GPU, the lowest level
    // fits it.
    const double max_pixels =
        static_cast<double>(report["max_buffer_mb"].GetUint64()) * 1024.0 * 1024.0 / 4.0;
    const double side_px = std::ceil(std::sqrt(max_pixels)) + 50.0;

    fstest::ScratchDir dir("gpu-api-validate-memory-level");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project, side_px / 5.0));

    const std::string request = request_json(ids, 10, kGpuHardware);
    // The memory of the lowest level only: the job runs there (research D9), where the GPU fits.
    const int64_t lowest_bytes = loomora_path_canvas_bytes(project, request.c_str(), 2);
    REQUIRE(lowest_bytes > 0);
    char msg[512];
    std::memset(msg, 0, sizeof msg);
    CHECK(loomora_path_validate(project, request.c_str(), static_cast<std::uint64_t>(lowest_bytes), msg,
                                sizeof msg) == 0);

    // With a large budget the job runs at the standard level, which the GPU refuses.
    CHECK(loomora_path_validate(project, request.c_str(), 1ull << 40, msg, sizeof msg) ==
          LOOMORA_ERR_NO_MEMORY);
    CHECK(std::string(msg) == "engine: This computation is larger than the GPU engine can handle.");

    loomora_project_close(project);
}

TEST_CASE("job create: a hardware GPU request the report refuses gives LOOMORA_ERR_INVALID_ITEM",
          "[path][gpu-c-api]") {
    fstest::ScratchDir dir("gpu-api-create-report");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_reference(dir.file("reference.loomora"), path_reference::kSmallNailCount, &ids,
                           &project));

    rapidjson::Document report;
    parse_object(gpu_info_text(0), &report);
    loomora_path_job *job = nullptr;
    const int32_t rc = create_job(project, ids, 10, kGpuHardware, &job);
    if (report_is_usable(report)) {
        CHECK(rc == 0);
        loomora_path_job_free(job);
    } else {
        CHECK(rc == LOOMORA_ERR_INVALID_ITEM);
        CHECK(job == nullptr);
    }

    loomora_project_close(project);
}

TEST_CASE("job engine: a NULL job gives LOOMORA_ERR_INVALID", "[path][gpu-c-api]") {
    CHECK(loomora_path_job_engine(nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
}
