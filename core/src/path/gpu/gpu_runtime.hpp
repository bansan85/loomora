// GPU runtime (spec 009, research D1, D8, D9, D13). It loads Direct3D 12, DXGI and the shader
// compiler at run time, reads the clock through a seam, caches the capability report, creates the
// devices and counts the live GPU objects. Declaration only: the definitions are in gpu_runtime.cpp
// and the Windows part in its system section. Offers: capability() and refresh_capability(),
// create_device(), kernels(), compile_error(), compile_kernel(), clock(), live_gpu_objects(), and
// the system loader table and clock. Hides: the module handles, the adapter choice (research D9),
// the DXGI and COM objects, and the compiler blobs. No Direct3D type appears here. Every Windows
// entry point is a plain function pointer over void pointers, so this header compiles without the
// Windows SDK, and a test replaces the whole loader with fakes (research D12, layer 9). Thread use:
// capability(), refresh_capability(), create_device(), kernels() and compile_error() may be called
// from any thread, and the runtime serializes them. compile_kernel() reads only the loader table,
// so it needs no lock. The loader table and the clock are fixed at construction. The first call of
// capability() or create_device() for an adapter kind runs the check of that kind, and each call of
// refresh_capability() runs it again, so no call needs an earlier capability() call.
#ifndef LOOMORA_PATH_GPU_GPU_RUNTIME_HPP
#define LOOMORA_PATH_GPU_GPU_RUNTIME_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "path/gpu/gpu_capability.hpp"

