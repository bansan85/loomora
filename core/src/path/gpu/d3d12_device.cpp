// Direct3D 12 device of the GPU engine (spec 009, research D4, D6, D7): buffers, uploads and readbacks, pipeline states,
// recorded batches of dispatches with UAV barriers, and submission with a wait on a fence. Offers the members of
// D3D12Device (d3d12_device.hpp). Hides every COM interface, the shader-visible descriptor heap, the resource states and
// the fence values. The file compiles to nothing unless LOOMORA_HAS_GPU_ENGINE is 1. The root signature is serialized by
// the function of d3d12.dll that the device already has loaded, found with GetProcAddress, so the library has no import
// of d3d12.dll (research D1).
#include "path/gpu/d3d12_device.hpp"

#include "internal/config.hpp"

#if LOOMORA_HAS_GPU_ENGINE

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <d3d12.h>
#include <d3dcommon.h>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "path/gpu/gpu_capability.hpp"

namespace loomora {
namespace path {
namespace gpu {

namespace {

// Descriptors of the shader-visible heap. Each dispatch takes kUavSlotCount of them. A full heap is submitted and emptied.
const std::uint32_t kDescriptorCapacity = 262144;

// Largest buffer in bytes: the largest single buffer of the capability report (2048 MB).
const std::size_t kMaxBufferBytes = static_cast<std::size_t>(2048) * 1024 * 1024;

// Every UAV view is structured with a 4-byte stride. The view covers the whole buffer, and a kernel that indexes its own,
// larger element type stays inside that range.
const std::size_t kViewStrideBytes = 4;

// Longest wait for the GPU in milliseconds. A longer wait means that the GPU hung or was removed.
const DWORD kWaitTimeoutMs = 30000;

// Hexadecimal text of an HRESULT.
std::string hresult_text(HRESULT hr) {
    char text[16];
    std::snprintf(text, sizeof text, "0x%08lX", static_cast<unsigned long>(hr));
    return std::string(text);
}

// Throws GpuError for a failed device step: the reason of the capability report, then the step and the HRESULT.
[[noreturn]] void throw_with_reason(UnusableCause cause, const std::string &step, HRESULT hr) {
    throw GpuError(std::string(unusable_reason(cause)) + " " + step + ": HRESULT " + hresult_text(hr) + ".");
}

// Throws GpuError for a failed call that has no reason of the capability report: the step and the HRESULT.
[[noreturn]] void throw_technical(const std::string &step, HRESULT hr) {
    throw GpuError(step + ": HRESULT " + hresult_text(hr) + ".");
}

// Owns one COM interface and releases it on destruction. Only one owner per interface: the type cannot be copied.
template <typename T> class ComPtr {
public:
    ComPtr() : ptr_(nullptr) {}
    explicit ComPtr(T *ptr) : ptr_(ptr) {}
    ~ComPtr() { reset(); }
    ComPtr(ComPtr &&other) : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    ComPtr &operator=(ComPtr &&other) {
        if (this != &other) {
            reset(other.ptr_);
            other.ptr_ = nullptr;
        }
        return *this;
    }
    ComPtr(const ComPtr &) = delete;
    ComPtr &operator=(const ComPtr &) = delete;

    // Releases the current interface and takes ptr, which may be null. ptr must not be the current interface.
    void reset(T *ptr = nullptr) {
        if (ptr_ != nullptr) {
            ptr_->Release();
        }
        ptr_ = ptr;
    }
    T *get() const { return ptr_; }
    T *operator->() const { return ptr_; }

private:
    T *ptr_;
};

// Owns one event handle and closes it on destruction.
class EventHandle {
public:
    EventHandle() : handle_(nullptr) {}
    ~EventHandle() { reset(); }
    EventHandle(const EventHandle &) = delete;
    EventHandle &operator=(const EventHandle &) = delete;

