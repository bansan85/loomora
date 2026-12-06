// Spike S-G1 (spec 009, research D6, D7, D17, tasks T021): time of the batch loop of the GPU search
// on synthetic data.
//
// Not registered with ctest, and not built by CMake: the name starts with spike_, so the test globs
// skip it, and no target builds it (the owner adds one if the spike is run regularly). Usage:
// spike_gpu_loop (no argument). It loads Direct3D 12, DXGI and the shader compiler itself
// (LoadLibraryExW with LOAD_LIBRARY_SEARCH_SYSTEM32), picks the first hardware adapter by high
// performance, and runs the five kernels of research D6 (begin, geometry, gains, select, apply) for
// batches of 256 lines: one command submission and one readback per batch. The canvas is 5,000 by
// 5,000 pixels, and the nails are 50, 250, 1,000 and 4,000, each with and without the float
// pre-filter of research D2.
//
// The data are synthetic. The nails lie on a circle, the residual is a fixed pseudo-random field,
// and every candidate is admissible, so each line scans 2 N segments. The segment geometry is the
// chord between the nail centres, and the exact coverage test is an integer test on rounded end
// points. The spike measures the cost of the scheme, not the result of the search. The state words
// follow gpu_state.hpp, except word 13, the batch slot of this spike.
//
// Output: the adapter, then one row per configuration: time per line, time per batch (the
// recording, the submission, the wait and the readback), the readback overhead (a batch with no
// dispatch, the same copy and wait), and the number of dispatches per line. The spike asserts
// nothing: a Direct3D error stops it with a message and status 1.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

const unsigned kCanvasSide = 5000;
const unsigned kBatchLines = 256;
const unsigned kDispatchesPerLine = 5;
const unsigned kGroupThreads = 128;
const unsigned kStateWords = 32;
const unsigned kStepSlots = 256;
const unsigned kRootConstants = 3; // nails, width, prefilter
const unsigned kUavCount = 5;      // residual, nail_xy, cand, state, steps
const unsigned kKernelCount = 5;
const unsigned kWarmupBatches = 1;
const unsigned kMeasuredBatches = 3;
const unsigned kReadbackBytes = kStateWords * 4 + kStepSlots * 4;
const double kPi = 3.14159265358979323846;

const char *const kKernelNames[kKernelCount] = {"begin", "geometry", "gains", "select", "apply"};

// The five kernels and their layout. Compiled once per entry point with cs_5_1 (research D1, D6).
const char kShader[] = R"HLSL(
cbuffer Params : register(b0)
{
    uint nails;
    uint width;
    uint prefilter;
};

struct Cand
{
    float x0;
    float y0;
    float x1;
    float y1;
    float len;
    float gain;
    uint valid;
    uint pad;
};

RWStructuredBuffer<int> residual : register(u0);
RWStructuredBuffer<float2> nail_xy : register(u1);
RWStructuredBuffer<Cand> cand : register(u2);
RWStructuredBuffer<uint> state : register(u3);
RWStructuredBuffer<uint> steps : register(u4);

groupshared float g_sum[128];
groupshared int g_count[128];
groupshared float g_best[128];
groupshared uint g_arg[128];

bool covered(Cand c, int px, int py, int L)
{
    const float ex = c.x1 - c.x0;
    const float ey = c.y1 - c.y0;
    const float cx = (float)px + 0.5 - c.x0;
    const float cy = (float)py + 0.5 - c.y0;
    const float d = abs(ex * cy - ey * cx) / max(c.len, 1.0);
    bool hit = false;
    if (prefilter != 0u && d < 0.4)
    {
        hit = true;
    }
    else if (prefilter != 0u && d > 0.6)
    {
        hit = false;
    }
    else
    {
        const int ax = (int)round(c.x0);
        const int ay = (int)round(c.y0);
        const int dx = (int)round(c.x1) - ax;
        const int dy = (int)round(c.y1) - ay;
        const int cross = dx * (py - ay) - dy * (px - ax);
        hit = 2 * abs(cross) <= L;
    }
    return hit;
}

