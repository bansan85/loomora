// Direct3D 12 device of the GPU engine (spec 009, research D4, D6, D7): buffers, uploads and
// readbacks, pipeline states, recorded batches of dispatches with shader resource views and
// unordered access views, UAV barriers, and submission with a wait on a fence. Offers the members
// of D3D12Device (d3d12_device.hpp). Hides every COM interface, the shader-visible descriptor heap,
// the resource states and the fence values. Every failure is returned as a DeviceStatus. The file
// compiles to nothing unless LOOMORA_HAS_GPU_ENGINE is 1. The root signature is serialized by the
// entry point that open receives from the loader table, so the file reads no process state and
// imports nothing from d3d12.dll (research D1).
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

// Descriptors of the shader-visible heap. A dispatch takes kSrvSlotCount + kUavSlotCount of them. A
// full heap is submitted and emptied before the next dispatch is recorded.
const std::uint32_t kDescriptorCapacity = 262144;

// Largest buffer in bytes: the largest single buffer of the capability report (2048 MB).
const std::size_t kMaxBufferBytes = static_cast<std::size_t>(2048) * 1024 * 1024;

// Size of one word. Resources are rounded up to whole words.
const std::size_t kWordBytes = 4;

// Longest wait for the GPU in milliseconds. A longer wait means that the GPU hung or was removed.
const DWORD kWaitTimeoutMs = 30000;

// Hexadecimal text of an HRESULT.
std::string hresult_text(HRESULT hr) {
    char text[16];
    std::snprintf(text, sizeof text, "0x%08lX", static_cast<unsigned long>(hr));
    return std::string(text);
}

// Failure of a device step: the reason of the capability report, then the step and the HRESULT.
DeviceStatus device_failure(UnusableCause cause, const std::string &step, HRESULT hr) {
    return DeviceStatus::failure(std::string(unusable_reason(cause)) + " " + step + ": HRESULT " +
                                 hresult_text(hr) + ".");
}

// Failure of a call that has no reason of the capability report: the step and the HRESULT.
DeviceStatus technical_failure(const std::string &step, HRESULT hr) {
    return DeviceStatus::failure(step + ": HRESULT " + hresult_text(hr) + ".");
}

// Owns one COM interface and releases it on destruction. Only one owner per interface: the type
// cannot be copied.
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

    // Releases the current interface and takes ptr, which may be null. ptr must not be the current
    // interface.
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
    // State after the last recorded command that uses the buffer. Only a storage buffer changes its
    // state.
    D3D12_RESOURCE_STATES state;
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

// State of a new buffer. A storage buffer starts in the UAV state. An upload buffer stays in the
// generic read state, which allows the constant buffer, shader resource and copy source uses. A
// readback buffer stays in the copy destination state.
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

// Number of elements of a view over size_bytes bytes.
UINT element_count(std::size_t size_bytes, ElementBytes element) {
    return static_cast<UINT>(size_bytes / static_cast<std::size_t>(element));
}

// Structured view of count elements of stride bytes, read by a shader.
D3D12_SHADER_RESOURCE_VIEW_DESC structured_srv(UINT count, UINT stride) {
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.Buffer.FirstElement = 0;
    desc.Buffer.NumElements = count;
    desc.Buffer.StructureByteStride = stride;
    desc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
    return desc;
}

// Structured view of count elements of stride bytes, read and written by a shader.
D3D12_UNORDERED_ACCESS_VIEW_DESC structured_uav(UINT count, UINT stride) {
    D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {};
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    desc.Buffer.FirstElement = 0;
    desc.Buffer.NumElements = count;
    desc.Buffer.StructureByteStride = stride;
    desc.Buffer.CounterOffsetInBytes = 0;
    desc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE;
    return desc;
}

// Copies size bytes from the host into a mapped upload resource at offset. The CPU reads nothing
// from the heap.
DeviceStatus write_mapped(ID3D12Resource *resource, std::size_t offset, const void *source,
                          std::size_t size) {
    const D3D12_RANGE no_read = {0, 0};
    void *mapped = nullptr;
    const HRESULT hr = resource->Map(0, &no_read, &mapped);
    if (FAILED(hr)) {
        return technical_failure("Mapping an upload buffer", hr);
    }
    std::memcpy(static_cast<unsigned char *>(mapped) + offset, source, size);
    const D3D12_RANGE written = {offset, offset + size};
    resource->Unmap(0, &written);
    return DeviceStatus::success();
}

