// Path computation, job integration of the GPU engine (spec 009, T016, quickstart.md section 6): the fallback matrix
// through Job::create, with a fake loader of the GPU runtime and a fake clock. Expected values come from
// quickstart.md section 6, data-model.md (Resolution of the engine used, Computation run) and research D8 to D10.
// The loader seam has no context argument, so the fakes keep their state in static records that each test resets.
// The fake COM objects answer the adapter and device calls with the vtable slots of the Windows SDK interfaces
// (dxgi.h, dxgi1_6.h). Every other slot returns E_NOTIMPL. Built for 64-bit Windows only, the GPU engine target.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <memory>
#include <string>
#include <vector>

#include "../../../include/loomora.h"
#include "../fixtures/reference_project.hpp"
#include "c_api_project_reader_handle.hpp"
#include "path/canvas.hpp"
#include "path/gpu/engine_choice.hpp"
#include "path/gpu/gpu_runtime.hpp"
#include "path/job.hpp"

namespace {

namespace fx = path_reference;
namespace path = loomora::path;
namespace gpu = loomora::path::gpu;

static_assert(sizeof(void *) == 8, "the COM fakes mirror 64-bit DXGI structures");

// HRESULT values of the fakes.
const std::int32_t kOk = 0;
const std::int32_t kFail = static_cast<std::int32_t>(0x80004005u);           // E_FAIL
const std::int32_t kNotImplemented = static_cast<std::int32_t>(0x80004001u); // E_NOTIMPL
const std::int32_t kNotFound = static_cast<std::int32_t>(0x887A0002u);       // DXGI_ERROR_NOT_FOUND

// D3D_FEATURE_LEVEL values.
const std::uint32_t kLevel10 = 0xa000;
const std::uint32_t kLevel11_1 = 0xb100;

const std::uint64_t kMiB = 1024ull * 1024ull;
const std::uint64_t kGiB = 1024ull * kMiB;
const std::uint64_t kAvailable = kGiB; // host memory of every test but the canvas size row
const std::uint32_t kTargetSide = 64;
const std::uint32_t kLowSide = 1250; // 500 mm frame at 0.4 mm per pixel: low memory with the 0.2 mm spool
const char kProjectPath[] = "path-gpu-job.loomora";
const char kThinSpoolJson[] =
    "{\"name\":\"Black 0.1 mm\",\"color\":\"#101010\",\"opacity\":0.6,\"diameter_mm\":0.1}";

// The machine that the fake loader describes. Every test starts from the default one, a usable GPU.
struct FakeMachine {
    bool d3d12_present = true;
    bool dxgi_present = true;
    bool compiler_present = true;
    bool adapter_present = true;
    bool kernels_compile = true;
    bool budget_known = true;
    std::uint32_t max_feature_level = kLevel11_1;
    std::uint64_t dedicated_bytes = 4096 * kMiB; // largest buffer 1024 MB
    std::uint64_t budget_bytes = 3 * kGiB;
    unsigned load_calls = 0;
    unsigned factory_calls = 0;
    unsigned device_calls = 0;
};

FakeMachine g_machine;
int g_module = 0; // the handle of every loaded library

// A fake COM object: its first member points to its vtable, as in the C++ binding of COM.
struct FakeObject {
    const void *const *vtable;
};

// The fake objects, built on first use with their vtables (defined below the functions of the slots).
FakeObject &factory_object();
FakeObject &adapter_object();
FakeObject &device_object();

// Vtable slots of the SDK interfaces: IUnknown 0 to 2, IDXGIAdapter1 GetDesc1 10, IDXGIFactory1
// EnumAdapters1 12, IDXGIFactory6 EnumAdapterByGpuPreference 29. The factory interfaces extend one
// another, so one table holds all of them.
const std::size_t kSlots = 30;
const std::size_t kSlotGetDesc1 = 10;
const std::size_t kSlotEnumAdapters1 = 12;
const std::size_t kSlotEnumAdapterByGpuPreference = 29;

struct Vtable {
    const void *slot[kSlots];
};

// DXGI_ADAPTER_DESC1 (dxgi.h) on a 64-bit target.
struct AdapterDesc1 {
    wchar_t description[128];
    std::uint32_t vendor_id;
    std::uint32_t device_id;
    std::uint32_t sub_sys_id;
    std::uint32_t revision;
    std::uint64_t dedicated_video_memory;
    std::uint64_t dedicated_system_memory;
    std::uint64_t shared_system_memory;
    std::uint32_t adapter_luid_low;
    std::int32_t adapter_luid_high;
    std::uint32_t flags;
};

std::int32_t not_implemented() { return kNotImplemented; }

std::int32_t query_interface(void *self, const void *, void **out) {
    *out = self;
    return kOk;
}

std::uint32_t add_ref(void *) { return 1; }

std::uint32_t release(void *) { return 1; }

std::int32_t enum_adapters1(void *, std::uint32_t index, void **adapter) {
    if (index != 0 || !g_machine.adapter_present)
        return kNotFound;
    *adapter = &adapter_object();
    return kOk;
}

std::int32_t enum_adapter_by_gpu_preference(void *, std::uint32_t index, std::uint32_t, const void *,
                                            void **adapter) {
    return enum_adapters1(nullptr, index, adapter);
}

std::int32_t adapter_get_desc1(void *, AdapterDesc1 *desc) {
    std::memset(desc, 0, sizeof *desc);
    const wchar_t name[] = L"Fake adapter";
    std::memcpy(desc->description, name, sizeof name);
    desc->dedicated_video_memory = g_machine.dedicated_bytes;
    return kOk;
}

std::int32_t create_device(void *, std::uint32_t minimum_level, const void *, void **device) {
    ++g_machine.device_calls;
    if (minimum_level > g_machine.max_feature_level)
        return kFail;
    *device = &device_object();
    return kOk;
}

std::int32_t create_factory(const void *, void **factory) {
    ++g_machine.factory_calls;
    *factory = &factory_object();
    return kOk;
}

bool compile(const gpu::ShaderSource &, std::vector<unsigned char> *bytecode, std::string *messages) {
    if (!g_machine.kernels_compile) {
        *messages = "error X3000: syntax error";
        return false;
    }
    const unsigned char code[] = {'D', 'X', 'B', 'C'};
    bytecode->assign(code, code + sizeof code);
    messages->clear();
    return true;
}

bool query_budget(void *, std::uint64_t *budget_bytes) {
    if (!g_machine.budget_known)
        return false;
    *budget_bytes = g_machine.budget_bytes;
    return true;
}

void *load_library(const wchar_t *name, void *, std::uint32_t) {
    ++g_machine.load_calls;
    bool present = false;
    if (std::wcscmp(name, L"d3d12.dll") == 0)
        present = g_machine.d3d12_present;
    else if (std::wcscmp(name, L"dxgi.dll") == 0)
        present = g_machine.dxgi_present;
    else if (std::wcscmp(name, L"d3dcompiler_47.dll") == 0)
        present = g_machine.compiler_present;
    return present ? static_cast<void *>(&g_module) : nullptr;
}

Vtable stubbed_vtable() {
    Vtable v;
    for (std::size_t i = 0; i < kSlots; ++i)
        v.slot[i] = reinterpret_cast<const void *>(&not_implemented);
    v.slot[0] = reinterpret_cast<const void *>(&query_interface);
    v.slot[1] = reinterpret_cast<const void *>(&add_ref);
    v.slot[2] = reinterpret_cast<const void *>(&release);
    return v;
}

Vtable factory_vtable() {
    Vtable v = stubbed_vtable();
    v.slot[kSlotEnumAdapters1] = reinterpret_cast<const void *>(&enum_adapters1);
    v.slot[kSlotEnumAdapterByGpuPreference] =
        reinterpret_cast<const void *>(&enum_adapter_by_gpu_preference);
    return v;
}

Vtable adapter_vtable() {
    Vtable v = stubbed_vtable();
    v.slot[kSlotGetDesc1] = reinterpret_cast<const void *>(&adapter_get_desc1);
    return v;
}

const Vtable &factory_slots() {
    static const Vtable slots = factory_vtable();
    return slots;
}

const Vtable &adapter_slots() {
    static const Vtable slots = adapter_vtable();
    return slots;
}

const Vtable &device_slots() {
    static const Vtable slots = stubbed_vtable();
    return slots;
}

FakeObject &factory_object() {
    static FakeObject object = {factory_slots().slot};
    return object;
}

FakeObject &adapter_object() {
    static FakeObject object = {adapter_slots().slot};
    return object;
}

FakeObject &device_object() {
    static FakeObject object = {device_slots().slot};
    return object;
}

// A fake clock: each read returns the time and moves it on by step_ms.
struct FakeClock {
    std::uint64_t now_ms;
    std::uint64_t step_ms;
    unsigned reads;
};

std::uint64_t fake_now(void *context) {
    FakeClock *clock = static_cast<FakeClock *>(context);
    ++clock->reads;
    const std::uint64_t now = clock->now_ms;
    clock->now_ms += clock->step_ms;
    return now;
}

gpu::GpuLoaderTable fake_loader() {
    gpu::GpuLoaderTable table;
    table.load_library_ex_w = &load_library;
    table.d3d12_create_device = &create_device;
    table.create_dxgi_factory = &create_factory;
    table.d3d_compile = &compile;
    table.query_video_memory_budget = &query_budget;
    return table;
}

// The GPU runtime of one test: the fake loader and a fake clock. The machine is reset to the default one.
class Rig {
  public:
    explicit Rig(std::uint64_t step_ms = 5)
        : clock_{0, step_ms, 0}, runtime_(fake_loader(), gpu::ClockSeam{&fake_now, &clock_}) {
        g_machine = FakeMachine();
    }
    gpu::GpuRuntime &runtime() { return runtime_; }
    const FakeClock &clock() const { return clock_; }

