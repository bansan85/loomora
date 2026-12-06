// GPU search batches (spec 009, research D6, FR-006, FR-017). The callback is called after each
// batch, and a non-zero return stops the run after that batch. Stop keeps exactly the lines read
// back. A fast clock gives few batches. A search freed while it runs, or a creation that throws,
// leaves no live GPU object. The tests run on the software adapter (WARP) with a scripted clock, so
// the batch sizes are those of batch_policy.hpp and do not depend on the host. They use GpuSearch
// and GpuRuntime through their public interfaces. Each test has its own runtime and search.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "path/admissibility.hpp"
#include "path/gpu/gpu_runtime.hpp"
#include "path/gpu/gpu_search.hpp"
#include "path/greedy.hpp"
#include "path/line_search.hpp"

namespace {

namespace gpu = loomora::path::gpu;
namespace path = loomora::path;

// Scene (micrometres): a square frame of kSide pixels, one pixel per string diameter, twelve nails
// on a ring around the centre of the frame, every pixel masked. The target is kDiscLayers (Q8
// units) inside a disc at the centre.
const std::int64_t kDiameter = 2000;
const std::int64_t kSide = 24;
const std::int64_t kFrame = kSide * kDiameter;
const std::int64_t kNailRing = 20000;
const std::int64_t kNailRadius = 1000;
const std::int64_t kMinStep = 3000;
const std::int64_t kDiscRadius = 12000;
const std::int64_t kDiscLayers = 8 * 256;
// Layers of the runs that must draw sixty lines: the search stops for lack of gain after 40 lines
// on kDiscLayers.
const std::int64_t kLongRunLayers = 24 * 256;
const std::size_t kNails = 12;
const double kTransparency = 0.1;
const std::int64_t kLongBudget = 10000000; // micrometres: no length limit in these tests

// Clock of the test: batch k takes durations[k] milliseconds, the last value repeats. The search
// reads the clock twice per batch, at its start and at its end.
struct ScriptedClock {
    std::vector<std::uint64_t> durations;
    std::size_t reads;
    std::uint64_t now;
};

std::uint64_t scripted_now(void *context) {
    ScriptedClock &clock = *static_cast<ScriptedClock *>(context);
    if (clock.reads % 2 == 1) {
        const std::size_t batch = clock.reads / 2;
        const std::size_t last = clock.durations.size() - 1;
        clock.now += clock.durations[batch < last ? batch : last];
    }
    ++clock.reads;
    return clock.now;
}

ScriptedClock clock_of(std::uint64_t ms_per_batch) {
    ScriptedClock clock;
    clock.durations.assign(1, ms_per_batch);
    clock.reads = 0;
    clock.now = 0;
    return clock;
}

gpu::ClockSeam seam_of(ScriptedClock &clock) {
    gpu::ClockSeam seam;
    seam.now_ms = scripted_now;
    seam.context = &clock;
    return seam;
}

// A runtime on the system libraries, with its kernels compiled (research D8). A missing kernel
// fails the test with the reason of the report.
std::unique_ptr<gpu::GpuRuntime> make_runtime(const gpu::ClockSeam &clock) {
    std::unique_ptr<gpu::GpuRuntime> runtime(
        new gpu::GpuRuntime(gpu::system_loader_table(), clock));
    const gpu::CapabilityReport report = runtime->capability();
    INFO("capability reason: " << report.reason);
    REQUIRE(!runtime->kernels().empty());
    return runtime;
}

// The admissibility table of the scene, built to the end. The search keeps a pointer to it, so the
// scene owns it.
struct Scene {
    std::vector<path::NailGeometry> nails;
    std::unique_ptr<path::AdmissibilityTable> table;
};

path::NailGeometry nail_at(std::int64_t x, std::int64_t y) {
    path::NailGeometry nail = path::NailGeometry();
    nail.centre.x = x;
    nail.centre.y = y;
    nail.radius = kNailRadius;
    return nail;
}

Scene make_scene() {
    Scene scene;
    const std::int64_t centre = kFrame / 2;
    const double pi = 3.14159265358979323846;
    for (std::size_t k = 0; k < kNails; ++k) {
        const double angle = 2.0 * pi * static_cast<double>(k) / static_cast<double>(kNails);
        const std::int64_t x =
            centre + static_cast<std::int64_t>(std::floor(kNailRing * std::cos(angle) + 0.5));
        const std::int64_t y =
            centre + static_cast<std::int64_t>(std::floor(kNailRing * std::sin(angle) + 0.5));
        scene.nails.push_back(nail_at(x, y));
    }
    path::RegionGeometry region;
    const path::Point corners[4] = {{0, 0}, {kFrame, 0}, {kFrame, kFrame}, {0, kFrame}};
    region.outline.assign(corners, corners + 4);
    path::AdmissibilityInput input = {region, scene.nails, kDiameter, kMinStep};
    scene.table.reset(new path::AdmissibilityTable(input));
    while (!scene.table->build_step(64)) {
    }
    return scene;
}

// The greedy input of the scene: target layers (Q8 units) inside the disc, no error threshold, the
// start at nail 0.
path::GreedyInput make_input(const Scene &scene, std::int64_t layers) {
    path::GreedyInput input = path::GreedyInput();
    input.canvas = path::GreedyCanvas();
    input.canvas.width = kSide;
    input.canvas.height = kSide;
    input.canvas.pixel_um = kDiameter;
    input.canvas.origin_x = 0;
    input.canvas.origin_y = 0;
    input.canvas.residual.assign(static_cast<std::size_t>(kSide * kSide), 0);
    input.canvas.mask.assign(static_cast<std::size_t>(kSide * kSide), 1);
    for (std::int64_t iy = 0; iy < kSide; ++iy) {
        for (std::int64_t ix = 0; ix < kSide; ++ix) {
            const std::int64_t dx = (2 * ix + 1) * kDiameter - kFrame;
            const std::int64_t dy = (2 * iy + 1) * kDiameter - kFrame;
            const bool inside = dx * dx + dy * dy <= 4 * kDiscRadius * kDiscRadius;
            input.canvas.residual[static_cast<std::size_t>(iy * kSide + ix)] = inside ? layers : 0;
        }
    }
    input.admissibility = scene.table.get();
    input.nails = scene.nails;
    input.string_diameter = kDiameter;
    input.transparency = kTransparency;
    input.start_nail = 0;
    input.max_length = kLongBudget;
    input.error_threshold_percent = 0.0;
    return input;
}

// Callback of the tests: records each call and returns cancel_with after the first call.
struct Recorder {
    std::size_t calls;
    std::size_t last_lines;
    std::size_t last_max;
    int cancel_with;
};

int record_call(void *user, std::size_t lines, std::size_t max_lines) {
    Recorder &recorder = *static_cast<Recorder *>(user);
    ++recorder.calls;
    recorder.last_lines = lines;
    recorder.last_max = max_lines;
    return recorder.cancel_with;
}

void check_same_steps(const path::LineSearch &a, const path::LineSearch &b) {
    REQUIRE(a.steps().size() == b.steps().size());
    for (std::size_t k = 0; k < a.steps().size(); ++k) {
        INFO("step " << k);
        CHECK(a.steps()[k].kind == b.steps()[k].kind);
        CHECK(a.steps()[k].nail == b.steps()[k].nail);
        CHECK(a.steps()[k].winding == b.steps()[k].winding);
    }
    CHECK(a.lines() == b.lines());
}

// The line count of each callback call, in order.
struct LineLog {
    std::vector<std::size_t> lines;
};

int log_lines(void *user, std::size_t lines, std::size_t max_lines) {
    (void)max_lines;
    static_cast<LineLog *>(user)->lines.push_back(lines);
    return 0;
}

} // namespace

