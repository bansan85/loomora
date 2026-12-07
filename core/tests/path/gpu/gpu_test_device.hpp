// Test harness of the GPU engine (spec 009, T015, research D12): a Direct3D 12 device on the WARP
// adapter, reached through GpuRuntime with the system loader, and the helpers that the kernel tests
// share. Offers WarpTestDevice (one entry point of an embedded kernel file, buffers of 32-bit
// words, a single dispatch, the live GPU object count), the word indexes of the constant buffer
// (layout.hlsli) and the candidate flag bit. Hides the loader table, the runtime and the device
// lifetime: the device is destroyed before the runtime. It names no Direct3D type. Test use only,
// one thread at a time.
//
// Bindings of a dispatch (BufferBinding): each buffer names its register. The slot is the t or u
// register number, and the element is the byte size of the structured element that the kernel
// declares for it (the register tables of core/src/path/gpu/shaders/).
#ifndef LOOMORA_TESTS_PATH_GPU_GPU_TEST_DEVICE_HPP
#define LOOMORA_TESTS_PATH_GPU_GPU_TEST_DEVICE_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "path/gpu/d3d12_device.hpp"
#include "path/gpu/gpu_capability.hpp"
#include "path/gpu/gpu_runtime.hpp"

namespace loomora {
namespace path {
namespace gpu {

// Text of the embedded kernel file named file_name, for example "gains.hlsl". The function is
// generated into the build tree by cmake/loomora_gpu_shaders.cmake, which writes no header for it.
// Returns nullptr for an unknown name.
const char *shader_text(const char *file_name);

namespace testing {

// Index of the 32-bit words of the constant buffer (layout.hlsli, kArg...).
enum ArgWord : std::size_t {
    kArgWidth = 0,
    kArgHeight = 1,
    kArgPixel = 2,
    kArgOriginX = 3,
    kArgOriginY = 4,
    kArgDiameter = 5,
    kArgLayerUnits = 6,
    kArgBatchLines = 7,
    kArgMaxLength = 8,
    kArgThreshold = 10,
    kArgMasked = 12,
    kArgNails = 13,
    kArgMaxLayers = 14,
    kArgWords = 32
};

// Bit 0 of the flags of a candidate (layout.hlsli, kFlagValid).
const std::uint32_t kFlagValidBit = 1u;

// Number of groups that cover count items of group_size items each.
inline std::uint32_t groups_for(std::size_t count, std::uint32_t group_size) {
    return static_cast<std::uint32_t>((count + group_size - 1) / group_size);
}

// A Direct3D 12 device on the WARP adapter, created through GpuRuntime with the system loader. It
// owns the runtime, the device and the kernels it has compiled. Throws GpuError from the
// constructor when no WARP device can be made.
class WarpTestDevice {
  public:
    WarpTestDevice();

    // Compiles one entry point of an embedded kernel file through GpuRuntime::compile_kernel and
    // registers it on the device. A kernel is compiled once per device. Throws GpuError with the
    // reason when the file is not embedded, the compilation fails, or the device refuses the
    // kernel.
    KernelId load_kernel(const char *file_name, const char *entry_point);

    // Creates a buffer of count 32-bit words, count at least 1. Throws GpuError with the reason
    // when the allocation fails.
    BufferId create_words(std::size_t count, BufferKind kind);

    // Writes words at the start of a buffer. A kUpload buffer is written at once, a kStorage buffer
    // at the next submit.
    void write_words(BufferId buffer, const std::vector<std::uint32_t> &words);

    // Reads count words from word first of a buffer that is not kUpload. Valid after the last
    // dispatch.
    std::vector<std::uint32_t> read_words(BufferId buffer, std::size_t first, std::size_t count);

    // Releases a buffer that no later dispatch uses.
    void release(BufferId buffer);

    // Records one dispatch, submits it and waits for the GPU. srvs bind the t registers of the
    // kernel, uavs its u registers, and constants is the kUpload buffer of b0. Throws GpuError with
    // the reason when the dispatch fails.
    void dispatch(KernelId kernel, std::uint32_t groups, const std::vector<BufferBinding> &srvs,
                  const std::vector<BufferBinding> &uavs, BufferId constants);