  private:
    FakeClock clock_;
    gpu::GpuRuntime runtime_;
};

// The reference project of 24 nails and a thin spool of 0.1 mm, saved to kProjectPath and opened through the C API.
// Closes the project when it goes out of scope.
class OpenProject {
  public:
    OpenProject() : ids_(), thin_spool_(0), project_(nullptr) {
        loomora_editor *editor = nullptr;
        REQUIRE(fx::build_reference_project(&editor, fx::kSmallNailCount, &ids_, "Path GPU job") == 0);
        REQUIRE(loomora_editor_add_spool(editor, kThinSpoolJson, &thin_spool_) == 0);
        const int32_t saved = fx::save_project(editor, kProjectPath);
        loomora_editor_close(editor);
        REQUIRE(saved == 0);
        loomora_report *report = nullptr;
        const int32_t rc = loomora_project_open_path(kProjectPath, nullptr, nullptr, &project_, &report);
        loomora_report_free(report);
        REQUIRE(rc == 0);
        REQUIRE(project_ != nullptr);
    }
    ~OpenProject() { loomora_project_close(project_); }
    OpenProject(const OpenProject &) = delete;
    OpenProject &operator=(const OpenProject &) = delete;

    const loomora_project &project() const { return *project_; }
    const fx::Ids &ids() const { return ids_; }
    std::uint32_t thin_spool() const { return thin_spool_; }

