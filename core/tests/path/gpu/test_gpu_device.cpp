// Tests of the Direct3D 12 device of the GPU engine (spec 009, T013, research D4, D6, D7): buffers of each kind, uploads,
// dispatches, UAV barriers, readbacks, a batch of 1,000 dispatches and the live-object counter (FR-017). They run on the
// WARP software adapter, so they need no graphics card. The kernels are small inline HLSL texts compiled here with
// D3DCompile at cs_5_1, not by GpuRuntime. The expected values are computed by hand from the kernel texts.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <catch2/catch.hpp>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "path/gpu/d3d12_device.hpp"
#include "path/gpu/gpu_capability.hpp"
#include "path/gpu/gpu_runtime.hpp"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace loomora {
namespace path {
namespace gpu {

// Test access to the private constructor of D3D12Device. The device of a test comes from a WARP interface that the test
// makes itself, so the test needs no GpuRuntime and no loader.
struct D3D12DeviceTestAccess {
    static std::unique_ptr<D3D12Device> create(void *device, LiveObjectCount live_objects) {
        return std::unique_ptr<D3D12Device>(new D3D12Device(device, live_objects));
    }
};

} // namespace gpu
} // namespace path
} // namespace loomora

namespace gpu = loomora::path::gpu;

namespace {

// Elements of one test buffer, and its size in bytes.
const std::size_t kCount = 200;
const std::size_t kBytes = kCount * 4;

// Size of a constant buffer. Its first four words are the arguments of the kernels.
const std::size_t kArgsBytes = 256;

// Thread groups of 64 threads that cover kCount elements.
const std::uint32_t kGroups = 4;

// Size that no device can allocate: 1 TiB.
const std::size_t kHugeBytes = static_cast<std::size_t>(1) << 40;

// Adds args.x to data[i] for every i below args.y. One UAV: u0.
const char kAddSource[] = R"HLSL(
cbuffer Params : register(b0)
{
    uint4 args;
};
RWStructuredBuffer<uint> data : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x < args.y)
    {
        data[id.x] = data[id.x] + args.x;
    }
}
)HLSL";

// target[i] = source[i] + args.x for every i below args.y. Two UAVs: source is u0, target is u1.
const char kChainSource[] = R"HLSL(
cbuffer Params : register(b0)
{
    uint4 args;
};
RWStructuredBuffer<uint> source : register(u0);
RWStructuredBuffer<uint> target : register(u1);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x < args.y)
    {
        target[id.x] = source[id.x] + args.x;
    }
}
)HLSL";

gpu::LiveObjectCount new_live_count() {
    return std::make_shared<std::atomic<std::size_t>>(0);
}

// Creates a Direct3D 12 device on the WARP adapter at feature level 11_0. The caller owns the returned interface.
ID3D12Device *create_warp_device() {
    IDXGIFactory4 *factory = nullptr;
    REQUIRE(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))));
    IDXGIAdapter *warp = nullptr;
    const HRESULT warp_hr = factory->EnumWarpAdapter(IID_PPV_ARGS(&warp));
    ID3D12Device *device = nullptr;
    const HRESULT device_hr = SUCCEEDED(warp_hr)
        ? D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))
        : warp_hr;
    if (warp != nullptr) {
        warp->Release();
    }
    factory->Release();
    REQUIRE(SUCCEEDED(device_hr));
    return device;
}

// Compiles a kernel with the entry point main at cs_5_1, as the runtime does.
gpu::KernelCode compile_kernel(const char *name, const char *source) {
    ID3DBlob *code = nullptr;
    ID3DBlob *messages = nullptr;
    const HRESULT hr = D3DCompile(source, std::strlen(source), name, nullptr, nullptr, "main", "cs_5_1",
                                  D3DCOMPILE_IEEE_STRICTNESS, 0, &code, &messages);
    std::string text;
    if (messages != nullptr) {
        text.assign(static_cast<const char *>(messages->GetBufferPointer()), messages->GetBufferSize());
        messages->Release();
    }
    INFO(text);
    REQUIRE(SUCCEEDED(hr));
    gpu::KernelCode kernel;
    kernel.name = name;
    const unsigned char *bytes = static_cast<const unsigned char *>(code->GetBufferPointer());
    kernel.bytecode.assign(bytes, bytes + code->GetBufferSize());
    code->Release();
    return kernel;
}

