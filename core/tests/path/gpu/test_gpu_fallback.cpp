// Capability check of the GPU runtime against a fake loader and a fake clock (spec 009, research
// D1, D8, D9, D10 and D12 layer 9). The fake loader stands for the system libraries. It records
// every library load and every COM object it hands out, and each test sets the scenario that it
// needs. It loads no system library, and the fake clock returns the time the test sets. The tests
// run on every host.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "path/gpu/d3d12_device.hpp"
#include "path/gpu/gpu_capability.hpp"
#include "path/gpu/gpu_runtime.hpp"

namespace gpu = loomora::path::gpu;

namespace {

// Values of the Windows headers, written out: LOAD_LIBRARY_SEARCH_SYSTEM32 (libloaderapi.h), the
// feature levels (d3dcommon.h), D3DCOMPILE_IEEE_STRICTNESS (d3dcompiler.h) and E_FAIL (winerror.h).
const std::uint32_t kLoadLibrarySearchSystem32 = 0x00000800;
const std::uint32_t kFeatureLevel10 = 0xa000;
const std::uint32_t kFeatureLevel11_0 = 0xb000;
const std::uint32_t kFeatureLevel11_1 = 0xb100;
const std::uint32_t kD3dCompileIeeeStrictness = 1u << 13;
const std::int32_t kFailed = static_cast<std::int32_t>(0x80004005u);
const std::uint64_t kMiB = 1024 * 1024;

// The reasons of research D8, as the report must carry them.
const char kNoDriverReason[] = "No graphics driver found.";
const char kNoDirect3d12Reason[] =
    "The graphics card does not support Direct3D 12 (feature level 11_0 needed).";
const char kNoShaderCompilerReason[] = "The shader compiler is missing.";
const char kKernelsReason[] = "The graphics kernels did not compile.";

// An adapter that the fake enumeration reports.
struct FakeAdapter {
    std::string name;
    bool software;
    std::uint64_t dedicated_bytes;
};

// One library load seen by the fake loader.
struct LoadCall {
    std::string name;
    std::uint32_t flags;
};

// One shader compile seen by the fake compiler.
struct CompileCall {
    std::string name;
    std::string target;
    std::uint32_t flags;
    std::size_t text_size;
};

// What a COM object of the fake stands for.
enum class FakeKind { kFactory, kAdapter, kDevice };

// Scenario, record and object table of one fake system. It is the context of every fake entry point
// and of the clock.
struct FakeSystem {
    // A COM object handed out by the fake. adapter is the index of the adapter, for an adapter
    // object.
    struct Object {
        FakeKind kind;
        std::size_t adapter;
    };

    // Scenario, set by the test before the check.
    bool has_d3d12 = true;
    bool has_dxgi = true;
    bool has_d3dcompiler = true;
    bool factory_fails = false;
    bool device_fails = false;
    std::vector<FakeAdapter> adapters;
    std::uint32_t max_level = kFeatureLevel11_1;
    std::string failing_kernel;
    gpu::BudgetStatus budget_status = gpu::BudgetStatus::kRead;
    std::uint64_t budget_bytes = 0;
    std::uint64_t now_ms = 0;

    // Record of the calls.
    std::vector<LoadCall> loads;
    std::vector<std::uint32_t> device_min_levels;
    std::vector<std::string> device_adapters;
    std::vector<CompileCall> compiles;
    std::size_t bad_releases = 0;
    std::map<std::uintptr_t, Object> live; // objects not released yet, by handle
    std::uintptr_t next_handle = 1;

    void *make(FakeKind kind, std::size_t adapter) {
        const std::uintptr_t handle = next_handle++;
        const Object object = {kind, adapter};
        live[handle] = object;
        return reinterpret_cast<void *>(handle);
    }