    // Closes the current handle and takes handle, which may be null.
    void reset(HANDLE handle = nullptr) {
        if (handle_ != nullptr) {
            CloseHandle(handle_);
        }
        handle_ = handle;
    }
    HANDLE get() const { return handle_; }

private:
    HANDLE handle_;
};

// A buffer of the device. The resource is null after release_buffer.
struct Buffer {
    ComPtr<ID3D12Resource> resource;
    std::size_t size_bytes;
    BufferKind kind;
};

// Heap of a buffer kind (research D6).
D3D12_HEAP_TYPE heap_type(BufferKind kind) {
    switch (kind) {
    case BufferKind::kStorage:
        return D3D12_HEAP_TYPE_DEFAULT;
    case BufferKind::kUpload:
        return D3D12_HEAP_TYPE_UPLOAD;
    case BufferKind::kReadback:
        return D3D12_HEAP_TYPE_READBACK;
    }
    assert(false);
    return D3D12_HEAP_TYPE_DEFAULT;
}

// State of a new buffer. A storage buffer starts in the UAV state, and the kernels keep it there between copies.
D3D12_RESOURCE_STATES initial_state(BufferKind kind) {
    switch (kind) {
    case BufferKind::kStorage:
        return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    case BufferKind::kUpload:
        return D3D12_RESOURCE_STATE_GENERIC_READ;
    case BufferKind::kReadback:
        return D3D12_RESOURCE_STATE_COPY_DEST;
    }
    assert(false);
    return D3D12_RESOURCE_STATE_COMMON;
}

// Copies size bytes from the host into a mapped upload resource at offset. The CPU reads nothing from the heap.
void write_mapped(ID3D12Resource *resource, std::size_t offset, const void *source, std::size_t size) {
    const D3D12_RANGE no_read = {0, 0};
    void *mapped = nullptr;
    const HRESULT hr = resource->Map(0, &no_read, &mapped);
    if (FAILED(hr)) {
        throw_technical("Mapping an upload buffer", hr);
    }
    std::memcpy(static_cast<unsigned char *>(mapped) + offset, source, size);
    const D3D12_RANGE written = {offset, offset + size};
    resource->Unmap(0, &written);
}

// Copies size bytes from a readback resource at offset into the host memory target.
void read_mapped(ID3D12Resource *resource, std::size_t offset, void *target, std::size_t size) {
    const D3D12_RANGE read = {offset, offset + size};
    void *mapped = nullptr;
    const HRESULT hr = resource->Map(0, &read, &mapped);
    if (FAILED(hr)) {
        throw_technical("Mapping a readback buffer", hr);
    }
    std::memcpy(target, static_cast<const unsigned char *>(mapped) + offset, size);
    const D3D12_RANGE no_write = {0, 0};
    resource->Unmap(0, &no_write);
}

} // namespace

// The state of one device. The members are declared in the order of their release: the device is released last.
struct D3D12Device::Impl {
    // Creates the objects of the device. Throws GpuError when one of them cannot be created, after it released the
    // device. Counts the device in counter only when every object exists.
    Impl(void *raw_device, LiveObjectCount counter);
    // Waits for the submitted work, ignoring a failed wait, then subtracts the objects from the counter. Never throws.
    ~Impl();
    Impl(const Impl &) = delete;
    Impl &operator=(const Impl &) = delete;

    // The public operations of D3D12Device, see d3d12_device.hpp.
    BufferId create_buffer(std::size_t size_bytes, BufferKind kind);
    void upload(BufferId target, std::size_t offset_bytes, const void *source, std::size_t bytes);
    void download(BufferId source, std::size_t offset_bytes, void *target, std::size_t bytes);
    KernelId register_kernel(const KernelCode &kernel);
    void record_batch(const std::vector<DispatchStep> &steps);
    void record_copy(const CopyRange &range);
    void submit_and_wait();
    void release_buffer(BufferId buffer);

    // Creation of the objects, in the order of the constructor.
    void create_queue_and_list();
    void create_root_signature();
    void create_fence_and_heap();
    // Creates a committed buffer resource of kind, rounded up to whole 4-byte words. Throws GpuError when it fails.
    ComPtr<ID3D12Resource> create_resource(BufferKind kind, std::size_t size_bytes);

    // Returns the live buffer of id. Pre: id is a buffer that create_buffer returned and release_buffer did not release.
    Buffer &live_buffer(BufferId id);
    // Records one dispatch, with the descriptors of its buffers in the shader-visible heap.
    void record_dispatch(const DispatchStep &step);
    // Writes a UAV view of buffer into the descriptor at handle, a view of the shader-visible heap.
    void create_view(const Buffer &buffer, D3D12_CPU_DESCRIPTOR_HANDLE handle);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu_descriptor(std::uint32_t index) const;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu_descriptor(std::uint32_t index) const;
    // Records a copy from source to target. A storage source is in the UAV state before and after it.
    void record_copy_out(const Buffer &source, std::size_t source_offset, ID3D12Resource *target,
                         std::size_t target_offset, std::size_t bytes);
    // Records the state change of one resource.
    void record_transition(ID3D12Resource *resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after);

