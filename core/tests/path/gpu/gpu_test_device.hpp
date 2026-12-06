// Test harness of the GPU engine (spec 009, T015, research D12): a Direct3D 12 device on the WARP adapter, reached
// through GpuRuntime with the system loader, and the helpers that the kernel tests share. Offers WarpTestDevice (one
// entry point of an embedded kernel file, buffers of 32-bit words, a single dispatch, the live GPU object count), the
// word indexes of the constant buffer (layout.hlsli) and the candidate flag bit. Hides the loader table, the runtime
// and the device lifetime: the device is destroyed before the runtime. It names no Direct3D type. Test use only, one
// thread at a time.
//
// Binding order of a dispatch (the bindings of DispatchStep): the read-only buffers (SRV, t registers) in ascending
// register order, then the unordered access buffers (UAV, u registers) in ascending order, then the constant buffer.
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

// Text of the embedded kernel file named file_name, for example "gains.hlsl". The function is generated into the
// build tree by cmake/loomora_gpu_shaders.cmake, which writes no header for it. Returns nullptr for an unknown name.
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

// D3DCOMPILE_IEEE_STRICTNESS of d3dcompiler.h, the compile flag of every kernel of the engine (research D1).
const std::uint32_t kIeeeStrictness = 1u << 13;

// Number of groups that cover count items of group_size items each.
inline std::uint32_t groups_for(std::size_t count, std::uint32_t group_size) {
    return static_cast<std::uint32_t>((count + group_size - 1) / group_size);
}

// A Direct3D 12 device on the WARP adapter, created through GpuRuntime with the system loader. It owns the runtime,
// the device and the kernels it has compiled. Throws GpuError from the constructor when no WARP device can be made.
class WarpTestDevice {
public:
    WarpTestDevice();

    // Compiles one entry point of an embedded kernel file (target cs_5_1) and registers it on the device. A kernel is
    // compiled once per device. Throws GpuError with the compiler messages when the compilation fails.
    KernelId load_kernel(const char *file_name, const char *entry_point);

    // Creates a buffer of count 32-bit words, count at least 1.
    BufferId create_words(std::size_t count, BufferKind kind);

    // Writes words at the start of a buffer. A kUpload buffer is written at once, a kStorage buffer at the next submit.
    void write_words(BufferId buffer, const std::vector<std::uint32_t> &words);

    // Reads count words from word first of a buffer that is not kUpload. Valid after the last dispatch.
    std::vector<std::uint32_t> read_words(BufferId buffer, std::size_t first, std::size_t count);

    // Releases a buffer that no later dispatch uses.
    void release(BufferId buffer);

    // Records one dispatch with the bindings in slot order and submits it, then waits for the GPU.
    void dispatch(KernelId kernel, std::uint32_t groups, const std::vector<BufferId> &bindings);

    // Number of live GPU objects of the runtime.
    std::size_t live_gpu_objects() const;

    // Destroys the device, which releases its buffers and kernels, and returns the live object count. Zero means no
    // object leaked. No other member may be called afterwards.
    std::size_t finish();

private:
    GpuLoaderTable loader_;
    GpuRuntime runtime_;
    std::unique_ptr<D3D12Device> device_;
    std::map<std::string, KernelId> kernels_;
};

inline WarpTestDevice::WarpTestDevice() : loader_(system_loader_table()), runtime_(loader_, system_clock()) {
    // The report of the hardware adapter is not used: the tests run on WARP. The call is the precondition of
    // create_device, and it compiles the production kernels.
    runtime_.capability();
    device_ = runtime_.create_device(AdapterKind::kSoftware);
}

inline KernelId WarpTestDevice::load_kernel(const char *file_name, const char *entry_point) {
    const std::string key = std::string(file_name) + ":" + entry_point;
    const std::map<std::string, KernelId>::const_iterator found = kernels_.find(key);
    if (found != kernels_.end()) {
        return found->second;
    }
    const char *text = shader_text(file_name);
    if (text == nullptr) {
        throw GpuError("no embedded kernel file named " + std::string(file_name));
    }
    if (loader_.d3d_compile == nullptr) {
        throw GpuError(unusable_reason(UnusableCause::kNoShaderCompiler));
    }
    const ShaderSource source = {entry_point, text, std::strlen(text), entry_point, "cs_5_1", kIeeeStrictness};
    KernelCode code;
    code.name = entry_point;
    std::string messages;
    if (!loader_.d3d_compile(source, &code.bytecode, &messages)) {
        throw GpuError("kernel " + key + " does not compile: " + messages);
    }
    const KernelId id = device_->register_kernel(code);
    kernels_[key] = id;
    return id;
}

inline BufferId WarpTestDevice::create_words(std::size_t count, BufferKind kind) {
    return device_->create_buffer(count * sizeof(std::uint32_t), kind);
}

inline void WarpTestDevice::write_words(BufferId buffer, const std::vector<std::uint32_t> &words) {
    device_->upload(buffer, 0, words.data(), words.size() * sizeof(std::uint32_t));
}

inline std::vector<std::uint32_t> WarpTestDevice::read_words(BufferId buffer, std::size_t first, std::size_t count) {
    std::vector<std::uint32_t> words(count);
    device_->download(buffer, first * sizeof(std::uint32_t), words.data(), count * sizeof(std::uint32_t));
    return words;
}

inline void WarpTestDevice::release(BufferId buffer) { device_->release_buffer(buffer); }

inline void WarpTestDevice::dispatch(KernelId kernel, std::uint32_t groups, const std::vector<BufferId> &bindings) {
    const DispatchStep step = {kernel, groups, bindings, false};
    device_->record_batch(std::vector<DispatchStep>(1, step));
    device_->submit_and_wait();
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