// Copies size bytes from a readback resource at offset into the host memory target.
DeviceStatus read_mapped(ID3D12Resource *resource, std::size_t offset, void *target,
                         std::size_t size) {
    const D3D12_RANGE read = {offset, offset + size};
    void *mapped = nullptr;
    const HRESULT hr = resource->Map(0, &read, &mapped);
    if (FAILED(hr)) {
        return technical_failure("Mapping a readback buffer", hr);
    }
    std::memcpy(target, static_cast<const unsigned char *>(mapped) + offset, size);
    const D3D12_RANGE no_write = {0, 0};
    resource->Unmap(0, &no_write);
    return DeviceStatus::success();
}

} // namespace

// The state of one device. The members are declared in the order of their release: the device is
// released last.
struct D3D12Device::Impl {
    // Stores the device and the counter. Creates nothing: initialize creates the objects.
    Impl(void *raw_device, LiveObjectCount counter);
    // Waits for the submitted work, ignoring a failed wait, then subtracts the objects from the
    // counter when the device was counted. Never fails.
    ~Impl();
    Impl(const Impl &) = delete;
    Impl &operator=(const Impl &) = delete;

    // Creates the queue, the command list, the root signature and the fence, then counts the
    // device. Fails with a status when one of them cannot be created, and counts nothing.
    DeviceStatus initialize(D3D12SerializeRootSignatureFn serialize, void *serialize_context);

    // The operations of D3D12Device, see d3d12_device.hpp.
    DeviceStatus create_buffer(std::size_t size_bytes, BufferKind kind, BufferId *buffer);
    DeviceStatus upload(BufferId target, std::size_t offset_bytes, const void *source,
                        std::size_t bytes);
    DeviceStatus download(BufferId source, std::size_t offset_bytes, void *target,
                          std::size_t bytes);
    DeviceStatus register_kernel(const KernelCode &code, KernelId *kernel);
    DeviceStatus record_batch(const std::vector<DispatchStep> &steps);
    DeviceStatus record_copy(const CopyRange &range);
    DeviceStatus submit_and_wait();
    void release_buffer(BufferId buffer);

    // Creation of the objects, in the order of initialize.
    DeviceStatus create_queue_and_list();
    DeviceStatus create_root_signature(D3D12SerializeRootSignatureFn serialize,
                                       void *serialize_context);
    DeviceStatus create_fence_and_heap();
    // Creates a committed buffer resource of kind, rounded up to whole words, and stores it in
    // resource.
    DeviceStatus create_resource(BufferKind kind, std::size_t size_bytes,
                                 ComPtr<ID3D12Resource> *resource);

    // Returns the live buffer of id. Pre: id is a buffer that create_buffer returned and
    // release_buffer did not release.
    Buffer &live_buffer(BufferId id);
    // Records the transition of a storage buffer to state, unless the buffer is in that state
    // already.
    void ensure_state(Buffer &buffer, D3D12_RESOURCE_STATES state);
    // Records one dispatch: the views of its registers are written into the shader-visible heap,
    // then the dispatch.
    DeviceStatus record_dispatch(const DispatchStep &step);
    // CPU and GPU handles of the descriptor at index of the shader-visible heap.
    D3D12_CPU_DESCRIPTOR_HANDLE cpu_descriptor(std::uint32_t index) const;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu_descriptor(std::uint32_t index) const;
    // Records a copy from source to target. A storage source is moved to the copy source state
    // first.
    void record_copy_out(Buffer &source, std::size_t source_offset, ID3D12Resource *target,
                         std::size_t target_offset, std::size_t bytes);
    // Records the state change of one resource.
    void record_transition(ID3D12Resource *resource, D3D12_RESOURCE_STATES before,
                           D3D12_RESOURCE_STATES after);
    // Returns the status of a submission step. A removed GPU gives the reason of the capability
    // report.
    DeviceStatus check_submission(HRESULT hr, const std::string &step);
    // Waits until the fence reaches value.
    DeviceStatus wait_for(std::uint64_t value);

