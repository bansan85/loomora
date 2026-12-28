// GPU runtime (spec 009, research D1, D8, D9, D13): the capability check, its cache, the adapter
// choice and the device creation, over the loader seam of gpu_runtime.hpp. Offers: GpuRuntime,
// system_loader_table() and system_clock(). Hides: the steps of the check and their order, the
// kernel table, the ownership of the COM objects (ComObject), and the Windows calls of the system
// section. A build without the GPU engine keeps the clock, the report and the refusal only. Thread
// use: one mutex guards the check, the report, the kernels, the error text and the factory. The
// check calls the loader under that mutex, so a concurrent call waits for the first check
// (GpuRuntime::capability).
#include "path/gpu/gpu_runtime.hpp"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "internal/config.hpp"
#include "internal/decimal.hpp"
#include "path/gpu/d3d12_device.hpp"
#include "path/gpu/gpu_capability.hpp"

#if LOOMORA_HAS_GPU_ENGINE
// Used by the engine only: without the engine, <mutex> does not compile on the MinGW-w64 win32
// model below Vista.
#include <mutex>

// The Windows headers belong to the system section. The two macros keep windows.h small and free of
// min and max.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>

#include "path/gpu/shader_text.hpp"
#endif

namespace loomora {
namespace path {
namespace gpu {

namespace {

// Clock of the system: steady_clock in milliseconds. The clock takes no context.
std::uint64_t steady_now_ms(void *) {
    const std::chrono::steady_clock::duration since_epoch =
        std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(since_epoch).count());
}

} // namespace

ClockSeam system_clock() {
    ClockSeam seam;
    seam.now_ms = &steady_now_ms;
    seam.context = nullptr;
    return seam;
}

bool is_software_adapter(bool flagged_software, std::uint32_t vendor_id, std::uint32_t device_id) {
    return flagged_software || (vendor_id == 0x1414 && device_id == 0x8c);
}

#if LOOMORA_HAS_GPU_ENGINE

namespace {

const std::uint64_t kMiB = 1024 * 1024;
// Feature level that the device must reach, 11_0 (research D8).
const std::uint32_t kMinimumFeatureLevel = D3D_FEATURE_LEVEL_11_0;
// Flags of LoadLibraryExW: the system folder only, so that a library next to the program is never
// loaded (research D1).
const DWORD kSystemFolderFlag = LOAD_LIBRARY_SEARCH_SYSTEM32;
const char kShaderTarget[] = "cs_5_1";
const char kEntryPoint[] = "main";
const std::uint32_t kCompileFlags = D3DCOMPILE_IEEE_STRICTNESS;

// A kernel of the engine (research D11). file is the name of its embedded text. The kernels of
// selftest.hlsl are not listed: the engine never dispatches them, and they are compiled by the
// tests only.
struct KernelFile {
    const char *name;
    const char *file;
};

const KernelFile kKernelFiles[] = {
    {"begin", "begin.hlsl"},   {"geometry", "geometry.hlsl"}, {"gains", "gains.hlsl"},
    {"select", "select.hlsl"}, {"apply", "apply.hlsl"},
};

// Name of a feature level value, for example "11_1" for 0xb100 (data-model.md, GPU capability
// report).
std::string feature_level_name(std::uint32_t level) {
    return loomora::internal::decimal(level >> 12) + "_" +
           loomora::internal::decimal((level >> 8) & 0xf);
}

// Report of a usable adapter with the level and the budget that the check measured.
CapabilityReport usable_report(const AdapterInfo &info, std::uint32_t level,
                               std::uint64_t budget_bytes) {
    CapabilityReport report;
    report.usable = true;
    report.adapter = info.name;
    report.software = info.software;
    report.feature_level = feature_level_name(level);
    report.dedicated_mb = info.dedicated_bytes / kMiB;
    report.budget_mb = budget_bytes / kMiB;
    report.max_buffer_mb = max_buffer_mb_for(report.dedicated_mb);
    return report;
}

// Message of a failed device creation: the HRESULT in hexadecimal, for the caller of create_device.
std::string device_failure_text(std::int32_t hr) {
    static const char kHex[] = "0123456789ABCDEF";
    std::string digits(8, '0');
    std::uint32_t value = static_cast<std::uint32_t>(hr);
    for (std::size_t i = digits.size(); i > 0; --i) {
        digits[i - 1] = kHex[value & 0xf];
        value >>= 4;
    }
    return "Direct3D 12 device creation failed, HRESULT 0x" + digits + ".";
}

// Source of an embedded kernel text, with the options of every kernel of the engine (research D1,
// D11). name is the name that the compiler gives in its messages.
ShaderSource kernel_source(const char *name, const char *text, const char *entry_point) {
    const ShaderSource source = {name,        text,          std::strlen(text),
                                 entry_point, kShaderTarget, kCompileFlags};
    return source;
}

// Compiles source with the compiler of the loader seam. On success it writes the bytecode and
// returns true. On failure it writes the compiler messages, or the reason when the compiler is
// missing, and returns false.
bool compile_source(const GpuLoaderTable &loader, const ShaderSource &source,
                    std::vector<unsigned char> *bytecode, std::string *messages) {
    if (loader.d3d_compile == nullptr) {
        *messages = unusable_reason(UnusableCause::kNoShaderCompiler);
        return false;
    }
    return loader.d3d_compile(loader.context, source, bytecode, messages);
}

// Owns one COM object of the loader seam and releases it with the seam's release function when it
// is reset or destroyed. It holds no object when it is given null.
class ComObject {
  public:
    ComObject(ReleaseFn release, void *context, void *object)
        : release_(release), context_(context), object_(object) {}
    ~ComObject() { reset(); }
    ComObject(const ComObject &) = delete;
    ComObject &operator=(const ComObject &) = delete;