    // Returns the live object of handle, or null.
    const Object *find(const void *handle) const {
        const auto found = live.find(reinterpret_cast<std::uintptr_t>(handle));
        return found == live.end() ? nullptr : &found->second;
    }
};

FakeSystem &system_of(void *context) { return *static_cast<FakeSystem *>(context); }

std::string narrow(const wchar_t *text) {
    std::string out;
    for (const wchar_t *c = text; *c != L'\0'; ++c) {
        out.push_back(static_cast<char>(*c));
    }
    return out;
}

void *fake_load_library(void *context, const wchar_t *name, std::uint32_t flags) {
    FakeSystem &fake = system_of(context);
    const std::string file = narrow(name);
    fake.loads.push_back(LoadCall{file, flags});
    const bool present = (file == "d3d12.dll" && fake.has_d3d12) ||
                         (file == "dxgi.dll" && fake.has_dxgi) ||
                         (file == "d3dcompiler_47.dll" && fake.has_d3dcompiler);
    if (!present) {
        return nullptr;
    }
    return reinterpret_cast<void *>(fake.loads.size());
}

std::int32_t fake_create_dxgi_factory(void *context, void **factory) {
    FakeSystem &fake = system_of(context);
    if (fake.factory_fails) {
        return kFailed;
    }
    *factory = fake.make(FakeKind::kFactory, 0);
    return 0;
}

bool fake_enumerate_adapter(void *context, void *factory, std::uint32_t index,
                            gpu::AdapterInfo *info) {
    FakeSystem &fake = system_of(context);
    const FakeSystem::Object *object = fake.find(factory);
    if (object == nullptr || object->kind != FakeKind::kFactory || index >= fake.adapters.size()) {
        return false;
    }
    const FakeAdapter &adapter = fake.adapters[index];
    info->adapter = fake.make(FakeKind::kAdapter, index);
    info->name = adapter.name;
    info->software = adapter.software;
    info->dedicated_bytes = adapter.dedicated_bytes;
    return true;
}

std::int32_t fake_create_device(void *context, void *adapter, std::uint32_t minimum_level,
                                void **device) {
    FakeSystem &fake = system_of(context);
    const FakeSystem::Object *object = fake.find(adapter);
    if (object == nullptr || object->kind != FakeKind::kAdapter) {
        return kFailed;
    }
    fake.device_min_levels.push_back(minimum_level);
    fake.device_adapters.push_back(fake.adapters[object->adapter].name);
    if (fake.device_fails || minimum_level > fake.max_level) {
        return kFailed;
    }
    *device = fake.make(FakeKind::kDevice, 0);
    return 0;
}

std::uint32_t fake_max_feature_level(void *context, void *device) {
    FakeSystem &fake = system_of(context);
    const FakeSystem::Object *object = fake.find(device);
    if (object == nullptr || object->kind != FakeKind::kDevice) {
        return 0;
    }
    return fake.max_level;
}

gpu::BudgetStatus fake_query_budget(void *context, void *, std::uint64_t *budget_bytes) {
    FakeSystem &fake = system_of(context);
    *budget_bytes = fake.budget_bytes;
    return fake.budget_status;
}

bool fake_d3d_compile(void *context, const gpu::ShaderSource &source,
                      std::vector<unsigned char> *bytecode, std::string *messages) {
    FakeSystem &fake = system_of(context);
    fake.compiles.push_back(
        CompileCall{source.name, source.target, source.flags, source.text_size});
    if (fake.failing_kernel == source.name) {
        *messages = "error X3000: fake compile error";
        return false;
    }
    *bytecode = std::vector<unsigned char>{'D', 'X', 'B', 'C'};
    return true;
}

std::int32_t fake_serialize_root_signature(void *, const void *,
                                           std::vector<unsigned char> *serialized, std::string *) {
    *serialized = std::vector<unsigned char>{'R', 'S', '0', '1'};
    return 0;
}

void fake_release(void *context, void *object) {
    FakeSystem &fake = system_of(context);
    if (fake.live.erase(reinterpret_cast<std::uintptr_t>(object)) == 0) {
        ++fake.bad_releases;
    }
}

std::uint64_t fake_now_ms(void *context) { return system_of(context).now_ms; }

// The loader table of the fake system, with every entry point present.
gpu::GpuLoaderTable fake_loader(FakeSystem &fake) {
    gpu::GpuLoaderTable table;
    table.context = &fake;
    table.load_library_ex_w = &fake_load_library;
    table.create_dxgi_factory = &fake_create_dxgi_factory;
    table.enumerate_adapter = &fake_enumerate_adapter;
    table.d3d12_create_device = &fake_create_device;
    table.max_feature_level = &fake_max_feature_level;
    table.query_video_memory_budget = &fake_query_budget;
    table.d3d12_serialize_root_signature = &fake_serialize_root_signature;
    table.d3d_compile = &fake_d3d_compile;
    table.release = &fake_release;
    return table;
}

gpu::ClockSeam fake_clock(FakeSystem &fake) {
    gpu::ClockSeam clock;
    clock.now_ms = &fake_now_ms;
    clock.context = &fake;
    return clock;
}

// A system where every step passes: one hardware adapter with 512 MB of dedicated memory and a
// budget of 400 MB.
FakeSystem healthy_system() {
    FakeSystem fake;
    fake.adapters.push_back(FakeAdapter{"Fake Hardware GPU", false, 512 * kMiB});
    fake.budget_bytes = 400 * kMiB;
    return fake;
}

std::size_t count_loads(const FakeSystem &fake, const std::string &name) {
    std::size_t count = 0;
    for (const LoadCall &load : fake.loads) {
        if (load.name == name) {
            ++count;
        }
    }
    return count;
}

// Every library load of a check names a bare file name, with no folder, and asks for the system
// folder only (D1).
void require_system_folder_loads(const FakeSystem &fake) {
    for (const LoadCall &load : fake.loads) {
        REQUIRE(load.name.find_first_of("\\/:") == std::string::npos);
        REQUIRE(load.flags == kLoadLibrarySearchSystem32);
    }
}

} // namespace