[numthreads(1, 1, 1)]
void begin()
{
    state[13] = state[2] & 255u;
}

[numthreads(64, 1, 1)]
void geometry(uint3 id : SV_DispatchThreadID)
{
    const uint k = id.x;
    if (k >= nails * 2u) return;
    const uint j = k / 2u;
    const float2 p = nail_xy[state[3]];
    const float2 q = nail_xy[j];
    Cand c;
    c.x0 = p.x;
    c.y0 = p.y;
    c.x1 = q.x;
    c.y1 = q.y;
    c.len = length(q - p);
    c.gain = -1.0e30;
    c.valid = (j != state[3]) ? 1u : 0u;
    c.pad = 0u;
    cand[k] = c;
}

[numthreads(128, 1, 1)]
void gains(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    const Cand c = cand[gid.x];
    float sum = 0.0;
    int count = 0;
    if (c.valid != 0u)
    {
        const float dx = c.x1 - c.x0;
        const float dy = c.y1 - c.y0;
        const int n = (int)ceil(max(abs(dx), abs(dy)));
        const bool x_major = abs(dx) >= abs(dy);
        const int L = (int)round(c.len);
        for (int t = (int)tid.x; t <= n; t += 128)
        {
            const float f = n > 0 ? (float)t / (float)n : 0.0;
            const int ix = (int)floor(c.x0 + dx * f);
            const int iy = (int)floor(c.y0 + dy * f);
            for (int s = 0; s < 2; s++)
            {
                const int qx = x_major ? ix : ix + s;
                const int qy = x_major ? iy + s : iy;
                if (qx < 0 || qy < 0 || qx >= (int)width || qy >= (int)width) continue;
                if (covered(c, qx, qy, L))
                {
                    sum += (float)residual[qy * (int)width + qx];
                    count += 1;
                }
            }
        }
    }
    g_sum[tid.x] = sum;
    g_count[tid.x] = count;
    GroupMemoryBarrierWithGroupSync();
    for (uint s = 64u; s > 0u; s >>= 1u)
    {
        if (tid.x < s)
        {
            g_sum[tid.x] += g_sum[tid.x + s];
            g_count[tid.x] += g_count[tid.x + s];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (tid.x == 0u)
    {
        cand[gid.x].gain = (c.valid != 0u) ? 2.0 * g_sum[0] - 256.0 * (float)g_count[0] : -1.0e30;
    }
}

[numthreads(128, 1, 1)]
void select(uint3 tid : SV_GroupThreadID)
{
    const uint total = nails * 2u;
    float best = -3.0e38;
    uint arg = 0u;
    for (uint k = tid.x; k < total; k += 128u)
    {
        const float g = cand[k].gain;
        if (g > best)
        {
            best = g;
            arg = k;
        }
    }
    g_best[tid.x] = best;
    g_arg[tid.x] = arg;
    GroupMemoryBarrierWithGroupSync();
    for (uint s = 64u; s > 0u; s >>= 1u)
    {
        if (tid.x < s)
        {
            if (g_best[tid.x + s] > g_best[tid.x])
            {
                g_best[tid.x] = g_best[tid.x + s];
                g_arg[tid.x] = g_arg[tid.x + s];
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (tid.x == 0u)
    {
        const uint chosen = g_arg[0];
        state[11] = chosen;
        state[12] = (uint)cand[chosen].len;
        state[3] = chosen / 2u;
        state[4] = chosen % 2u;
        state[7] += (uint)cand[chosen].len;
        steps[state[13]] = chosen;
        state[2] += 1u;
    }
}

[numthreads(1, 1, 1)]
void apply()
{
    const Cand c = cand[state[11]];
    const float dx = c.x1 - c.x0;
    const float dy = c.y1 - c.y0;
    const int n = (int)ceil(max(abs(dx), abs(dy)));
    const bool x_major = abs(dx) >= abs(dy);
    const int L = (int)round(c.len);
    for (int t = 0; t <= n; t++)
    {
        const float f = n > 0 ? (float)t / (float)n : 0.0;
        const int ix = (int)floor(c.x0 + dx * f);
        const int iy = (int)floor(c.y0 + dy * f);
        for (int s = 0; s < 2; s++)
        {
            const int qx = x_major ? ix : ix + s;
            const int qy = x_major ? iy + s : iy;
            if (qx < 0 || qy < 0 || qx >= (int)width || qy >= (int)width) continue;
            if (covered(c, qx, qy, L)) residual[qy * (int)width + qx] -= 256;
        }
    }
}
)HLSL";

// ---- Direct3D 12 loading (its own, as the engine does: no import library)
// -----------------------------------------

typedef HRESULT(WINAPI *PFN_D3D12CreateDevice)(IUnknown *adapter, D3D_FEATURE_LEVEL level,
                                               REFIID riid, void **device);
typedef HRESULT(WINAPI *PFN_D3D12SerializeRootSignature)(const D3D12_ROOT_SIGNATURE_DESC *desc,
                                                         D3D_ROOT_SIGNATURE_VERSION version,
                                                         ID3DBlob **blob, ID3DBlob **error);
typedef HRESULT(WINAPI *PFN_CreateDXGIFactory1)(REFIID riid, void **factory);
typedef HRESULT(WINAPI *PFN_D3DCompile)(LPCVOID source, SIZE_T source_size, LPCSTR source_name,
                                        const D3D_SHADER_MACRO *defines, ID3DInclude *include,
                                        LPCSTR entry, LPCSTR target, UINT flags1, UINT flags2,
                                        ID3DBlob **code, ID3DBlob **errors);

// The entry points of the spike. Each one is loaded from its system library.
struct Api {
    PFN_D3D12CreateDevice create_device;
    PFN_D3D12SerializeRootSignature serialize_root;
    PFN_CreateDXGIFactory1 create_factory;
    PFN_D3DCompile compile;
};

// Prints the message and exits with status 1. The spike has no recovery: a Direct3D failure ends
// the measurement.
[[noreturn]] void die(const char *message) {
    std::fprintf(stderr, "spike_gpu_loop: %s\n", message);
    std::exit(1);
}

void check(HRESULT hr, const char *what) {
    if (FAILED(hr)) {
        std::fprintf(stderr, "spike_gpu_loop: %s failed with HRESULT 0x%08lx\n", what,
                     static_cast<unsigned long>(hr));
        std::exit(1);
    }
}

// Loads one system library by its bare name from the system folder.
HMODULE load_system_library(const wchar_t *name) {
    HMODULE module = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (module == nullptr)
        die("a system library of Direct3D 12 cannot be loaded (d3d12.dll, dxgi.dll, "
            "d3dcompiler_47.dll)");
    return module;
}

template <typename Fn> Fn entry_point(HMODULE module, const char *name) {
    FARPROC proc = GetProcAddress(module, name);
    if (proc == nullptr) {
        std::fprintf(stderr, "spike_gpu_loop: the system library has no entry point %s\n", name);
        std::exit(1);
    }
    return reinterpret_cast<Fn>(proc);
}

Api load_api() {
    HMODULE d3d12 = load_system_library(L"d3d12.dll");
    HMODULE dxgi = load_system_library(L"dxgi.dll");
    HMODULE compiler = load_system_library(L"d3dcompiler_47.dll");
    Api api;
    api.create_device = entry_point<PFN_D3D12CreateDevice>(d3d12, "D3D12CreateDevice");
    api.serialize_root =
        entry_point<PFN_D3D12SerializeRootSignature>(d3d12, "D3D12SerializeRootSignature");
    api.create_factory = entry_point<PFN_CreateDXGIFactory1>(dxgi, "CreateDXGIFactory1");
    api.compile = entry_point<PFN_D3DCompile>(compiler, "D3DCompile");
    return api;
}

// The first hardware adapter by high performance (research D9). Software adapters are skipped.
IDXGIAdapter1 *pick_hardware_adapter(IDXGIFactory1 *factory) {
    IDXGIFactory6 *factory6 = nullptr;
    if (SUCCEEDED(factory->QueryInterface(__uuidof(IDXGIFactory6),
                                          reinterpret_cast<void **>(&factory6)))) {
        for (UINT i = 0;; ++i) {
            IDXGIAdapter1 *adapter = nullptr;
            if (factory6->EnumAdapterByGpuPreference(
                    i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, __uuidof(IDXGIAdapter1),
                    reinterpret_cast<void **>(&adapter)) == DXGI_ERROR_NOT_FOUND)
                break;
            DXGI_ADAPTER_DESC1 desc;
            adapter->GetDesc1(&desc);
            if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
                factory6->Release();
                return adapter;
            }
            adapter->Release();
        }
        factory6->Release();
    }
    for (UINT i = 0;; ++i) {
        IDXGIAdapter1 *adapter = nullptr;
        if (factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND)
            return nullptr;
        DXGI_ADAPTER_DESC1 desc;
        adapter->GetDesc1(&desc);
        if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0)
            return adapter;
        adapter->Release();
    }
}

std::string narrow(const WCHAR *text) {
    char buffer[256];
    WideCharToMultiByte(CP_UTF8, 0, text, -1, buffer, sizeof buffer, nullptr, nullptr);
    return buffer;
}

// ---- The command state of the spike
// --------------------------------------------------------------------------------

// The objects of one device and queue. Released by release_all, in the reverse order of their
// creation.
struct Gpu {
    ID3D12Device *device;
    ID3D12CommandQueue *queue;
    ID3D12CommandAllocator *allocator;
    ID3D12GraphicsCommandList *list;
    ID3D12Fence *fence;
    HANDLE event;
    UINT64 fence_value;
    ID3D12RootSignature *root;
    ID3D12PipelineState *pipelines[kKernelCount];
};

template <typename T> void release(T **object) {
    if (*object != nullptr) {
        (*object)->Release();
        *object = nullptr;
    }
}

ID3D12Resource *make_buffer(ID3D12Device *device, UINT64 bytes, D3D12_HEAP_TYPE heap,
                            D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    D3D12_HEAP_PROPERTIES props;
    std::memset(&props, 0, sizeof props);
    props.Type = heap;
    props.CreationNodeMask = 1;
    props.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc;
    std::memset(&desc, 0, sizeof desc);
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    ID3D12Resource *resource = nullptr;
    check(device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                          __uuidof(ID3D12Resource),
                                          reinterpret_cast<void **>(&resource)),
          "CreateCommittedResource");
    return resource;
}

D3D12_RESOURCE_BARRIER transition(ID3D12Resource *resource, D3D12_RESOURCE_STATES before,
                                  D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barrier;
    std::memset(&barrier, 0, sizeof barrier);
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return barrier;
}

// Reset the allocator and the list for a new batch. Only after the previous batch was waited for.
void begin_list(Gpu &gpu) {
    check(gpu.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    check(gpu.list->Reset(gpu.allocator, nullptr), "ID3D12GraphicsCommandList::Reset");
}

// Closes the list, runs it on the queue, and signals the fence.
void submit(Gpu &gpu) {
    check(gpu.list->Close(), "ID3D12GraphicsCommandList::Close");
    ID3D12CommandList *lists[] = {gpu.list};
    gpu.queue->ExecuteCommandLists(1, lists);
    check(gpu.queue->Signal(gpu.fence, ++gpu.fence_value), "ID3D12CommandQueue::Signal");
}

// Waits until the GPU has passed the last submission. The CPU waits here once per batch (SC-007).
void wait_gpu(Gpu &gpu) {
    if (gpu.fence->GetCompletedValue() < gpu.fence_value) {
        check(gpu.fence->SetEventOnCompletion(gpu.fence_value, gpu.event), "SetEventOnCompletion");
        WaitForSingleObject(gpu.event, INFINITE);
    }
}

// Copies bytes into a buffer of the default heap through an upload buffer, and waits for the copy.
void upload(Gpu &gpu, ID3D12Resource *target, const void *data, UINT64 bytes) {
    ID3D12Resource *staging =
        make_buffer(gpu.device, bytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                    D3D12_RESOURCE_FLAG_NONE);
    void *mapped = nullptr;
    check(staging->Map(0, nullptr, &mapped), "ID3D12Resource::Map (upload)");
    std::memcpy(mapped, data, static_cast<std::size_t>(bytes));
    staging->Unmap(0, nullptr);
    begin_list(gpu);
    D3D12_RESOURCE_BARRIER to_copy =
        transition(target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    gpu.list->ResourceBarrier(1, &to_copy);
    gpu.list->CopyBufferRegion(target, 0, staging, 0, bytes);
    D3D12_RESOURCE_BARRIER to_uav =
        transition(target, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    gpu.list->ResourceBarrier(1, &to_uav);
    submit(gpu);
    wait_gpu(gpu);
    release(&staging);
}

// The buffers of one configuration.
struct Buffers {
    ID3D12Resource *residual;
    ID3D12Resource *nail_xy;
    ID3D12Resource *cand;
    ID3D12Resource *state;
    ID3D12Resource *steps;
    ID3D12Resource *readback;
};

void create_buffers(ID3D12Device *device, unsigned nails, Buffers *b) {
    const UINT64 pixels = static_cast<UINT64>(kCanvasSide) * kCanvasSide;
    const D3D12_RESOURCE_FLAGS uav = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    const D3D12_RESOURCE_STATES uav_state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    b->residual = make_buffer(device, pixels * 4, D3D12_HEAP_TYPE_DEFAULT, uav_state, uav);
    b->nail_xy = make_buffer(device, static_cast<UINT64>(nails) * 8, D3D12_HEAP_TYPE_DEFAULT,
                             uav_state, uav);
    b->cand = make_buffer(device, static_cast<UINT64>(nails) * 2 * 32, D3D12_HEAP_TYPE_DEFAULT,
                          uav_state, uav);
    b->state = make_buffer(device, kStateWords * 4, D3D12_HEAP_TYPE_DEFAULT, uav_state, uav);
    b->steps = make_buffer(device, kStepSlots * 4, D3D12_HEAP_TYPE_DEFAULT, uav_state, uav);
    b->readback = make_buffer(device, kReadbackBytes, D3D12_HEAP_TYPE_READBACK,
                              D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
}

void release_buffers(Buffers *b) {
    release(&b->residual);
    release(&b->nail_xy);
    release(&b->cand);
    release(&b->state);
    release(&b->steps);
    release(&b->readback);
}

// Binds the root signature and the parameters of the batch: the constants (nails, width, prefilter)
// and the five UAVs.
void bind_batch(Gpu &gpu, const Buffers &b, unsigned nails, bool prefilter) {
    gpu.list->SetComputeRootSignature(gpu.root);
    const UINT constants[kRootConstants] = {nails, kCanvasSide, prefilter ? 1u : 0u};
    gpu.list->SetComputeRoot32BitConstants(0, kRootConstants, constants, 0);
    gpu.list->SetComputeRootUnorderedAccessView(1, b.residual->GetGPUVirtualAddress());
    gpu.list->SetComputeRootUnorderedAccessView(2, b.nail_xy->GetGPUVirtualAddress());
    gpu.list->SetComputeRootUnorderedAccessView(3, b.cand->GetGPUVirtualAddress());
    gpu.list->SetComputeRootUnorderedAccessView(4, b.state->GetGPUVirtualAddress());
    gpu.list->SetComputeRootUnorderedAccessView(5, b.steps->GetGPUVirtualAddress());
}

// Records one line: the five dispatches of research D6, with a UAV barrier after each one.
void record_line(Gpu &gpu, unsigned nails, unsigned *dispatches) {
    const UINT candidates = nails * 2;
    const UINT geometry_groups = (candidates + 63) / 64;
    const UINT counts[kKernelCount][3] = {
        {1, 1, 1}, {geometry_groups, 1, 1}, {candidates, 1, 1}, {1, 1, 1}, {1, 1, 1}};
    for (unsigned k = 0; k < kKernelCount; ++k) {
        gpu.list->SetPipelineState(gpu.pipelines[k]);
        gpu.list->Dispatch(counts[k][0], counts[k][1], counts[k][2]);
        D3D12_RESOURCE_BARRIER barrier;
        std::memset(&barrier, 0, sizeof barrier);
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        barrier.UAV.pResource = nullptr;
        gpu.list->ResourceBarrier(1, &barrier);
        ++*dispatches;
    }
}

// Records the copy of the state and the steps of the batch to the readback buffer (research D6, one
// per batch).
void record_readback(Gpu &gpu, const Buffers &b) {
    D3D12_RESOURCE_BARRIER to_source[2] = {
        transition(b.state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_COPY_SOURCE),
        transition(b.steps, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_COPY_SOURCE)};
    gpu.list->ResourceBarrier(2, to_source);
    gpu.list->CopyBufferRegion(b.readback, 0, b.state, 0, kStateWords * 4);
    gpu.list->CopyBufferRegion(b.readback, kStateWords * 4, b.steps, 0, kStepSlots * 4);
    D3D12_RESOURCE_BARRIER to_uav[2] = {transition(b.state, D3D12_RESOURCE_STATE_COPY_SOURCE,
                                                   D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
                                        transition(b.steps, D3D12_RESOURCE_STATE_COPY_SOURCE,
                                                   D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
    gpu.list->ResourceBarrier(2, to_uav);
}

// Reads the state words of the last readback. Only after the wait of the batch that copied them.
std::vector<std::uint32_t> read_state(const Buffers &b) {
    void *mapped = nullptr;
    D3D12_RANGE range = {0, kStateWords * 4};
    check(b.readback->Map(0, &range, &mapped), "ID3D12Resource::Map (readback)");
    const std::uint32_t *words = static_cast<const std::uint32_t *>(mapped);
    std::vector<std::uint32_t> out(words, words + kStateWords);
    D3D12_RANGE written = {0, 0};
    b.readback->Unmap(0, &written);
    return out;
}

// One batch of kBatchLines lines with one readback. Returns the milliseconds of the batch, from the
// recording to the end of the readback. The readback overhead is measured by the batch of
// readback_only.
double run_batch(Gpu &gpu, const Buffers &b, unsigned nails, bool prefilter, unsigned *dispatches) {
    const auto start = std::chrono::steady_clock::now();
    begin_list(gpu);
    bind_batch(gpu, b, nails, prefilter);
    for (unsigned line = 0; line < kBatchLines; ++line)
        record_line(gpu, nails, dispatches);
    record_readback(gpu, b);
    submit(gpu);
    wait_gpu(gpu);
    const auto end = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(end - start).count();
}

// A batch with no dispatch: the copy of the state and the steps, the submission and the wait. Its
// time is the readback overhead of research D6.
double readback_only(Gpu &gpu, const Buffers &b) {
    const auto start = std::chrono::steady_clock::now();
    begin_list(gpu);
    record_readback(gpu, b);
    submit(gpu);
    wait_gpu(gpu);
    const auto end = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(end - start).count();
}

// The residual field and the nails of one configuration, as the synthetic data of the spike.
void fill_field(std::vector<std::int32_t> *field) {
    std::uint32_t seed = 12345u;
    for (std::size_t i = 0; i < field->size(); ++i) {
        seed = seed * 1664525u + 1013904223u;
        (*field)[i] = static_cast<std::int32_t>((seed >> 16) % (256u * 64u));
    }
}

std::vector<float> nail_positions(unsigned nails) {
    std::vector<float> xy(static_cast<std::size_t>(nails) * 2);
    const double centre = kCanvasSide / 2.0;
    const double radius = kCanvasSide * 0.48;
    for (unsigned k = 0; k < nails; ++k) {
        const double a = 2.0 * kPi * k / nails;
        xy[2 * k] = static_cast<float>(centre + radius * std::cos(a));
        xy[2 * k + 1] = static_cast<float>(centre + radius * std::sin(a));
    }
    return xy;
}

// Measures one configuration and prints its row.
void measure(Gpu &gpu, const std::vector<std::int32_t> &field, unsigned nails, bool prefilter) {
    Buffers b;
    create_buffers(gpu.device, nails, &b);
    upload(gpu, b.residual, field.data(), field.size() * sizeof(std::int32_t));
    const std::vector<float> xy = nail_positions(nails);
    upload(gpu, b.nail_xy, xy.data(), xy.size() * sizeof(float));
    const std::vector<std::uint32_t> zero(kStateWords + kStepSlots, 0u);
    upload(gpu, b.state, zero.data(), kStateWords * sizeof(std::uint32_t));
    upload(gpu, b.steps, zero.data(), kStepSlots * sizeof(std::uint32_t));

    unsigned dispatches = 0;
    for (unsigned w = 0; w < kWarmupBatches; ++w)
        run_batch(gpu, b, nails, prefilter, &dispatches);
    double batch_ms = 0.0;
    dispatches = 0;
    for (unsigned m = 0; m < kMeasuredBatches; ++m)
        batch_ms += run_batch(gpu, b, nails, prefilter, &dispatches);
    batch_ms /= kMeasuredBatches;

    double readback_ms = 0.0;
    for (unsigned m = 0; m < kMeasuredBatches; ++m)
        readback_ms += readback_only(gpu, b);
    readback_ms /= kMeasuredBatches;

    // The state after the warm-up and the measured batches: the lines drawn, read once for the
    // record.
    begin_list(gpu);
    record_readback(gpu, b);
    submit(gpu);
    wait_gpu(gpu);
    const std::vector<std::uint32_t> state = read_state(b);
    const std::uint32_t expected = kBatchLines * (kWarmupBatches + kMeasuredBatches);
    if (state[2] != expected)
        std::printf("note: the state counts %u lines, %u were recorded\n", state[2], expected);

    std::printf("%6u  %-9s %10.4f %12.2f %14.3f %10.1f %12u\n", nails, prefilter ? "yes" : "no",
                batch_ms / kBatchLines, batch_ms, readback_ms,
                static_cast<double>(dispatches) / kMeasuredBatches / kBatchLines,
                static_cast<unsigned>(state[2]));
    release_buffers(&b);
}

} // namespace

int main() {
    const Api api = load_api();

    IDXGIFactory1 *factory = nullptr;
    check(api.create_factory(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory)),
          "CreateDXGIFactory1");
    IDXGIAdapter1 *adapter = pick_hardware_adapter(factory);
    if (adapter == nullptr)
        die("no hardware adapter: the spike measures a hardware GPU only");
    DXGI_ADAPTER_DESC1 adapter_desc;
    adapter->GetDesc1(&adapter_desc);

    Gpu gpu;
    std::memset(&gpu, 0, sizeof gpu);
    check(api.create_device(adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device),
                            reinterpret_cast<void **>(&gpu.device)),
          "D3D12CreateDevice (feature level 11_0)");
    std::printf("adapter: %s, dedicated video memory %llu MB\n",
                narrow(adapter_desc.Description).c_str(),
                static_cast<unsigned long long>(adapter_desc.DedicatedVideoMemory >> 20));

    D3D12_COMMAND_QUEUE_DESC queue_desc;
    std::memset(&queue_desc, 0, sizeof queue_desc);
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    check(gpu.device->CreateCommandQueue(&queue_desc, __uuidof(ID3D12CommandQueue),
                                         reinterpret_cast<void **>(&gpu.queue)),
          "CreateCommandQueue");
    check(gpu.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE,
                                             __uuidof(ID3D12CommandAllocator),
                                             reinterpret_cast<void **>(&gpu.allocator)),
          "CreateCommandAllocator");
    check(gpu.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, gpu.allocator, nullptr,
                                        __uuidof(ID3D12GraphicsCommandList),
                                        reinterpret_cast<void **>(&gpu.list)),
          "CreateCommandList");
    check(gpu.list->Close(), "ID3D12GraphicsCommandList::Close (initial)");
    check(gpu.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
                                  reinterpret_cast<void **>(&gpu.fence)),
          "CreateFence");
    gpu.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (gpu.event == nullptr)
        die("CreateEventW failed");

    // Root signature: constants at b0, five UAVs at u0 to u4 (root descriptors, no descriptor
    // heap).
    D3D12_ROOT_PARAMETER params[1 + kUavCount];
    std::memset(params, 0, sizeof params);
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.Num32BitValues = kRootConstants;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    for (unsigned u = 0; u < kUavCount; ++u) {
        params[1 + u].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[1 + u].Descriptor.ShaderRegister = u;
        params[1 + u].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    D3D12_ROOT_SIGNATURE_DESC root_desc;
    std::memset(&root_desc, 0, sizeof root_desc);
    root_desc.NumParameters = 1 + kUavCount;
    root_desc.pParameters = params;
    ID3DBlob *blob = nullptr;
    ID3DBlob *errors = nullptr;
    check(api.serialize_root(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, &errors),
          "D3D12SerializeRootSignature");
    check(gpu.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                          __uuidof(ID3D12RootSignature),
                                          reinterpret_cast<void **>(&gpu.root)),
          "CreateRootSignature");
    release(&blob);
    release(&errors);

    // One compute pipeline per kernel, compiled from the same source with cs_5_1 (research D1).
    for (unsigned k = 0; k < kKernelCount; ++k) {
        ID3DBlob *code = nullptr;
        ID3DBlob *messages = nullptr;
        const HRESULT hr =
            api.compile(kShader, std::strlen(kShader), "spike_gpu_loop.hlsl", nullptr, nullptr,
                        kKernelNames[k], "cs_5_1", D3DCOMPILE_IEEE_STRICTNESS, 0, &code, &messages);
        if (FAILED(hr)) {
            std::fprintf(
                stderr, "kernel %s does not compile:\n%s\n", kKernelNames[k],
                messages != nullptr ? static_cast<const char *>(messages->GetBufferPointer()) : "");
            std::exit(1);
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC pso_desc;
        std::memset(&pso_desc, 0, sizeof pso_desc);
        pso_desc.pRootSignature = gpu.root;
        pso_desc.CS.pShaderBytecode = code->GetBufferPointer();
        pso_desc.CS.BytecodeLength = code->GetBufferSize();
        check(gpu.device->CreateComputePipelineState(&pso_desc, __uuidof(ID3D12PipelineState),
                                                     reinterpret_cast<void **>(&gpu.pipelines[k])),
              "CreateComputePipelineState");
        release(&code);
        release(&messages);
    }

    std::printf("S-G1 batch loop: canvas %u x %u, batch %u lines, %u dispatches per line, one "
                "readback per batch\n",
                kCanvasSide, kCanvasSide, kBatchLines, kDispatchesPerLine);
    std::printf(
        "time per batch includes the recording, the submission, the wait and the readback\n");
    std::printf("%6s  %-9s %10s %12s %14s %10s %12s\n", "nails", "prefilter", "ms/line", "ms/batch",
                "readback ms", "disp/line", "lines (state)");

    std::vector<std::int32_t> field(static_cast<std::size_t>(kCanvasSide) * kCanvasSide);
    fill_field(&field);
    const unsigned nail_counts[] = {50, 250, 1000, 4000};
    for (std::size_t n = 0; n < sizeof nail_counts / sizeof nail_counts[0]; ++n) {
        measure(gpu, field, nail_counts[n], false);
        measure(gpu, field, nail_counts[n], true);
    }

    for (unsigned k = 0; k < kKernelCount; ++k)
        release(&gpu.pipelines[k]);
    release(&gpu.root);
    CloseHandle(gpu.event);
    release(&gpu.fence);
    release(&gpu.list);
    release(&gpu.allocator);
    release(&gpu.queue);
    release(&gpu.device);
    release(&adapter);
    release(&factory);
    return 0;
}