    void *get() const { return object_; }

    // Releases the current object, then owns object.
    void assign(void *object) {
        reset();
        object_ = object;
    }

    // Releases the object, if any, and holds nothing.
    void reset() {
        if (object_ != nullptr) {
            release_(context_, object_);
            object_ = nullptr;
        }
    }

    // Gives up ownership. The caller is then responsible for the returned object.
    void *detach() {
        void *object = object_;
        object_ = nullptr;
        return object;
    }

  private:
    ReleaseFn release_;
    void *context_;
    void *object_;
};

} // namespace

// State of one runtime (GpuRuntime). loader and clock are fixed at construction. Every other member
// is guarded by mutex.
struct GpuRuntime::Impl {
    Impl(const GpuLoaderTable &loader_table, const ClockSeam &clock_seam);

    // Index of the report slot of kind: 0 for the hardware adapter, 1 for WARP.
    static std::size_t slot_of(AdapterKind kind);

    // Runs the steps of research D8 for kind and returns its report. The caller holds mutex. Each
    // step that fails sets the cause and stops the check, and the objects of the check are released
    // before it returns.
    CapabilityReport run_check(AdapterKind kind);

    // Returns the report of kind, and runs the check first when kind has none yet. The caller holds
    // mutex.
    const CapabilityReport &report_of(AdapterKind kind);

    // Steps of the check. Each returns false with the cause of the failure.
    bool open_factory(UnusableCause *cause);
    bool open_adapter(AdapterKind kind, AdapterInfo *info, UnusableCause *cause);
    bool probe_device(std::uint32_t *level, UnusableCause *cause);
    bool load_compiler(UnusableCause *cause);
    bool compile_kernels(UnusableCause *cause);
    // Returns the memory budget of the adapter in bytes (research D10). It never fails.
    std::uint64_t read_budget(const AdapterInfo &info);

    // Returns the first adapter of kind in the order of research D9, with its description in info,
    // or null when there is none. The caller owns the returned object. The other adapters are
    // released.
    void *choose_adapter(AdapterKind kind, AdapterInfo *info);

    // Loads a library of the system folder. Returns false when it cannot be loaded.
    bool load_system_library(const wchar_t *name);

