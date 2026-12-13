// Tests of the Direct3D 12 device of the GPU engine (spec 009, T013, research D4, D6, D7): buffers
// of each kind, uploads, dispatches through shader resource views and unordered access views, UAV
// barriers, readbacks, a batch of 1,000 dispatches, status returns and the live-object counter
// (FR-017). They run on the WARP software adapter, so they need no graphics card. The kernels are
// small inline HLSL texts compiled here with D3DCompile at cs_5_1, not by GpuRuntime. The expected
// values are computed by hand from the kernel texts.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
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
#include <utility>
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

// Test access to the private open function of D3D12Device. The device of a test comes from a WARP
// interface that the test makes itself. The root signature serializer is the one of the system
// loader, so the test needs no GpuRuntime.
struct D3D12DeviceTestAccess {
    static DeviceStatus open(void *device, LiveObjectCount live_objects,
                             std::unique_ptr<D3D12Device> *out) {
        const GpuLoaderTable loader = system_loader_table();
        return D3D12Device::open(device, loader.d3d12_serialize_root_signature, loader.context,
                                 live_objects, out);
    }
};

} // namespace gpu
} // namespace path
} // namespace loomora

namespace gpu = loomora::path::gpu;

namespace {

// Elements of one test buffer of 4-byte elements, and its size in bytes.
const std::size_t kCount = 200;
const std::size_t kBytes = kCount * 4;

// Pairs of 8-byte elements and quadruples of 16-byte elements, one per element of the test buffers.
const std::size_t kPairBytes = kCount * 8;
const std::size_t kQuadBytes = kCount * 16;

// Size of a constant buffer. Its first four words are the arguments of the kernels.
const std::size_t kArgsBytes = 256;

// Thread groups of 64 threads that cover kCount elements.
const std::uint32_t kGroups = 4;

// Size that no device can allocate: 1 TiB.
const std::size_t kHugeBytes = static_cast<std::size_t>(1) << 40;

// Adds args.x to data[i] for every i below args.y. One UAV: u0, a uint element.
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

// target[i] = source[i] + args.x for every i below args.y. source is read through t0, a uint
// element, and target is u0.
const char kChainSource[] = R"HLSL(
cbuffer Params : register(b0)
{
    uint4 args;
};
StructuredBuffer<uint> source : register(t0);
RWStructuredBuffer<uint> target : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x < args.y)
    {
        target[id.x] = source[id.x] + args.x;
    }
}
)HLSL";

// sums[i] = pairs[i].x + pairs[i].y + args.x for every i below args.y. pairs is read through t0,
// 8-byte elements.
const char kPairSource[] = R"HLSL(
cbuffer Params : register(b0)
{
    uint4 args;
};
StructuredBuffer<uint2> pairs : register(t0);
RWStructuredBuffer<uint> sums : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x < args.y)
    {
        sums[id.x] = pairs[id.x].x + pairs[id.x].y + args.x;
    }
}
)HLSL";

// quads[i] = (i, i + 1, i + 2, i + 3) for every i below args.y. One UAV: u0, 16-byte elements.
const char kQuadSource[] = R"HLSL(
cbuffer Params : register(b0)
{
    uint4 args;
};
RWStructuredBuffer<uint4> quads : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x < args.y)
    {
        quads[id.x] = uint4(id.x, id.x + 1, id.x + 2, id.x + 3);
    }
}
)HLSL";

gpu::LiveObjectCount new_live_count() { return std::make_shared<std::atomic<std::size_t>>(0); }

