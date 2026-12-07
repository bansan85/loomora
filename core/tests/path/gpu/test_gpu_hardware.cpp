// Hardware check of the GPU engine (spec 009, SC-001, SC-004, SC-007, research D12 layer 11): the
// reference project (circular frame, 250 nails, standard resolution, up to 3,000 lines) on the CPU
// and on the hardware adapter, through the public C API only. The speed ratio (SC-001) is printed
// against its target and does not fail the test, because the owner reads it before any tolerance is
// set. The waits of the CPU (SC-007) and the Stop latency (SC-004) are checked, with the real
// clock. Without a usable hardware adapter the test prints "not run" with the reason and checks
// nothing. Catch2 2.13 has no skip, so such a case has no assertion: it reports as passed unless
// the run uses -w NoAssertions.
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "../../../include/loomora.h"
#include "../../format/fs_test_util.hpp"
#include "../fixtures/reference_project.hpp"

namespace {

namespace fx = path_reference;
typedef std::chrono::steady_clock Clock;

const uint32_t kTargetSide = 512;
const uint64_t kAvailableBytes =
    1024ull * 1024ull * 1024ull;      // the standard level fits (spec 006 D9)
const unsigned kLineLimit = 3000;     // the reference computation (spec 009, SC-001)
const uint64_t kStopAfterLines = 500; // the Stop of the latency test (SC-004)
const double kStopLimitMs = 1000.0;   // Stop takes effect within one second (SC-004)
const double kSpeedTarget = 5.0;      // first target of SC-001, printed only
const uint32_t kStopReasonUser = 5;   // stop_reason of a Stop (loomora_path.h)

// The admissibility table of a job is built in blocks of kPrepareChunkPairs nail pairs, one block per
// advance call (core/src/path/job.cpp). The call bound of a project of `nails` nails, plus a margin.
const std::uint64_t kPrepareChunkPairs = 4096;
const std::uint64_t kPrepareMarginCalls = 4;

std::uint64_t prepare_call_bound(std::uint64_t nails) {
    const std::uint64_t pairs = nails * (nails - 1u) / 2u;
    return (pairs + kPrepareChunkPairs - 1u) / kPrepareChunkPairs + kPrepareMarginCalls;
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

// The compute_path request on the reference project. The GPU requests name the hardware adapter
// (the default).
std::string request_json(const fx::Ids &ids, unsigned line_count, const char *engine) {
    const std::string adapter = std::string(engine) == "gpu" ? ",\"gpu_adapter\":\"hardware\"" : "";
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) +
           "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":" +
           fx::uint_text(line_count) +
           ",\"max_length_m\":300,\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,"
           "\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"" +
           engine + "\"" + adapter + ",\"strategy\":\"sequential\",\"start_nail\":null}";
}

// The progress callback of a run that never stops.
int32_t keep_going(void *user, uint64_t done, uint64_t total) {
    (void)user;
    (void)done;
    (void)total;
    return 0;
}

// The text of a stop_reason of loomora_path_progress (loomora_path.h).
const char *stop_text(uint32_t reason) {
    switch (reason) {
    case 1:
        return "line_limit";
    case 2:
        return "length_limit";
    case 3:
        return "error_threshold";
    case 4:
        return "no_improvement";
    case 5:
        return "user";
    default:
        return "none";
    }
}

double ms_between(Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}

// Frees a project when the test ends, also when a check ends it early.
class ProjectHandle {
  public:
    explicit ProjectHandle(loomora_project *project) : project_(project) {}
    ~ProjectHandle() { loomora_project_close(project_); }
    loomora_project *get() const { return project_; }

  private:
    ProjectHandle(const ProjectHandle &);
    ProjectHandle &operator=(const ProjectHandle &);
    loomora_project *project_;
};

// Frees a job when the test ends, also when a check ends it early.
class JobHandle {
  public:
    explicit JobHandle(loomora_path_job *job) : job_(job) {}
    ~JobHandle() { loomora_path_job_free(job_); }