namespace loomora {
namespace path {
namespace gpu {

class D3D12Device;

// Entry points of the loader seam (research D1). Each entry point receives the context of the table
// as its first argument. A null function pointer means the entry point is missing: the capability
// check then fails the step that needs it, as stated for each step in GpuRuntime::capability. The
// system table takes the entry points from the libraries of the system folder. A test fills the
// table with fakes.

// LoadLibraryExW(name, null, flags). Returns the module handle, or null when the library cannot be
// loaded. name is a bare file name. The GPU engine passes LOAD_LIBRARY_SEARCH_SYSTEM32, so that a
// library of the same name next to the program is never loaded.
typedef void *(*LoadLibraryExWFn)(void *context, const wchar_t *name, std::uint32_t flags);

// CreateDXGIFactory1. Returns an HRESULT: negative on failure. On success factory receives the
// factory object, which the caller releases with ReleaseFn.
typedef std::int32_t (*CreateDXGIFactoryFn)(void *context, void **factory);

// One adapter of an enumeration (research D9). adapter is the adapter object, which the receiver
// releases with ReleaseFn. name is the description of the adapter in UTF-8. software is true for
// the Microsoft Basic Render Driver (WARP). dedicated_bytes is the dedicated video memory of the
// adapter.
struct AdapterInfo {
    void *adapter;
    std::string name;
    bool software;
    std::uint64_t dedicated_bytes;
};

// True when the adapter is rendered by the CPU (WARP): DXGI flags it as software, or it has the
// vendor and device ids of the Microsoft Basic Render Driver. On a machine with no display driver,
// the primary adapter has these ids and no flag.
bool is_software_adapter(bool flagged_software, std::uint32_t vendor_id, std::uint32_t device_id);

// Adapter at index of the factory, in the order of research D9: high performance first. Returns
// false when index is past the last adapter or its description cannot be read, and then writes
// nothing to info. On success the caller owns info->adapter.
typedef bool (*EnumerateAdapterFn)(void *context, void *factory, std::uint32_t index,
                                   AdapterInfo *info);

// D3D12CreateDevice(adapter, minimum_feature_level, IID of the ID3D12Device interface). adapter is
// an object returned by EnumerateAdapterFn, the hardware adapter or the WARP adapter.
// minimum_feature_level is a feature level value, 0xb000 for 11_0. device receives the ID3D12Device
// object. Returns an HRESULT: zero or positive on success, negative on failure.
typedef std::int32_t (*D3D12CreateDeviceFn)(void *context, void *adapter,
                                            std::uint32_t minimum_feature_level, void **device);

// D3D12SerializeRootSignature of a root signature description (research D6). description is a
// D3D12_ROOT_SIGNATURE_DESC of version 1.0, opaque to this header. On success serialized receives
// the bytes of the serialized description, and the function returns zero or positive. On failure it
// returns a negative HRESULT and writes the compiler messages (possibly empty) to messages.
typedef std::int32_t (*D3D12SerializeRootSignatureFn)(void *context, const void *description,
                                                      std::vector<unsigned char> *serialized,
                                                      std::string *messages);

// Highest feature level that the device supports, as a feature level value (0xb100 for 11_1).
// Returns 0 when the query fails.
typedef std::uint32_t (*MaxFeatureLevelFn)(void *context, void *device);

// Result of the memory budget query (research D10).
enum class BudgetStatus {
    kRead,       // the budget was read
    kNotOffered, // the adapter has no DXGI 1.4 query, so the check takes half of the dedicated
                 // memory
    kFailed      // the query is offered and fails, so the check takes half of the dedicated memory
};

// Budget in bytes of the local video memory segment of an adapter
// (IDXGIAdapter3::QueryVideoMemoryInfo). A null entry point counts as kNotOffered.
typedef BudgetStatus (*QueryVideoMemoryBudgetFn)(void *context, void *adapter,
                                                 std::uint64_t *budget_bytes);

// One shader to compile (research D1). The text is HLSL in UTF-8, with text_size bytes.
struct ShaderSource {
    const char *name;        // kernel name, for the messages
    const char *text;        // HLSL source
    std::size_t text_size;   // bytes of text
    const char *entry_point; // function of the kernel
    const char *target;      // shader profile, "cs_5_1" for the kernels of this engine
    std::uint32_t flags;     // D3DCOMPILE_* flags, D3DCOMPILE_IEEE_STRICTNESS for this engine
};

// D3DCompile of one source. On success it writes the bytecode and returns true. On failure it
// returns false and writes the compiler messages (possibly empty). The bytecode is a copy, so no
// COM object leaves the implementation.
typedef bool (*D3DCompileFn)(void *context, const ShaderSource &source,
                             std::vector<unsigned char> *bytecode, std::string *messages);

// Releases one COM object (IUnknown::Release). Each object that an entry point above returned is
// released once.
typedef void (*ReleaseFn)(void *context, void *object);

// The loader seam: one field per entry point, and the context that every entry point receives.
// release must not be null. Any other null entry point fails the step that needs it, except the
// budget query, which takes half of the dedicated memory.
struct GpuLoaderTable {
    void *context;
    LoadLibraryExWFn load_library_ex_w;
    CreateDXGIFactoryFn create_dxgi_factory;
    EnumerateAdapterFn enumerate_adapter;
    D3D12CreateDeviceFn d3d12_create_device;
    D3D12SerializeRootSignatureFn d3d12_serialize_root_signature;
    MaxFeatureLevelFn max_feature_level;
    QueryVideoMemoryBudgetFn query_video_memory_budget;
    D3DCompileFn d3d_compile;
    ReleaseFn release;
};

// Current time in milliseconds of a monotonic clock. context is passed back unchanged. Batch timing
// (research D6) reads this seam, so a test gives its own times.
typedef std::uint64_t (*NowMsFn)(void *context);

// The clock seam. now_ms must not be null.
struct ClockSeam {
    NowMsFn now_ms;
    void *context;
};

// A compiled kernel: its name and the bytecode of the compiler.
struct KernelCode {
    std::string name;
    std::vector<unsigned char> bytecode;
};

// Adapter of a device (research D9): the first hardware adapter by high performance, or the WARP
// software adapter for the tests of the request member gpu_adapter "software".
enum class AdapterKind { kHardware, kSoftware };

// Count of live GPU objects of one runtime: devices, buffers and pipeline states. Each object adds
// one when it is created and removes one when it is released (FR-017). The runtime and its devices
// share the count.
typedef std::shared_ptr<std::atomic<std::size_t>> LiveObjectCount;

// Owns the loader table, the clock, the cached capability reports (one per adapter kind) and the
// kernels of the last check. Each report is computed once per runtime, and the C API keeps one
// runtime per process (research D8). Every device created by create_device must be destroyed before
// the runtime.
class GpuRuntime {
  public:
    // Stores the loader table and the clock. Loads nothing and starts no thread. Never fails.
    GpuRuntime(const GpuLoaderTable &loader, const ClockSeam &clock);
    ~GpuRuntime();
    GpuRuntime(const GpuRuntime &) = delete;
    GpuRuntime &operator=(const GpuRuntime &) = delete;