TEST_CASE("GPU batch: the callback cancel stops after the current batch", "[path][gpu-batch]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    Recorder recorder = {0, 0, 0, 1};
    CHECK(search.run(40, record_call, &recorder) == path::kStopUser);
    // The first batch draws 16 lines, and the callback sees them before the run stops.
    CHECK(search.lines() == 16);
    CHECK(search.batches() == 1);
    CHECK(recorder.calls == 1);
    CHECK(recorder.last_lines == 16);
    CHECK(recorder.last_max == 40);
}

TEST_CASE("GPU batch: Stop leaves exactly the lines read back", "[path][gpu-batch]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers);
    gpu::GpuSearch cancelled(input, gpu::AdapterKind::kSoftware, *runtime);
    Recorder recorder = {0, 0, 0, 1};
    REQUIRE(cancelled.run(40, record_call, &recorder) == path::kStopUser);
    CHECK(cancelled.steps().size() == cancelled.lines() + 1);

    // The lines of the first batch are the ones of a run to 16 lines, with nothing more.
    gpu::GpuSearch reference(input, gpu::AdapterKind::kSoftware, *runtime);
    REQUIRE(reference.run(16, nullptr, nullptr) == path::kStopLineLimit);
    check_same_steps(cancelled, reference);

    CHECK(cancelled.run(40, nullptr, nullptr) == path::kStopUser);
    CHECK(cancelled.lines() == 16);
}