  private:
    fx::Ids ids_;
    std::uint32_t thin_spool_;
    loomora_project *project_;
};

// The request of data-model.md with the given spool, engine and resolution, 3 lines.
std::string request(const fx::Ids &ids, std::uint32_t spool, const char *engine, const char *resolution) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(spool) + "]," +
           "\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\",\"engine\":\"" + engine +
           "\",\"line_count\":3,\"max_length_m\":300,\"error_threshold_pct\":0," +
           "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"" + resolution + "\",\"start_nail\":null}";
}

// A 64 by 64 opaque RGBA8 target: a grey gradient.
std::vector<std::uint8_t> target_pixels() {
    std::vector<std::uint8_t> rgba(kTargetSide * kTargetSide * 4);
    for (std::uint32_t y = 0; y < kTargetSide; ++y) {
        for (std::uint32_t x = 0; x < kTargetSide; ++x) {
            const std::uint8_t v = static_cast<std::uint8_t>((x + y) * 255 / (2 * (kTargetSide - 1)));
            std::uint8_t *p = &rgba[(y * kTargetSide + x) * 4];
            p[0] = v;
            p[1] = v;
            p[2] = v;
            p[3] = 255;
        }
    }
    return rgba;
}

// The result of Job::create: the return code, the job when it is 0, and the message.
struct Outcome {
    std::int32_t rc;
    std::unique_ptr<path::Job> job;
    std::string message;
};