std::unique_ptr<gpu::D3D12Device> make_device(const gpu::LiveObjectCount &live) {
    return gpu::D3D12DeviceTestAccess::create(create_warp_device(), live);
}

// Words first, first + 1, ... of one test buffer.
std::vector<std::uint32_t> counting_words(std::uint32_t first) {
    std::vector<std::uint32_t> words(kCount);
    for (std::size_t i = 0; i < kCount; ++i) {
        words[i] = first + static_cast<std::uint32_t>(i);
    }
    return words;
}

// Arguments of the kernels: the addend, the element count, and two unused words.
std::vector<std::uint32_t> args_words(std::uint32_t addend) {
    return {addend, static_cast<std::uint32_t>(kCount), 0u, 0u};
}

// One dispatch. The kernel reads and writes the buffers of uavs, in order from u0. The root signature has
// kUavSlotCount UAV slots, so the unused slots repeat the first buffer, which the kernel never reads.
gpu::DispatchStep make_step(gpu::KernelId kernel, const std::vector<gpu::BufferId> &uavs, gpu::BufferId args,
                            bool barrier_after) {
    gpu::DispatchStep step;
    step.kernel = kernel;
    step.groups = kGroups;
    step.bindings.assign(gpu::kUavSlotCount, uavs.front());
    for (std::size_t i = 0; i < uavs.size(); ++i) {
        step.bindings[i] = uavs[i];
    }
    step.bindings.push_back(args);
    step.uav_barrier_after = barrier_after;
    return step;
}

// Copies a storage buffer into a new readback buffer, submits, and returns the words of the copy.
std::vector<std::uint32_t> read_storage(gpu::D3D12Device &device, gpu::BufferId storage) {
    const gpu::BufferId readback = device.create_buffer(kBytes, gpu::BufferKind::kReadback);
    device.record_copy(gpu::CopyRange{storage, 0, readback, 0, kBytes});
    device.submit_and_wait();
    std::vector<std::uint32_t> words(kCount);
    device.download(readback, 0, words.data(), kBytes);
    device.release_buffer(readback);
    return words;
}

} // namespace