// Creates a Direct3D 12 device on the WARP adapter at feature level 11_0. The caller owns the
// returned interface.
ID3D12Device *create_warp_device() {
    IDXGIFactory4 *factory = nullptr;
    REQUIRE(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))));
    IDXGIAdapter *warp = nullptr;
    const HRESULT warp_hr = factory->EnumWarpAdapter(IID_PPV_ARGS(&warp));
    ID3D12Device *device = nullptr;
    const HRESULT device_hr =
        SUCCEEDED(warp_hr) ? D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))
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
    const HRESULT hr = D3DCompile(source, std::strlen(source), name, nullptr, nullptr, "main",
                                  "cs_5_1", D3DCOMPILE_IEEE_STRICTNESS, 0, &code, &messages);
    std::string text;
    if (messages != nullptr) {
        text.assign(static_cast<const char *>(messages->GetBufferPointer()),
                    messages->GetBufferSize());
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

// Fails the test with the message of a call that did not succeed.
void require_ok(const gpu::DeviceStatus &status) {
    INFO(status.message);
    REQUIRE(status.ok);
}

std::unique_ptr<gpu::D3D12Device> make_device(const gpu::LiveObjectCount &live) {
    std::unique_ptr<gpu::D3D12Device> device;
    require_ok(gpu::D3D12DeviceTestAccess::open(create_warp_device(), live, &device));
    return device;
}

gpu::BufferId new_buffer(gpu::D3D12Device &device, std::size_t bytes, gpu::BufferKind kind) {
    gpu::BufferId buffer = 0;
    require_ok(device.create_buffer(bytes, kind, &buffer));
    return buffer;
}

gpu::KernelId new_kernel(gpu::D3D12Device &device, const char *name, const char *source) {
    gpu::KernelId kernel = 0;
    require_ok(device.register_kernel(compile_kernel(name, source), &kernel));
    return kernel;
}

// Words first, first + 1, ... of one test buffer of 4-byte elements.
std::vector<std::uint32_t> counting_words(std::uint32_t first) {
    std::vector<std::uint32_t> words(kCount);
    for (std::size_t i = 0; i < kCount; ++i) {
        words[i] = first + static_cast<std::uint32_t>(i);
    }
    return words;
}

// Pairs (i, 2 i) of the input of the pair kernel: two words per element.
std::vector<std::uint32_t> pair_words() {
    std::vector<std::uint32_t> words(2 * kCount);
    for (std::size_t i = 0; i < kCount; ++i) {
        words[2 * i] = static_cast<std::uint32_t>(i);
        words[2 * i + 1] = static_cast<std::uint32_t>(2 * i);
    }
    return words;
}

// Arguments of the kernels: the addend, the element count, and two unused words.
std::vector<std::uint32_t> args_words(std::uint32_t addend) {
    return {addend, static_cast<std::uint32_t>(kCount), 0u, 0u};
}

// A buffer bound to register slot of a kernel, with the byte size of its element.
gpu::BufferBinding bind(std::uint32_t slot, gpu::BufferId buffer, gpu::ElementBytes element) {
    gpu::BufferBinding binding;
    binding.slot = slot;
    binding.buffer = buffer;
    binding.element = element;
    return binding;
}

// One dispatch of kGroups thread groups.
gpu::DispatchStep make_step(gpu::KernelId kernel, std::vector<gpu::BufferBinding> srvs,
                            std::vector<gpu::BufferBinding> uavs, gpu::BufferId args,
                            bool barrier_after) {
    gpu::DispatchStep step;
    step.kernel = kernel;
    step.groups = kGroups;
    step.srvs = std::move(srvs);
    step.uavs = std::move(uavs);
    step.constants = args;
    step.uav_barrier_after = barrier_after;
    return step;
}

// Copies bytes of a storage buffer into a new readback buffer, submits, and returns the words of
// the copy.
std::vector<std::uint32_t> read_storage(gpu::D3D12Device &device, gpu::BufferId storage,
                                        std::size_t bytes) {
    const gpu::BufferId readback = new_buffer(device, bytes, gpu::BufferKind::kReadback);
    require_ok(device.record_copy(gpu::CopyRange{storage, 0, readback, 0, bytes}));
    require_ok(device.submit_and_wait());
    std::vector<std::uint32_t> words(bytes / 4);
    require_ok(device.download(readback, 0, words.data(), bytes));
    device.release_buffer(readback);
    return words;
}

} // namespace