    // Throws GpuError with the reason of a removed GPU when the device was removed.
    void fail_if_removed();
    // Throws GpuError when a submission or a wait failed, after checking for a removed GPU.
    void check_submission(HRESULT hr, const std::string &step);
    // Waits until the fence reaches value. Throws GpuError when the GPU was removed or the wait times out.
    void wait_for(std::uint64_t value);

    LiveObjectCount live_objects;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12RootSignature> root_signature;
    ComPtr<ID3D12Fence> fence;
    EventHandle fence_event;
    std::uint64_t fence_value;  // the value the last submission signals
    ComPtr<ID3D12DescriptorHeap> descriptors;
    std::uint32_t descriptor_size;  // bytes of one descriptor
    std::uint32_t next_descriptor;  // first free descriptor of the recording
    std::vector<Buffer> buffers;
    std::vector<ComPtr<ID3D12PipelineState>> kernels;
    // Upload buffers that the recorded copies read. Released by the submission that runs them.
    std::vector<ComPtr<ID3D12Resource>> staging;
};

D3D12Device::Impl::Impl(void *raw_device, LiveObjectCount counter)
    : live_objects(std::move(counter)), device(static_cast<ID3D12Device *>(raw_device)), fence_value(0),
      descriptor_size(0), next_descriptor(0) {
    assert(raw_device != nullptr);
    assert(live_objects != nullptr);
    create_queue_and_list();
    create_root_signature();
    create_fence_and_heap();
    live_objects->fetch_add(1);
}

D3D12Device::Impl::~Impl() {
    // A failed wait is ignored: the device is released either way.
    if (fence.get() != nullptr && fence_value > fence->GetCompletedValue() &&
        SUCCEEDED(fence->SetEventOnCompletion(fence_value, fence_event.get()))) {
        WaitForSingleObject(fence_event.get(), kWaitTimeoutMs);
    }
    std::size_t objects = 1 + kernels.size();
    for (const Buffer &buffer : buffers) {
        if (buffer.resource.get() != nullptr) {
            ++objects;
        }
    }
    live_objects->fetch_sub(objects);
}

void D3D12Device::Impl::create_queue_and_list() {
    D3D12_COMMAND_QUEUE_DESC queue_desc = {};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12CommandQueue *created_queue = nullptr;
    HRESULT hr = device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&created_queue));
    if (FAILED(hr)) {
        throw_with_reason(UnusableCause::kNoDirect3d12, "Creating the command queue", hr);
    }
    queue.reset(created_queue);

    ID3D12CommandAllocator *created_allocator = nullptr;
    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&created_allocator));
    if (FAILED(hr)) {
        throw_with_reason(UnusableCause::kNoDirect3d12, "Creating the command allocator", hr);
    }
    allocator.reset(created_allocator);

    // A command list is created open, so the first recording needs no reset.
    ID3D12GraphicsCommandList *created_list = nullptr;
    hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.get(), nullptr,
                                   IID_PPV_ARGS(&created_list));
    if (FAILED(hr)) {
        throw_with_reason(UnusableCause::kNoDirect3d12, "Creating the command list", hr);
    }
    list.reset(created_list);
}

void D3D12Device::Impl::create_root_signature() {
    typedef HRESULT(WINAPI * SerializeFn)(const D3D12_ROOT_SIGNATURE_DESC *, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob **,
                                          ID3DBlob **);
    // The device comes from d3d12.dll, so the module is loaded already. GetModuleHandleW searches no folder.
    const HMODULE module = GetModuleHandleW(L"d3d12.dll");
    const FARPROC entry = module != nullptr ? GetProcAddress(module, "D3D12SerializeRootSignature") : nullptr;
    if (entry == nullptr) {
        throw GpuError(std::string(unusable_reason(UnusableCause::kNoDirect3d12)) +
                       " D3D12SerializeRootSignature is missing from d3d12.dll.");
    }
    const SerializeFn serialize = reinterpret_cast<SerializeFn>(entry);

    // Parameter 0: one table of kUavSlotCount UAVs from u0. Parameter 1: the constant buffer at b0.
    D3D12_DESCRIPTOR_RANGE range = {};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    range.NumDescriptors = static_cast<UINT>(kUavSlotCount);
    range.BaseShaderRegister = 0;
    range.RegisterSpace = 0;
    range.OffsetInDescriptorsFromTableStart = 0;
    D3D12_ROOT_PARAMETER parameters[2] = {};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = 1;
    parameters[0].DescriptorTable.pDescriptorRanges = &range;
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[1].Descriptor.ShaderRegister = 0;
    parameters[1].Descriptor.RegisterSpace = 0;
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC desc = {};
    desc.NumParameters = 2;
    desc.pParameters = parameters;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ID3DBlob *serialized_raw = nullptr;
    ID3DBlob *messages_raw = nullptr;
    const HRESULT serialize_hr = serialize(&desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &serialized_raw, &messages_raw);
    const ComPtr<ID3DBlob> serialized(serialized_raw);
    const ComPtr<ID3DBlob> messages(messages_raw);
    if (FAILED(serialize_hr)) {
        throw_with_reason(UnusableCause::kNoDirect3d12, "Serializing the root signature", serialize_hr);
    }
    ID3D12RootSignature *created = nullptr;
    const HRESULT hr = device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
                                                   IID_PPV_ARGS(&created));
    if (FAILED(hr)) {
        throw_with_reason(UnusableCause::kNoDirect3d12, "Creating the root signature", hr);
    }
    root_signature.reset(created);
}