// Job::create of the request text. A null runtime means that the job has no GPU runtime.
Outcome create_job(const loomora_project &project, const std::string &json, std::uint64_t available,
                   gpu::GpuRuntime *runtime) {
    const std::vector<std::uint8_t> target = target_pixels();
    char msg[512];
    msg[0] = '\0';
    const loomora::format::ProjectReader &reader = *project.reader;
    Outcome out;
    out.rc = path::Job::create(reader, json.c_str(), json.size(), &target[0], kTargetSide, kTargetSide,
                               available, &out.job, msg, sizeof msg, runtime);
    out.message = msg;
    return out;
}

// The job of the request with the default spool (the 0.2 mm one of the fixture) and the low memory level.
Outcome create_low(const OpenProject &open, const char *engine, gpu::GpuRuntime *runtime) {
    return create_job(open.project(), request(open.ids(), open.ids().spool, engine, "low_memory"), kAvailable,
                      runtime);
}

bool starts_with(const std::string &text, const std::string &prefix) {
    return text.compare(0, prefix.size(), prefix) == 0;
}

bool ends_with(const std::string &text, const std::string &suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// The fallback rule of quickstart.md section 6 for one fake machine: Auto gives the CPU with `reason`, and a forced
// GPU is refused with `refusal` and the message "engine: " followed by the reason.
void expect_cpu_fallback(const OpenProject &open, gpu::GpuRuntime &runtime, const std::string &reason,
                         std::int32_t refusal) {
    const Outcome automatic = create_low(open, "auto", &runtime);
    REQUIRE(automatic.rc == 0);
    REQUIRE(automatic.job != nullptr);
    const path::JobEngine engine = automatic.job->engine();
    REQUIRE(engine.requested == path::kEngineAuto);
    REQUIRE(engine.used == path::kEngineUsedCpu);
    REQUIRE(engine.reason == reason);
    REQUIRE(engine.adapter.empty());

    const Outcome forced = create_low(open, "gpu", &runtime);
    REQUIRE(forced.rc == refusal);
    REQUIRE(forced.job == nullptr);
    REQUIRE(forced.message == "engine: " + reason);
}

} // namespace

TEST_CASE("Auto takes the CPU and a forced GPU is refused when d3d12.dll is missing", "[path][gpu-fallback]") {
    Rig rig;
    g_machine.d3d12_present = false;
    const OpenProject open;
    expect_cpu_fallback(open, rig.runtime(), "No graphics driver found.", LOOMORA_ERR_INVALID_ITEM);
}

TEST_CASE("Auto takes the CPU and a forced GPU is refused when the device is at feature level 10",
          "[path][gpu-fallback]") {
    Rig rig;
    g_machine.max_feature_level = kLevel10;
    const OpenProject open;
    expect_cpu_fallback(open, rig.runtime(),
                        "The graphics card does not support Direct3D 12 (feature level 11_0 needed).",
                        LOOMORA_ERR_INVALID_ITEM);
}

TEST_CASE("Auto takes the CPU and a forced GPU is refused when a shader does not compile",
          "[path][gpu-fallback]") {
    Rig rig;
    g_machine.kernels_compile = false;
    const OpenProject open;
    expect_cpu_fallback(open, rig.runtime(), "The graphics kernels did not compile.", LOOMORA_ERR_INVALID_ITEM);
}