    LiveObjectCount live_objects;
    bool counted; // true once initialize succeeded
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12RootSignature> root_signature;
    ComPtr<ID3D12Fence> fence;
    EventHandle fence_event;
    std::uint64_t fence_value; // the value that the last submission signals
    ComPtr<ID3D12DescriptorHeap> descriptors;
    std::uint32_t descriptor_size; // bytes of one descriptor
    std::uint32_t next_descriptor; // first free descriptor of the recording
    std::vector<Buffer> buffers;
    std::vector<ComPtr<ID3D12PipelineState>> kernels;
    // Upload buffers that the recorded copies read. Released by the submission that runs the
    // copies.
    std::vector<ComPtr<ID3D12Resource>> staging;
};

D3D12Device::Impl::Impl(void *raw_device, LiveObjectCount counter)
    : live_objects(std::move(counter)), counted(false),
      device(static_cast<ID3D12Device *>(raw_device)), fence_value(0), descriptor_size(0),
      next_descriptor(0) {
    assert(raw_device != nullptr);
    assert(live_objects != nullptr);
}

D3D12Device::Impl::~Impl() {
    // A failed wait is ignored: the device is released either way.
    if (fence.get() != nullptr && fence_value > fence->GetCompletedValue() &&
        SUCCEEDED(fence->SetEventOnCompletion(fence_value, fence_event.get()))) {
        WaitForSingleObject(fence_event.get(), kWaitTimeoutMs);
    }
    if (!counted) {
        return;
    }
    std::size_t objects = 1 + kernels.size();
    for (const Buffer &buffer : buffers) {
        if (buffer.resource.get() != nullptr) {
            ++objects;
        }
    }
    live_objects->fetch_sub(objects);
}

DeviceStatus D3D12Device::Impl::initialize(D3D12SerializeRootSignatureFn serialize,
                                           void *serialize_context) {
    DeviceStatus status = create_queue_and_list();
    if (!status.ok) {
        return status;
    }
    status = create_root_signature(serialize, serialize_context);
    if (!status.ok) {
        return status;
    }
    status = create_fence_and_heap();
    if (!status.ok) {
        return status;
    }
    live_objects->fetch_add(1);
    counted = true;
    return DeviceStatus::success();
}

DeviceStatus D3D12Device::Impl::create_queue_and_list() {
    D3D12_COMMAND_QUEUE_DESC queue_desc = {};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12CommandQueue *created_queue = nullptr;
    HRESULT hr = device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&created_queue));
    if (FAILED(hr)) {
        return device_failure(UnusableCause::kNoDirect3d12, "Creating the command queue", hr);
    }
    queue.reset(created_queue);

    ID3D12CommandAllocator *created_allocator = nullptr;
    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                        IID_PPV_ARGS(&created_allocator));
    if (FAILED(hr)) {
        return device_failure(UnusableCause::kNoDirect3d12, "Creating the command allocator", hr);
    }
    allocator.reset(created_allocator);

    // A command list is created open, so the first recording needs no reset.
    ID3D12GraphicsCommandList *created_list = nullptr;
    hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.get(), nullptr,
                                   IID_PPV_ARGS(&created_list));
    if (FAILED(hr)) {
        return device_failure(UnusableCause::kNoDirect3d12, "Creating the command list", hr);
    }
    list.reset(created_list);
    return DeviceStatus::success();
}