TEST_CASE("upload reaches the readback from a storage and from an upload buffer",
          "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const std::vector<std::uint32_t> input = counting_words(100);
    const gpu::BufferId storage = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId upload = new_buffer(*device, kBytes, gpu::BufferKind::kUpload);
    const gpu::BufferId from_storage = new_buffer(*device, kBytes, gpu::BufferKind::kReadback);
    const gpu::BufferId from_upload = new_buffer(*device, kBytes, gpu::BufferKind::kReadback);
    require_ok(device->upload(storage, 0, input.data(), kBytes));
    require_ok(device->upload(upload, 0, input.data(), kBytes));
    require_ok(device->record_copy(gpu::CopyRange{storage, 0, from_storage, 0, kBytes}));
    require_ok(device->record_copy(gpu::CopyRange{upload, 0, from_upload, 0, kBytes}));
    require_ok(device->submit_and_wait());

    std::vector<std::uint32_t> words(kCount);
    require_ok(device->download(from_storage, 0, words.data(), kBytes));
    REQUIRE(words == input);
    require_ok(device->download(from_upload, 0, words.data(), kBytes));
    REQUIRE(words == input);

    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("dispatch adds the constant buffer addend to a storage buffer",
          "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = new_kernel(*device, "add", kAddSource);
    const gpu::BufferId data = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args = new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    const std::vector<std::uint32_t> words = args_words(5);
    require_ok(device->upload(data, 0, counting_words(0).data(), kBytes));
    require_ok(device->upload(args, 0, words.data(), words.size() * 4));

    require_ok(device->record_batch(
        {make_step(add, {}, {bind(0, data, gpu::ElementBytes::k4)}, args, false)}));

    REQUIRE(read_storage(*device, data, kBytes) == counting_words(5));
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("UAV barrier orders a dispatch that reads what the previous one wrote",
          "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = new_kernel(*device, "add", kAddSource);
    const gpu::KernelId chain = new_kernel(*device, "chain", kChainSource);
    const gpu::BufferId a = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId b = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args_add = new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    const gpu::BufferId args_chain = new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    require_ok(device->upload(a, 0, counting_words(0).data(), kBytes));
    const std::vector<std::uint32_t> add_words = args_words(5);
    const std::vector<std::uint32_t> chain_words = args_words(7);
    require_ok(device->upload(args_add, 0, add_words.data(), add_words.size() * 4));
    require_ok(device->upload(args_chain, 0, chain_words.data(), chain_words.size() * 4));

    // The second dispatch reads a through t0, so the first one ends with a UAV barrier. a changes
    // from the UAV state to the shader resource state between the two dispatches.
    require_ok(device->record_batch({
        make_step(add, {}, {bind(0, a, gpu::ElementBytes::k4)}, args_add, true),
        make_step(chain, {bind(0, a, gpu::ElementBytes::k4)}, {bind(0, b, gpu::ElementBytes::k4)},
                  args_chain, false),
    }));

    REQUIRE(read_storage(*device, b, kBytes) == counting_words(12));
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("shader resource view reads 8-byte elements of an upload buffer",
          "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId pair = new_kernel(*device, "pair", kPairSource);
    const gpu::BufferId pairs = new_buffer(*device, kPairBytes, gpu::BufferKind::kUpload);
    const gpu::BufferId sums = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args = new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    const std::vector<std::uint32_t> pair_input = pair_words();
    const std::vector<std::uint32_t> args_input = args_words(7);
    require_ok(device->upload(pairs, 0, pair_input.data(), kPairBytes));
    require_ok(device->upload(args, 0, args_input.data(), args_input.size() * 4));

    require_ok(
        device->record_batch({make_step(pair, {bind(0, pairs, gpu::ElementBytes::k8)},
                                        {bind(0, sums, gpu::ElementBytes::k4)}, args, false)}));

    // Element i holds i + 2 i + 7 = 3 i + 7.
    std::vector<std::uint32_t> expected(kCount);
    for (std::size_t i = 0; i < kCount; ++i) {
        expected[i] = static_cast<std::uint32_t>(3 * i + 7);
    }
    REQUIRE(read_storage(*device, sums, kBytes) == expected);
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("unordered access view writes 16-byte elements", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId quad = new_kernel(*device, "quad", kQuadSource);
    const gpu::BufferId quads = new_buffer(*device, kQuadBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args = new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    const std::vector<std::uint32_t> args_input = args_words(0);
    require_ok(device->upload(args, 0, args_input.data(), args_input.size() * 4));

    require_ok(device->record_batch(
        {make_step(quad, {}, {bind(0, quads, gpu::ElementBytes::k16)}, args, false)}));

    // Element i holds the four words i, i + 1, i + 2 and i + 3.
    std::vector<std::uint32_t> expected(4 * kCount);
    for (std::size_t i = 0; i < kCount; ++i) {
        for (std::size_t j = 0; j < 4; ++j) {
            expected[4 * i + j] = static_cast<std::uint32_t>(i + j);
        }
    }
    REQUIRE(read_storage(*device, quads, kQuadBytes) == expected);
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("batch of 1,000 dispatches runs every step in order", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = new_kernel(*device, "add", kAddSource);
    const gpu::BufferId data = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args = new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    require_ok(device->upload(data, 0, counting_words(0).data(), kBytes));
    const std::vector<std::uint32_t> words = args_words(1);
    require_ok(device->upload(args, 0, words.data(), words.size() * 4));

    std::vector<gpu::DispatchStep> steps;
    for (std::size_t i = 0; i < 1000; ++i) {
        steps.push_back(make_step(add, {}, {bind(0, data, gpu::ElementBytes::k4)}, args, true));
    }
    require_ok(device->record_batch(steps));

    REQUIRE(read_storage(*device, data, kBytes) == counting_words(1000));
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("second submission reads the writes of the first", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = new_kernel(*device, "add", kAddSource);
    const gpu::BufferId data = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args_first = new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    const gpu::BufferId args_second = new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    require_ok(device->upload(data, 0, counting_words(0).data(), kBytes));
    const std::vector<std::uint32_t> first_words = args_words(5);
    const std::vector<std::uint32_t> second_words = args_words(7);
    require_ok(device->upload(args_first, 0, first_words.data(), first_words.size() * 4));
    require_ok(device->upload(args_second, 0, second_words.data(), second_words.size() * 4));

    require_ok(device->record_batch(
        {make_step(add, {}, {bind(0, data, gpu::ElementBytes::k4)}, args_first, false)}));
    require_ok(device->submit_and_wait());
    require_ok(device->record_batch(
        {make_step(add, {}, {bind(0, data, gpu::ElementBytes::k4)}, args_second, false)}));
    require_ok(device->submit_and_wait());

    REQUIRE(read_storage(*device, data, kBytes) == counting_words(12));
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("download reads a storage buffer after its submission", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const std::vector<std::uint32_t> input = counting_words(40);
    const gpu::BufferId data = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    require_ok(device->upload(data, 0, input.data(), kBytes));
    require_ok(device->submit_and_wait());

    std::vector<std::uint32_t> words(kCount);
    require_ok(device->download(data, 0, words.data(), kBytes));
    REQUIRE(words == input);
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("empty submission is valid", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    require_ok(device->submit_and_wait());
    require_ok(device->submit_and_wait());
    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("live-object counter counts devices, buffers and kernels", "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    REQUIRE(live->load() == 1);
    const gpu::BufferId storage = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    new_kernel(*device, "add", kAddSource);
    REQUIRE(live->load() == 4);

    device->release_buffer(storage);
    REQUIRE(live->load() == 3);

    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("creation that fails leaves the live-object counter unchanged",
          "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    gpu::BufferId too_big = 0;
    const gpu::DeviceStatus buffer_status =
        device->create_buffer(kHugeBytes, gpu::BufferKind::kStorage, &too_big);
    REQUIRE_FALSE(buffer_status.ok);
    REQUIRE_FALSE(buffer_status.message.empty());
    REQUIRE(live->load() == 1);

    gpu::KernelCode not_a_shader;
    not_a_shader.name = "not_a_shader";
    not_a_shader.bytecode.assign(16, 0x5a);
    gpu::KernelId kernel = 0;
    const gpu::DeviceStatus kernel_status = device->register_kernel(not_a_shader, &kernel);
    REQUIRE_FALSE(kernel_status.ok);
    REQUIRE_FALSE(kernel_status.message.empty());
    REQUIRE(live->load() == 1);

    device.reset();
    REQUIRE(live->load() == 0);
}

TEST_CASE("destroying a device with recorded work releases every object",
          "[path][gpu][gpu-device]") {
    const gpu::LiveObjectCount live = new_live_count();
    std::unique_ptr<gpu::D3D12Device> device = make_device(live);
    const gpu::KernelId add = new_kernel(*device, "add", kAddSource);
    const gpu::BufferId data = new_buffer(*device, kBytes, gpu::BufferKind::kStorage);
    const gpu::BufferId args = new_buffer(*device, kArgsBytes, gpu::BufferKind::kUpload);
    const std::vector<std::uint32_t> words = args_words(1);
    require_ok(device->upload(args, 0, words.data(), words.size() * 4));
    require_ok(device->record_batch(
        {make_step(add, {}, {bind(0, data, gpu::ElementBytes::k4)}, args, false)}));
    require_ok(device->submit_and_wait());
    require_ok(device->record_batch(
        {make_step(add, {}, {bind(0, data, gpu::ElementBytes::k4)}, args, false)}));

    device.reset();
    REQUIRE(live->load() == 0);
}
