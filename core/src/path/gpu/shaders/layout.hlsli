// Path computation on the GPU (spec 009, data-model.md "GPU buffers" and "State record"): the words that the host and
// the kernels share. Offers the constant words (GpuArgs, load_params), the state record word indexes, the phase, stop
// and candidate flag codes, and the Canvas struct. Hides the word positions: a kernel reads load_params(args) and
// state[kStateLines], never a bare index. The file declares no resource.
//
// Bounds the host guarantees: each micrometre value (positions, radii, origin, pixel size, string diameter) lies in
// (-2^28, 2^28), and the canvas extent (pixel count times pixel size) is below 2^28 micrometres on each axis. Doubled
// values and their differences then fit 32 bits (covers.hlsli).
#ifndef LOOMORA_GPU_LAYOUT_HLSLI
#define LOOMORA_GPU_LAYOUT_HLSLI

// Constant words (GpuArgs.words, 32 bits each). A 64-bit value takes two words, the low one first.
//  0 canvas width (pixels)          1 canvas height (pixels)         2 pixel size (micrometres, signed)
//  3 origin x (micrometres, signed) 4 origin y (micrometres, signed) 5 string diameter e (micrometres, signed)
//  6 layer units (256)              7 batch line limit (lines)
//  8, 9 string budget (u64, micrometres)
// 10, 11 error threshold (u64, Q32 percent)
// 12 masked pixel count            13 number of nails N            14 largest layer count (K - 1)
static const uint kArgWidth = 0u;
static const uint kArgHeight = 1u;
static const uint kArgPixel = 2u;
static const uint kArgOriginX = 3u;
static const uint kArgOriginY = 4u;
static const uint kArgDiameter = 5u;
static const uint kArgLayerUnits = 6u;
static const uint kArgBatchLines = 7u;
static const uint kArgMaxLength = 8u;
static const uint kArgThreshold = 10u;
static const uint kArgMasked = 12u;
static const uint kArgNails = 13u;
static const uint kArgMaxLayers = 14u;

// State record words (state[], 32 bits each, data-model.md). Words 7 and 8, and 9 and 10, hold a 64-bit value.
static const uint kStatePhase = 0u;
static const uint kStateStop = 1u;
static const uint kStateLines = 2u;
static const uint kStateNail = 3u;
static const uint kStateRotation = 4u;
static const uint kStateArrived = 5u;
static const uint kStateArrivalAngle = 6u;
static const uint kStateLength = 7u;
static const uint kStateError = 9u;
static const uint kStateChosen = 11u;
static const uint kStateStep = 12u;

// Phase (state word kStatePhase).
static const uint kPhaseRun = 0u;
static const uint kPhasePaused = 1u;
static const uint kPhaseDone = 2u;

// Stop reasons (state word kStateStop), the numbers of loomora_path.h. Zero is none while the run goes on. The kernels
// never write 5 (user): the host stops by submitting no more batches.
static const uint kStopLineLimit = 1u;
static const uint kStopLengthLimit = 2u;
static const uint kStopErrorThreshold = 3u;
static const uint kStopNoImprovement = 4u;

// Candidate flags (cand_info word 1).
static const uint kFlagValid = 1u;
static const uint kFlagFits = 2u;

// Constant buffer contents: the words above.
struct GpuArgs
{
    uint4 words[8];
};

// Canvas of the computation: size in pixels, pixel size and origin in micrometres.
struct Canvas
{
    uint width;
    uint height;
    int pixel_um;
    int origin_x;
    int origin_y;
    int string_diameter;
};

// The constants of one batch, decoded.
struct Params
{
    Canvas canvas;
    uint layer_units;
    uint batch_lines;
    uint2 max_length;
    uint2 threshold;
    uint masked;
    uint nails;
    uint max_layers;
};

// Constant word at index.
uint arg_word(GpuArgs a, uint index)
{
    return a.words[index >> 2u][index & 3u];
}

// Decodes the constant words.
Params load_params(GpuArgs a)
{
    Params p;
    p.canvas.width = arg_word(a, kArgWidth);
    p.canvas.height = arg_word(a, kArgHeight);
    p.canvas.pixel_um = asint(arg_word(a, kArgPixel));
    p.canvas.origin_x = asint(arg_word(a, kArgOriginX));
    p.canvas.origin_y = asint(arg_word(a, kArgOriginY));
    p.canvas.string_diameter = asint(arg_word(a, kArgDiameter));
    p.layer_units = arg_word(a, kArgLayerUnits);
    p.batch_lines = arg_word(a, kArgBatchLines);
    p.max_length = uint2(arg_word(a, kArgMaxLength), arg_word(a, kArgMaxLength + 1u));
    p.threshold = uint2(arg_word(a, kArgThreshold), arg_word(a, kArgThreshold + 1u));
    p.masked = arg_word(a, kArgMasked);
    p.nails = arg_word(a, kArgNails);
    p.max_layers = arg_word(a, kArgMaxLayers);
    return p;
}

#endif