    GpuLoaderTable loader;
    ClockSeam clock;
    mutable std::mutex mutex;
    bool checked[2];
    CapabilityReport reports[2];
    std::vector<KernelCode> kernels;
    std::string compile_error;
    ComObject factory; // DXGI factory of the last successful open_factory, kept for create_device
                       // (research D9)
    ComObject adapter; // adapter of the check in progress
    LiveObjectCount live;
};

std::size_t GpuRuntime::Impl::slot_of(AdapterKind kind) {
    return kind == AdapterKind::kSoftware ? 1 : 0;
}

GpuRuntime::Impl::Impl(const GpuLoaderTable &loader_table, const ClockSeam &clock_seam)
    : loader(loader_table), clock(clock_seam), checked(),
      factory(loader_table.release, loader_table.context, nullptr),
      adapter(loader_table.release, loader_table.context, nullptr),
      live(std::make_shared<std::atomic<std::size_t>>(0)) {
    assert(loader_table.release != nullptr);
}

CapabilityReport GpuRuntime::Impl::run_check(AdapterKind kind) {
    kernels.clear();
    compile_error.clear();
    adapter.reset();
    UnusableCause cause = UnusableCause::kNoDriver;
    AdapterInfo info;
    std::uint32_t level = 0;
    // The kernels come before the adapter steps: they need no adapter, and the software engine
    // needs them on a host without a hardware GPU.
    const bool passed = open_factory(&cause) && load_compiler(&cause) && compile_kernels(&cause) &&
                        open_adapter(kind, &info, &cause) && probe_device(&level, &cause);
    // The budget query needs the adapter, so it runs before the adapter is released.
    const std::uint64_t budget_bytes = passed ? read_budget(info) : 0;
    adapter.reset();
    if (!passed) {
        return unusable_report(cause);
    }
    return usable_report(info, level, budget_bytes);
}

const CapabilityReport &GpuRuntime::Impl::report_of(AdapterKind kind) {
    const std::size_t slot = slot_of(kind);
    if (!checked[slot]) {
        reports[slot] = run_check(kind);
        checked[slot] = true;
    }
    return reports[slot];
}

bool GpuRuntime::Impl::open_factory(UnusableCause *cause) {
    if (!load_system_library(L"d3d12.dll") || !load_system_library(L"dxgi.dll")) {
        *cause = UnusableCause::kNoDriver;
        return false;
    }
    void *created = nullptr;
    if (loader.create_dxgi_factory == nullptr || loader.enumerate_adapter == nullptr ||
        loader.create_dxgi_factory(loader.context, &created) < 0 || created == nullptr) {
        *cause = UnusableCause::kNoDriver;
        return false;
    }
    factory.assign(created);
    return true;
}

bool GpuRuntime::Impl::open_adapter(AdapterKind kind, AdapterInfo *info, UnusableCause *cause) {
    void *chosen = choose_adapter(kind, info);
    if (chosen == nullptr) {
        *cause = UnusableCause::kNoDriver;
        return false;
    }
    adapter.assign(chosen);
    return true;
}

bool GpuRuntime::Impl::probe_device(std::uint32_t *level, UnusableCause *cause) {
    void *created = nullptr;
    // The device builds its root signature with the serializer, so a missing serializer fails this
    // step too.
    if (loader.d3d12_create_device == nullptr || loader.max_feature_level == nullptr ||
        loader.d3d12_serialize_root_signature == nullptr ||
        loader.d3d12_create_device(loader.context, adapter.get(), kMinimumFeatureLevel, &created) <
            0 ||
        created == nullptr) {
        *cause = UnusableCause::kNoDirect3d12;
        return false;
    }
    live->fetch_add(1);
    ComObject device(loader.release, loader.context, created);
    const std::uint32_t highest = loader.max_feature_level(loader.context, created);
    device.reset();
    live->fetch_sub(1);
    if (highest < kMinimumFeatureLevel) {
        *cause = UnusableCause::kNoDirect3d12;
        return false;
    }
    *level = highest;
    return true;
}

bool GpuRuntime::Impl::load_compiler(UnusableCause *cause) {
    if (!load_system_library(L"d3dcompiler_47.dll") || loader.d3d_compile == nullptr) {
        *cause = UnusableCause::kNoShaderCompiler;
        return false;
    }
    return true;
}

bool GpuRuntime::Impl::compile_kernels(UnusableCause *cause) {
    std::vector<KernelCode> compiled;
    for (const KernelFile &kernel : kKernelFiles) {
        const char *text = shader_text(kernel.file);
        if (text == nullptr) {
            compile_error =
                std::string(kernel.name) + ": the embedded text of " + kernel.file + " is missing";
            *cause = UnusableCause::kKernelCompileFailed;
            return false;
        }
        KernelCode code;
        code.name = kernel.name;
        std::string messages;
        if (!compile_source(loader, kernel_source(kernel.name, text, kEntryPoint), &code.bytecode,
                            &messages)) {
            compile_error = std::string(kernel.name) + ": " + messages;
            *cause = UnusableCause::kKernelCompileFailed;
            return false;
        }
        compiled.push_back(std::move(code));
    }
    kernels = std::move(compiled);
    return true;
}

std::uint64_t GpuRuntime::Impl::read_budget(const AdapterInfo &info) {
    std::uint64_t budget_bytes = 0;
    const BudgetStatus status =
        loader.query_video_memory_budget == nullptr
            ? BudgetStatus::kNotOffered
            : loader.query_video_memory_budget(loader.context, adapter.get(), &budget_bytes);
    // Half of the dedicated memory when the query is not offered or fails (research D10).
    if (status == BudgetStatus::kRead) {
        return budget_bytes;
    }
    return info.dedicated_bytes / 2;
}

void *GpuRuntime::Impl::choose_adapter(AdapterKind kind, AdapterInfo *info) {
    if (loader.enumerate_adapter == nullptr) {
        return nullptr;
    }
    for (std::uint32_t index = 0;; ++index) {
        AdapterInfo candidate;
        if (!loader.enumerate_adapter(loader.context, factory.get(), index, &candidate)) {
            return nullptr;
        }
        ComObject owned(loader.release, loader.context, candidate.adapter);
        if (candidate.software == (kind == AdapterKind::kSoftware)) {
            *info = candidate;
            return owned.detach();
        }
    }
}

bool GpuRuntime::Impl::load_system_library(const wchar_t *name) {
    return loader.load_library_ex_w != nullptr &&
           loader.load_library_ex_w(loader.context, name, kSystemFolderFlag) != nullptr;
}

GpuRuntime::GpuRuntime(const GpuLoaderTable &loader, const ClockSeam &clock)
    : impl_(new Impl(loader, clock)) {}

GpuRuntime::~GpuRuntime() = default;

CapabilityReport GpuRuntime::capability(AdapterKind kind) {
    std::lock_guard<std::mutex> guard(impl_->mutex);
    return impl_->report_of(kind);
}

CapabilityReport GpuRuntime::refresh_capability(AdapterKind kind) {
    std::lock_guard<std::mutex> guard(impl_->mutex);
    const std::size_t slot = Impl::slot_of(kind);
    impl_->reports[slot] = impl_->run_check(kind);
    impl_->checked[slot] = true;
    return impl_->reports[slot];
}

std::unique_ptr<D3D12Device> GpuRuntime::create_device(AdapterKind kind) {
    std::lock_guard<std::mutex> guard(impl_->mutex);
    const CapabilityReport &report = impl_->report_of(kind);
    if (!report.usable) {
        throw GpuError(report.reason);
    }
    if (impl_->factory.get() == nullptr) {
        throw GpuError(unusable_reason(UnusableCause::kNoDriver));
    }
    if (impl_->kernels.empty()) {
        throw GpuError(unusable_reason(UnusableCause::kKernelCompileFailed));
    }
    AdapterInfo info;
    ComObject chosen(impl_->loader.release, impl_->loader.context,
                     impl_->choose_adapter(kind, &info));
    if (chosen.get() == nullptr) {
        throw GpuError(unusable_reason(UnusableCause::kNoDriver));
    }
    if (impl_->loader.d3d12_create_device == nullptr) {
        throw GpuError(unusable_reason(UnusableCause::kNoDirect3d12));
    }
    void *device = nullptr;
    const std::int32_t hr = impl_->loader.d3d12_create_device(impl_->loader.context, chosen.get(),
                                                              kMinimumFeatureLevel, &device);
    if (hr < 0 || device == nullptr) {
        throw GpuError(device_failure_text(hr));
    }
    // open takes ownership of the device object in every case. On failure it releases the object
    // and counts nothing.
    std::unique_ptr<D3D12Device> opened;
    const GpuLoaderTable &loader = impl_->loader;
    const DeviceStatus status = D3D12Device::open(device, loader.d3d12_serialize_root_signature,
                                                  loader.context, impl_->live, &opened);
    if (!status.ok) {
        throw GpuError(status.message);
    }
    return opened;
}

std::vector<KernelCode> GpuRuntime::kernels() const {
    std::lock_guard<std::mutex> guard(impl_->mutex);
    return impl_->kernels;
}

std::string GpuRuntime::compile_error() const {
    std::lock_guard<std::mutex> guard(impl_->mutex);
    return impl_->compile_error;
}

KernelCode GpuRuntime::compile_kernel(const char *file_name, const char *entry_point) const {
    assert(file_name != nullptr && entry_point != nullptr);
    const char *text = shader_text(file_name);
    if (text == nullptr) {
        throw GpuError("no embedded kernel file named " + std::string(file_name));
    }
    KernelCode code;
    code.name = entry_point;
    std::string messages;
    if (!compile_source(impl_->loader, kernel_source(file_name, text, entry_point), &code.bytecode,
                        &messages)) {
        throw GpuError(std::string(file_name) + ", entry point " + entry_point + ": " + messages);
    }
    return code;
}

const ClockSeam &GpuRuntime::clock() const { return impl_->clock; }

std::size_t GpuRuntime::live_gpu_objects() const { return impl_->live->load(); }

// ---- System section: the Windows libraries, reached through the entry points of the loader seam
// ----

namespace {

typedef HRESULT(WINAPI *CreateDXGIFactory1Entry)(REFIID riid, void **factory);
typedef HRESULT(WINAPI *D3D12CreateDeviceEntry)(IUnknown *adapter, D3D_FEATURE_LEVEL minimum_level,
                                                REFIID riid, void **device);
typedef HRESULT(WINAPI *D3DCompileEntry)(LPCVOID source, SIZE_T source_size, LPCSTR source_name,
                                         const D3D_SHADER_MACRO *defines, ID3DInclude *include,
                                         LPCSTR entry_point, LPCSTR target, UINT flags1,
                                         UINT flags2, ID3DBlob **code, ID3DBlob **errors);

typedef HRESULT(WINAPI *D3D12SerializeRootSignatureEntry)(
    const D3D12_ROOT_SIGNATURE_DESC *description, D3D_ROOT_SIGNATURE_VERSION version,
    ID3DBlob **blob, ID3DBlob **errors);

// Entry points resolved from the system libraries. A null pointer means the library or the symbol
// is missing.
struct SystemEntries {
    CreateDXGIFactory1Entry create_dxgi_factory1;
    D3D12CreateDeviceEntry d3d12_create_device;
    D3D12SerializeRootSignatureEntry serialize_root_signature;
    D3DCompileEntry d3d_compile;
};

FARPROC entry_of(HMODULE module, const char *name) {
    return module == nullptr ? nullptr : GetProcAddress(module, name);
}

// Loads dxgi.dll, d3d12.dll and d3dcompiler_47.dll from the system folder and resolves their entry
// points. The modules stay loaded for the life of the process.
SystemEntries resolve_system_entries() {
    SystemEntries entries = {};
    const HMODULE dxgi = LoadLibraryExW(L"dxgi.dll", nullptr, kSystemFolderFlag);
    const HMODULE d3d12 = LoadLibraryExW(L"d3d12.dll", nullptr, kSystemFolderFlag);
    const HMODULE compiler = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, kSystemFolderFlag);
    entries.create_dxgi_factory1 =
        reinterpret_cast<CreateDXGIFactory1Entry>(entry_of(dxgi, "CreateDXGIFactory1"));
    entries.d3d12_create_device =
        reinterpret_cast<D3D12CreateDeviceEntry>(entry_of(d3d12, "D3D12CreateDevice"));
    entries.serialize_root_signature = reinterpret_cast<D3D12SerializeRootSignatureEntry>(
        entry_of(d3d12, "D3D12SerializeRootSignature"));
    entries.d3d_compile = reinterpret_cast<D3DCompileEntry>(entry_of(compiler, "D3DCompile"));
    return entries;
}

void *system_load_library(void *, const wchar_t *name, std::uint32_t flags) {
    return LoadLibraryExW(name, nullptr, flags);
}

std::int32_t system_create_dxgi_factory(void *context, void **factory) {
    const SystemEntries &entries = *static_cast<const SystemEntries *>(context);
    if (entries.create_dxgi_factory1 == nullptr) {
        return E_FAIL;
    }
    IDXGIFactory1 *created = nullptr;
    const HRESULT hr =
        entries.create_dxgi_factory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&created));
    if (SUCCEEDED(hr)) {
        *factory = created;
    }
    return hr;
}