TEST_CASE("GPU batch: batches are at most a tenth of the lines on a fast clock",
          "[path][gpu-batch]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kLongRunLayers);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    REQUIRE(search.run(60, nullptr, nullptr) == path::kStopLineLimit);
    REQUIRE(search.lines() == 60);
    CHECK(search.batches() * 10 <= search.lines());
}

TEST_CASE("GPU batch: each batch is sized from the time of the batch before", "[path][gpu-batch]") {
    // At 50 ms per batch the policy gives 16 lines, then 16 * 100 / 50 = 32 lines, then 32 * 100 /
    // 50 = 64 lines cut to the 12 lines left. The progress callback sees the line count after each
    // batch (FR-006).
    ScriptedClock clock = clock_of(50);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kLongRunLayers);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    LineLog log;
    REQUIRE(search.run(60, log_lines, &log) == path::kStopLineLimit);
    REQUIRE(log.lines.size() == 3u);
    CHECK(log.lines[0] == 16u);
    CHECK(log.lines[1] == 48u);
    CHECK(log.lines[2] == 60u);
    CHECK(search.batches() == 3u);
}

TEST_CASE("GPU batch: a search freed while running leaves no live GPU object",
          "[path][gpu-batch]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers);
    std::unique_ptr<gpu::GpuSearch> search(
        new gpu::GpuSearch(input, gpu::AdapterKind::kSoftware, *runtime));
    REQUIRE(search->run(5, nullptr, nullptr) == path::kStopLineLimit);
    REQUIRE(runtime->live_gpu_objects() > 0);
    search.reset();
    CHECK(runtime->live_gpu_objects() == 0);
}

TEST_CASE("GPU batch: a creation that throws leaves no live GPU object", "[path][gpu-batch]") {
    // Without the loader entry points no driver is found, so the capability report is unusable and
    // the search cannot be created (research D8). The creation throws before any GPU object exists.
    ScriptedClock clock = clock_of(0);
    const gpu::GpuLoaderTable missing = {nullptr, nullptr, nullptr, nullptr, nullptr};
    std::unique_ptr<gpu::GpuRuntime> runtime(new gpu::GpuRuntime(missing, seam_of(clock)));
    REQUIRE(!runtime->capability().usable);
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers);
    CHECK_THROWS_AS(gpu::GpuSearch(input, gpu::AdapterKind::kHardware, *runtime), gpu::GpuError);
    CHECK(runtime->live_gpu_objects() == 0);
}
