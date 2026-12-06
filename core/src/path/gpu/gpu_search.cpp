// GPU search (spec 009, research D4, D6): GpuSearch, the GPU engine of LineSearch on D3D12Device.
// The canvas, the admissibility bits, the nails, the transmittance table and the start state are
// uploaded once. The lines are then drawn in batches: each line is five dispatches (begin,
// geometry, gains, select, apply), and each batch ends with one wait and one readback of the state
// record and of the new steps. The batch size comes from the batch policy and the clock of the
// runtime. Offers: GpuSearch (the LineSearch methods and batches()). Hides: the buffers and their
// slots, the kernel bindings, the argument words, the range checks of the GPU, the error threshold
// conversion, the batch loop and the readback layout. The file compiles to nothing unless
// LOOMORA_HAS_GPU_ENGINE is 1.
#include "path/gpu/gpu_search.hpp"

#include "internal/config.hpp"

#if LOOMORA_HAS_GPU_ENGINE

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "path/admissibility.hpp"
#include "path/canvas.hpp"
#include "path/gpu/batch_policy.hpp"
#include "path/gpu/d3d12_device.hpp"
#include "path/gpu/gpu_capability.hpp"
#include "path/gpu/gpu_runtime.hpp"
#include "path/gpu/gpu_state.hpp"
#include "path/greedy_internal.hpp"