  private:
    JobHandle(const JobHandle &);
    JobHandle &operator=(const JobHandle &);
    loomora_path_job *job_;
};

// What a run to its line limit gave: the time of the advance calls, the progress and the engine of
// the job.
struct Outcome {
    double ms;
    uint64_t lines;
    double error_percent;
    uint32_t stop_reason;
    std::string used;
    uint64_t batches;
};

// Prints one line per engine: time, lines and final error, with the stop reason.
void print_outcome(const char *engine, const Outcome &out) {
    std::printf("engine=%s used=%s time_ms=%.1f lines=%llu error=%.6f stop=%s batches=%llu\n",
                engine, out.used.c_str(), out.ms, static_cast<unsigned long long>(out.lines),
                out.error_percent, stop_text(out.stop_reason),
                static_cast<unsigned long long>(out.batches));
}

// Runs the job of the request to its line limit and reads its progress and engine answer.
Outcome run_to_limit(loomora_project *project, const std::string &request,
                     const std::vector<uint8_t> &target) {
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide,
                                    kAvailableBytes, &job) == 0);
    JobHandle handle(job);
    const Clock::time_point from = Clock::now();
    // The first calls build the admissibility table, one block each. The call that completes it
    // draws the lines up to the limit.
    const std::uint64_t bound = prepare_call_bound(fx::kReferenceNailCount);
    loomora_path_progress progress;
    std::memset(&progress, 0, sizeof progress);
    std::uint64_t calls = 0;
    do {
        REQUIRE(loomora_path_job_advance(job, 100000, keep_going, nullptr) == 0);
        REQUIRE(loomora_path_job_progress(job, &progress) == 0);
        ++calls;
    } while (progress.phase == 0u && calls < bound);
    REQUIRE(progress.phase != 0u); // the prepare phase ended within the bound
    Outcome out;
    out.ms = ms_between(from, Clock::now());

    out.lines = progress.lines;
    out.error_percent = progress.error_percent;
    out.stop_reason = progress.stop_reason;

    std::vector<char> buf(4096);
    const int64_t size = loomora_path_job_engine(job, &buf[0], buf.size());
    REQUIRE(size > 0);
    rapidjson::Document doc;
    doc.Parse(std::string(buf.begin(), buf.begin() + size).c_str());
    REQUIRE(doc.IsObject());
    out.used = doc["used"].GetString();
    out.batches = doc["batches"].GetUint64();
    return out;
}

// The reference project saved to dir and opened for the jobs of the test.
loomora_project *open_reference(const fstest::ScratchDir &dir, fx::Ids *ids) {
    const std::string path = dir.file("reference-hardware.loomora");
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, fx::kReferenceNailCount, ids) == 0);
    REQUIRE(fx::save_project(editor, path.c_str()) == 0);
    loomora_editor_close(editor);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(path.c_str(), nullptr, nullptr, &project, &report) == 0);
    loomora_report_free(report);
    return project;
}

// True when the hardware adapter is usable. Otherwise prints why the hardware test does not run
// (the "not run" line).
bool hardware_usable() {
    std::vector<char> buf(4096);
    const int64_t size = loomora_path_gpu_info(0, &buf[0], buf.size());
    REQUIRE(size > 0);
    rapidjson::Document doc;
    doc.Parse(std::string(buf.begin(), buf.begin() + size).c_str());
    REQUIRE(doc.IsObject());
    if (doc["usable"].GetBool())
        return true;
    const std::string adapter = doc["adapter"].GetString();
    const std::string reason = doc["reason"].GetString();
    if (adapter.empty())
        WARN("not run: no hardware adapter");
    else
        WARN("not run: the hardware adapter " << adapter << " is not usable: " << reason);
    return false;
}

// The watch of the Stop test. The progress callback stores the line count and reads the stop
// request. The watcher thread sets the request once the run has drawn kStopAfterLines lines, so the
// request lands at a random point of a batch, as a Stop of the person does.
struct StopWatch {
    StopWatch() : lines(0), stop(false), finished(false), requested(false) {}
    std::atomic<uint64_t> lines;    // the last line count of the progress callback
    std::atomic<bool> stop;         // set by the watcher, read by the progress callback
    std::atomic<bool> finished;     // set by the test when the run has ended
    bool requested;                 // written by the watcher, read after join
    Clock::time_point requested_at; // written by the watcher, read after join
};

int32_t stop_on_request(void *user, uint64_t done, uint64_t total) {
    (void)total;
    StopWatch *watch = static_cast<StopWatch *>(user);
    watch->lines.store(done);
    return watch->stop.load() ? 1 : 0;
}

void watch_lines(StopWatch *watch) {
    while (!watch->finished.load() && watch->lines.load() < kStopAfterLines)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if (watch->lines.load() >= kStopAfterLines) {
        watch->requested_at = Clock::now();
        watch->requested = true;
        watch->stop.store(true);
    }
}

