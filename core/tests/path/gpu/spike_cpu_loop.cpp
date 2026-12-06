// Spike S-G1 (spec 009, research D6, tasks T021): time per line of the CPU engine (GreedySearch) on the synthetic data
// of spike_gpu_loop.cpp, for the same nail counts and the same batches of 256 lines.
//
// Not registered with ctest, and not built by CMake: the name starts with spike_, so the test globs skip it, and no
// target builds it. It is built by hand against the static library libloomora (research.md, "Spike S-G1 result").
// Usage: spike_cpu_loop [side], the side of the square canvas in pixels (5000 when omitted, the canvas of the GPU spike).
//
// The data follow spike_gpu_loop.cpp: the nails lie on a circle of radius 0.48 side around the centre, rounded to whole
// pixels, and the residual is the same pseudo-random field, in units of 256 per layer. A pixel is one micrometre and
// the string diameter is one micrometre, so the band of a segment is one pixel wide, as in the GPU spike. The nails are
// points (radius 0), the mask is full, and the error threshold is 0, so the error never stops the run.
// The admissibility table is the table of the engine, built for these nails. The engine examines the admissible
// candidates only, while the GPU scan examines all 2 N of them, so the engine's pruning is part of what is measured.
//
// The table and the search are built before the timing. The time of a batch is the time of GreedySearch::run for 256
// more lines. The spike asserts nothing.
//
// The nail counts are 50, 250 and 1,000, the counts of the T021 comparison. The admissibility table of the engine
// grows fast with the nail count (about 16 s for 1,000 nails on a 5,000 pixel canvas), so 4,000 nails are not run.
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

#include "path/admissibility.hpp"
#include "path/greedy.hpp"