namespace loomora {
namespace path {
namespace gpu {

namespace {

// Limits of the GPU buffers (data-model.md, research D10). A search holds at most kMaxLines lines,
// so the steps buffer has kMaxLines + 1 records. Each micrometre value and the canvas extent stay
// below kCoordinateLimit (layout.hlsli).
const std::size_t kMaxLines = 100000;
const std::int64_t kCoordinateLimit = std::int64_t(1) << 28;
const std::int64_t kTargetLimit = (std::int64_t(1) << 24) - 1;
const std::uint64_t kMaskedLimit = std::uint64_t(1) << 31;

// Layer unit of the layer model (Q8): one layer is 256 units, as kLayer of greedy.cpp.
const std::int64_t kLayerUnits = 256;

// Bytes of one 32-bit word, of the constant buffer, of the state record and of a readback.
const std::size_t kWordBytes = 4;
const std::size_t kArgWords = 32;
const std::size_t kArgBytes = kArgWords * kWordBytes;
const std::size_t kStateBytes = kStateWords * kWordBytes;
const std::size_t kStagingBytes = kStateBytes + kMaxBatchLines * kWordBytes;

// Constant word that the host sets for each batch: the absolute line limit of the batch
// (layout.hlsli, kArgBatchLines).
const std::size_t kArgBatchLines = 7;

// Buffers of one search. A kernel reaches them through the registers of its table below. The
// argument buffer is not in the tables: it is bound to b0 of every kernel.
enum Slot {
    kSlotResidual,
    kSlotTargetMask,
    kSlotTransmit,
    kSlotNails,
    kSlotAdmissible,
    kSlotCandGeo,
    kSlotCandInfo,
    kSlotCandGain,
    kSlotSteps,
    kSlotState,
    kSlotArgs,
    kSlotStaging,
    kSlotCount
};

// The five kernels of one iteration, in dispatch order.
enum IterationKernel { kIterBegin, kIterGeometry, kIterGains, kIterSelect, kIterApply, kIterCount };

// Read-only t register (kSrv) or writable u register (kUav) of a kernel: its number, the buffer
// bound to it and the element size that the kernel declares (core/src/path/gpu/shaders/).
enum class RegisterKind { kSrv, kUav };

struct RegisterUse {
    RegisterKind kind;
    std::uint32_t number;
    Slot buffer;
    ElementBytes element;
};

const RegisterUse kBeginRegisters[] = {
    {RegisterKind::kUav, 5, kSlotState, ElementBytes::k4},
};
const RegisterUse kGeometryRegisters[] = {
    {RegisterKind::kSrv, 2, kSlotNails, ElementBytes::k16},
    {RegisterKind::kSrv, 3, kSlotAdmissible, ElementBytes::k4},
    {RegisterKind::kUav, 1, kSlotCandGeo, ElementBytes::k16},
    {RegisterKind::kUav, 2, kSlotCandInfo, ElementBytes::k16},
    {RegisterKind::kUav, 5, kSlotState, ElementBytes::k4},
};
const RegisterUse kGainsRegisters[] = {
    {RegisterKind::kSrv, 0, kSlotTargetMask, ElementBytes::k4},
    {RegisterKind::kSrv, 4, kSlotCandGeo, ElementBytes::k16},
    {RegisterKind::kSrv, 5, kSlotCandInfo, ElementBytes::k16},
    {RegisterKind::kUav, 0, kSlotResidual, ElementBytes::k4},
    {RegisterKind::kUav, 3, kSlotCandGain, ElementBytes::k16},
    {RegisterKind::kUav, 5, kSlotState, ElementBytes::k4},
};
const RegisterUse kSelectRegisters[] = {
    {RegisterKind::kSrv, 5, kSlotCandInfo, ElementBytes::k16},
    {RegisterKind::kSrv, 6, kSlotCandGain, ElementBytes::k16},
    {RegisterKind::kUav, 4, kSlotSteps, ElementBytes::k4},
    {RegisterKind::kUav, 5, kSlotState, ElementBytes::k4},
};
const RegisterUse kApplyRegisters[] = {
    {RegisterKind::kSrv, 0, kSlotTargetMask, ElementBytes::k4},
    {RegisterKind::kSrv, 1, kSlotTransmit, ElementBytes::k8},
    {RegisterKind::kSrv, 4, kSlotCandGeo, ElementBytes::k16},
    {RegisterKind::kUav, 0, kSlotResidual, ElementBytes::k4},
    {RegisterKind::kUav, 5, kSlotState, ElementBytes::k4},
};

// A kernel of the iteration: its name in the compiled kernels (the shader file name without
// extension), its registers.
struct KernelUse {
    const char *name;
    const RegisterUse *registers;
    std::size_t count;
};

const std::size_t kIterationSize = kIterCount;

const KernelUse kIteration[kIterCount] = {
    {"begin", kBeginRegisters, sizeof kBeginRegisters / sizeof kBeginRegisters[0]},
    {"geometry", kGeometryRegisters, sizeof kGeometryRegisters / sizeof kGeometryRegisters[0]},
    {"gains", kGainsRegisters, sizeof kGainsRegisters / sizeof kGainsRegisters[0]},
    {"select", kSelectRegisters, sizeof kSelectRegisters / sizeof kSelectRegisters[0]},
    {"apply", kApplyRegisters, sizeof kApplyRegisters / sizeof kApplyRegisters[0]},
};

// Thread groups of a kernel for nail_count nails: begin and select and apply use one group,
// geometry runs 64 lanes per candidate block, and gains uses one group per candidate (research D6,
// D7).
std::uint32_t groups_of(IterationKernel kernel, std::size_t nail_count) {
    const std::size_t candidates = 2 * nail_count;
    if (kernel == kIterGeometry)
        return static_cast<std::uint32_t>((candidates + 63) / 64);
    if (kernel == kIterGains)
        return static_cast<std::uint32_t>(candidates);
    return 1;
}

// Fails with GpuError when a value lies outside the range that the kernels handle (research D10).
// The message names the value, so a bad input is visible in the report.
void require(bool ok, const char *what) {
    if (!ok)
        throw GpuError(std::string("GPU search input out of range: ") + what);
}

// Throws GpuError with the message of a failed device call. call names the call for the message.
void check_device(const DeviceStatus &status, const char *call) {
    if (!status.ok)
        throw GpuError(std::string("GPU ") + call + " failed: " + status.message);
}

// Creates a buffer of kind and returns its id. Throws GpuError when the device refuses it.
BufferId make_buffer(D3D12Device &device, std::size_t size_bytes, BufferKind kind) {
    BufferId buffer = 0;
    check_device(device.create_buffer(size_bytes, kind, &buffer), "create_buffer");
    return buffer;
}

bool within_coordinate(std::int64_t value) {
    return value > -kCoordinateLimit && value < kCoordinateLimit;
}

// Low and high 32-bit words of a 64-bit value, low first (the layout of the kernels).
std::uint32_t low_word(std::uint64_t value) {
    return static_cast<std::uint32_t>(value & 0xffffffffu);
}
std::uint32_t high_word(std::uint64_t value) { return static_cast<std::uint32_t>(value >> 32); }

// Error threshold in Q32 percent: the rule of percent_to_q32 of greedy.cpp, which the CPU engine
// uses. A value that is not above zero reads as zero, and a huge one saturates.
std::uint64_t threshold_q32(double percent) {
    if (!(percent > 0.0))
        return 0;
    if (percent >= 1e9)
        return static_cast<std::uint64_t>(1000000000) << 32;
    return static_cast<std::uint64_t>(percent * 4294967296.0 + 0.5);
}

// Host arrays of one search, computed from the input before any GPU object exists. The vectors are
// uploaded once.
struct HostData {
    std::vector<std::int32_t> residual;     // one per pixel, row by row
    std::vector<std::uint32_t> target_mask; // bit 31 the mask, bits 0 to 23 the target layers
    std::vector<std::uint64_t>
        transmit; // T[k] in Q32 for k layers, k from 0 to the largest layer count
    std::vector<std::int32_t> nail_records; // centre x, centre y, radius, padding, per nail
    std::vector<std::uint32_t>
        admissible;                   // the admissibility bits of AdmissibilityTable::export_bits
    std::uint32_t args[kArgWords];    // constant words, the batch line limit is set per batch
    std::uint32_t state[kStateWords]; // the start state
    std::uint64_t masked;
    std::uint64_t error_sum; // the start error in Q32 units
};

// Computes the host arrays of input and checks every value against the range of the GPU (research
// D10). Throws GpuError when a value does not fit. The input is only read.
HostData prepare(const GreedyInput &input) {
    const GreedyCanvas &canvas = input.canvas;
    assert(input.admissibility != nullptr);
    assert(canvas.width >= 1 && canvas.height >= 1);
    assert(input.start_nail < input.nails.size());
    const std::size_t pixels = static_cast<std::size_t>(canvas.width * canvas.height);
    assert(canvas.residual.size() == pixels && canvas.mask.size() == pixels);
    require(input.nails.size() >= 1 && input.nails.size() <= kMaxLines, "nail count");
    require(canvas.pixel_um > 0 && canvas.pixel_um < kCoordinateLimit, "pixel size");
    require(canvas.width * canvas.pixel_um < kCoordinateLimit, "canvas width");
    require(canvas.height * canvas.pixel_um < kCoordinateLimit, "canvas height");
    require(within_coordinate(canvas.origin_x) && within_coordinate(canvas.origin_y),
            "canvas origin");
    require(input.string_diameter >= 0 && within_coordinate(input.string_diameter),
            "string diameter");

    HostData host;
    host.transmit = ::loomora::path::detail::build_transmittance_table(input.transparency);
    const std::int64_t max_layers = static_cast<std::int64_t>(host.transmit.size()) - 1;
    const ::loomora::path::detail::ErrorSum start =
        ::loomora::path::detail::initial_error_sum(canvas, input.transparency);
    host.masked = start.count;
    host.error_sum = start.sum;
    require(host.masked <= kMaskedLimit, "masked pixel count");

    host.residual.resize(pixels);
    host.target_mask.resize(pixels);
    for (std::size_t p = 0; p < pixels; ++p) {
        const std::int64_t target = canvas.residual[p];
        require(target >= -static_cast<std::int64_t>(INT32_MAX) &&
                    target <= static_cast<std::int64_t>(INT32_MAX),
                "residual");
        host.residual[p] = static_cast<std::int32_t>(target);
        if (canvas.mask[p] == 0) {
            host.target_mask[p] = 0;
            continue;
        }
        require(target >= 0 && target <= kTargetLimit, "target layers");
        host.target_mask[p] = 0x80000000u | static_cast<std::uint32_t>(target);
    }

    host.nail_records.reserve(4 * input.nails.size());
    for (std::size_t n = 0; n < input.nails.size(); ++n) {
        const NailGeometry &nail = input.nails[n];
        require(within_coordinate(nail.centre.x) && within_coordinate(nail.centre.y),
                "nail centre");
        require(nail.radius >= 0 && within_coordinate(nail.radius), "nail radius");
        host.nail_records.push_back(static_cast<std::int32_t>(nail.centre.x));
        host.nail_records.push_back(static_cast<std::int32_t>(nail.centre.y));
        host.nail_records.push_back(static_cast<std::int32_t>(nail.radius));
        host.nail_records.push_back(0);
    }
    host.admissible = input.admissibility->export_bits();

    // Constant words (layout.hlsli). The string budget and the threshold are 64-bit values, low
    // word first.
    const std::uint64_t budget =
        input.max_length > 0 ? static_cast<std::uint64_t>(input.max_length) : 0;
    const std::uint64_t threshold = threshold_q32(input.error_threshold_percent);
    for (std::size_t w = 0; w < kArgWords; ++w)
        host.args[w] = 0;
    host.args[0] = static_cast<std::uint32_t>(canvas.width);
    host.args[1] = static_cast<std::uint32_t>(canvas.height);
    host.args[2] = static_cast<std::uint32_t>(canvas.pixel_um);
    host.args[3] = static_cast<std::uint32_t>(canvas.origin_x);
    host.args[4] = static_cast<std::uint32_t>(canvas.origin_y);
    host.args[5] = static_cast<std::uint32_t>(input.string_diameter);
    host.args[6] = static_cast<std::uint32_t>(kLayerUnits);
    host.args[8] = low_word(budget);
    host.args[9] = high_word(budget);
    host.args[10] = low_word(threshold);
    host.args[11] = high_word(threshold);
    host.args[12] = static_cast<std::uint32_t>(host.masked);
    host.args[13] = static_cast<std::uint32_t>(input.nails.size());
    host.args[14] = static_cast<std::uint32_t>(max_layers);

    // Start state (gpu_state.hpp): run, no stop, no line, the start nail with clockwise rotation,
    // no arc, the start error.
    for (std::size_t w = 0; w < kStateWords; ++w)
        host.state[w] = 0;
    host.state[kWordCurrentNail] = static_cast<std::uint32_t>(input.start_nail);
    host.state[kWordErrorLow] = low_word(host.error_sum);
    host.state[kWordErrorHigh] = high_word(host.error_sum);
    return host;
}

// Copies a host vector into a buffer at offset 0. The buffer must be at least as large as the
// vector.
template <typename T>
void upload_all(D3D12Device &device, BufferId buffer, const std::vector<T> &values) {
    if (!values.empty())
        check_device(device.upload(buffer, 0, values.data(), values.size() * sizeof(T)), "upload");
}

// Steps word 0: the start nail with clockwise rotation.
std::uint32_t start_record(std::size_t nail) { return static_cast<std::uint32_t>(nail << 1); }

} // namespace

// The state of one search. The device and its buffers belong to it, and they are released with it.
struct GpuSearch::Impl {
    Impl(GreedyInput input, AdapterKind adapter, GpuRuntime &runtime);

