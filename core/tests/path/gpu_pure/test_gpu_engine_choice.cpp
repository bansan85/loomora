// GPU engine choice and capability report (spec 009, data-model.md "Resolution of the engine used", research D8 and
// D10, contracts/c-api-path-gpu.md): the engine used, the reason and the refusal kind of each request, the single-buffer
// limits, the memory estimate, and the JSON of the report. The expected values are computed by hand from these rules.
// The report is a value here: no GPU is touched and no clock is read.
#include <catch2/catch.hpp>

#include <cstdint>
#include <string>

#include "path/gpu/engine_choice.hpp"
#include "path/gpu/gpu_capability.hpp"

namespace gpu = loomora::path::gpu;

namespace {

// A usable report of an adapter with the given dedicated and budget memory, in MB. max_buffer_mb follows research D10.
gpu::CapabilityReport usable_report(std::uint64_t dedicated_mb, std::uint64_t budget_mb) {
    gpu::CapabilityReport report;
    report.usable = true;
    report.adapter = "Test adapter";
    report.feature_level = "11_0";
    report.dedicated_mb = dedicated_mb;
    report.budget_mb = budget_mb;
    report.max_buffer_mb = gpu::max_buffer_mb_for(dedicated_mb);
    return report;
}

gpu::JobSize job_size(std::uint64_t width, std::uint64_t height, std::uint64_t nails, std::uint64_t lines,
                      std::uint64_t layers) {
    gpu::JobSize size;
    size.width = width;
    size.height = height;
    size.nails = nails;
    size.lines = lines;
    size.layers = layers;
    return size;
}

gpu::EngineQuery query(gpu::RequestedEngine requested, const gpu::CapabilityReport &report,
                       const gpu::JobSize &size) {
    gpu::EngineQuery q;
    q.requested = requested;
    q.report = report;
    q.size = size;
    q.auto_min_nails = 0;
    return q;
}

// The 5000 by 5000 canvas of data-model.md: 250 nails, 1,418,000 layers, 3,000 lines. Its estimate is 212,463,830
// bytes, which rounds up to 203 MB.
gpu::JobSize example_job() {
    return job_size(5000, 5000, 250, 3000, 1418000);
}

// A job that fits every usable report of these tests.
gpu::JobSize tiny_job() {
    return job_size(100, 50, 4, 3, 10);
}

} // namespace

TEST_CASE("gpu_bytes_of gives the example of data-model.md", "[path][gpu]") {
    // 200,000,000 + 11,344,000 + 31,250 + 28,000 + 12,004 + 1,048,576
    REQUIRE(gpu::gpu_bytes_of(example_job()) == 212463830);
}

TEST_CASE("gpu_bytes_of counts every term of the formula", "[path][gpu]") {
    // 40,000 + 80 + 8 + 448 + 16 + 1,048,576
    REQUIRE(gpu::gpu_bytes_of(tiny_job()) == 1089128);
}

TEST_CASE("gpu_bytes_of of an empty job is the fixed megabyte", "[path][gpu]") {
    REQUIRE(gpu::gpu_bytes_of(job_size(0, 0, 0, 0, 0)) == 1048576);
}

