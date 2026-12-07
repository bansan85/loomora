// GPU search runs (spec 009, research D12 layers 4 to 7). The steps of a run on the software
// adapter (WARP) are checked against the admissibility table, the string budget and a CPU replay of
// the residual: the gain of each line is the decrease of the sum of squared residuals
// (segment_gain). The stop reasons, the resumable run, the batch size and the determinism are
// checked on the same scene. The tests use GpuSearch, GpuRuntime and AdmissibilityTable through
// their public interfaces and the CPU helpers of greedy_internal.hpp. Each test has its own runtime
// and search.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "path/admissibility.hpp"
#include "path/canvas.hpp"
#include "path/gpu/gpu_runtime.hpp"
#include "path/gpu/gpu_search.hpp"
#include "path/greedy.hpp"
#include "path/greedy_internal.hpp"
#include "path/line_search.hpp"

namespace {

namespace gpu = loomora::path::gpu;
namespace path = loomora::path;
namespace detail = loomora::path::detail;

// Scene (micrometres): a square frame of kSide pixels, one pixel per string diameter, twelve nails
// on a ring around the centre of the frame, every pixel masked. The target is kDiscLayers (Q8
// units) inside a disc at the centre and zero outside it.
const std::int64_t kDiameter = 2000;
const std::int64_t kSide = 24;
const std::int64_t kFrame = kSide * kDiameter;
const std::int64_t kNailRing = 20000;
const std::int64_t kNailRadius = 1000;
const std::int64_t kMinStep = 3000;
const std::int64_t kDiscRadius = 12000;
const std::int64_t kDiscLayers = 8 * 256;
const std::size_t kNails = 12;
const double kTransparency = 0.1;
const std::int64_t kLongBudget = 10000000; // micrometres: no length limit in the runs below

// Clock of the test: batch k takes durations[k] milliseconds, the last value repeats. The search
// reads the clock twice per batch, at its start and at its end, so the batch index is the number of
// reads divided by two.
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

// A runtime on the system libraries, with its kernels compiled (research D8). The software adapter
// needs the kernels, and a missing kernel fails the test with the reason of the report.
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

// The greedy input of the scene: target layers (Q8 units) inside the disc, the string budget and
// the error threshold in percent. The search starts at nail 0.
path::GreedyInput make_input(const Scene &scene, std::int64_t layers, std::int64_t max_length,
                             double threshold) {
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
            // Doubled coordinates of the pixel centre and of the frame centre, as the coverage test
            // uses them.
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
    input.max_length = max_length;
    input.error_threshold_percent = threshold;
    return input;
}

// The CPU replay of a run (spec 006, research D1). Each line is drawn with the candidate geometry
// of candidate_geometry: one layer comes off each masked pixel that the segment covers. The replay
// records the gain of each line (segment_gain before the line) and the sum of squared residuals
// before and after it.
struct Replay {
    std::vector<std::int64_t> gains;
    std::vector<std::int64_t> squares_before;
    std::vector<std::int64_t> squares_after;
    double length_um;
    double error_percent;
};

std::int64_t squares_of(const path::GreedyCanvas &canvas) {
    std::int64_t sum = 0;
    for (std::size_t p = 0; p < canvas.residual.size(); ++p) {
        if (canvas.mask[p] != 0)
            sum += canvas.residual[p] * canvas.residual[p];
    }
    return sum;
}

Replay replay(const path::GreedyInput &input, const std::vector<path::GreedyStep> &steps) {
    Replay out = Replay();
    path::GreedyCanvas canvas = input.canvas;
    const std::vector<std::int64_t> target = input.canvas.residual;
    const std::uint64_t coefficient =
        path::layer_coefficient_q32(path::layer_transparency_q32(input.transparency));
    const std::int64_t max_layers = path::max_layers_q8(input.transparency);
    const detail::ErrorSum start = detail::initial_error_sum(input.canvas, input.transparency);
    std::uint64_t diff = start.sum;
    std::int64_t length = 0;
    detail::StringState state = detail::StringState();
    state.nail = steps[0].nail;
    state.rotation = steps[0].winding;
    state.arrived = false;
    state.arrival_angle = 0.0;
    for (std::size_t k = 1; k < steps.size(); ++k) {
        detail::Candidate cand = detail::Candidate();
        REQUIRE(detail::candidate_geometry(input, state.nail, state.rotation, steps[k].nail,
                                           steps[k].winding, cand));
        out.gains.push_back(detail::segment_gain(canvas, input.string_diameter, cand));
        out.squares_before.push_back(squares_of(canvas));
        length += detail::step_length_um(input, state, cand);
        for (std::int64_t iy = 0; iy < canvas.height; ++iy) {
            for (std::int64_t ix = 0; ix < canvas.width; ++ix) {
                const std::size_t idx = static_cast<std::size_t>(iy * canvas.width + ix);
                if (canvas.mask[idx] == 0)
                    continue;
                const std::int64_t cx = 2 * canvas.origin_x + (2 * ix + 1) * canvas.pixel_um;
                const std::int64_t cy = 2 * canvas.origin_y + (2 * iy + 1) * canvas.pixel_um;
                if (!detail::covers_pixel(cx, cy, 2 * cand.leave.x, 2 * cand.leave.y,
                                          2 * cand.arrive.x, 2 * cand.arrive.y,
                                          input.string_diameter))
                    continue;
                const std::int64_t before = canvas.residual[idx];
                canvas.residual[idx] = before - 256;
                diff += detail::gap_q32(coefficient, max_layers, target[idx], canvas.residual[idx]);
                diff -= detail::gap_q32(coefficient, max_layers, target[idx], before);
            }
        }
        out.squares_after.push_back(squares_of(canvas));
        state.nail = cand.nail;
        state.rotation = cand.rotation;
        state.arrived = true;
        state.arrival_angle = cand.arrive_angle;
    }
    out.length_um = static_cast<double>(length);
    const std::uint64_t error_q32 = start.count == 0 ? 0 : detail::percent_q32(diff, start.count);
    out.error_percent = static_cast<double>(error_q32) / 4294967296.0;
    return out;
}

// Compares two searches record by record, with their length and error.
void check_same_run(const path::LineSearch &a, const path::LineSearch &b) {
    REQUIRE(a.steps().size() == b.steps().size());
    for (std::size_t k = 0; k < a.steps().size(); ++k) {
        INFO("step " << k);
        CHECK(a.steps()[k].kind == b.steps()[k].kind);
        CHECK(a.steps()[k].nail == b.steps()[k].nail);
        CHECK(a.steps()[k].winding == b.steps()[k].winding);
    }
    CHECK(a.lines() == b.lines());
    CHECK(a.length_um() == b.length_um());
    CHECK(a.error_percent() == b.error_percent());
}

// Draws max_lines lines in one call with no callback and returns the stop reason.
path::StopReason run_to(path::LineSearch &search, std::size_t max_lines) {
    return search.run(max_lines, nullptr, nullptr);
}

} // namespace