namespace {

namespace path = loomora::path;
typedef std::chrono::steady_clock clock_type;

const unsigned kDefaultSide = 5000;
const unsigned kMaxSide = 20000;
const std::size_t kBatchLines = 256;
const std::size_t kWarmupLines = 256;
const unsigned kBatches = 3;
const std::size_t kChunkPairs = 4096;
const double kPi = 3.14159265358979323846;
const double kTransparency = 0.5;
const std::int64_t kMaxLength = 1000000000000000LL; // 10^15 um: the run never reaches this budget
const unsigned kNailCounts[] = {50, 250, 1000};

// The residual of the GPU spike (fill_field): one value per pixel, row by row, in units of 256 per layer.
std::vector<std::int64_t> make_field(std::size_t pixels) {
    std::vector<std::int64_t> field(pixels);
    std::uint32_t seed = 12345u;
    for (std::size_t i = 0; i < pixels; ++i) {
        seed = seed * 1664525u + 1013904223u;
        field[i] = static_cast<std::int64_t>((seed >> 16) % (256u * 64u));
    }
    return field;
}

// The nails of the GPU spike (nail_positions), rounded to whole micrometres. Radius 0: each nail is a point.
std::vector<path::NailGeometry> make_nails(unsigned side, unsigned count) {
    std::vector<path::NailGeometry> nails(count);
    const double centre = side / 2.0;
    const double radius = side * 0.48;
    for (unsigned k = 0; k < count; ++k) {
        const double a = 2.0 * kPi * k / count;
        nails[k].centre.x = static_cast<std::int64_t>(std::floor(centre + radius * std::cos(a) + 0.5));
        nails[k].centre.y = static_cast<std::int64_t>(std::floor(centre + radius * std::sin(a) + 0.5));
        nails[k].radius = 0;
    }
    return nails;
}

// The admissibility table of the nails on the square outline of the canvas, with no exclusion, built to the end.
std::unique_ptr<path::AdmissibilityTable> build_table(unsigned side, const std::vector<path::NailGeometry> &nails) {
    const std::int64_t s = static_cast<std::int64_t>(side);
    const path::Point corners[4] = {{0, 0}, {s, 0}, {s, s}, {0, s}};
    path::AdmissibilityInput input;
    input.region.outline.assign(corners, corners + 4);
    input.nails = nails;
    input.string_diameter = 1;
    input.min_step = 1;
    std::unique_ptr<path::AdmissibilityTable> table(new path::AdmissibilityTable(input));
    while (!table->build_step(kChunkPairs)) {
    }
    return table;
}

// The input of the search: the canvas with the field as residual and a full mask, one micrometre per pixel.
path::GreedyInput make_input(unsigned side, const std::vector<path::NailGeometry> &nails,
                             const path::AdmissibilityTable *table, const std::vector<std::int64_t> &field) {
    path::GreedyInput input;
    input.canvas.width = static_cast<std::int64_t>(side);
    input.canvas.height = static_cast<std::int64_t>(side);
    input.canvas.pixel_um = 1;
    input.canvas.origin_x = 0;
    input.canvas.origin_y = 0;
    input.canvas.residual = field;
    input.canvas.mask.assign(field.size(), static_cast<std::uint8_t>(1));
    input.admissibility = table;
    input.nails = nails;
    input.string_diameter = 1;
    input.transparency = kTransparency;
    input.start_nail = 0;
    input.max_length = kMaxLength;
    input.error_threshold_percent = 0.0;
    return input;
}

// Mean number of admissible candidates of a state (nail, rotation): the candidates a heap of the engine can hold.
double mean_admissible(const path::AdmissibilityTable &table, std::size_t count) {
    std::uint64_t total = 0;
    for (std::size_t i = 0; i < count; ++i) {
        for (int ri = 0; ri < 2; ++ri) {
            for (std::size_t j = 0; j < count; ++j) {
                if (j == i) {
                    continue;
                }
                for (int rj = 0; rj < 2; ++rj) {
                    if (table.admissible(i, static_cast<path::Rotation>(ri), j, static_cast<path::Rotation>(rj))) {
                        ++total;
                    }
                }
            }
        }
    }
    return static_cast<double>(total) / static_cast<double>(2 * count);
}

const char *stop_name(path::StopReason stop) {
    switch (stop) {
    case path::kStopNone:
        return "none";
    case path::kStopLineLimit:
        return "line limit";
    case path::kStopLengthLimit:
        return "length limit";
    case path::kStopErrorThreshold:
        return "error threshold";
    case path::kStopNoImprovement:
        return "no improvement";
    case path::kStopUser:
        return "user";
    }
    return "unknown";
}

double ms_between(clock_type::time_point start, clock_type::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

// One row of the table: the search of one nail count on a square canvas of side pixels.
void measure(unsigned side, unsigned count, const std::vector<std::int64_t> &field) {
    const clock_type::time_point setup_start = clock_type::now();
    const std::vector<path::NailGeometry> nails = make_nails(side, count);
    std::unique_ptr<path::AdmissibilityTable> table = build_table(side, nails);
    path::GreedySearch search(make_input(side, nails, table.get(), field));
    const double setup_ms = ms_between(setup_start, clock_type::now());
    const double admissible = mean_admissible(*table, count);

    path::StopReason stop = search.run(kWarmupLines, nullptr, nullptr);
    const std::size_t first = search.lines();
    double total_ms = 0.0;
    for (unsigned b = 0; b < kBatches && stop == path::kStopLineLimit; ++b) {
        const clock_type::time_point start = clock_type::now();
        stop = search.run(first + (b + 1) * kBatchLines, nullptr, nullptr);
        total_ms += ms_between(start, clock_type::now());
    }
    const std::size_t lines = search.lines() - first;
    const double per_line = lines > 0 ? total_ms / static_cast<double>(lines) : 0.0;

    std::printf("%6u  %6u  %10.1f  %10.4f  %10.2f  %12.1f  %10lu  %s\n", count, side, setup_ms, per_line,
                per_line * static_cast<double>(kBatchLines), admissible, static_cast<unsigned long>(search.lines()),
                stop_name(stop));
}

} // namespace

int main(int argc, char **argv) {
    unsigned side = kDefaultSide;
    if (argc > 2) {
        std::fprintf(stderr, "usage: spike_cpu_loop [side]\n");
        return 2;
    }
    if (argc == 2) {
        const unsigned long value = std::strtoul(argv[1], nullptr, 10);
        if (value == 0 || value > kMaxSide) {
            std::fprintf(stderr, "spike_cpu_loop: the side must be between 1 and %u pixels\n", kMaxSide);
            return 2;
        }
        side = static_cast<unsigned>(value);
    }

    std::printf("S-G1 CPU loop (GreedySearch): square canvas, batch %lu lines, %u batches after one warm-up of %lu\n",
                static_cast<unsigned long>(kBatchLines), kBatches, static_cast<unsigned long>(kWarmupLines));
    std::printf("%6s  %6s  %10s  %10s  %10s  %12s  %10s  %s\n", "nails", "canvas", "setup ms", "ms/line",
                "ms/batch", "adm/state", "lines", "stop");

    const std::vector<std::int64_t> field = make_field(static_cast<std::size_t>(side) * side);
    for (std::size_t n = 0; n < sizeof kNailCounts / sizeof kNailCounts[0]; ++n) {
        measure(side, kNailCounts[n], field);
    }
    return 0;
}