TEST_CASE("the three libraries load by bare name with the system folder flag", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    REQUIRE(runtime.capability().usable);
    REQUIRE(fake.loads.size() == 3);
    REQUIRE(count_loads(fake, "d3d12.dll") == 1);
    REQUIRE(count_loads(fake, "dxgi.dll") == 1);
    REQUIRE(count_loads(fake, "d3dcompiler_47.dll") == 1);
    require_system_folder_loads(fake);
}

TEST_CASE("every library load of a failing check uses the system folder flag", "[path][gpu]") {
    SECTION("no d3d12.dll") {
        FakeSystem fake = healthy_system();
        fake.has_d3d12 = false;
        gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
        REQUIRE_FALSE(runtime.capability().usable);
        require_system_folder_loads(fake);
    }
    SECTION("no dxgi.dll") {
        FakeSystem fake = healthy_system();
        fake.has_dxgi = false;
        gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
        REQUIRE_FALSE(runtime.capability().usable);
        require_system_folder_loads(fake);
    }
    SECTION("no d3dcompiler_47.dll") {
        FakeSystem fake = healthy_system();
        fake.has_d3dcompiler = false;
        gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
        REQUIRE_FALSE(runtime.capability().usable);
        require_system_folder_loads(fake);
    }
}

TEST_CASE("the success case reports the adapter, the feature level and the memory", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE(report.usable);
    REQUIRE(report.reason.empty());
    REQUIRE(report.adapter == "Fake Hardware GPU");
    REQUIRE_FALSE(report.software);
    REQUIRE(report.feature_level == "11_1");
    REQUIRE(report.dedicated_mb == 512);
    REQUIRE(report.budget_mb == 400);
    REQUIRE(report.max_buffer_mb == 128);
    REQUIRE(gpu::capability_report_json(report) ==
            "{\"usable\":true,\"adapter\":\"Fake Hardware "
            "GPU\",\"software\":false,\"feature_level\":\"11_1\","
            "\"dedicated_mb\":512,\"budget_mb\":400,\"max_buffer_mb\":128,\"reason\":\"\"}");
    REQUIRE(fake.device_min_levels == std::vector<std::uint32_t>{kFeatureLevel11_0});
}