TEST_CASE("GPU run: every step is admissible by the table", "[path][gpu-valid]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers, kLongBudget, 0.0);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    REQUIRE(run_to(search, 40) == path::kStopLineLimit);
    REQUIRE(search.lines() == 40);
    for (std::size_t k = 1; k < search.steps().size(); ++k) {
        const path::GreedyStep &from = search.steps()[k - 1];
        const path::GreedyStep &to = search.steps()[k];
        INFO("step " << k);
        CHECK(scene.table->admissible(from.nail, from.winding, to.nail, to.winding));
    }
}

TEST_CASE("GPU run: the string length stays within the budget", "[path][gpu-valid]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const std::int64_t budget = 100000;
    const path::GreedyInput input = make_input(scene, kDiscLayers, budget, 0.0);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    run_to(search, 1000);
    CHECK(search.length_um() <= static_cast<double>(budget));
    const Replay r = replay(input, search.steps());
    CHECK(r.length_um <= static_cast<double>(budget));
}

TEST_CASE("GPU run: the residual error decreases with each line (CPU replay)",
          "[path][gpu-valid]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers, kLongBudget, 0.0);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    REQUIRE(run_to(search, 40) == path::kStopLineLimit);
    const Replay r = replay(input, search.steps());
    REQUIRE(r.gains.size() == search.lines());
    for (std::size_t k = 0; k < r.gains.size(); ++k) {
        INFO("line " << k + 1);
        CHECK(r.gains[k] > 0);
        CHECK(r.squares_after[k] == r.squares_before[k] - r.gains[k]);
    }
    // The replayed error is the error of the GPU state exactly. The length differs by at most one
    // micrometre per line, because the GPU rounds its tangent in float (research D3).
    CHECK(search.error_percent() == r.error_percent);
    CHECK(std::fabs(search.length_um() - r.length_um) <= static_cast<double>(search.lines()));
}

TEST_CASE("GPU run: the line limit ends the call and the run can go on", "[path][gpu-stop]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers, kLongBudget, 0.0);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    CHECK(run_to(search, 7) == path::kStopLineLimit);
    CHECK(search.lines() == 7);
    CHECK(search.steps().size() == 8);
    CHECK(run_to(search, 7) == path::kStopLineLimit);
    CHECK(search.lines() == 7);
    CHECK(run_to(search, 9) == path::kStopLineLimit);
    CHECK(search.lines() == 9);
}

