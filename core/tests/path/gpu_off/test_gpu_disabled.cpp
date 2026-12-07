// The build without the GPU engine (spec 009, research D13): the capability report says so, and a
// request for the GPU engine is refused with the reason of the build. Compiled only when
// LOOMORA_HAS_GPU_ENGINE is 0, which the CMake option LOOMORA_GPU_ENGINE OFF sets. The runtime
// takes the system table, which holds no entry point in this build, so no Windows library is
// touched.
#include <catch2/catch.hpp>

#include "path/gpu/engine_choice.hpp"
#include "path/gpu/gpu_capability.hpp"
#include "path/gpu/gpu_runtime.hpp"
#include "path/request.hpp"

namespace gpu = loomora::path::gpu;
namespace lp = loomora::path;

namespace {

const char kNoEngineReason[] = "This build has no GPU engine.";

// A computation small enough for any usable report. The fit checks never run in this build.
gpu::JobSize small_job() {
    gpu::JobSize size;
    size.width = 100;
    size.height = 50;
    size.nails = 4;
    size.lines = 3;
    size.layers = 10;
    return size;
}

gpu::EngineQuery query_for(lp::Engine requested, const gpu::CapabilityReport &report) {
    gpu::EngineQuery query;
    query.requested = requested;
    query.report = report;
    query.size = small_job();
    query.auto_min_nails = 0;
    return query;
}

} // namespace

TEST_CASE("the capability report of a build without the GPU engine is unusable", "[path][gpu]") {
    gpu::GpuRuntime runtime(gpu::system_loader_table(), gpu::system_clock());
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE_FALSE(report.usable);
    REQUIRE(report.reason == kNoEngineReason);
    REQUIRE(gpu::capability_report_json(report) ==
            "{\"usable\":false,\"adapter\":\"\",\"software\":false,\"feature_level\":\"\","
            "\"dedicated_mb\":0,"
            "\"budget_mb\":0,\"max_buffer_mb\":0,\"reason\":\"This build has no GPU engine.\"}");
    REQUIRE(runtime.live_gpu_objects() == 0);
    REQUIRE(runtime.kernels().empty());
}

TEST_CASE("a request for the GPU engine is refused in a build without it", "[path][gpu]") {
    gpu::GpuRuntime runtime(gpu::system_loader_table(), gpu::system_clock());
    const gpu::EngineChoice choice =
        gpu::choose_engine(query_for(lp::kEngineGpu, runtime.capability()));
    REQUIRE(choice.refusal == gpu::Refusal::kUnavailable);
    REQUIRE(choice.used == lp::kEngineUsedCpu);
    REQUIRE(choice.reason == kNoEngineReason);
}

TEST_CASE("auto takes the CPU in a build without the GPU engine, with the same reason",
          "[path][gpu]") {
    gpu::GpuRuntime runtime(gpu::system_loader_table(), gpu::system_clock());
    const gpu::EngineChoice choice =
        gpu::choose_engine(query_for(lp::kEngineAuto, runtime.capability()));
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
    REQUIRE(choice.used == lp::kEngineUsedCpu);
    REQUIRE(choice.reason == kNoEngineReason);
}