    // Returns the capability report of the adapter kind: the hardware adapter by default, or the
    // WARP adapter for AdapterKind::kSoftware. The first call for a kind runs the steps of research
    // D8 in this order. Load d3d12.dll and dxgi.dll, and create the DXGI factory (kNoDriver when
    // one fails). Load d3dcompiler_47.dll (kNoShaderCompiler). Compile every kernel
    // (kKernelCompileFailed). The kernels need no adapter, so they compile on a host without a
    // hardware GPU. Choose the adapter of kind (kNoDriver when none exists). Create a device at
    // feature level 11_0 and read its highest feature level (kNoDirect3d12 when the device is not
    // created or its level is below 11_0). The first failing step gives the report, and the later
    // steps do not run. Then read the memory budget (research D10): the DXGI budget, or half of the
    // dedicated memory when the query is not offered or fails, so the budget never fails the check.
    // The report of each kind is cached on its own. The first call for a kind can take about one
    // second.
    // Thread-safe: a concurrent call waits for the first one.
    CapabilityReport capability(AdapterKind kind = AdapterKind::kHardware);

    // Discards the cached report of kind and runs the steps again, as capability() does. Returns
    // the new report.
    CapabilityReport refresh_capability(AdapterKind kind = AdapterKind::kHardware);

    // Creates a Direct3D 12 device on the adapter of kind, at feature level 11_0 or above. The
    // first call for a kind runs its check, as capability() does. Post: live_gpu_objects() is one
    // more than before. Throws GpuError with the reason of the cached report of kind when that
    // report is not usable, with the reason of research D8 when the kernels are missing or no
    // adapter of kind exists, and with the HRESULT when the device cannot be created. Thread-safe.
    std::unique_ptr<D3D12Device> create_device(AdapterKind kind);

    // Returns the compiled kernels of the last check. The list is empty when no check ran, or when
    // the last check failed before the kernels were compiled. Returns a copy. Thread-safe.
    std::vector<KernelCode> kernels() const;

    // Returns the compiler messages of the kernel that failed in the last check, prefixed with the
    // kernel name, or an empty string when no kernel failed. Returns a copy. Thread-safe.
    std::string compile_error() const;

    // Compiles the embedded file file_name (for example "selftest.hlsl") at entry point
    // entry_point, with the options of the production kernels: cs_5_1, IEEE strictness and the
    // embedded includes. Returns the kernel, named after the entry point. Throws GpuError when the
    // file is not embedded, when the shader compiler is missing, or when the compiler fails, with
    // the compiler messages. It changes neither kernels() nor compile_error(). Pre: file_name and
    // entry_point are not null. Thread-safe: it reads only the loader table, which is fixed at
    // construction.
    KernelCode compile_kernel(const char *file_name, const char *entry_point) const;

    // The clock of the runtime, for timing the batches of a search.
    const ClockSeam &clock() const;

    // Number of live GPU objects. Any thread may read it.
    std::size_t live_gpu_objects() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The loader table of the system libraries. The entry points of d3d12.dll, dxgi.dll and
// d3dcompiler_47.dll are resolved with GetProcAddress from modules that LoadLibraryExW loads from
// the system folder. The modules stay loaded for the life of the process. An entry point that the
// system lacks is resolved as a failing call. In a build without the GPU engine every entry point
// is null, except release, which does nothing because that build creates no object. Thread-safe.
GpuLoaderTable system_loader_table();

// The clock of the system: a monotonic millisecond counter (std::chrono::steady_clock) with no
// context. Never fails.
ClockSeam system_clock();

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