void D3D12Device::Impl::create_fence_and_heap() {
    ID3D12Fence *created_fence = nullptr;
    HRESULT hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&created_fence));
    if (FAILED(hr)) {
        throw_with_reason(UnusableCause::kNoDirect3d12, "Creating the fence", hr);
    }
    fence.reset(created_fence);

    const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event == nullptr) {
        throw_technical("Creating the fence event", HRESULT_FROM_WIN32(GetLastError()));
    }
    fence_event.reset(event);

    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = kDescriptorCapacity;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ID3D12DescriptorHeap *created_heap = nullptr;
    hr = device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&created_heap));
    if (FAILED(hr)) {
        throw_with_reason(UnusableCause::kNoDirect3d12, "Creating the descriptor heap", hr);
    }
    descriptors.reset(created_heap);
    descriptor_size = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
}

ComPtr<ID3D12Resource> D3D12Device::Impl::create_resource(BufferKind kind, std::size_t size_bytes) {
    const std::size_t padded = (size_bytes + kViewStrideBytes - 1) / kViewStrideBytes * kViewStrideBytes;
    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = heap_type(kind);
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = padded;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = kind == BufferKind::kStorage ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
    ID3D12Resource *created = nullptr;
    const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, initial_state(kind),
                                                       nullptr, IID_PPV_ARGS(&created));
    if (FAILED(hr)) {
        throw GpuError("Cannot allocate " + std::to_string(size_bytes) + " bytes on the GPU: HRESULT " +
                       hresult_text(hr) + ".");
    }
    return ComPtr<ID3D12Resource>(created);
}

BufferId D3D12Device::Impl::create_buffer(std::size_t size_bytes, BufferKind kind) {
    assert(size_bytes >= 1);
    if (size_bytes > kMaxBufferBytes) {
        throw GpuError("Cannot create a buffer of " + std::to_string(size_bytes) +
                       " bytes: the limit is 2048 MB, the largest buffer of the capability report.");
    }
    Buffer buffer;
    buffer.resource = create_resource(kind, size_bytes);
    buffer.size_bytes = size_bytes;
    buffer.kind = kind;
    buffers.push_back(std::move(buffer));
    live_objects->fetch_add(1);
    return static_cast<BufferId>(buffers.size() - 1);
}