TEST_CASE("A forced GPU is refused with NO_MEMORY when the budget is below the estimate",
          "[path][gpu-fallback]") {
    Rig rig;
    g_machine.budget_bytes = kMiB;
    const OpenProject open;
    const Outcome automatic = create_low(open, "auto", &rig.runtime());
    REQUIRE(automatic.rc == 0);
    const path::JobEngine engine = automatic.job->engine();
    REQUIRE(engine.used == path::kEngineUsedCpu);
    REQUIRE(starts_with(engine.reason, "Not enough video memory: needs "));
    REQUIRE(ends_with(engine.reason, " MB, 1 MB free."));

    const Outcome forced = create_low(open, "gpu", &rig.runtime());
    REQUIRE(forced.rc == LOOMORA_ERR_NO_MEMORY);
    REQUIRE(forced.job == nullptr);
    REQUIRE(forced.message == "engine: " + engine.reason);
}

// The Auto row of the canvas limit is not built here: its CPU canvas would take about 1.6 GB. The choice itself is
// tested with the pure engine choice (gpu_pure/test_gpu_engine_choice.cpp).
TEST_CASE("A forced GPU is refused with NO_MEMORY when the canvas is above the single buffer limit",
          "[path][gpu-fallback]") {
    Rig rig;
    g_machine.dedicated_bytes = 512 * kMiB; // largest buffer 128 MB, 33.5 million pixels
    const OpenProject open;
    // The thin spool and the high quality level give a 10000 by 10000 canvas.
    const Outcome forced =
        create_job(open.project(), request(open.ids(), open.thin_spool(), "gpu", "high_quality"), 4 * kGiB,
                   &rig.runtime());
    REQUIRE(forced.rc == LOOMORA_ERR_NO_MEMORY);
    REQUIRE(forced.job == nullptr);
    REQUIRE(forced.message == "engine: This computation is larger than the GPU engine can handle.");
}

TEST_CASE("Auto takes the GPU when the report is usable, and a forced GPU is accepted", "[path][gpu-fallback]") {
    Rig rig;
    const OpenProject open;
    const Outcome automatic = create_low(open, "auto", &rig.runtime());
    REQUIRE(automatic.rc == 0);
    const path::JobEngine engine = automatic.job->engine();
    REQUIRE(engine.requested == path::kEngineAuto);
    REQUIRE(engine.used == path::kEngineUsedGpu);
    REQUIRE(engine.reason == "GPU usable");
    REQUIRE(engine.adapter == "Fake adapter");
    REQUIRE(engine.elapsed_ms == 0);
    REQUIRE(engine.batches == 0);

    const Outcome forced = create_low(open, "gpu", &rig.runtime());
    REQUIRE(forced.rc == 0);
    REQUIRE(forced.job != nullptr);
    REQUIRE(forced.job->engine().requested == path::kEngineGpu);
    REQUIRE(forced.job->engine().used == path::kEngineUsedGpu);
    REQUIRE(forced.job->engine().adapter == "Fake adapter");
}

TEST_CASE("A cpu request does not ask the GPU runtime for its report", "[path][gpu-fallback]") {
    Rig rig;
    g_machine.d3d12_present = false;
    const OpenProject open;
    const Outcome cpu = create_low(open, "cpu", &rig.runtime());
    REQUIRE(cpu.rc == 0);
    const path::JobEngine engine = cpu.job->engine();
    REQUIRE(engine.requested == path::kEngineCpu);
    REQUIRE(engine.used == path::kEngineUsedCpu);
    REQUIRE(engine.reason == "CPU requested.");
    REQUIRE(engine.adapter.empty());
    REQUIRE(g_machine.load_calls == 0);
}