TEST_CASE("upload reaches the readback from a storage and from an upload buffer", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const std::vector<std::uint32_t> input = counting_words(100);
    const gpu::BufferId storage = device->create_buffer(kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId upload = device->create_buffer(kBytes, gpu::BufferKind::kUpload);
    const gpu::BufferId from_storage = device->create_buffer(kBytes, gpu::BufferKind::kReadback);
    const gpu::BufferId from_upload = device->create_buffer(kBytes, gpu::BufferKind::kReadback);
    device->upload(storage, 0, input.data(), kBytes);
    device->upload(upload, 0, input.data(), kBytes);
    device->record_copy(gpu::CopyRange{storage, 0, from_storage, 0, kBytes});
    device->record_copy(gpu::CopyRange{upload, 0, from_upload, 0, kBytes});
    device->submit_and_wait();

    std::vector<std::uint32_t> words(kCount);
    device->download(from_storage, 0, words.data(), kBytes);
    REQUIRE(words == input);
    device->download(from_upload, 0, words.data(), kBytes);
    REQUIRE(words == input);

    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("dispatch adds the constant buffer addend to a storage buffer", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = device->register_kernel(compile_kernel("add", kAddSource));
    const gpu::BufferId data = device->create_buffer(kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args = device->create_buffer(kArgsBytes, gpu::BufferKind::kUpload);
    device->upload(data, 0, counting_words(0).data(), kBytes);
    const std::vector<std::uint32_t> words = args_words(5);
    device->upload(args, 0, words.data(), words.size() * 4);

    device->record_batch({make_step(add, {data}, args, false)});

    REQUIRE(read_storage(*device, data) == counting_words(5));
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("UAV barrier orders two dependent dispatches", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = device->register_kernel(compile_kernel("add", kAddSource));
    const gpu::KernelId chain = device->register_kernel(compile_kernel("chain", kChainSource));
    const gpu::BufferId a = device->create_buffer(kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId b = device->create_buffer(kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args_add = device->create_buffer(kArgsBytes, gpu::BufferKind::kUpload);
    const gpu::BufferId args_chain = device->create_buffer(kArgsBytes, gpu::BufferKind::kUpload);
    device->upload(a, 0, counting_words(0).data(), kBytes);
    const std::vector<std::uint32_t> add_words = args_words(5);
    const std::vector<std::uint32_t> chain_words = args_words(7);
    device->upload(args_add, 0, add_words.data(), add_words.size() * 4);
    device->upload(args_chain, 0, chain_words.data(), chain_words.size() * 4);

    // The second dispatch reads what the first one wrote, so the first one ends with a UAV barrier.
    device->record_batch({make_step(add, {a}, args_add, true), make_step(chain, {a, b}, args_chain, false)});

    REQUIRE(read_storage(*device, b) == counting_words(12));
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("batch of 1,000 dispatches runs every step in order", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = device->register_kernel(compile_kernel("add", kAddSource));
    const gpu::BufferId data = device->create_buffer(kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args = device->create_buffer(kArgsBytes, gpu::BufferKind::kUpload);
    device->upload(data, 0, counting_words(0).data(), kBytes);
    const std::vector<std::uint32_t> words = args_words(1);
    device->upload(args, 0, words.data(), words.size() * 4);

    std::vector<gpu::DispatchStep> steps;
    for (std::size_t i = 0; i < 1000; ++i) {
        steps.push_back(make_step(add, {data}, args, true));
    }
    device->record_batch(steps);

    REQUIRE(read_storage(*device, data) == counting_words(1000));
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("second submission reads the writes of the first", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = device->register_kernel(compile_kernel("add", kAddSource));
    const gpu::BufferId data = device->create_buffer(kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args_first = device->create_buffer(kArgsBytes, gpu::BufferKind::kUpload);
    const gpu::BufferId args_second = device->create_buffer(kArgsBytes, gpu::BufferKind::kUpload);
    device->upload(data, 0, counting_words(0).data(), kBytes);
    const std::vector<std::uint32_t> first_words = args_words(5);
    const std::vector<std::uint32_t> second_words = args_words(7);
    device->upload(args_first, 0, first_words.data(), first_words.size() * 4);
    device->upload(args_second, 0, second_words.data(), second_words.size() * 4);

    device->record_batch({make_step(add, {data}, args_first, false)});
    device->submit_and_wait();
    device->record_batch({make_step(add, {data}, args_second, false)});
    device->submit_and_wait();

    REQUIRE(read_storage(*device, data) == counting_words(12));
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("download reads a storage buffer after its submission", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const std::vector<std::uint32_t> input = counting_words(40);
    const gpu::BufferId data = device->create_buffer(kBytes, gpu::BufferKind::kStorage);
    device->upload(data, 0, input.data(), kBytes);
    device->submit_and_wait();

    std::vector<std::uint32_t> words(kCount);
    device->download(data, 0, words.data(), kBytes);
    REQUIRE(words == input);
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("empty submission is valid", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    REQUIRE_NOTHROW(device->submit_and_wait());
    REQUIRE_NOTHROW(device->submit_and_wait());
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("live-object counter counts devices, buffers and kernels", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    REQUIRE(live->load() == 1);
    const gpu::BufferId storage = device->create_buffer(kBytes, gpu::BufferKind::kStorage);
    device->create_buffer(kArgsBytes, gpu::BufferKind::kUpload);
    device->register_kernel(compile_kernel("add", kAddSource));
    REQUIRE(live->load() == 4);

    device->release_buffer(storage);
    REQUIRE(live->load() == 3);

    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("creation that throws leaves the live-object counter unchanged", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    REQUIRE_THROWS_AS(device->create_buffer(kHugeBytes, gpu::BufferKind::kStorage), gpu::GpuError);
    REQUIRE(live->load() == 1);

    gpu::KernelCode not_a_shader;
    not_a_shader.name = "not_a_shader";
    not_a_shader.bytecode.assign(16, 0x5a);
    REQUIRE_THROWS_AS(device->register_kernel(not_a_shader), gpu::GpuError);
    REQUIRE(live->load() == 1);

    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("destroying a device with recorded work releases every object", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = device->register_kernel(compile_kernel("add", kAddSource));
    const gpu::BufferId data = device->create_buffer(kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args = device->create_buffer(kArgsBytes, gpu::BufferKind::kUpload);
    device->upload(args, 0, args_words(1).data(), 16);
    device->record_batch({make_step(add, {data}, args, false)});
    device->submit_and_wait();
    device->record_batch({make_step(add, {data}, args, false)});

    device.reset();
    REQUIRE(live->load() == 0);
}