// UTF-8 text of a description of the system. Empty when the conversion fails.
std::string utf8_of(const WCHAR *text) {
    const int needed = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) {
        return std::string();
    }
    std::vector<char> buffer(static_cast<std::size_t>(needed));
    WideCharToMultiByte(CP_UTF8, 0, text, -1, buffer.data(), needed, nullptr, nullptr);
    return std::string(buffer.data());
}

// Dedicated video memory of an adapter in bytes, or 0 when its description cannot be read.
std::uint64_t dedicated_memory(IDXGIAdapter1 *adapter) {
    DXGI_ADAPTER_DESC1 desc = {};
    if (FAILED(adapter->GetDesc1(&desc))) {
        return 0;
    }
    return static_cast<std::uint64_t>(desc.DedicatedVideoMemory);
}

// Describes an adapter whose ownership passes to info. Releases the adapter and returns false when
// its description cannot be read.
bool describe_adapter(IDXGIAdapter1 *adapter, AdapterInfo *info) {
    DXGI_ADAPTER_DESC1 desc = {};
    if (FAILED(adapter->GetDesc1(&desc))) {
        adapter->Release();
        return false;
    }
    info->adapter = adapter;
    info->name = utf8_of(desc.Description);
    info->software = is_software_adapter((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0,
                                         desc.VendorId, desc.DeviceId);
    info->dedicated_bytes = static_cast<std::uint64_t>(desc.DedicatedVideoMemory);
    return true;
}

// Fallback of research D9 without IDXGIFactory6: the adapters are ordered by dedicated memory,
// largest first. The list is read on each call. The end of the list is the first adapter that
// cannot be enumerated.
bool enumerate_by_memory(IDXGIFactory1 *dxgi, std::uint32_t index, AdapterInfo *info) {
    std::vector<IDXGIAdapter1 *> listed;
    for (UINT i = 0;; ++i) {
        IDXGIAdapter1 *adapter = nullptr;
        if (FAILED(dxgi->EnumAdapters1(i, &adapter))) {
            break;
        }
        listed.push_back(adapter);
    }
    std::stable_sort(listed.begin(), listed.end(), [](IDXGIAdapter1 *a, IDXGIAdapter1 *b) {
        return dedicated_memory(a) > dedicated_memory(b);
    });
    const bool found = index < listed.size();
    for (std::size_t i = 0; i < listed.size(); ++i) {
        if (!found || i != index) {
            listed[i]->Release();
        }
    }
    return found && describe_adapter(listed[index], info);
}

bool system_enumerate_adapter(void *, void *factory, std::uint32_t index, AdapterInfo *info) {
    IDXGIFactory1 *dxgi = static_cast<IDXGIFactory1 *>(factory);
    IDXGIFactory6 *factory6 = nullptr;
    if (FAILED(
            dxgi->QueryInterface(__uuidof(IDXGIFactory6), reinterpret_cast<void **>(&factory6)))) {
        return enumerate_by_memory(dxgi, index, info);
    }
    IDXGIAdapter1 *adapter = nullptr;
    const HRESULT hr = factory6->EnumAdapterByGpuPreference(
        index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, __uuidof(IDXGIAdapter1),
        reinterpret_cast<void **>(&adapter));
    factory6->Release();
    if (FAILED(hr)) {
        return false;
    }
    return describe_adapter(adapter, info);
}

std::int32_t system_d3d12_create_device(void *context, void *adapter, std::uint32_t minimum_level,
                                        void **device) {
    const SystemEntries &entries = *static_cast<const SystemEntries *>(context);
    if (entries.d3d12_create_device == nullptr) {
        return E_FAIL;
    }
    return entries.d3d12_create_device(static_cast<IUnknown *>(adapter),
                                       static_cast<D3D_FEATURE_LEVEL>(minimum_level),
                                       __uuidof(ID3D12Device), device);
}

std::uint32_t system_max_feature_level(void *, void *device) {
    ID3D12Device *d3d12 = static_cast<ID3D12Device *>(device);
    const D3D_FEATURE_LEVEL requested[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_11_1,
                                           D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_12_1,
                                           D3D_FEATURE_LEVEL_12_2};
    D3D12_FEATURE_DATA_FEATURE_LEVELS levels = {};
    levels.NumFeatureLevels = static_cast<UINT>(sizeof(requested) / sizeof(requested[0]));
    levels.pFeatureLevelsRequested = requested;
    if (FAILED(d3d12->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &levels, sizeof(levels)))) {
        return 0;
    }
    return static_cast<std::uint32_t>(levels.MaxSupportedFeatureLevel);
}