TEST_CASE("A job without a GPU runtime takes the CPU, and a forced GPU is refused", "[path][gpu-fallback]") {
    g_machine = FakeMachine();
    const OpenProject open;
    const Outcome automatic = create_low(open, "auto", nullptr);
    REQUIRE(automatic.rc == 0);
    const path::JobEngine engine = automatic.job->engine();
    REQUIRE(engine.used == path::kEngineUsedCpu);
    REQUIRE(!engine.reason.empty());

    const Outcome forced = create_low(open, "gpu", nullptr);
    REQUIRE(forced.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(forced.job == nullptr);
    REQUIRE(forced.message == "engine: " + engine.reason);
}

TEST_CASE("Both engines use the same resolution level and canvas", "[path][gpu-fallback]") {
    Rig rig;
    const OpenProject open;
    // The host memory of the low memory canvas only: the requested high quality level must fall back to low memory.
    const std::uint64_t fits = path::Job::estimate_bytes(kLowSide, kLowSide, fx::kSmallNailCount);
    const Outcome cpu = create_job(open.project(), request(open.ids(), open.ids().spool, "cpu", "high_quality"),
                                   fits, &rig.runtime());
    REQUIRE(cpu.rc == 0);
    const Outcome gpu_job = create_job(open.project(), request(open.ids(), open.ids().spool, "auto", "high_quality"),
                                       fits, &rig.runtime());
    REQUIRE(gpu_job.rc == 0);
    REQUIRE(gpu_job.job->engine().used == path::kEngineUsedGpu);

    const path::JobProgress on_cpu = cpu.job->progress();
    const path::JobProgress on_gpu = gpu_job.job->progress();
    REQUIRE(on_cpu.level == static_cast<std::uint32_t>(path::kLowMemory));
    REQUIRE(on_cpu.canvas_w == kLowSide);
    REQUIRE(on_cpu.canvas_h == kLowSide);
    REQUIRE(on_gpu.level == on_cpu.level);
    REQUIRE(on_gpu.canvas_w == on_cpu.canvas_w);
    REQUIRE(on_gpu.canvas_h == on_cpu.canvas_h);
}

TEST_CASE("The engine information of a CPU job is complete at creation", "[path][gpu-fallback]") {
    Rig rig;
    const OpenProject open;
    const Outcome cpu = create_low(open, "cpu", &rig.runtime());
    REQUIRE(cpu.rc == 0);
    const path::JobEngine engine = cpu.job->engine();
    REQUIRE(engine.requested == path::kEngineCpu);
    REQUIRE(engine.used == path::kEngineUsedCpu);
    REQUIRE(engine.reason == "CPU requested.");
    REQUIRE(engine.adapter.empty());
    REQUIRE(engine.elapsed_ms == 0);
    REQUIRE(engine.batches == 0);
    REQUIRE(rig.clock().reads == 0);
}

TEST_CASE("elapsed_ms sums the clock over the advance calls that run", "[path][gpu-fallback]") {
    Rig rig(5);
    const OpenProject open;
    const Outcome cpu = create_low(open, "cpu", &rig.runtime());
    REQUIRE(cpu.rc == 0);

    // The first call prepares the admissibility table (one chunk) and draws the 3 lines: one timed call.
    REQUIRE(cpu.job->advance(4, nullptr, nullptr) == 0);
    REQUIRE(cpu.job->progress().phase == path::kJobFinished);
    REQUIRE(cpu.job->engine().elapsed_ms == 5);
    REQUIRE(cpu.job->engine().batches == 0);
    REQUIRE(rig.clock().reads == 2);

    // A finished job changes nothing, and its call is not timed.
    REQUIRE(cpu.job->advance(4, nullptr, nullptr) == 0);
    REQUIRE(cpu.job->engine().elapsed_ms == 5);
    REQUIRE(rig.clock().reads == 2);
}

// loomora_path_validate has no runtime argument, so it cannot create a device. The test checks that it accepts a
// gpu request while every loader entry point would fail, and that the refusal comes at job creation.
TEST_CASE("loomora_path_validate accepts a gpu request and creates no device", "[path][gpu-fallback]") {
    Rig rig;
    g_machine.d3d12_present = false;
    const OpenProject open;
    const std::string json = request(open.ids(), open.ids().spool, "gpu", "low_memory");
    char msg[512];
    msg[0] = '\0';
    REQUIRE(loomora_path_validate(&open.project(), json.c_str(), kAvailable, msg, sizeof msg) == 0);
    REQUIRE(g_machine.load_calls == 0);
    REQUIRE(g_machine.factory_calls == 0);
    REQUIRE(g_machine.device_calls == 0);

    const Outcome forced = create_job(open.project(), json, kAvailable, &rig.runtime());
    REQUIRE(forced.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(forced.message == "engine: No graphics driver found.");
}
