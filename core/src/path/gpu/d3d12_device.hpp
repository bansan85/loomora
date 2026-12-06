// Direct3D 12 device of the GPU engine (spec 009, research D4, D6, D7). Declaration only: the definitions are in
// d3d12_device.cpp. This is the only header of the engine that may name a Direct3D type, and it names none: the device,
// queue, allocator, command list, root signature, pipeline states, resources and fence are hidden in the implementation.
// Offers: buffers of a size and a kind, upload and download, kernel registration, the recording of batches of
// dispatches with a UAV barrier after each dispatch that a later one reads, submit and wait, and release.
// Hides: every COM object, the descriptor heaps, the resource states and the fence values.
// Thread use: one thread at a time. A device is created only by GpuRuntime::create_device, and by the tests through
// D3D12DeviceTestAccess.
#ifndef LOOMORA_PATH_GPU_D3D12_DEVICE_HPP
#define LOOMORA_PATH_GPU_D3D12_DEVICE_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "path/gpu/gpu_runtime.hpp"

namespace loomora {
namespace path {
namespace gpu {

// Index of a buffer of one device, from create_buffer. Valid until release_buffer or the destruction of the device.
typedef std::uint32_t BufferId;

// Index of a kernel of one device, from register_kernel.
typedef std::uint32_t KernelId;

// Number of unordered access view slots of the root signature: u0 to u5, the slots the kernels of this engine use.
// Every DispatchStep binds this many buffers, then the constant buffer.
const std::size_t kUavSlotCount = 6;

// Heap of a buffer (research D6). kStorage is written and read by kernels. kUpload is written by the CPU and read by
// kernels. kReadback is written by a copy of a kernel buffer and read by the CPU.
enum class BufferKind { kStorage, kUpload, kReadback };

// One dispatch of a batch. bindings are the kUavSlotCount buffers of the unordered access views u0 to u5, in slot order,
// and then the constant buffer. uav_barrier_after is true when a later dispatch reads a buffer that this dispatch
// writes (research D6).
struct DispatchStep {
    KernelId kernel;
    std::uint32_t groups;  // thread groups in x, each of the group size of the kernel
    std::vector<BufferId> bindings;
    bool uav_barrier_after;
};

// A copy of bytes between two buffers, recorded into the batch: the readback of the state after each batch (research D6).
struct CopyRange {
    BufferId source;
    std::size_t source_offset;  // bytes
    BufferId target;
    std::size_t target_offset;  // bytes
    std::size_t bytes;
};

// The GPU device of one search. Owns its buffers and kernels, and the GPU objects behind them.
class D3D12Device {
public:
    // Waits until the GPU has finished the submitted work, then releases every buffer, kernel and object. Never throws.
    ~D3D12Device();
    D3D12Device(const D3D12Device &) = delete;
    D3D12Device &operator=(const D3D12Device &) = delete;

    // Creates a buffer of size_bytes bytes, which must be at least 1, of kind. The contents are undefined until written.
    // Throws GpuError when the allocation fails, with the size in the message.
    BufferId create_buffer(std::size_t size_bytes, BufferKind kind);

    // Copies bytes into the buffer at offset_bytes. A kUpload buffer is written at once. A kStorage buffer receives the
    // bytes when the next submit_and_wait runs. Pre: the range lies inside the buffer, and the buffer is not kReadback.
    // Throws GpuError when the copy fails.
    void upload(BufferId target, std::size_t offset_bytes, const void *source, std::size_t bytes);

    // Copies bytes out of the buffer at offset_bytes into target. Pre: the range lies inside the buffer, the buffer is
    // not kUpload, and submit_and_wait returned after the last recorded write to it. Throws GpuError when the read fails.
    void download(BufferId source, std::size_t offset_bytes, void *target, std::size_t bytes);

    // Creates the pipeline state of a compiled kernel and returns its id. Throws GpuError when the pipeline state cannot
    // be created, with the HRESULT in the message.
    KernelId register_kernel(const KernelCode &kernel);

    // Appends the dispatches of a batch to the commands of the next submission, in order. Pre: every kernel and buffer id
    // is valid, each bindings list holds kUavSlotCount kStorage buffers and then one kUpload buffer. When the descriptor
    // heap is full, it submits and waits first, so it throws GpuError when that submission fails.
    void record_batch(const std::vector<DispatchStep> &steps);

    // Appends a copy to the commands of the next submission. Pre: the ranges lie inside their buffers, and the target is
    // a kReadback buffer. Never fails for valid input.
    void record_copy(const CopyRange &range);

    // Submits the recorded commands, waits until the GPU has finished them, and starts an empty recording. An empty
    // recording is a valid submission. Throws GpuError when the submission or the wait fails, with the HRESULT in the
    // message, and when the GPU was removed while it worked.
    void submit_and_wait();

    // Releases one buffer. Pre: no recorded command still uses it. The id is invalid afterwards.
    void release_buffer(BufferId buffer);

private:
    friend class GpuRuntime;
    friend struct D3D12DeviceTestAccess;

    // Takes ownership of device, an interface created by GpuRuntime::create_device (or by a test through
    // D3D12DeviceTestAccess), and counts the device in live_objects. Creates the queue, the command allocator, the command
    // list, the root signature and the fence. Throws GpuError when one of them cannot be created, after it has released
    // the device.
    D3D12Device(void *device, LiveObjectCount live_objects);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
