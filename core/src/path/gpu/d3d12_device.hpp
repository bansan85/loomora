// Direct3D 12 device of the GPU engine (spec 009, research D4, D6, D7). Declaration only: the
// definitions are in d3d12_device.cpp. This is the only header of the engine that may name a
// Direct3D type, and it names none: the device, queue, allocator, command list, root signature,
// pipeline states, resources and fence are hidden in the implementation. Offers: buffers of a size
// and a kind, upload and download, kernel registration, the recording of batches of dispatches
// (each with the shader resource views and unordered access views of its kernel), a UAV barrier
// after each dispatch that a later one reads, submit and wait, and release. Every call that can
// fail returns a DeviceStatus. Hides: every COM object, the descriptor heap, the resource states
// and the fence values. Thread use: one thread at a time. A device is opened only by GpuRuntime and
// by the tests through D3D12DeviceTestAccess.
#ifndef LOOMORA_PATH_GPU_D3D12_DEVICE_HPP
#define LOOMORA_PATH_GPU_D3D12_DEVICE_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "path/gpu/gpu_runtime.hpp"

namespace loomora {
namespace path {
namespace gpu {

// Index of a buffer of one device, from create_buffer. Valid until release_buffer or the
// destruction of the device.
typedef std::uint32_t BufferId;

// Index of a kernel of one device, from register_kernel.
typedef std::uint32_t KernelId;

// Register counts of the root signature. The kernels of this engine read t0 to t6 through shader
// resource views and write u0 to u5 through unordered access views (the register table of
// core/src/path/gpu/shaders/). The constant buffer is b0.
const std::size_t kSrvSlotCount = 7;
const std::size_t kUavSlotCount = 6;

// Heap of a buffer (research D6). kStorage is written and read by kernels. kUpload is written by
// the CPU and read by kernels. kReadback is written by a copy of a kernel buffer and read by the
// CPU.
enum class BufferKind { kStorage, kUpload, kReadback };

// Byte size of the element of a structured view: 4 for uint and int, 8 for uint2, 16 for uint4 and
// int4. It is the element type that the kernel declares for the register.
enum class ElementBytes { k4 = 4, k8 = 8, k16 = 16 };

// Outcome of a call. ok is false when the call failed, and message is then one line: a reason of
// the capability report, or a technical line with the HRESULT. message is empty when ok is true.
struct DeviceStatus {
    bool ok;
    std::string message;

    DeviceStatus() : ok(false) {}
    static DeviceStatus success() {
        DeviceStatus status;
        status.ok = true;
        return status;
    }
    static DeviceStatus failure(std::string text) {
        DeviceStatus status;
        status.message = std::move(text);
        return status;
    }
};

// One buffer bound to one register of a kernel. slot is the register number: t for an srv, u for a
// uav.
struct BufferBinding {
    std::uint32_t slot;
    BufferId buffer;
    ElementBytes element;
};

// One dispatch of a batch. srvs lists the registers the kernel reads and uavs the registers it
// writes. constants is the buffer of b0, a kUpload buffer. A register that is not listed is bound
// to a null view, which the kernel never reads. uav_barrier_after is true when a later dispatch
// reads a buffer that this dispatch writes (research D6).
struct DispatchStep {
    KernelId kernel;
    std::uint32_t groups; // thread groups in x, each of the group size of the kernel
    std::vector<BufferBinding> srvs;
    std::vector<BufferBinding> uavs;
    BufferId constants;
    bool uav_barrier_after;
};

// A copy of bytes between two buffers, recorded into the batch: the readback of the state after
// each batch (research D6).
struct CopyRange {
    BufferId source;
    std::size_t source_offset; // bytes
    BufferId target;
    std::size_t target_offset; // bytes
    std::size_t bytes;
};

// The GPU device of one search. Owns its buffers and kernels, and the GPU objects behind them.
class D3D12Device {
  public:
    // Waits until the GPU has finished the submitted work, then releases every buffer, kernel and
    // object. Never fails.
    ~D3D12Device();
    D3D12Device(const D3D12Device &) = delete;
    D3D12Device &operator=(const D3D12Device &) = delete;

    // Creates a buffer of size_bytes bytes, which must be at least 1, of kind, and stores its id in
    // buffer. The contents are undefined until written. Fails when size_bytes is above 2048 MB or
    // the allocation fails.
    DeviceStatus create_buffer(std::size_t size_bytes, BufferKind kind, BufferId *buffer);

    // Copies bytes into the buffer at offset_bytes. A kUpload buffer is written at once. A kStorage
    // buffer receives the bytes in the order of the recording, when the next submit_and_wait runs.
    // Pre: the range lies inside the buffer, and the buffer is not kReadback. Fails when the copy
    // fails.
    DeviceStatus upload(BufferId target, std::size_t offset_bytes, const void *source,
                        std::size_t bytes);

    // Copies bytes out of the buffer at offset_bytes into target. Pre: the range lies inside the
    // buffer, the buffer is not kUpload, and submit_and_wait returned after the last recorded write
    // to it. A kStorage buffer is copied through a temporary readback buffer, which this call
    // submits. Fails when the read fails.
    DeviceStatus download(BufferId source, std::size_t offset_bytes, void *target,
                          std::size_t bytes);

    // Creates the pipeline state of a compiled kernel and stores its id in kernel. Fails when the
    // pipeline state cannot be created. The message gives the kernel name and the HRESULT.
    DeviceStatus register_kernel(const KernelCode &code, KernelId *kernel);

    // Appends the dispatches of a batch to the commands of the next submission, in order. Pre:
    // every kernel and buffer id is valid, every register is listed at most once and inside its
    // table, the srvs are kStorage or kUpload buffers, the uavs are kStorage buffers, and constants
    // is a kUpload buffer. When the descriptor heap is full, the call submits and waits first, so
    // it fails when that submission fails.
    DeviceStatus record_batch(const std::vector<DispatchStep> &steps);

    // Appends a copy to the commands of the next submission. Pre: the ranges lie inside their
    // buffers, and the target is a kReadback buffer. Never fails for valid input.
    DeviceStatus record_copy(const CopyRange &range);

    // Submits the recorded commands, waits until the GPU has finished them, and starts an empty
    // recording. An empty recording is a valid submission. Fails when the submission or the wait
    // fails, with the HRESULT in the message, and when the GPU was removed while it worked. After a
    // failure the device must be destroyed.
    DeviceStatus submit_and_wait();

    // Releases one buffer. Pre: no recorded command still uses it. The id is invalid afterwards.
    void release_buffer(BufferId buffer);

  private:
    friend class GpuRuntime;
    friend struct D3D12DeviceTestAccess;

    // Takes ownership of device, an interface created by GpuRuntime::create_device (or by a test
    // through D3D12DeviceTestAccess). On success it stores the device in *out and counts the device
    // in live_objects. On failure it releases the device, counts nothing, and leaves *out
    // unchanged. Creates the queue, the command allocator, the command list, the root signature and
    // the fence. serialize and serialize_context are the root signature serializer of the loader
    // table. A null serialize fails the root-signature step with kNoDirect3d12.
    static DeviceStatus open(void *device, D3D12SerializeRootSignatureFn serialize,
                             void *serialize_context, LiveObjectCount live_objects,
                             std::unique_ptr<D3D12Device> *out);

    struct Impl;
    explicit D3D12Device(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