    StopReason run(std::size_t max_lines, GreedyCallback callback, void *user);
    double error_percent() const;

    GpuRuntime &runtime;
    std::unique_ptr<D3D12Device> device;
    BufferId buffers[kSlotCount];
    KernelId kernels[kIterCount];
    std::vector<DispatchStep> iteration; // the five dispatches of one line, with their bindings
    std::uint32_t args[kArgWords];
    std::size_t nail_count;
    std::vector<GreedyStep> steps;
    std::size_t lines;
    std::uint64_t length;    // string length in micrometres
    std::uint64_t error_sum; // Q32 units, the sum of the gaps over the mask
    std::uint64_t masked;    // number of masked pixels
    StopReason stop;         // kStopNone while the run can go on, then the final reason
    std::size_t batches;
    std::size_t previous_lines; // lines of the last batch, for the batch policy
    double previous_ms;         // time of the last batch
    bool broken;                // a batch failed, the GPU state is not known

  private:
    // The outcome of one batch: the lines drawn, and the stop reason when the GPU run is done.
    struct Batch {
        std::size_t drawn;
        bool done;
        StopReason reason;
    };

    void create_buffers(const HostData &host);
    void register_kernels(const std::vector<KernelCode> &code);
    void build_iteration();
    void upload_start(const HostData &host);
    std::uint64_t read_clock() const;
    Batch submit(std::size_t size);
};

GpuSearch::Impl::Impl(GreedyInput input, AdapterKind adapter, GpuRuntime &rt)
    : runtime(rt), device(), iteration(), nail_count(input.nails.size()), steps(), lines(0),
      length(0), error_sum(0), masked(0), stop(kStopNone), batches(0), previous_lines(0),
      previous_ms(0.0), broken(false) {
    const HostData host = prepare(input);
    const CapabilityReport report = runtime.capability();
    if (adapter == AdapterKind::kHardware && !report.usable)
        throw GpuError(report.reason);
    const std::vector<KernelCode> code = runtime.kernels();
    if (code.empty())
        throw GpuError(report.reason.empty() ? std::string("GPU kernels are not compiled")
                                             : report.reason);

    device = runtime.create_device(adapter);
    register_kernels(code);
    create_buffers(host);
    build_iteration();
    upload_start(host);
    check_device(device->submit_and_wait(), "submit_and_wait");

    masked = host.masked;
    error_sum = host.error_sum;
    GreedyStep start = GreedyStep();
    start.kind = kStepStart;
    start.nail = input.start_nail;
    start.winding = kClockwise;
    steps.push_back(start);
    for (std::size_t w = 0; w < kArgWords; ++w)
        args[w] = host.args[w];
}

// Creates one pipeline state per kernel of the iteration. A kernel of the build that is missing is
// a failure of the search, the same as a failed pipeline (GpuError, with the name).
void GpuSearch::Impl::register_kernels(const std::vector<KernelCode> &code) {
    for (std::size_t k = 0; k < kIterationSize; ++k) {
        const KernelCode *found = nullptr;
        for (std::size_t c = 0; c < code.size() && found == nullptr; ++c) {
            if (code[c].name == kIteration[k].name)
                found = &code[c];
        }
        if (found == nullptr)
            throw GpuError(std::string("GPU kernel missing from the build: ") + kIteration[k].name);
        check_device(device->register_kernel(*found, &kernels[k]), "register_kernel");
    }
}

// Creates the buffers of data-model.md. The storage buffers are written by the upload of
// upload_start, the argument buffer is written by each batch, and the staging buffer receives the
// readback.
void GpuSearch::Impl::create_buffers(const HostData &host) {
    D3D12Device &dev = *device;
    const std::size_t nails = nail_count;
    const std::size_t candidates = 2 * nails;
    buffers[kSlotResidual] =
        make_buffer(dev, host.residual.size() * kWordBytes, BufferKind::kStorage);
    buffers[kSlotTargetMask] =
        make_buffer(dev, host.target_mask.size() * kWordBytes, BufferKind::kStorage);
    buffers[kSlotTransmit] =
        make_buffer(dev, host.transmit.size() * sizeof(std::uint64_t), BufferKind::kStorage);
    buffers[kSlotNails] = make_buffer(dev, nails * 4 * kWordBytes, BufferKind::kStorage);
    buffers[kSlotAdmissible] =
        make_buffer(dev, host.admissible.size() * kWordBytes, BufferKind::kStorage);
    buffers[kSlotCandGeo] = make_buffer(dev, candidates * 4 * kWordBytes, BufferKind::kStorage);
    buffers[kSlotCandInfo] = make_buffer(dev, candidates * 4 * kWordBytes, BufferKind::kStorage);
    buffers[kSlotCandGain] = make_buffer(dev, candidates * 4 * kWordBytes, BufferKind::kStorage);
    buffers[kSlotSteps] = make_buffer(dev, (kMaxLines + 1) * kWordBytes, BufferKind::kStorage);
    buffers[kSlotState] = make_buffer(dev, kStateBytes, BufferKind::kStorage);
    buffers[kSlotArgs] = make_buffer(dev, kArgBytes, BufferKind::kUpload);
    buffers[kSlotStaging] = make_buffer(dev, kStagingBytes, BufferKind::kReadback);
}

// The dispatches of one line: each kernel with its groups, its srvs, its uavs and the argument
// buffer, followed by a UAV barrier. Every dispatch writes a buffer that a later one of the
// iteration, or of the next one, reads (research D6).
void GpuSearch::Impl::build_iteration() {
    iteration.clear();
    for (std::size_t k = 0; k < kIterationSize; ++k) {
        DispatchStep step = DispatchStep();
        step.kernel = kernels[k];
        step.groups = groups_of(static_cast<IterationKernel>(k), nail_count);
        for (std::size_t r = 0; r < kIteration[k].count; ++r) {
            const RegisterUse &use = kIteration[k].registers[r];
            const BufferBinding binding = {use.number, buffers[use.buffer], use.element};
            if (use.kind == RegisterKind::kSrv)
                step.srvs.push_back(binding);
            else
                step.uavs.push_back(binding);
        }
        step.constants = buffers[kSlotArgs];
        step.uav_barrier_after = true;
        iteration.push_back(step);
    }
}

// Writes the constant tables, the nails, the admissibility bits, the start state and the start
// record. The storage buffers receive their bytes at the next submit_and_wait, which the
// constructor runs.
void GpuSearch::Impl::upload_start(const HostData &host) {
    D3D12Device &dev = *device;
    upload_all(dev, buffers[kSlotResidual], host.residual);
    upload_all(dev, buffers[kSlotTargetMask], host.target_mask);
    upload_all(dev, buffers[kSlotTransmit], host.transmit);
    upload_all(dev, buffers[kSlotNails], host.nail_records);
    upload_all(dev, buffers[kSlotAdmissible], host.admissible);
    check_device(dev.upload(buffers[kSlotState], 0, host.state, kStateBytes), "upload");
    const std::uint32_t start =
        start_record(static_cast<std::size_t>(host.state[kWordCurrentNail]));
    check_device(dev.upload(buffers[kSlotSteps], 0, &start, kWordBytes), "upload");
}

std::uint64_t GpuSearch::Impl::read_clock() const {
    const ClockSeam &clock = runtime.clock();
    return clock.now_ms(clock.context);
}

// Runs one batch of size lines: the five dispatches per line, the copy of the state and of the new
// steps to the staging buffer, one submission and one readback. The clock is read before and after
// the submission.
GpuSearch::Impl::Batch GpuSearch::Impl::submit(std::size_t size) {
    const std::size_t first = lines;
    args[kArgBatchLines] = static_cast<std::uint32_t>(first + size);
    check_device(device->upload(buffers[kSlotArgs], 0, args, kArgBytes), "upload");

    for (std::size_t line = 0; line < size; ++line)
        check_device(device->record_batch(iteration), "record_batch");

    CopyRange state_copy = CopyRange();
    state_copy.source = buffers[kSlotState];
    state_copy.source_offset = 0;
    state_copy.target = buffers[kSlotStaging];
    state_copy.target_offset = 0;
    state_copy.bytes = kStateBytes;
    check_device(device->record_copy(state_copy), "record_copy");
    CopyRange steps_copy = CopyRange();
    steps_copy.source = buffers[kSlotSteps];
    steps_copy.source_offset = (first + 1) * kWordBytes;
    steps_copy.target = buffers[kSlotStaging];
    steps_copy.target_offset = kStateBytes;
    steps_copy.bytes = size * kWordBytes;
    check_device(device->record_copy(steps_copy), "record_copy");

    const std::uint64_t started = read_clock();
    check_device(device->submit_and_wait(), "submit_and_wait");
    const std::uint64_t ended = read_clock();
    ++batches;

    const std::size_t bytes = kStateBytes + size * kWordBytes;
    std::vector<std::uint32_t> readback(bytes / kWordBytes);
    check_device(device->download(buffers[kSlotStaging], 0, readback.data(), bytes), "download");
    const std::uint32_t *state = readback.data();
    const std::uint32_t *drawn = readback.data() + kStateWords;

    const std::size_t lines_now = state[kWordLinesDrawn];
    require(lines_now >= first && lines_now <= first + size, "lines drawn by a batch");
    for (std::size_t line = first + 1; line <= lines_now; ++line) {
        const std::uint32_t record = drawn[line - first - 1];
        GreedyStep step = GreedyStep();
        step.kind = kStepSegment;
        step.nail = static_cast<std::size_t>(record >> 1);
        step.winding = (record & 1u) != 0 ? kCounterClockwise : kClockwise;
        steps.push_back(step);
    }
    lines = lines_now;
    length = (static_cast<std::uint64_t>(state[kWordLengthHigh]) << 32) | state[kWordLengthLow];
    error_sum = (static_cast<std::uint64_t>(state[kWordErrorHigh]) << 32) | state[kWordErrorLow];
    previous_lines = lines_now - first;
    previous_ms = static_cast<double>(ended - started);

    Batch outcome = Batch();
    outcome.drawn = lines_now - first;
    outcome.done = state[kWordPhase] == static_cast<std::uint32_t>(kPhaseDone);
    if (outcome.done) {
        const std::uint32_t reason = state[kWordStopReason];
        require(reason >= static_cast<std::uint32_t>(kStopLineLimit) &&
                    reason <= static_cast<std::uint32_t>(kStopNoImprovement),
                "stop reason of the GPU state");
        outcome.reason = static_cast<StopReason>(reason);
    }
    return outcome;
}

// Draws lines in batches until max_lines lines are drawn or the run stops. The batch policy sizes
// each batch from the last one. After each batch that drew lines the callback runs. A stop of the
// GPU state is final. A cancel is final too, except that a done run keeps its own reason and a
// cancel on the batch that reaches max_lines gives way to the line limit.
StopReason GpuSearch::Impl::run(std::size_t max_lines, GreedyCallback callback, void *user) {
    if (stop != kStopNone)
        return stop;
    if (broken)
        throw GpuError("GPU search: an earlier batch failed, the search cannot go on");
    require(max_lines <= kMaxLines, "line limit");
    while (lines < max_lines) {
        const std::size_t size = next_batch_lines(max_lines - lines, previous_lines, previous_ms);
        Batch outcome = Batch();
        try {
            outcome = submit(size);
        } catch (const GpuError &) {
            broken = true;
            throw;
        }
        const bool cancelled =
            outcome.drawn > 0 && callback != nullptr && callback(user, lines, max_lines) != 0;
        if (outcome.done) {
            stop = outcome.reason;
            return stop;
        }
        if (cancelled && lines < max_lines) {
            stop = kStopUser;
            return stop;
        }
    }
    return kStopLineLimit;
}

// Transmittance error in percent, as CPU GreedySearch::error_percent: 100 times the mean gap, zero
// with no masked pixel.
double GpuSearch::Impl::error_percent() const {
    if (masked == 0)
        return 0.0;
    return static_cast<double>(::loomora::path::detail::percent_q32(error_sum, masked)) /
           4294967296.0;
}

GpuSearch::GpuSearch(GreedyInput input, AdapterKind adapter, GpuRuntime &runtime)
    : impl_(new Impl(std::move(input), adapter, runtime)) {}

GpuSearch::~GpuSearch() {}

StopReason GpuSearch::run(std::size_t max_lines, GreedyCallback callback, void *user) {
    return impl_->run(max_lines, callback, user);
}

const std::vector<GreedyStep> &GpuSearch::steps() const { return impl_->steps; }

std::size_t GpuSearch::lines() const { return impl_->lines; }

double GpuSearch::length_um() const { return static_cast<double>(impl_->length); }

double GpuSearch::error_percent() const { return impl_->error_percent(); }

std::size_t GpuSearch::batches() const { return impl_->batches; }

} // namespace gpu
} // namespace path
} // namespace loomora

#endif // LOOMORA_HAS_GPU_ENGINE
