// Batch size of the GPU search (spec 009, research D6): the first batch has 16 lines, the next ones
// are scaled from the time of the last batch to take about 100 ms, between 1 and 4,096 lines, and
// never above the lines left. The expected values are computed by hand from these rules. The rule
// takes the time as a number, so no clock is used.
#include <catch2/catch.hpp>

#include <cstddef>
#include <limits>

#include "path/gpu/batch_policy.hpp"

namespace gpu = loomora::path::gpu;

TEST_CASE("first batch of a run has 16 lines", "[path][gpu]") {
    REQUIRE(gpu::next_batch_lines(1000, 0, 0.0) == 16);
}

TEST_CASE("first batch ignores the time when no batch ran before", "[path][gpu]") {
    REQUIRE(gpu::next_batch_lines(1000, 0, 500.0) == 16);
}

TEST_CASE("first batch is cut to the lines left", "[path][gpu]") {
    REQUIRE(gpu::next_batch_lines(5, 0, 0.0) == 5);
    REQUIRE(gpu::next_batch_lines(16, 0, 0.0) == 16);
    REQUIRE(gpu::next_batch_lines(17, 0, 0.0) == 16);
}

TEST_CASE("no lines left gives an empty batch", "[path][gpu]") {
    REQUIRE(gpu::next_batch_lines(0, 0, 0.0) == 0);
    REQUIRE(gpu::next_batch_lines(0, 16, 100.0) == 0);
}

TEST_CASE("batch that took 100 ms keeps its size", "[path][gpu]") {
    REQUIRE(gpu::next_batch_lines(1000, 64, 100.0) == 64);
}

TEST_CASE("fast batch makes the next one larger", "[path][gpu]") {
    // 16 lines in 50 ms: 16 * 100 / 50 = 32 lines.
    REQUIRE(gpu::next_batch_lines(1000, 16, 50.0) == 32);
}

TEST_CASE("slow batch makes the next one smaller", "[path][gpu]") {
    // 100 lines in 400 ms: 100 * 100 / 400 = 25 lines.
    REQUIRE(gpu::next_batch_lines(1000, 100, 400.0) == 25);
}

TEST_CASE("scaled batch size truncates to whole lines", "[path][gpu]") {
    // 16 lines in 30 ms: 53.33 lines, truncated to 53.
    REQUIRE(gpu::next_batch_lines(1000, 16, 30.0) == 53);
}

TEST_CASE("scaled batch size is at least one line", "[path][gpu]") {
    // 1 line in 1000 ms: 0.1 line, raised to 1.
    REQUIRE(gpu::next_batch_lines(1000, 1, 1000.0) == 1);
    // 10 lines in 100000 ms: 0.01 line, raised to 1.
    REQUIRE(gpu::next_batch_lines(1000, 10, 100000.0) == 1);
}

TEST_CASE("scaled batch size is at most 4096 lines", "[path][gpu]") {
    REQUIRE(gpu::next_batch_lines(100000, 4096, 100.0) == 4096);
    // 4096 lines in 1 ms: 409,600 lines scaled, capped at 4096.
    REQUIRE(gpu::next_batch_lines(100000, 4096, 1.0) == 4096);
}

TEST_CASE("zero batch time gives the largest batch", "[path][gpu]") {
    REQUIRE(gpu::next_batch_lines(100000, 16, 0.0) == 4096);
}

TEST_CASE("very short batch time does not overflow the size", "[path][gpu]") {
    REQUIRE(gpu::next_batch_lines(100000, 4096, 1e-300) == 4096);
}

TEST_CASE("batch is never above the lines left", "[path][gpu]") {
    REQUIRE(gpu::next_batch_lines(7, 100, 100.0) == 7);
    REQUIRE(gpu::next_batch_lines(1, 4096, 1.0) == 1);
    REQUIRE(gpu::next_batch_lines(3, 4096, 100.0) == 3);
}

TEST_CASE("huge number of lines left keeps the 4096 cap", "[path][gpu]") {
    const std::size_t most = std::numeric_limits<std::size_t>::max();
    REQUIRE(gpu::next_batch_lines(most, 4096, 100.0) == 4096);
}

TEST_CASE("batch size stays between one line and the cap for every input", "[path][gpu]") {
    const std::size_t lines_left[] = {1, 2, 15, 16, 17, 4096, 4097, 100000};
    const std::size_t previous_lines[] = {0, 1, 16, 100, 4096, 100000};
    const double previous_ms[] = {0.0, 0.5, 1.0, 99.9, 100.0, 101.0, 1000.0, 1e9};
    for (std::size_t left : lines_left) {
        for (std::size_t previous : previous_lines) {
            for (double ms : previous_ms) {
                INFO("lines left " << left << ", previous lines " << previous << ", previous ms "
                                   << ms);
                const std::size_t lines = gpu::next_batch_lines(left, previous, ms);
                REQUIRE(lines >= 1);
                REQUIRE(lines <= 4096);
                REQUIRE(lines <= left);
            }
        }
    }
}