DeviceStatus D3D12Device::Impl::create_root_signature(D3D12SerializeRootSignatureFn serialize,
                                                      void *serialize_context) {
    if (serialize == nullptr) {
        return DeviceStatus::failure(std::string(unusable_reason(UnusableCause::kNoDirect3d12)) +
                                     " D3D12SerializeRootSignature is missing from d3d12.dll.");
    }

    // Parameter 0: the shader resource table t0 to t6. Parameter 1: the unordered access table u0
    // to u5. Parameter 2: the constant buffer b0.
    D3D12_DESCRIPTOR_RANGE ranges[2] = {};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[0].NumDescriptors = static_cast<UINT>(kSrvSlotCount);
    ranges[0].BaseShaderRegister = 0;
    ranges[0].RegisterSpace = 0;
    ranges[0].OffsetInDescriptorsFromTableStart = 0;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    ranges[1].NumDescriptors = static_cast<UINT>(kUavSlotCount);
    ranges[1].BaseShaderRegister = 0;
    ranges[1].RegisterSpace = 0;
    ranges[1].OffsetInDescriptorsFromTableStart = 0;
    D3D12_ROOT_PARAMETER parameters[3] = {};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = 1;
    parameters[0].DescriptorTable.pDescriptorRanges = &ranges[0];
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable.NumDescriptorRanges = 1;
    parameters[1].DescriptorTable.pDescriptorRanges = &ranges[1];
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[2].Descriptor.ShaderRegister = 0;
    parameters[2].Descriptor.RegisterSpace = 0;
    parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC desc = {};
    desc.NumParameters = 3;
    desc.pParameters = parameters;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    std::vector<unsigned char> serialized;
    std::string messages;
    const std::int32_t serialize_hr = serialize(serialize_context, &desc, &serialized, &messages);
    if (serialize_hr < 0) {
        return device_failure(UnusableCause::kNoDirect3d12, "Serializing the root signature",
                              serialize_hr);
    }
    ID3D12RootSignature *created = nullptr;
    const HRESULT hr = device->CreateRootSignature(0, serialized.data(), serialized.size(),
                                                   IID_PPV_ARGS(&created));
    if (FAILED(hr)) {
        return device_failure(UnusableCause::kNoDirect3d12, "Creating the root signature", hr);
    }
    root_signature.reset(created);
    return DeviceStatus::success();
}

DeviceStatus D3D12Device::Impl::create_fence_and_heap() {
    ID3D12Fence *created_fence = nullptr;
    HRESULT hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&created_fence));
    if (FAILED(hr)) {
        return device_failure(UnusableCause::kNoDirect3d12, "Creating the fence", hr);
    }
    fence.reset(created_fence);

    const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event == nullptr) {
        return technical_failure("Creating the fence event", HRESULT_FROM_WIN32(GetLastError()));
    }
    fence_event.reset(event);

    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = kDescriptorCapacity;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ID3D12DescriptorHeap *created_heap = nullptr;
    hr = device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&created_heap));
    if (FAILED(hr)) {
        return device_failure(UnusableCause::kNoDirect3d12, "Creating the descriptor heap", hr);
    }
    descriptors.reset(created_heap);
    descriptor_size =
        device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return DeviceStatus::success();
}

DeviceStatus D3D12Device::Impl::create_resource(BufferKind kind, std::size_t size_bytes,
                                                ComPtr<ID3D12Resource> *resource) {
    const std::size_t padded = (size_bytes + kWordBytes - 1) / kWordBytes * kWordBytes;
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
    desc.Flags = kind == BufferKind::kStorage ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS
                                              : D3D12_RESOURCE_FLAG_NONE;
    ID3D12Resource *created = nullptr;
    const HRESULT hr = device->CreateCommittedResource(
        &heap, D3D12_HEAP_FLAG_NONE, &desc, initial_state(kind), nullptr, IID_PPV_ARGS(&created));
    if (FAILED(hr)) {
        return DeviceStatus::failure("Cannot allocate " + std::to_string(size_bytes) +
                                     " bytes on the GPU: HRESULT " + hresult_text(hr) + ".");
    }
    resource->reset(created);
    return DeviceStatus::success();
}

DeviceStatus D3D12Device::Impl::create_buffer(std::size_t size_bytes, BufferKind kind,
                                              BufferId *buffer) {
    assert(size_bytes >= 1);
    assert(buffer != nullptr);
    if (size_bytes > kMaxBufferBytes) {
        return DeviceStatus::failure(
            "Cannot create a buffer of " + std::to_string(size_bytes) +
            " bytes: the limit is 2048 MB, the largest buffer of the capability report.");
    }
    Buffer created;
    created.size_bytes = size_bytes;
    created.kind = kind;
    created.state = initial_state(kind);
    const DeviceStatus status = create_resource(kind, size_bytes, &created.resource);
    if (!status.ok) {
        return status;
    }
    buffers.push_back(std::move(created));
    live_objects->fetch_add(1);
    *buffer = static_cast<BufferId>(buffers.size() - 1);
    return DeviceStatus::success();
}