    // The same for a kernel that reads no constant buffer. A one-word upload buffer serves as b0,
    // and it is released after the wait.
    void dispatch(KernelId kernel, std::uint32_t groups, const std::vector<BufferBinding> &srvs,
                  const std::vector<BufferBinding> &uavs);

    // Number of live GPU objects of the runtime.
    std::size_t live_gpu_objects() const;

    // Destroys the device, which releases its buffers and kernels, and returns the live object
    // count. Zero means no object leaked. No other member may be called afterwards.
    std::size_t finish();

  private:
    GpuLoaderTable loader_;
    GpuRuntime runtime_;
    std::unique_ptr<D3D12Device> device_;
    std::map<std::string, KernelId> kernels_;
};

inline WarpTestDevice::WarpTestDevice()
    : loader_(system_loader_table()), runtime_(loader_, system_clock()) {
    // The report of the hardware adapter is not used: the tests run on WARP. The first use of the
    // runtime reads the capability, and create_device does so itself. The call below reads the
    // hardware capability, which compiles the production kernels.
    runtime_.capability();
    device_ = runtime_.create_device(AdapterKind::kSoftware);
}

inline KernelId WarpTestDevice::load_kernel(const char *file_name, const char *entry_point) {
    const std::string key = std::string(file_name) + ":" + entry_point;
    const std::map<std::string, KernelId>::const_iterator found = kernels_.find(key);
    if (found != kernels_.end()) {
        return found->second;
    }
    const KernelCode code = runtime_.compile_kernel(file_name, entry_point);
    KernelId id = 0;
    const DeviceStatus status = device_->register_kernel(code, &id);
    if (!status.ok) {
        throw GpuError(status.message);
    }
    kernels_[key] = id;
    return id;
}

inline BufferId WarpTestDevice::create_words(std::size_t count, BufferKind kind) {
    BufferId buffer = 0;
    const DeviceStatus status =
        device_->create_buffer(count * sizeof(std::uint32_t), kind, &buffer);
    if (!status.ok) {
        throw GpuError(status.message);
    }
    return buffer;
}

inline void WarpTestDevice::write_words(BufferId buffer, const std::vector<std::uint32_t> &words) {
    device_->upload(buffer, 0, words.data(), words.size() * sizeof(std::uint32_t));
}

inline std::vector<std::uint32_t> WarpTestDevice::read_words(BufferId buffer, std::size_t first,
                                                             std::size_t count) {
    std::vector<std::uint32_t> words(count);
    device_->download(buffer, first * sizeof(std::uint32_t), words.data(),
                      count * sizeof(std::uint32_t));
    return words;
}

inline void WarpTestDevice::release(BufferId buffer) { device_->release_buffer(buffer); }

inline void WarpTestDevice::dispatch(KernelId kernel, std::uint32_t groups,
                                     const std::vector<BufferBinding> &srvs,
                                     const std::vector<BufferBinding> &uavs, BufferId constants) {
    const DispatchStep step = {kernel, groups, srvs, uavs, constants, false};
    DeviceStatus status = device_->record_batch(std::vector<DispatchStep>(1, step));
    if (status.ok) {
        status = device_->submit_and_wait();
    }
    if (!status.ok) {
        throw GpuError(status.message);
    }
}

inline void WarpTestDevice::dispatch(KernelId kernel, std::uint32_t groups,
                                     const std::vector<BufferBinding> &srvs,
                                     const std::vector<BufferBinding> &uavs) {
    const BufferId constants = create_words(1, BufferKind::kUpload);
    try {
        dispatch(kernel, groups, srvs, uavs, constants);
    } catch (...) {
        release(constants);
        throw;
    }
    release(constants);
}

inline std::size_t WarpTestDevice::live_gpu_objects() const { return runtime_.live_gpu_objects(); }

inline std::size_t WarpTestDevice::finish() {
    kernels_.clear();
    device_.reset();
    return runtime_.live_gpu_objects();
}

} // namespace testing
} // namespace gpu
} // namespace path
} // namespace loomora

#endif