TEST_CASE("no d3d12.dll gives the driver reason and creates no device", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.has_d3d12 = false;
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE_FALSE(report.usable);
    REQUIRE(report.reason == kNoDriverReason);
    REQUIRE(fake.loads.size() == 1);
    REQUIRE(fake.device_min_levels.empty());
}

TEST_CASE("no hardware adapter gives the driver reason, and WARP is never chosen", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.adapters.clear();
    fake.adapters.push_back(FakeAdapter{"Microsoft Basic Render Driver", true, 0});
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE_FALSE(report.usable);
    REQUIRE(report.reason == kNoDriverReason);
    REQUIRE(fake.device_min_levels.empty());
}

TEST_CASE("the hardware adapter is chosen before the software adapter", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.adapters.insert(fake.adapters.begin(),
                         FakeAdapter{"Microsoft Basic Render Driver", true, 0});
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE(report.usable);
    REQUIRE(report.adapter == "Fake Hardware GPU");
    REQUIRE(fake.device_adapters == std::vector<std::string>{"Fake Hardware GPU"});
}

TEST_CASE("a device that fails at feature level 11_0 gives the Direct3D 12 reason", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.device_fails = true;
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE_FALSE(report.usable);
    REQUIRE(report.reason == kNoDirect3d12Reason);
    REQUIRE(fake.device_min_levels == std::vector<std::uint32_t>{kFeatureLevel11_0});
    // The kernels do not depend on an adapter, so they compile before the adapter steps.
    REQUIRE(fake.compiles.size() == 5);
}

TEST_CASE("a device at feature level 10 gives the Direct3D 12 reason", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.max_level = kFeatureLevel10;
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE_FALSE(report.usable);
    REQUIRE(report.reason == kNoDirect3d12Reason);
    REQUIRE(fake.device_min_levels == std::vector<std::uint32_t>{kFeatureLevel11_0});
}

TEST_CASE("a missing d3dcompiler_47.dll gives the shader compiler reason", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.has_d3dcompiler = false;
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE_FALSE(report.usable);
    REQUIRE(report.reason == kNoShaderCompilerReason);
    REQUIRE(fake.compiles.empty());
}

TEST_CASE("a kernel that does not compile gives the kernel reason and its messages",
          "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.failing_kernel = "gains";
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE_FALSE(report.usable);
    REQUIRE(report.reason == kKernelsReason);
    REQUIRE(runtime.compile_error() == "gains: error X3000: fake compile error");
    REQUIRE(runtime.kernels().empty());
    // The kernels after the failing one are not compiled: begin, geometry and gains.
    REQUIRE(fake.compiles.size() == 3);
}

TEST_CASE("a memory budget that cannot be read takes half of the dedicated memory", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    // The fake still writes its 400 MB budget: the failed query must not use that value.
    fake.budget_status = gpu::BudgetStatus::kFailed;
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE(report.usable);
    REQUIRE(report.reason.empty());
    REQUIRE(report.dedicated_mb == 512);
    REQUIRE(report.budget_mb == 256);
    REQUIRE(runtime.live_gpu_objects() == 0);
    REQUIRE(fake.live.size() == 1);
    REQUIRE(fake.bad_releases == 0);
}

TEST_CASE("a memory budget that is not offered takes half of the dedicated memory", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.budget_status = gpu::BudgetStatus::kNotOffered;
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability();
    REQUIRE(report.usable);
    REQUIRE(report.dedicated_mb == 512);
    REQUIRE(report.budget_mb == 256);
}

