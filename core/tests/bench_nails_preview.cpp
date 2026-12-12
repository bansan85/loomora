// Benchmark of the preview of a slider step on the Nails page (spec 012, research R5, contract section 3.4). It is not
// a test: the optional target loomora_bench_nails_preview builds it (core/tests/CMakeLists.txt, EXCLUDE_FROM_ALL), and
// ctest does not run it. Time it in Release only. Usage: loomora_bench_nails_preview (no argument).
//
// The preview copy of a 4096 by 4096 px RGBA picture is made by loomora_image_thumbnail with a maximum side of 512 px.
// Then loomora_image_adjust and loomora_image_crop_rotate run on that copy, as a slider step does. Each of the three
// steps is timed around its C API call only, with the steady clock, over 20 runs. The median of each step is printed.
//   adjust:       brightness 10, contrast 20, gamma 1.2, blur 2 px, threshold 128, grayscale and threshold on.
//   crop_rotate:  rotation 30 degrees, mask circle on, the whole rotated canvas (crop 0, 0, 0, 0).
// The picture is a fixed pattern, so the runs are the same on every machine.
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "../include/loomora.h"
#include "../include/loomora_image.h"

namespace {

typedef std::chrono::steady_clock Clock;

const int32_t kSourceSide = 4096;   // the picture side, in pixels
const int32_t kPreviewSide = 512;   // the maximum side of the preview copy, in pixels
const int kRuns = 20;               // the runs of each step

// The median of an even number of values: the mean of the two middle ones.
double median_of(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    const std::size_t half = values.size() / 2;
    return (values[half - 1] + values[half]) / 2.0;
}

// The picture of the benchmark: RGBA8, row by row, top to bottom, fully opaque.
std::vector<uint8_t> make_source() {
    const std::size_t side = static_cast<std::size_t>(kSourceSide);
    std::vector<uint8_t> rgba(side * side * 4);
    for (std::size_t y = 0; y < side; ++y)
        for (std::size_t x = 0; x < side; ++x) {
            uint8_t *px = &rgba[(y * side + x) * 4];
            px[0] = static_cast<uint8_t>((x ^ y) & 0xFF);
            px[1] = static_cast<uint8_t>((x + 2 * y) & 0xFF);
            px[2] = static_cast<uint8_t>((3 * x + y) & 0xFF);
            px[3] = 255;
        }
    return rgba;
}

// One run of the thumbnail step into `preview` (sized for the preview). Returns false on an error.
bool time_thumbnail(const std::vector<uint8_t> &source, std::vector<uint8_t> &preview, double &ms) {
    int32_t width = 0;
    int32_t height = 0;
    const Clock::time_point start = Clock::now();
    const int64_t n = loomora_image_thumbnail(&source[0], kSourceSide, kSourceSide, kPreviewSide, &width, &height,
                                              &preview[0], preview.size());
    const Clock::time_point end = Clock::now();
    ms = std::chrono::duration<double, std::milli>(end - start).count();
    return n == static_cast<int64_t>(kPreviewSide) * kPreviewSide * 4;
}

// One run of the adjustment step on the preview copy. Returns false on an error.
bool time_adjust(const std::vector<uint8_t> &preview, std::vector<uint8_t> &adjusted, std::vector<uint8_t> &scratch,
                 double &ms) {
    const Clock::time_point start = Clock::now();
    const int64_t n = loomora_image_adjust(&preview[0], kPreviewSide, kPreviewSide, 10.0, 20.0, 1.2, 2.0, 128,
                                           LOOMORA_IMAGE_ADJ_GRAYSCALE | LOOMORA_IMAGE_ADJ_THRESHOLD, &adjusted[0],
                                           adjusted.size(), &scratch[0], scratch.size());
    const Clock::time_point end = Clock::now();
    ms = std::chrono::duration<double, std::milli>(end - start).count();
    return n == static_cast<int64_t>(kPreviewSide) * kPreviewSide * 4;
}

// One run of the crop and rotation step on the adjusted copy. Returns false on an error.
bool time_crop_rotate(const std::vector<uint8_t> &adjusted, std::vector<uint8_t> &out, double &ms) {
    int32_t width = 0;
    int32_t height = 0;
    const Clock::time_point start = Clock::now();
    const int64_t n = loomora_image_crop_rotate(&adjusted[0], kPreviewSide, kPreviewSide, LOOMORA_IMAGE_MASK_CIRCLE,
                                                30.0, 0, 0, 0, 0, &width, &height, &out[0], out.size());
    const Clock::time_point end = Clock::now();
    ms = std::chrono::duration<double, std::milli>(end - start).count();
    return n == static_cast<int64_t>(width) * height * 4;
}

} // namespace

int main() {
#ifdef NDEBUG
    std::printf("build: optimised (NDEBUG defined)\n");
#else
    std::printf("build: NOT optimised (NDEBUG not defined): the timings are not meaningful\n");
#endif
    std::printf("picture %d x %d pixels, preview %d pixels a side, %d runs per step\n", kSourceSide, kSourceSide,
                kPreviewSide, kRuns);

    const std::vector<uint8_t> source = make_source();
    const std::size_t preview_bytes = static_cast<std::size_t>(kPreviewSide) * kPreviewSide * 4;

    std::vector<uint8_t> preview(preview_bytes);
    std::vector<uint8_t> adjusted(preview_bytes);
    std::vector<uint8_t> scratch(preview_bytes);
    std::vector<double> thumbnail_ms;
    std::vector<double> adjust_ms;
    std::vector<double> crop_rotate_ms;
    double ms = 0.0;
    for (int run = 0; run < kRuns; ++run) {
        if (!time_thumbnail(source, preview, ms)) {
            std::fprintf(stderr, "the thumbnail step failed\n");
            return 1;
        }
        thumbnail_ms.push_back(ms);
    }
    for (int run = 0; run < kRuns; ++run) {
        if (!time_adjust(preview, adjusted, scratch, ms)) {
            std::fprintf(stderr, "the adjust step failed\n");
            return 1;
        }
        adjust_ms.push_back(ms);
    }
    // The output of the crop and rotation is sized by a length query on the adjusted copy (rotation 30 degrees).
    int32_t rotated_width = 0;
    int32_t rotated_height = 0;
    const int64_t rotated_bytes = loomora_image_crop_rotate(
        &adjusted[0], kPreviewSide, kPreviewSide, LOOMORA_IMAGE_MASK_CIRCLE, 30.0, 0, 0, 0, 0, &rotated_width,
        &rotated_height, NULL, 0);
    if (rotated_bytes <= 0) {
        std::fprintf(stderr, "cannot size the rotated preview\n");
        return 2;
    }
    std::vector<uint8_t> rotated(static_cast<std::size_t>(rotated_bytes));
    for (int run = 0; run < kRuns; ++run) {
        if (!time_crop_rotate(adjusted, rotated, ms)) {
            std::fprintf(stderr, "the crop and rotate step failed\n");
            return 1;
        }
        crop_rotate_ms.push_back(ms);
    }

    std::printf("median thumbnail %d to %d px: %.3f ms (%d runs)\n", kSourceSide, kPreviewSide,
                median_of(thumbnail_ms), kRuns);
    std::printf("median adjust on %d px copy: %.3f ms (%d runs)\n", kPreviewSide, median_of(adjust_ms), kRuns);
    std::printf("median crop_rotate on %d px copy: %.3f ms (%d runs)\n", kPreviewSide, median_of(crop_rotate_ms),
                kRuns);
    return 0;
}