TEST_CASE("cpu request uses the CPU when the GPU is usable", "[path][gpu]") {
    const gpu::EngineChoice choice =
        gpu::choose_engine(query(gpu::RequestedEngine::kCpu, usable_report(4096, 3000), tiny_job()));
    REQUIRE(choice.used == gpu::EngineUsed::kCpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
    REQUIRE(choice.reason == "CPU requested.");
}

TEST_CASE("cpu request uses the CPU when the GPU is unusable", "[path][gpu]") {
    const gpu::EngineChoice choice = gpu::choose_engine(query(
        gpu::RequestedEngine::kCpu, gpu::unusable_report(gpu::UnusableCause::kNoDriver), tiny_job()));
    REQUIRE(choice.used == gpu::EngineUsed::kCpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
    REQUIRE(choice.reason == "CPU requested.");
}

TEST_CASE("gpu request uses the GPU when usable and the job fits", "[path][gpu]") {
    const gpu::EngineChoice choice =
        gpu::choose_engine(query(gpu::RequestedEngine::kGpu, usable_report(4096, 3000), tiny_job()));
    REQUIRE(choice.used == gpu::EngineUsed::kGpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
    REQUIRE(choice.reason == "GPU usable");
}

TEST_CASE("gpu request is refused with the driver reason when no driver is found", "[path][gpu]") {
    const gpu::EngineChoice choice = gpu::choose_engine(query(
        gpu::RequestedEngine::kGpu, gpu::unusable_report(gpu::UnusableCause::kNoDriver), tiny_job()));
    REQUIRE(choice.used == gpu::EngineUsed::kCpu);
    REQUIRE(choice.refusal == gpu::Refusal::kUnavailable);
    REQUIRE(choice.reason == "No graphics driver found.");
}

TEST_CASE("gpu request is refused when the build has no GPU engine", "[path][gpu]") {
    const gpu::EngineChoice choice = gpu::choose_engine(query(
        gpu::RequestedEngine::kGpu, gpu::unusable_report(gpu::UnusableCause::kNoEngineInBuild), tiny_job()));
    REQUIRE(choice.refusal == gpu::Refusal::kUnavailable);
    REQUIRE(choice.reason == "This build has no GPU engine.");
}

TEST_CASE("gpu request is refused for memory with the size and the budget", "[path][gpu]") {
    // 212,463,830 bytes needs 203 MB (rounded up), and the budget is 150 MB.
    const gpu::EngineChoice choice =
        gpu::choose_engine(query(gpu::RequestedEngine::kGpu, usable_report(4096, 150), example_job()));
    REQUIRE(choice.used == gpu::EngineUsed::kCpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNoMemory);
    REQUIRE(choice.reason == "Not enough video memory: needs 203 MB, 150 MB free.");
}

TEST_CASE("memory check accepts a budget of exactly the estimate", "[path][gpu]") {
    // 203 MB = 212,860,928 bytes, more than the 212,463,830 bytes of the estimate.
    const gpu::EngineChoice choice =
        gpu::choose_engine(query(gpu::RequestedEngine::kGpu, usable_report(4096, 203), example_job()));
    REQUIRE(choice.used == gpu::EngineUsed::kGpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
}

TEST_CASE("memory check refuses a budget one megabyte below the estimate", "[path][gpu]") {
    // 202 MB = 211,812,352 bytes, less than the estimate.
    const gpu::EngineChoice choice =
        gpu::choose_engine(query(gpu::RequestedEngine::kGpu, usable_report(4096, 202), example_job()));
    REQUIRE(choice.refusal == gpu::Refusal::kNoMemory);
    REQUIRE(choice.reason == "Not enough video memory: needs 203 MB, 202 MB free.");
}

TEST_CASE("gpu request is refused when a canvas buffer is above the single-buffer limit", "[path][gpu]") {
    // A 1024 MB buffer holds 268,435,456 pixels at 4 bytes each. 16384 * 16385 pixels is more.
    const gpu::EngineChoice choice = gpu::choose_engine(
        query(gpu::RequestedEngine::kGpu, usable_report(4096, 100000), job_size(16384, 16385, 4, 3, 10)));
    REQUIRE(choice.refusal == gpu::Refusal::kNoMemory);
    REQUIRE(choice.reason == "This computation is larger than the GPU engine can handle.");
}

TEST_CASE("canvas of exactly the single-buffer limit is accepted", "[path][gpu]") {
    const gpu::EngineChoice choice = gpu::choose_engine(
        query(gpu::RequestedEngine::kGpu, usable_report(4096, 100000), job_size(16384, 16384, 4, 3, 10)));
    REQUIRE(choice.used == gpu::EngineUsed::kGpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
}

TEST_CASE("nail count above the single-buffer limit is refused", "[path][gpu]") {
    // The admissibility buffer of N nails holds N * N / 2 bytes. 1024 MB allows N * N <= 2^31, so N <= 46340.
    const gpu::EngineChoice choice = gpu::choose_engine(
        query(gpu::RequestedEngine::kGpu, usable_report(4096, 100000), job_size(1, 1, 46341, 3, 10)));
    REQUIRE(choice.refusal == gpu::Refusal::kNoMemory);
    REQUIRE(choice.reason == "This computation is larger than the GPU engine can handle.");
}

TEST_CASE("nail count at the single-buffer limit is accepted", "[path][gpu]") {
    const gpu::EngineChoice choice = gpu::choose_engine(
        query(gpu::RequestedEngine::kGpu, usable_report(4096, 100000), job_size(1, 1, 46340, 3, 10)));
    REQUIRE(choice.used == gpu::EngineUsed::kGpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
}

TEST_CASE("128 MB single-buffer limit allows 33554432 pixels", "[path][gpu]") {
    // A 512 MB adapter has a 128 MB largest buffer. 5792 * 5792 = 33,547,264 fits, 5793 * 5793 = 33,558,849 does not.
    const gpu::CapabilityReport small = usable_report(512, 100000);
    REQUIRE(gpu::choose_engine(query(gpu::RequestedEngine::kGpu, small, job_size(5792, 5792, 4, 3, 10))).used ==
            gpu::EngineUsed::kGpu);
    const gpu::EngineChoice refused =
        gpu::choose_engine(query(gpu::RequestedEngine::kGpu, small, job_size(5793, 5793, 4, 3, 10)));
    REQUIRE(refused.refusal == gpu::Refusal::kNoMemory);
}

TEST_CASE("128 MB single-buffer limit allows 16384 nails", "[path][gpu]") {
    const gpu::CapabilityReport small = usable_report(512, 100000);
    REQUIRE(gpu::choose_engine(query(gpu::RequestedEngine::kGpu, small, job_size(1, 1, 16384, 3, 10))).used ==
            gpu::EngineUsed::kGpu);
    const gpu::EngineChoice refused =
        gpu::choose_engine(query(gpu::RequestedEngine::kGpu, small, job_size(1, 1, 16385, 3, 10)));
    REQUIRE(refused.refusal == gpu::Refusal::kNoMemory);
}

TEST_CASE("auto request uses the GPU when usable and the job fits", "[path][gpu]") {
    const gpu::EngineChoice choice =
        gpu::choose_engine(query(gpu::RequestedEngine::kAuto, usable_report(4096, 3000), tiny_job()));
    REQUIRE(choice.used == gpu::EngineUsed::kGpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
    REQUIRE(choice.reason == "GPU usable");
}

TEST_CASE("auto request uses the CPU with the GPU reason when the GPU is unusable", "[path][gpu]") {
    const gpu::EngineChoice choice = gpu::choose_engine(query(
        gpu::RequestedEngine::kAuto, gpu::unusable_report(gpu::UnusableCause::kNoDirect3d12), tiny_job()));
    REQUIRE(choice.used == gpu::EngineUsed::kCpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
    REQUIRE(choice.reason == "The graphics card does not support Direct3D 12 (feature level 11_0 needed).");
}

TEST_CASE("auto request uses the CPU with the memory reason when the memory is too small", "[path][gpu]") {
    const gpu::EngineChoice choice =
        gpu::choose_engine(query(gpu::RequestedEngine::kAuto, usable_report(4096, 150), example_job()));
    REQUIRE(choice.used == gpu::EngineUsed::kCpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
    REQUIRE(choice.reason == "Not enough video memory: needs 203 MB, 150 MB free.");
}

TEST_CASE("auto request uses the CPU when the canvas is above the single-buffer limit", "[path][gpu]") {
    const gpu::EngineChoice choice = gpu::choose_engine(
        query(gpu::RequestedEngine::kAuto, usable_report(4096, 100000), job_size(16384, 16385, 4, 3, 10)));
    REQUIRE(choice.used == gpu::EngineUsed::kCpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
    REQUIRE(choice.reason == "This computation is larger than the GPU engine can handle.");
}

TEST_CASE("auto request is never refused because of the GPU", "[path][gpu]") {
    const gpu::CapabilityReport reports[] = {
        usable_report(4096, 3000),
        usable_report(4096, 1),
        gpu::unusable_report(gpu::UnusableCause::kNoEngineInBuild),
        gpu::unusable_report(gpu::UnusableCause::kNoDriver),
        gpu::unusable_report(gpu::UnusableCause::kNoDirect3d12),
        gpu::unusable_report(gpu::UnusableCause::kNoShaderCompiler),
        gpu::unusable_report(gpu::UnusableCause::kKernelCompileFailed),
    };
    const gpu::JobSize sizes[] = {
        tiny_job(),
        example_job(),
        job_size(16384, 16385, 4, 3, 10),
        job_size(1, 1, 46341, 3, 10),
    };
    for (const gpu::CapabilityReport &report : reports) {
        for (const gpu::JobSize &size : sizes) {
            const gpu::EngineChoice choice = gpu::choose_engine(query(gpu::RequestedEngine::kAuto, report, size));
            REQUIRE(choice.refusal == gpu::Refusal::kNone);
            REQUIRE(choice.reason != "");
        }
    }
}

TEST_CASE("auto threshold keeps a job with few nails on the CPU", "[path][gpu]") {
    gpu::EngineQuery q = query(gpu::RequestedEngine::kAuto, usable_report(4096, 3000), job_size(100, 50, 50, 3, 10));
    q.auto_min_nails = 100;
    const gpu::EngineChoice choice = gpu::choose_engine(q);
    REQUIRE(choice.used == gpu::EngineUsed::kCpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
    REQUIRE(choice.reason == "The computation is too small for the GPU engine.");
}

TEST_CASE("auto threshold admits a job at the threshold", "[path][gpu]") {
    gpu::EngineQuery q = query(gpu::RequestedEngine::kAuto, usable_report(4096, 3000), job_size(100, 50, 100, 3, 10));
    q.auto_min_nails = 100;
    REQUIRE(gpu::choose_engine(q).used == gpu::EngineUsed::kGpu);
}

TEST_CASE("gpu request ignores the auto threshold", "[path][gpu]") {
    gpu::EngineQuery q = query(gpu::RequestedEngine::kGpu, usable_report(4096, 3000), job_size(100, 50, 50, 3, 10));
    q.auto_min_nails = 100;
    const gpu::EngineChoice choice = gpu::choose_engine(q);
    REQUIRE(choice.used == gpu::EngineUsed::kGpu);
    REQUIRE(choice.refusal == gpu::Refusal::kNone);
}

TEST_CASE("zero auto threshold means always the GPU when usable", "[path][gpu]") {
    const gpu::EngineChoice choice =
        gpu::choose_engine(query(gpu::RequestedEngine::kAuto, usable_report(4096, 3000), job_size(100, 50, 1, 3, 10)));
    REQUIRE(choice.used == gpu::EngineUsed::kGpu);
}

TEST_CASE("max_buffer_mb is min(max(128, dedicated / 4), 2048)", "[path][gpu]") {
    REQUIRE(gpu::max_buffer_mb_for(0) == 128);
    REQUIRE(gpu::max_buffer_mb_for(512) == 128);
    REQUIRE(gpu::max_buffer_mb_for(1024) == 256);
    REQUIRE(gpu::max_buffer_mb_for(2052) == 513);
    REQUIRE(gpu::max_buffer_mb_for(4096) == 1024);
    REQUIRE(gpu::max_buffer_mb_for(8192) == 2048);
    REQUIRE(gpu::max_buffer_mb_for(12026) == 2048);
}

TEST_CASE("unusable reasons are the texts of research D8", "[path][gpu]") {
    REQUIRE(std::string(gpu::unusable_reason(gpu::UnusableCause::kNoEngineInBuild)) ==
            "This build has no GPU engine.");
    REQUIRE(std::string(gpu::unusable_reason(gpu::UnusableCause::kNoDriver)) == "No graphics driver found.");
    REQUIRE(std::string(gpu::unusable_reason(gpu::UnusableCause::kNoDirect3d12)) ==
            "The graphics card does not support Direct3D 12 (feature level 11_0 needed).");
    REQUIRE(std::string(gpu::unusable_reason(gpu::UnusableCause::kNoShaderCompiler)) ==
            "The shader compiler is missing.");
    REQUIRE(std::string(gpu::unusable_reason(gpu::UnusableCause::kKernelCompileFailed)) ==
            "The graphics kernels did not compile.");
}

TEST_CASE("capability JSON of a usable GPU has the members of the contract", "[path][gpu]") {
    gpu::CapabilityReport report = usable_report(12026, 9800);
    report.adapter = "NVIDIA GeForce RTX 4070";
    report.feature_level = "11_1";
    REQUIRE(gpu::capability_report_json(report) ==
            R"json({"usable":true,"adapter":"NVIDIA GeForce RTX 4070","software":false,"feature_level":"11_1",)json"
            R"json("dedicated_mb":12026,"budget_mb":9800,"max_buffer_mb":2048,"reason":""})json");
}

TEST_CASE("capability JSON of an unusable GPU carries the reason", "[path][gpu]") {
    REQUIRE(gpu::capability_report_json(gpu::unusable_report(gpu::UnusableCause::kNoEngineInBuild)) ==
            R"json({"usable":false,"adapter":"","software":false,"feature_level":"","dedicated_mb":0,)json"
            R"json("budget_mb":0,"max_buffer_mb":0,"reason":"This build has no GPU engine."})json");
}

TEST_CASE("capability JSON of the software adapter says software true", "[path][gpu]") {
    gpu::CapabilityReport report = usable_report(2048, 1024);
    report.adapter = "Microsoft Basic Render Driver";
    report.software = true;
    REQUIRE(gpu::capability_report_json(report) ==
            R"json({"usable":true,"adapter":"Microsoft Basic Render Driver","software":true,"feature_level":"11_0",)json"
            R"json("dedicated_mb":2048,"budget_mb":1024,"max_buffer_mb":512,"reason":""})json");
}

TEST_CASE("capability JSON escapes quotes, backslashes and control bytes", "[path][gpu]") {
    gpu::CapabilityReport report = usable_report(4096, 3000);
    report.adapter = std::string("Card \"A\"\\B\t1\x1f");
    const std::string json = gpu::capability_report_json(report);
    REQUIRE(json.find(R"json("adapter":"Card \"A\"\\B\u00091\u001f")json") != std::string::npos);
}

TEST_CASE("capability JSON copies UTF-8 bytes unchanged", "[path][gpu]") {
    gpu::CapabilityReport report = usable_report(4096, 3000);
    report.adapter = "Carte \xC3\xA9t\xC3\xA9";
    const std::string json = gpu::capability_report_json(report);
    REQUIRE(json.find("\"adapter\":\"Carte \xC3\xA9t\xC3\xA9\"") != std::string::npos);
}