TEST_CASE("GPU run: the length limit ends the run with its reason", "[path][gpu-stop]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const std::int64_t budget = 100000;
    const path::GreedyInput input = make_input(scene, kDiscLayers, budget, 0.0);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    CHECK(run_to(search, 1000) == path::kStopLengthLimit);
    CHECK(search.length_um() <= static_cast<double>(budget));
    CHECK(run_to(search, 1001) == path::kStopLengthLimit);
}

TEST_CASE("GPU run: the error threshold ends the run with its reason", "[path][gpu-stop]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();

    // The errors after 4 and after 5 lines, of runs without a threshold. The threshold lies between
    // them, so the fifth line is the one that reaches it.
    const path::GreedyInput free_input = make_input(scene, kDiscLayers, kLongBudget, 0.0);
    gpu::GpuSearch four(free_input, gpu::AdapterKind::kSoftware, *runtime);
    REQUIRE(run_to(four, 4) == path::kStopLineLimit);
    gpu::GpuSearch five(free_input, gpu::AdapterKind::kSoftware, *runtime);
    REQUIRE(run_to(five, 5) == path::kStopLineLimit);
    const double e4 = four.error_percent();
    const double e5 = five.error_percent();
    REQUIRE(e5 < e4);

    const path::GreedyInput input = make_input(scene, kDiscLayers, kLongBudget, (e4 + e5) / 2.0);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    CHECK(run_to(search, 1000) == path::kStopErrorThreshold);
    CHECK(search.lines() == 5);
    CHECK(search.error_percent() < (e4 + e5) / 2.0);
    CHECK(run_to(search, 1000) == path::kStopErrorThreshold);
}

TEST_CASE("GPU run: no improvement ends the run at the start", "[path][gpu-stop]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    // No pixel wants a layer, so no segment has a positive gain.
    const path::GreedyInput input = make_input(scene, 0, kLongBudget, 0.0);
    gpu::GpuSearch search(input, gpu::AdapterKind::kSoftware, *runtime);
    CHECK(run_to(search, 10) == path::kStopNoImprovement);
    CHECK(search.lines() == 0);
    CHECK(search.steps().size() == 1);
}

TEST_CASE("GPU run: run(n) then run(m) equals run(m)", "[path][gpu-batch]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers, kLongBudget, 0.0);
    gpu::GpuSearch split(input, gpu::AdapterKind::kSoftware, *runtime);
    CHECK(run_to(split, 15) == path::kStopLineLimit);
    CHECK(run_to(split, 40) == path::kStopLineLimit);
    gpu::GpuSearch whole(input, gpu::AdapterKind::kSoftware, *runtime);
    CHECK(run_to(whole, 40) == path::kStopLineLimit);
    check_same_run(split, whole);
}

TEST_CASE("GPU run: batch size 1 equals large batches", "[path][gpu-batch]") {
    // One millisecond per batch gives a batch of one line after the first batch of 16 lines. Zero
    // milliseconds gives the largest batches the policy allows.
    ScriptedClock slow_clock = clock_of(1000);
    std::unique_ptr<gpu::GpuRuntime> slow_runtime = make_runtime(seam_of(slow_clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers, kLongBudget, 0.0);
    gpu::GpuSearch small(input, gpu::AdapterKind::kSoftware, *slow_runtime);
    CHECK(run_to(small, 40) == path::kStopLineLimit);
    CHECK(small.batches() == 25);

    ScriptedClock fast_clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> fast_runtime = make_runtime(seam_of(fast_clock));
    gpu::GpuSearch large(input, gpu::AdapterKind::kSoftware, *fast_runtime);
    CHECK(run_to(large, 40) == path::kStopLineLimit);
    CHECK(large.batches() == 2);
    check_same_run(small, large);
}

TEST_CASE("GPU run: two runs give the same sequence", "[path][gpu-determinism]") {
    ScriptedClock clock = clock_of(0);
    std::unique_ptr<gpu::GpuRuntime> runtime = make_runtime(seam_of(clock));
    const Scene scene = make_scene();
    const path::GreedyInput input = make_input(scene, kDiscLayers, kLongBudget, 0.0);
    gpu::GpuSearch first(input, gpu::AdapterKind::kSoftware, *runtime);
    gpu::GpuSearch second(input, gpu::AdapterKind::kSoftware, *runtime);
    CHECK(run_to(first, 40) == path::kStopLineLimit);
    CHECK(run_to(second, 40) == path::kStopLineLimit);
    check_same_run(first, second);
}