TEST_CASE("a missing entry point fails the step that needs it", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    gpu::GpuLoaderTable table = fake_loader(fake);
    SECTION("no DXGI factory entry point") {
        table.create_dxgi_factory = nullptr;
        gpu::GpuRuntime runtime(table, fake_clock(fake));
        REQUIRE(runtime.capability().reason == kNoDriverReason);
    }
    SECTION("no adapter enumeration entry point") {
        table.enumerate_adapter = nullptr;
        gpu::GpuRuntime runtime(table, fake_clock(fake));
        REQUIRE(runtime.capability().reason == kNoDriverReason);
    }
    SECTION("no device creation entry point") {
        table.d3d12_create_device = nullptr;
        gpu::GpuRuntime runtime(table, fake_clock(fake));
        REQUIRE(runtime.capability().reason == kNoDirect3d12Reason);
    }
    SECTION("no root signature serializer") {
        table.d3d12_serialize_root_signature = nullptr;
        gpu::GpuRuntime runtime(table, fake_clock(fake));
        REQUIRE(runtime.capability().reason == kNoDirect3d12Reason);
    }
    SECTION("no compiler entry point") {
        table.d3d_compile = nullptr;
        gpu::GpuRuntime runtime(table, fake_clock(fake));
        REQUIRE(runtime.capability().reason == kNoShaderCompilerReason);
    }
    SECTION("no budget query: half of the dedicated memory") {
        table.query_video_memory_budget = nullptr;
        gpu::GpuRuntime runtime(table, fake_clock(fake));
        const gpu::CapabilityReport report = runtime.capability();
        REQUIRE(report.usable);
        REQUIRE(report.budget_mb == 256);
    }
}

TEST_CASE("the capability report is cached until a refresh", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport first = runtime.capability();
    REQUIRE(first.budget_mb == 400);
    REQUIRE(fake.loads.size() == 3);

    const gpu::CapabilityReport second = runtime.capability();
    REQUIRE(fake.loads.size() == 3);
    REQUIRE(second.budget_mb == 400);

    fake.budget_bytes = 300 * kMiB;
    const gpu::CapabilityReport refreshed = runtime.refresh_capability();
    REQUIRE(fake.loads.size() == 6);
    REQUIRE(refreshed.budget_mb == 300);
    REQUIRE(runtime.capability().budget_mb == 300);
    REQUIRE(fake.loads.size() == 6);
}

TEST_CASE("the check compiles the engine kernels for cs_5_1 with IEEE strictness", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    REQUIRE(runtime.capability().usable);

    const std::vector<std::string> expected = {"begin", "geometry", "gains", "select", "apply"};
    REQUIRE(fake.compiles.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        REQUIRE(fake.compiles[i].name == expected[i]);
        REQUIRE(fake.compiles[i].target == "cs_5_1");
        REQUIRE(fake.compiles[i].flags == kD3dCompileIeeeStrictness);
        REQUIRE(fake.compiles[i].text_size > 0);
    }
    const std::vector<gpu::KernelCode> kernels = runtime.kernels();
    REQUIRE(kernels.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        REQUIRE(kernels[i].name == expected[i]);
        REQUIRE(kernels[i].bytecode.size() == 4);
    }
    REQUIRE(runtime.compile_error().empty());
}

TEST_CASE("the check releases every COM object except the factory it keeps", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    {
        gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
        REQUIRE(runtime.capability().usable);
        REQUIRE(runtime.live_gpu_objects() == 0);
        REQUIRE(fake.live.size() == 1);
        REQUIRE(fake.live.begin()->second.kind == FakeKind::kFactory);
        REQUIRE(fake.bad_releases == 0);
    }
    REQUIRE(fake.live.empty());
    REQUIRE(fake.bad_releases == 0);
}

TEST_CASE("a failed check releases the adapter and the device it created", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    SECTION("the device fails") { fake.device_fails = true; }
    SECTION("the kernel does not compile") { fake.failing_kernel = "apply"; }
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    REQUIRE_FALSE(runtime.capability().usable);
    REQUIRE(runtime.live_gpu_objects() == 0);
    REQUIRE(fake.live.size() == 1);
    REQUIRE(fake.bad_releases == 0);
}