DeviceStatus D3D12Device::Impl::upload(BufferId target, std::size_t offset_bytes,
                                       const void *source, std::size_t bytes) {
    if (bytes == 0) {
        return DeviceStatus::success();
    }
    Buffer &buffer = live_buffer(target);
    assert(buffer.kind != BufferKind::kReadback);
    assert(offset_bytes <= buffer.size_bytes && bytes <= buffer.size_bytes - offset_bytes);
    if (buffer.kind == BufferKind::kUpload) {
        return write_mapped(buffer.resource.get(), offset_bytes, source, bytes);
    }
    // A storage buffer is written by the next submission: the copy is recorded now, and its staging
    // buffer lives until then.
    ComPtr<ID3D12Resource> staged;
    DeviceStatus status = create_resource(BufferKind::kUpload, bytes, &staged);
    if (!status.ok) {
        return status;
    }
    status = write_mapped(staged.get(), 0, source, bytes);
    if (!status.ok) {
        return status;
    }
    ensure_state(buffer, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(buffer.resource.get(), offset_bytes, staged.get(), 0, bytes);
    staging.push_back(std::move(staged));
    return DeviceStatus::success();
}

DeviceStatus D3D12Device::Impl::download(BufferId source, std::size_t offset_bytes, void *target,
                                         std::size_t bytes) {
    if (bytes == 0) {
        return DeviceStatus::success();
    }
    Buffer &buffer = live_buffer(source);
    assert(buffer.kind != BufferKind::kUpload);
    assert(offset_bytes <= buffer.size_bytes && bytes <= buffer.size_bytes - offset_bytes);
    if (buffer.kind == BufferKind::kReadback) {
        return read_mapped(buffer.resource.get(), offset_bytes, target, bytes);
    }
    // A storage buffer cannot be mapped. Its bytes go to a temporary readback buffer, which this
    // call submits.
    ComPtr<ID3D12Resource> readback;
    DeviceStatus status = create_resource(BufferKind::kReadback, bytes, &readback);
    if (!status.ok) {
        return status;
    }
    record_copy_out(buffer, offset_bytes, readback.get(), 0, bytes);
    status = submit_and_wait();
    if (!status.ok) {
        return status;
    }
    return read_mapped(readback.get(), 0, target, bytes);
}

DeviceStatus D3D12Device::Impl::register_kernel(const KernelCode &code, KernelId *kernel) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    desc.pRootSignature = root_signature.get();
    desc.CS.pShaderBytecode = code.bytecode.data();
    desc.CS.BytecodeLength = code.bytecode.size();
    ID3D12PipelineState *created = nullptr;
    const HRESULT hr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&created));
    if (FAILED(hr)) {
        return device_failure(UnusableCause::kKernelCompileFailed,
                              "Creating the pipeline state of kernel " + code.name, hr);
    }
    kernels.push_back(ComPtr<ID3D12PipelineState>(created));
    live_objects->fetch_add(1);
    *kernel = static_cast<KernelId>(kernels.size() - 1);
    return DeviceStatus::success();
}

DeviceStatus D3D12Device::Impl::record_batch(const std::vector<DispatchStep> &steps) {
    for (const DispatchStep &step : steps) {
        const DeviceStatus status = record_dispatch(step);
        if (!status.ok) {
            return status;
        }
    }
    return DeviceStatus::success();
}