BudgetStatus system_query_budget(void *, void *adapter, std::uint64_t *budget_bytes) {
    IDXGIAdapter3 *adapter3 = nullptr;
    if (FAILED(static_cast<IUnknown *>(adapter)->QueryInterface(
            __uuidof(IDXGIAdapter3), reinterpret_cast<void **>(&adapter3)))) {
        return BudgetStatus::kNotOffered;
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    const HRESULT hr = adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
    adapter3->Release();
    if (FAILED(hr)) {
        return BudgetStatus::kFailed;
    }
    *budget_bytes = static_cast<std::uint64_t>(info.Budget);
    return BudgetStatus::kRead;
}

// Serves the #include directives of a kernel from the embedded texts, so that no kernel file is
// read from disk.
class EmbeddedIncludes : public ID3DInclude {
  public:
    HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, LPCSTR file_name, LPCVOID, LPCVOID *data,
                                   UINT *bytes) override {
        const char *text = shader_text(file_name);
        if (text == nullptr) {
            return E_FAIL;
        }
        const std::size_t length = std::strlen(text);
        if (length > UINT_MAX) {
            return E_FAIL;
        }
        *data = text;
        *bytes = static_cast<UINT>(length);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Close(LPCVOID) override { return S_OK; }
};

bool system_d3d_compile(void *context, const ShaderSource &source,
                        std::vector<unsigned char> *bytecode, std::string *messages) {
    const SystemEntries &entries = *static_cast<const SystemEntries *>(context);
    if (entries.d3d_compile == nullptr) {
        *messages = "d3dcompiler_47.dll has no D3DCompile entry point";
        return false;
    }
    EmbeddedIncludes includes;
    ID3DBlob *code = nullptr;
    ID3DBlob *errors = nullptr;
    const HRESULT hr =
        entries.d3d_compile(source.text, source.text_size, source.name, nullptr, &includes,
                            source.entry_point, source.target, source.flags, 0, &code, &errors);
    messages->clear();
    if (errors != nullptr) {
        messages->assign(static_cast<const char *>(errors->GetBufferPointer()),
                         errors->GetBufferSize());
        errors->Release();
    }
    if (FAILED(hr) || code == nullptr) {
        if (code != nullptr) {
            code->Release();
        }
        return false;
    }
    const unsigned char *begin = static_cast<const unsigned char *>(code->GetBufferPointer());
    bytecode->assign(begin, begin + code->GetBufferSize());
    code->Release();
    return true;
}

// Serializes a version 1.0 root signature description (the pointer of a D3D12_ROOT_SIGNATURE_DESC).
std::int32_t system_serialize_root_signature(void *context, const void *description,
                                             std::vector<unsigned char> *serialized,
                                             std::string *messages) {
    const SystemEntries &entries = *static_cast<const SystemEntries *>(context);
    if (entries.serialize_root_signature == nullptr) {
        *messages = "d3d12.dll has no D3D12SerializeRootSignature entry point";
        return E_FAIL;
    }
    ID3DBlob *blob = nullptr;
    ID3DBlob *errors = nullptr;
    const HRESULT hr = entries.serialize_root_signature(
        static_cast<const D3D12_ROOT_SIGNATURE_DESC *>(description), D3D_ROOT_SIGNATURE_VERSION_1,
        &blob, &errors);
    messages->clear();
    if (errors != nullptr) {
        messages->assign(static_cast<const char *>(errors->GetBufferPointer()),
                         errors->GetBufferSize());
        errors->Release();
    }
    if (FAILED(hr)) {
        if (blob != nullptr) {
            blob->Release();
        }
        return hr;
    }
    if (blob == nullptr) {
        return E_FAIL;
    }
    const unsigned char *begin = static_cast<const unsigned char *>(blob->GetBufferPointer());
    serialized->assign(begin, begin + blob->GetBufferSize());
    blob->Release();
    return hr;
}

void system_release(void *, void *object) { static_cast<IUnknown *>(object)->Release(); }

#if LOOMORA_UI_TEST_DOUBLE
// Test double only: true when the environment variable LOOMORA_TEST_GPU_REPORT is "unusable". The UI test runner sets it
// (double_env of a scenario) so that the library finds no Direct3D 12 whatever the host has.
bool test_gpu_report_unusable() {
    wchar_t value[16] = {};
    const DWORD length = GetEnvironmentVariableW(L"LOOMORA_TEST_GPU_REPORT", value, 16);
    return length == 8 && std::wcscmp(value, L"unusable") == 0;
}
#endif

} // namespace