// Runs watch_lines on its own thread. join() ends the thread, and the destructor joins it too, so
// no thread outlives the test case.
class Watcher {
  public:
    explicit Watcher(StopWatch *watch) : watch_(watch), thread_(watch_lines, watch) {}
    ~Watcher() { join(); }
    void join() {
        watch_->finished.store(true);
        if (thread_.joinable())
            thread_.join();
    }

  private:
    Watcher(const Watcher &);
    Watcher &operator=(const Watcher &);
    StopWatch *watch_;
    std::thread thread_;
};

} // namespace

TEST_CASE("reference project on the CPU and on the hardware adapter (SC-001, SC-007)",
          "[.gpu-hardware]") {
    if (!hardware_usable())
        return;
    fstest::ScratchDir dir("gpu-hardware-run");
    fx::Ids ids;
    ProjectHandle project(open_reference(dir, &ids));
    const std::vector<uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);

    const Outcome cpu = run_to_limit(project.get(), request_json(ids, kLineLimit, "cpu"), target);
    const Outcome gpu = run_to_limit(project.get(), request_json(ids, kLineLimit, "gpu"), target);
    print_outcome("cpu", cpu);
    print_outcome("gpu", gpu);
    CHECK(cpu.used == "cpu");
    CHECK(gpu.used == "gpu");

    // The stop reasons are printed side by side. A difference is reported, not a failure.
    const bool same_stop = cpu.stop_reason == gpu.stop_reason;
    std::printf("stop reasons: cpu %s, gpu %s%s\n", stop_text(cpu.stop_reason),
                stop_text(gpu.stop_reason),
                same_stop ? "" : " (different: reported, not a failure)");

    // SC-001: the ratio is printed against the target. It is not asserted, the owner decides on it.
    const double ratio = cpu.ms / gpu.ms;
    std::printf("speed ratio cpu/gpu: %.2f (SC-001 first target %.1f): %s\n", ratio, kSpeedTarget,
                ratio >= kSpeedTarget ? "reached" : "not reached");

    // SC-007: the CPU waits for the GPU at most once per 10 lines.
    CHECK(gpu.lines > 0u);
    CHECK(gpu.batches * 10u <= gpu.lines);
}

TEST_CASE("Stop on the hardware GPU ends within one second after about 500 lines (SC-004)",
          "[.gpu-hardware]") {
    if (!hardware_usable())
        return;
    fstest::ScratchDir dir("gpu-hardware-stop");
    fx::Ids ids;
    ProjectHandle project(open_reference(dir, &ids));
    const std::vector<uint8_t> target = gradient_rgba(kTargetSide, kTargetSide);

    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project.get(), request_json(ids, kLineLimit, "gpu").c_str(),
                                    &target[0], kTargetSide, kTargetSide, kAvailableBytes,
                                    &job) == 0);
    JobHandle handle(job);

    // The first calls build the admissibility table, one block each. The call that completes it
    // draws one line, so the timed call below draws the lines and the watcher stops it.
    const std::uint64_t bound = prepare_call_bound(fx::kReferenceNailCount);
    loomora_path_progress prep;
    std::memset(&prep, 0, sizeof prep);
    std::uint64_t calls = 0;
    do {
        REQUIRE(loomora_path_job_advance(job, 1, keep_going, nullptr) == 0);
        REQUIRE(loomora_path_job_progress(job, &prep) == 0);
        ++calls;
    } while (prep.phase == 0u && calls < bound);
    REQUIRE(prep.phase != 0u); // the prepare phase ended within the bound

    StopWatch watch;
    Watcher watcher(&watch);
    const int32_t rc = loomora_path_job_advance(job, 100000, stop_on_request, &watch);
    const Clock::time_point ended = Clock::now();
    watcher.join();

    CHECK(rc == LOOMORA_ERR_CANCELLED);
    REQUIRE(watch.requested); // the run reached kStopAfterLines before it ended
    const double latency = ms_between(watch.requested_at, ended);
    std::printf("stop latency on the hardware GPU: %.1f ms (SC-004 limit %.0f ms)\n", latency,
                kStopLimitMs);
    CHECK(latency <= kStopLimitMs);

    // The lines shown are the lines saved: the progress, the step count and the last progress
    // report agree.
    loomora_path_progress progress;
    std::memset(&progress, 0, sizeof progress);
    REQUIRE(loomora_path_job_progress(job, &progress) == 0);
    CHECK(progress.phase == 3u);
    CHECK(progress.stop_reason == kStopReasonUser);
    CHECK(progress.lines >= kStopAfterLines);
    CHECK(watch.lines.load() == progress.lines);
    CHECK(loomora_path_job_step_count(job) == static_cast<int64_t>(progress.lines) + 1);
}