DeviceStatus D3D12Device::Impl::record_dispatch(const DispatchStep &step) {
    assert(step.kernel < kernels.size());
    const Buffer &constants = live_buffer(step.constants);
    assert(constants.kind == BufferKind::kUpload);
    const std::uint32_t views = static_cast<std::uint32_t>(kSrvSlotCount + kUavSlotCount);
    if (next_descriptor + views > kDescriptorCapacity) {
        const DeviceStatus flushed = submit_and_wait();
        if (!flushed.ok) {
            return flushed;
        }
    }
    const std::uint32_t srv_first = next_descriptor;
    const std::uint32_t uav_first = srv_first + static_cast<std::uint32_t>(kSrvSlotCount);
    next_descriptor += views;

    // Each listed register gets the view of its buffer. The other registers of a table get null
    // views.
    bool srv_bound[kSrvSlotCount] = {};
    for (const BufferBinding &binding : step.srvs) {
        assert(binding.slot < kSrvSlotCount && !srv_bound[binding.slot]);
        srv_bound[binding.slot] = true;
        Buffer &buffer = live_buffer(binding.buffer);
        assert(buffer.kind != BufferKind::kReadback);
        if (buffer.kind == BufferKind::kStorage) {
            ensure_state(buffer, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        assert(buffer.size_bytes >= static_cast<std::size_t>(binding.element));
        const D3D12_SHADER_RESOURCE_VIEW_DESC desc = structured_srv(
            element_count(buffer.size_bytes, binding.element), static_cast<UINT>(binding.element));
        device->CreateShaderResourceView(buffer.resource.get(), &desc,
                                         cpu_descriptor(srv_first + binding.slot));
    }
    for (std::uint32_t slot = 0; slot < kSrvSlotCount; ++slot) {
        if (!srv_bound[slot]) {
            const D3D12_SHADER_RESOURCE_VIEW_DESC null_desc =
                structured_srv(1, static_cast<UINT>(kWordBytes));
            device->CreateShaderResourceView(nullptr, &null_desc, cpu_descriptor(srv_first + slot));
        }
    }

    bool uav_bound[kUavSlotCount] = {};
    for (const BufferBinding &binding : step.uavs) {
        assert(binding.slot < kUavSlotCount && !uav_bound[binding.slot]);
        uav_bound[binding.slot] = true;
        Buffer &buffer = live_buffer(binding.buffer);
        assert(buffer.kind == BufferKind::kStorage);
        ensure_state(buffer, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        assert(buffer.size_bytes >= static_cast<std::size_t>(binding.element));
        const D3D12_UNORDERED_ACCESS_VIEW_DESC desc = structured_uav(
            element_count(buffer.size_bytes, binding.element), static_cast<UINT>(binding.element));
        device->CreateUnorderedAccessView(buffer.resource.get(), nullptr, &desc,
                                          cpu_descriptor(uav_first + binding.slot));
    }
    for (std::uint32_t slot = 0; slot < kUavSlotCount; ++slot) {
        if (!uav_bound[slot]) {
            const D3D12_UNORDERED_ACCESS_VIEW_DESC null_desc =
                structured_uav(1, static_cast<UINT>(kWordBytes));
            device->CreateUnorderedAccessView(nullptr, nullptr, &null_desc,
                                              cpu_descriptor(uav_first + slot));
        }
    }

    ID3D12DescriptorHeap *heaps[] = {descriptors.get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_signature.get());
    list->SetPipelineState(kernels[step.kernel].get());
    list->SetComputeRootDescriptorTable(0, gpu_descriptor(srv_first));
    list->SetComputeRootDescriptorTable(1, gpu_descriptor(uav_first));
    list->SetComputeRootConstantBufferView(2, constants.resource->GetGPUVirtualAddress());
    list->Dispatch(step.groups, 1, 1);
    if (step.uav_barrier_after) {
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        barrier.UAV.pResource = nullptr; // every UAV of the device
        list->ResourceBarrier(1, &barrier);
    }
    return DeviceStatus::success();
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

DeviceStatus D3D12Device::Impl::record_copy(const CopyRange &range) {
    if (range.bytes == 0) {
        return DeviceStatus::success();
    }
    Buffer &source = live_buffer(range.source);
    const Buffer &target = live_buffer(range.target);
    assert(target.kind == BufferKind::kReadback);
    assert(source.kind != BufferKind::kReadback);
    assert(range.source_offset <= source.size_bytes &&
           range.bytes <= source.size_bytes - range.source_offset);
    assert(range.target_offset <= target.size_bytes &&
           range.bytes <= target.size_bytes - range.target_offset);
    record_copy_out(source, range.source_offset, target.resource.get(), range.target_offset,
                    range.bytes);
    return DeviceStatus::success();
}

void D3D12Device::Impl::record_copy_out(Buffer &source, std::size_t source_offset,
                                        ID3D12Resource *target, std::size_t target_offset,
                                        std::size_t bytes) {
    // An upload buffer is in the generic read state, which includes the copy source state.
    if (source.kind == BufferKind::kStorage) {
        ensure_state(source, D3D12_RESOURCE_STATE_COPY_SOURCE);
    }
    list->CopyBufferRegion(target, target_offset, source.resource.get(), source_offset, bytes);
}

void D3D12Device::Impl::ensure_state(Buffer &buffer, D3D12_RESOURCE_STATES state) {
    if (buffer.state == state) {
        return;
    }
    record_transition(buffer.resource.get(), buffer.state, state);
    buffer.state = state;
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

DeviceStatus D3D12Device::Impl::submit_and_wait() {
    DeviceStatus status = check_submission(list->Close(), "Closing the command list");
    if (!status.ok) {
        return status;
    }
    ID3D12CommandList *lists[] = {list.get()};
    queue->ExecuteCommandLists(1, lists);
    const std::uint64_t value = fence_value + 1;
    status = check_submission(queue->Signal(fence.get(), value), "Signalling the fence");
    if (!status.ok) {
        return status;
    }
    fence_value = value;
    status = wait_for(value);
    if (!status.ok) {
        return status;
    }
    // The GPU has run the copies, so their staging buffers and the descriptors of the recording can
    // be reused.
    staging.clear();
    next_descriptor = 0;
    status = check_submission(allocator->Reset(), "Resetting the command allocator");
    if (!status.ok) {
        return status;
    }
    return check_submission(list->Reset(allocator.get(), nullptr), "Resetting the command list");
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

DeviceStatus D3D12Device::Impl::check_submission(HRESULT hr, const std::string &step) {
    if (SUCCEEDED(hr)) {
        return DeviceStatus::success();
    }
    const HRESULT removed = device->GetDeviceRemovedReason();
    if (FAILED(removed)) {
        return device_failure(UnusableCause::kNoDriver, "The GPU was removed while it worked",
                              removed);
    }
    return technical_failure(step, hr);
}

DeviceStatus D3D12Device::Impl::wait_for(std::uint64_t value) {
    if (fence->GetCompletedValue() >= value) {
        return DeviceStatus::success();
    }
    const DeviceStatus status = check_submission(
        fence->SetEventOnCompletion(value, fence_event.get()), "Setting the fence event");
    if (!status.ok) {
        return status;
    }
    if (WaitForSingleObject(fence_event.get(), kWaitTimeoutMs) == WAIT_OBJECT_0) {
        return DeviceStatus::success();
    }
    const HRESULT removed = device->GetDeviceRemovedReason();
    if (FAILED(removed)) {
        return device_failure(UnusableCause::kNoDriver, "The GPU was removed while it worked",
                              removed);
    }
    return DeviceStatus::failure("The GPU did not finish the submitted work within 30 seconds.");
}

// Opens a device: creates the implementation, then keeps it when every object exists.
DeviceStatus D3D12Device::open(void *device, D3D12SerializeRootSignatureFn serialize,
                               void *serialize_context, LiveObjectCount live_objects,
                               std::unique_ptr<D3D12Device> *out) {
    assert(out != nullptr);
    std::unique_ptr<Impl> impl(new Impl(device, std::move(live_objects)));
    const DeviceStatus status = impl->initialize(serialize, serialize_context);
    if (!status.ok) {
        // impl is destroyed here: it releases the device interface and counts nothing.
        return status;
    }
    out->reset(new D3D12Device(std::move(impl)));
    return DeviceStatus::success();
}

D3D12Device::D3D12Device(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

D3D12Device::~D3D12Device() = default;

// The public operations of D3D12Device forward to the implementation.

DeviceStatus D3D12Device::create_buffer(std::size_t size_bytes, BufferKind kind, BufferId *buffer) {
    return impl_->create_buffer(size_bytes, kind, buffer);
}

DeviceStatus D3D12Device::upload(BufferId target, std::size_t offset_bytes, const void *source,
                                 std::size_t bytes) {
    return impl_->upload(target, offset_bytes, source, bytes);
}

DeviceStatus D3D12Device::download(BufferId source, std::size_t offset_bytes, void *target,
                                   std::size_t bytes) {
    return impl_->download(source, offset_bytes, target, bytes);
}

DeviceStatus D3D12Device::register_kernel(const KernelCode &code, KernelId *kernel) {
    return impl_->register_kernel(code, kernel);
}

DeviceStatus D3D12Device::record_batch(const std::vector<DispatchStep> &steps) {
    return impl_->record_batch(steps);
}

DeviceStatus D3D12Device::record_copy(const CopyRange &range) { return impl_->record_copy(range); }

DeviceStatus D3D12Device::submit_and_wait() { return impl_->submit_and_wait(); }

void D3D12Device::release_buffer(BufferId buffer) { impl_->release_buffer(buffer); }

} // namespace gpu
} // namespace path
} // namespace loomora

#endif // LOOMORA_HAS_GPU_ENGINE
