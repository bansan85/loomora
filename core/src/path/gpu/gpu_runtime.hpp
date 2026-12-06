// GPU runtime (spec 009, research D1, D8, D9, D13). It loads Direct3D 12, DXGI and the shader compiler at run time,
// reads the clock through a seam, caches the capability report, creates the devices and counts the live GPU objects.
// Declaration only: the definitions are in gpu_runtime.cpp and the Windows part in its system section.
// Offers: capability() and refresh_capability(), create_device(), kernels(), clock(), live_gpu_objects().
// Hides: the module handles, the adapter choice (research D9), the DXGI and COM objects, and the compiler blobs.
// No Direct3D type appears here. Every Windows entry point is a plain function pointer over void pointers, so this
// header compiles without the Windows SDK, and a test replaces the whole loader with fakes (research D12, layer 9).
// Thread use: capability(), refresh_capability() and create_device() may be called from any thread, and the runtime
// serialises them. The loader table and the clock are fixed at construction.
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

// Entry points of the loader seam (research D1). A null function pointer means the entry point is missing, and the
// capability check reports the step that needs it as failed. The system table (system_loader_table) takes the entry
// points from the libraries of the system folder. A test fills the table with fakes.

// LoadLibraryExW. Returns the module handle, or null when the library cannot be loaded. The GPU engine passes
// LOAD_LIBRARY_SEARCH_SYSTEM32 as flags, so that a library of the same name next to the program is never loaded.
typedef void *(*LoadLibraryExWFn)(const wchar_t *name, void *reserved, std::uint32_t flags);

// D3D12CreateDevice(adapter, minimum_feature_level, iid, device). adapter is the adapter of the capability report, or
// null for WARP. minimum_feature_level is a feature level value, 0xb000 for 11_0. iid points to the IID of the device
// interface, and device receives the interface. Returns an HRESULT: zero or positive on success, negative on failure.
typedef std::int32_t (*D3D12CreateDeviceFn)(void *adapter, std::uint32_t minimum_feature_level, const void *iid,
                                            void **device);

// CreateDXGIFactory(iid, factory). Returns an HRESULT: negative on failure. factory receives the factory interface.
typedef std::int32_t (*CreateDXGIFactoryFn)(const void *iid, void **factory);

// One shader to compile (research D1). The text is HLSL in UTF-8, with text_size bytes.
struct ShaderSource {
    const char *name;         // kernel name, for the messages
    const char *text;         // HLSL source
    std::size_t text_size;    // bytes of text
    const char *entry_point;  // function of the kernel
    const char *target;       // shader profile, "cs_5_1" for the kernels of this engine
    std::uint32_t flags;      // D3DCOMPILE_* flags, D3DCOMPILE_IEEE_STRICTNESS for this engine
};

// D3DCompile of one source. On success it writes the bytecode and returns true. On failure it returns false and writes
// the compiler messages (possibly empty). The bytecode is a copy, so no COM object leaves the implementation.
typedef bool (*D3DCompileFn)(const ShaderSource &source, std::vector<unsigned char> *bytecode, std::string *messages);

// Memory budget of an adapter in bytes, read from the DXGI 1.4 query of the local video memory segment (research D10).
// Returns false when the adapter does not offer the query. The check then takes half of the dedicated memory.
typedef bool (*QueryVideoMemoryBudgetFn)(void *adapter, std::uint64_t *budget_bytes);

// The loader seam: one field per entry point.
struct GpuLoaderTable {
    LoadLibraryExWFn load_library_ex_w;
    D3D12CreateDeviceFn d3d12_create_device;
    CreateDXGIFactoryFn create_dxgi_factory;
    D3DCompileFn d3d_compile;
    QueryVideoMemoryBudgetFn query_video_memory_budget;
};

// Current time in milliseconds of a monotonic clock. context is passed back unchanged. Batch timing (research D6) reads
// this seam, so a test gives its own times.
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

// Adapter of a device (research D9): the first hardware adapter by high performance, or the WARP software adapter for
// the tests of the request member gpu_adapter "software".
enum class AdapterKind { kHardware, kSoftware };

// Count of live GPU objects of one runtime: devices, buffers and pipeline states. Each object adds one when it is
// created and removes one when it is released (FR-017). The runtime and its devices share the count.
typedef std::shared_ptr<std::atomic<std::size_t>> LiveObjectCount;

// Owns the loader table, the clock, the cached capability report and the kernels of the last check. The report is
// computed once per runtime, and the C API keeps one runtime per process (research D8). Every device created by
// create_device must be destroyed before the runtime.
class GpuRuntime {
public:
    // Stores the loader table and the clock. Loads nothing and starts no thread. Never fails.
    GpuRuntime(const GpuLoaderTable &loader, const ClockSeam &clock);
    ~GpuRuntime();
    GpuRuntime(const GpuRuntime &) = delete;
    GpuRuntime &operator=(const GpuRuntime &) = delete;

    // Returns the capability report. The first call runs the steps of research D8 in this order: load d3d12.dll and
    // dxgi.dll (reason kNoDriver when one fails), create the DXGI factory and choose the hardware adapter (kNoDriver),
    // create a device at feature level 11_0 (kNoDirect3d12), load d3dcompiler_47.dll (kNoShaderCompiler), compile every
    // kernel (kKernelCompileFailed), and read the memory budget (half of the dedicated memory when the query is missing).
    // The first failing step gives the report, and the later steps do not run. The result is cached. The first call can
    // take about one second. Thread-safe: a concurrent call waits for the first one.
    CapabilityReport capability();

    // Discards the cached report and runs the steps again, as capability() does. Returns the new report.
    CapabilityReport refresh_capability();

    // Creates a Direct3D 12 device on the adapter of kind, at feature level 11_0 or above. Pre: capability() ran at
    // least once. Post: live_gpu_objects() is one more than before. Throws GpuError with the reason of research D8 when
    // no adapter of kind exists or the device cannot be created. Thread-safe.
    std::unique_ptr<D3D12Device> create_device(AdapterKind kind);

    // Returns the compiled kernels of the last check. The list is empty when no check ran, or when the last check
    // failed before the kernels were compiled. Returns a copy. Thread-safe.
    std::vector<KernelCode> kernels() const;

    // The clock of the runtime, for timing the batches of a search.
    const ClockSeam &clock() const;

    // Number of live GPU objects. Any thread may read it.
    std::size_t live_gpu_objects() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The loader table of the system libraries: LoadLibraryExW, and the entry points of d3d12.dll, dxgi.dll and
// d3dcompiler_47.dll resolved with GetProcAddress. An entry point that the system lacks is null. Windows only.
GpuLoaderTable system_loader_table();

// The clock of the system: a monotonic millisecond counter with no context. Windows only.
ClockSeam system_clock();

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