void D3D12Device::Impl::upload(BufferId target, std::size_t offset_bytes, const void *source, std::size_t bytes) {
    if (bytes == 0) {
        return;
    }
    Buffer &buffer = live_buffer(target);
    assert(buffer.kind != BufferKind::kReadback);
    assert(offset_bytes <= buffer.size_bytes && bytes <= buffer.size_bytes - offset_bytes);
    if (buffer.kind == BufferKind::kUpload) {
        write_mapped(buffer.resource.get(), offset_bytes, source, bytes);
        return;
    }
    // A storage buffer is copied by the next submission: the copy is recorded now, the staging buffer lives until then.
    ComPtr<ID3D12Resource> staged = create_resource(BufferKind::kUpload, bytes);
    write_mapped(staged.get(), 0, source, bytes);
    record_transition(buffer.resource.get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(buffer.resource.get(), offset_bytes, staged.get(), 0, bytes);
    record_transition(buffer.resource.get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    staging.push_back(std::move(staged));
}

void D3D12Device::Impl::download(BufferId source, std::size_t offset_bytes, void *target, std::size_t bytes) {
    if (bytes == 0) {
        return;
    }
    const Buffer &buffer = live_buffer(source);
    assert(buffer.kind != BufferKind::kUpload);
    assert(offset_bytes <= buffer.size_bytes && bytes <= buffer.size_bytes - offset_bytes);
    if (buffer.kind == BufferKind::kReadback) {
        read_mapped(buffer.resource.get(), offset_bytes, target, bytes);
        return;
    }
    // A storage buffer cannot be mapped: its bytes are copied to a temporary readback buffer, which this call submits.
    ComPtr<ID3D12Resource> readback = create_resource(BufferKind::kReadback, bytes);
    record_copy_out(buffer, offset_bytes, readback.get(), 0, bytes);
    submit_and_wait();
    read_mapped(readback.get(), 0, target, bytes);
}

KernelId D3D12Device::Impl::register_kernel(const KernelCode &kernel) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    desc.pRootSignature = root_signature.get();
    desc.CS.pShaderBytecode = kernel.bytecode.data();
    desc.CS.BytecodeLength = kernel.bytecode.size();
    ID3D12PipelineState *created = nullptr;
    const HRESULT hr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&created));
    if (FAILED(hr)) {
        throw_with_reason(UnusableCause::kKernelCompileFailed, "Creating the pipeline state of kernel " + kernel.name, hr);
    }
    kernels.push_back(ComPtr<ID3D12PipelineState>(created));
    live_objects->fetch_add(1);
    return static_cast<KernelId>(kernels.size() - 1);
}

void D3D12Device::Impl::record_batch(const std::vector<DispatchStep> &steps) {
    for (const DispatchStep &step : steps) {
        record_dispatch(step);
    }
}

void D3D12Device::Impl::record_dispatch(const DispatchStep &step) {
    assert(step.kernel < kernels.size());
    assert(step.bindings.size() == kUavSlotCount + 1);
    const Buffer &constants = live_buffer(step.bindings.back());
    assert(constants.kind == BufferKind::kUpload);
    if (next_descriptor + kUavSlotCount > kDescriptorCapacity) {
        submit_and_wait();
    }
    const std::uint32_t first = next_descriptor;
    next_descriptor += static_cast<std::uint32_t>(kUavSlotCount);
    for (std::uint32_t slot = 0; slot < kUavSlotCount; ++slot) {
        const Buffer &view = live_buffer(step.bindings[slot]);
        assert(view.kind == BufferKind::kStorage);
        create_view(view, cpu_descriptor(first + slot));
    }
    ID3D12DescriptorHeap *heaps[] = {descriptors.get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_signature.get());
    list->SetPipelineState(kernels[step.kernel].get());
    list->SetComputeRootDescriptorTable(0, gpu_descriptor(first));
    list->SetComputeRootConstantBufferView(1, constants.resource->GetGPUVirtualAddress());
    list->Dispatch(step.groups, 1, 1);
    if (step.uav_barrier_after) {
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        barrier.UAV.pResource = nullptr;  // every UAV of the device
        list->ResourceBarrier(1, &barrier);
    }
}

void D3D12Device::Impl::create_view(const Buffer &buffer, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {};
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    desc.Buffer.FirstElement = 0;
    desc.Buffer.NumElements = static_cast<UINT>((buffer.size_bytes + kViewStrideBytes - 1) / kViewStrideBytes);
    desc.Buffer.StructureByteStride = static_cast<UINT>(kViewStrideBytes);
    desc.Buffer.CounterOffsetInBytes = 0;
    desc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE;
    device->CreateUnorderedAccessView(buffer.resource.get(), nullptr, &desc, handle);
}