GpuLoaderTable system_loader_table() {
    static SystemEntries entries = resolve_system_entries();
    GpuLoaderTable table = {};
    table.context = &entries;
    table.load_library_ex_w = &system_load_library;
    table.create_dxgi_factory = &system_create_dxgi_factory;
    table.enumerate_adapter = &system_enumerate_adapter;
    table.d3d12_create_device = &system_d3d12_create_device;
    table.d3d12_serialize_root_signature = &system_serialize_root_signature;
    table.max_feature_level = &system_max_feature_level;
    table.query_video_memory_budget = &system_query_budget;
    table.d3d_compile = &system_d3d_compile;
    table.release = &system_release;
#if LOOMORA_UI_TEST_DOUBLE
    // Without a library loader the runtime finds no driver, so its report is unusable.
    if (test_gpu_report_unusable())
        table.load_library_ex_w = nullptr;
#endif
    return table;
}

#else

// Without the GPU engine the runtime keeps the clock. Every check reports the build, and no entry
// point is set.
struct GpuRuntime::Impl {
    explicit Impl(const ClockSeam &clock_seam) : clock(clock_seam) {}

    ClockSeam clock;
};

GpuRuntime::GpuRuntime(const GpuLoaderTable &, const ClockSeam &clock) : impl_(new Impl(clock)) {}