TEST_CASE("the runtime reads time through the injected clock", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.now_ms = 1234;
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::ClockSeam clock = runtime.clock();
    REQUIRE(clock.now_ms(clock.context) == 1234);
    fake.now_ms = 1500;
    REQUIRE(clock.now_ms(clock.context) == 1500);
}

TEST_CASE("the kernels compile without a hardware adapter, for the software engine",
          "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.adapters.clear();
    fake.adapters.push_back(FakeAdapter{"Microsoft Basic Render Driver", true, 0});
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    REQUIRE(runtime.capability().reason == kNoDriverReason);
    REQUIRE(runtime.kernels().size() == 5);
    REQUIRE(runtime.compile_error().empty());
}

TEST_CASE("a software device is refused when the kernels did not compile", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.failing_kernel = "select";
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    REQUIRE(runtime.capability(gpu::AdapterKind::kSoftware).reason == kKernelsReason);
    try {
        runtime.create_device(gpu::AdapterKind::kSoftware);
        FAIL("create_device returned a device although no kernel compiled");
    } catch (const gpu::GpuError &error) {
        REQUIRE(std::string(error.what()) == kKernelsReason);
    }
    REQUIRE(fake.device_min_levels.empty());
}

TEST_CASE("the software report is usable on WARP without a hardware GPU", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.adapters.clear();
    fake.adapters.push_back(FakeAdapter{"Microsoft Basic Render Driver", true, 0});
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    REQUIRE(runtime.capability().reason == kNoDriverReason);
    const gpu::CapabilityReport report = runtime.capability(gpu::AdapterKind::kSoftware);
    REQUIRE(report.usable);
    REQUIRE(report.reason.empty());
    REQUIRE(report.software);
    REQUIRE(report.adapter == "Microsoft Basic Render Driver");
    REQUIRE(report.feature_level == "11_1");
    REQUIRE(fake.device_adapters == std::vector<std::string>{"Microsoft Basic Render Driver"});
    REQUIRE(fake.device_min_levels == std::vector<std::uint32_t>{kFeatureLevel11_0});
}

TEST_CASE("the software report takes WARP even when a hardware adapter comes first",
          "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.adapters.insert(fake.adapters.begin(),
                         FakeAdapter{"Microsoft Basic Render Driver", true, 0});
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    const gpu::CapabilityReport report = runtime.capability(gpu::AdapterKind::kSoftware);
    REQUIRE(report.usable);
    REQUIRE(report.software);
    REQUIRE(report.adapter == "Microsoft Basic Render Driver");
    REQUIRE(fake.device_adapters == std::vector<std::string>{"Microsoft Basic Render Driver"});
}

TEST_CASE("the software report is unusable when no WARP adapter exists", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));
    REQUIRE(runtime.capability().usable);
    const gpu::CapabilityReport report = runtime.capability(gpu::AdapterKind::kSoftware);
    REQUIRE_FALSE(report.usable);
    REQUIRE(report.reason == kNoDriverReason);
}

TEST_CASE("the report of each adapter kind is cached on its own", "[path][gpu]") {
    FakeSystem fake = healthy_system();
    fake.adapters.insert(fake.adapters.begin(),
                         FakeAdapter{"Microsoft Basic Render Driver", true, 0});
    gpu::GpuRuntime runtime(fake_loader(fake), fake_clock(fake));

    REQUIRE(runtime.capability().adapter == "Fake Hardware GPU");
    REQUIRE(fake.loads.size() == 3);
    REQUIRE(runtime.capability(gpu::AdapterKind::kSoftware).adapter ==
            "Microsoft Basic Render Driver");
    REQUIRE(fake.loads.size() == 6);

    REQUIRE(runtime.capability().software == false);
    REQUIRE(runtime.capability(gpu::AdapterKind::kSoftware).software == true);
    REQUIRE(fake.loads.size() == 6);

    runtime.refresh_capability(gpu::AdapterKind::kSoftware);
    REQUIRE(fake.loads.size() == 9);
    REQUIRE(runtime.capability().adapter == "Fake Hardware GPU");
    REQUIRE(fake.loads.size() == 9);
}