D3D12_CPU_DESCRIPTOR_HANDLE D3D12Device::Impl::cpu_descriptor(std::uint32_t index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = descriptors->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(index) * descriptor_size;
    return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE D3D12Device::Impl::gpu_descriptor(std::uint32_t index) const {
    D3D12_GPU_DESCRIPTOR_HANDLE handle = descriptors->GetGPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<UINT64>(index) * descriptor_size;
    return handle;
}

void D3D12Device::Impl::record_copy(const CopyRange &range) {
    if (range.bytes == 0) {
        return;
    }
    const Buffer &source = live_buffer(range.source);
    const Buffer &target = live_buffer(range.target);
    assert(target.kind == BufferKind::kReadback);
    assert(source.kind != BufferKind::kReadback);
    assert(range.source_offset <= source.size_bytes && range.bytes <= source.size_bytes - range.source_offset);
    assert(range.target_offset <= target.size_bytes && range.bytes <= target.size_bytes - range.target_offset);
    record_copy_out(source, range.source_offset, target.resource.get(), range.target_offset, range.bytes);
}

void D3D12Device::Impl::record_copy_out(const Buffer &source, std::size_t source_offset, ID3D12Resource *target,
                                        std::size_t target_offset, std::size_t bytes) {
    const bool is_storage = source.kind == BufferKind::kStorage;
    if (is_storage) {
        record_transition(source.resource.get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                          D3D12_RESOURCE_STATE_COPY_SOURCE);
    }
    list->CopyBufferRegion(target, target_offset, source.resource.get(), source_offset, bytes);
    if (is_storage) {
        record_transition(source.resource.get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                          D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
}

void D3D12Device::Impl::record_transition(ID3D12Resource *resource, D3D12_RESOURCE_STATES before,
                                          D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    list->ResourceBarrier(1, &barrier);
}

void D3D12Device::Impl::submit_and_wait() {
    check_submission(list->Close(), "Closing the command list");
    ID3D12CommandList *lists[] = {list.get()};
    queue->ExecuteCommandLists(1, lists);
    const std::uint64_t value = fence_value + 1;
    check_submission(queue->Signal(fence.get(), value), "Signalling the fence");
    fence_value = value;
    wait_for(value);
    // The GPU has run the copies, so their staging buffers and the descriptors of the recording can be reused.
    staging.clear();
    next_descriptor = 0;
    check_submission(allocator->Reset(), "Resetting the command allocator");
    check_submission(list->Reset(allocator.get(), nullptr), "Resetting the command list");
}

void D3D12Device::Impl::release_buffer(BufferId buffer) {
    live_buffer(buffer).resource.reset();
    live_objects->fetch_sub(1);
}

Buffer &D3D12Device::Impl::live_buffer(BufferId id) {
    assert(id < buffers.size());
    assert(buffers[id].resource.get() != nullptr);
    return buffers[id];
}

void D3D12Device::Impl::fail_if_removed() {
    const HRESULT removed = device->GetDeviceRemovedReason();
    if (FAILED(removed)) {
        throw_with_reason(UnusableCause::kNoDriver, "The GPU was removed while it worked", removed);
    }
}

void D3D12Device::Impl::check_submission(HRESULT hr, const std::string &step) {
    if (FAILED(hr)) {
        fail_if_removed();
        throw_technical(step, hr);
    }
}

void D3D12Device::Impl::wait_for(std::uint64_t value) {
    if (fence->GetCompletedValue() >= value) {
        return;
    }
    check_submission(fence->SetEventOnCompletion(value, fence_event.get()), "Setting the fence event");
    if (WaitForSingleObject(fence_event.get(), kWaitTimeoutMs) != WAIT_OBJECT_0) {
        fail_if_removed();
        throw GpuError("The GPU did not finish the submitted work within 30 seconds.");
    }
}

// The public operations of D3D12Device forward to the implementation.

D3D12Device::D3D12Device(void *device, LiveObjectCount live_objects)
    : impl_(new Impl(device, std::move(live_objects))) {}

D3D12Device::~D3D12Device() = default;

BufferId D3D12Device::create_buffer(std::size_t size_bytes, BufferKind kind) {
    return impl_->create_buffer(size_bytes, kind);
}

void D3D12Device::upload(BufferId target, std::size_t offset_bytes, const void *source, std::size_t bytes) {
    impl_->upload(target, offset_bytes, source, bytes);
}

void D3D12Device::download(BufferId source, std::size_t offset_bytes, void *target, std::size_t bytes) {
    impl_->download(source, offset_bytes, target, bytes);
}

KernelId D3D12Device::register_kernel(const KernelCode &kernel) {
    return impl_->register_kernel(kernel);
}

void D3D12Device::record_batch(const std::vector<DispatchStep> &steps) {
    impl_->record_batch(steps);
}

void D3D12Device::record_copy(const CopyRange &range) {
    impl_->record_copy(range);
}

void D3D12Device::submit_and_wait() {
    impl_->submit_and_wait();
}

void D3D12Device::release_buffer(BufferId buffer) {
    impl_->release_buffer(buffer);
}

} // namespace gpu
} // namespace path
} // namespace loomora

#endif // LOOMORA_HAS_GPU_ENGINE