GpuRuntime::~GpuRuntime() = default;

CapabilityReport GpuRuntime::capability(AdapterKind) {
    return unusable_report(UnusableCause::kNoEngineInBuild);
}

CapabilityReport GpuRuntime::refresh_capability(AdapterKind) {
    return unusable_report(UnusableCause::kNoEngineInBuild);
}

std::unique_ptr<D3D12Device> GpuRuntime::create_device(AdapterKind) {
    throw GpuError(unusable_reason(UnusableCause::kNoEngineInBuild));
}

std::vector<KernelCode> GpuRuntime::kernels() const { return std::vector<KernelCode>(); }

std::string GpuRuntime::compile_error() const { return std::string(); }

KernelCode GpuRuntime::compile_kernel(const char *, const char *) const {
    throw GpuError(unusable_reason(UnusableCause::kNoEngineInBuild));
}

const ClockSeam &GpuRuntime::clock() const { return impl_->clock; }

std::size_t GpuRuntime::live_gpu_objects() const { return 0; }

namespace {

// The release entry of the disabled loader. This build creates no COM object, so nothing is ever
// released.
void disabled_release(void *, void *) {}

} // namespace

// The loader table of a build without the GPU engine: every entry point is null except release,
// which does nothing.
GpuLoaderTable system_loader_table() {
    GpuLoaderTable table = {};
    table.release = &disabled_release;
    return table;
}

#endif

} // namespace gpu
} // namespace path
} // namespace loomora
