// Luminance raster of the placement (spec 005, T016; research R3): the working grid of at most 1024 by
// 1024 cells made by box filter, the use of a raster that is small enough as given, the mapping of a
// cell to its centre in the frame bounding box (top row at +height/2), the validity of a raster, and the
// darkness at its two exact ends. Only the integer and mapping rules are checked here.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "placement/geometry.hpp"
#include "placement/raster.hpp"

using loomora::placement::Point;
using loomora::placement::Raster;
using loomora::placement::cell_centre;
using loomora::placement::darkness;
using loomora::placement::is_valid_raster;
using loomora::placement::working_grid;

namespace {

// A raster of width x height pixels, all of the same luma.
Raster make_raster(std::uint32_t width, std::uint32_t height, std::uint8_t luma) {
    Raster raster;
    raster.width = width;
    raster.height = height;
    raster.luma.assign(static_cast<std::size_t>(width) * height, luma);
    return raster;
}

} // namespace

TEST_CASE("a raster of at most 1024 by 1024 is its own working grid", "[placement][raster]") {
    Raster small;
    small.width = 3;
    small.height = 2;
    small.luma = {0, 64, 128, 192, 255, 7};
    const Raster grid = working_grid(small);
    REQUIRE(grid.width == 3);
    REQUIRE(grid.height == 2);
    REQUIRE(grid.luma == small.luma);

    // Exactly 1024 by 1024 is not reduced.
    const Raster full = make_raster(1024, 1024, 77);
    const Raster same = working_grid(full);
    REQUIRE(same.width == 1024);
    REQUIRE(same.height == 1024);
    REQUIRE(same.luma == full.luma);
}

TEST_CASE("a larger raster is reduced to square cells, at most 1024 on its longer side",
          "[placement][raster]") {
    // Width 2048, height 1030: box 2 on both axes, so the grid is 1024 by 515. A constant picture:
    // every box has the same mean, whatever the box size.
    const Raster big = make_raster(2048, 1030, 77);
    const Raster grid = working_grid(big);
    REQUIRE(grid.width == 1024);
    REQUIRE(grid.height == 515);
    REQUIRE(grid.luma.size() == static_cast<std::size_t>(1024) * 515);
    REQUIRE(std::all_of(grid.luma.begin(), grid.luma.end(),
                        [](std::uint8_t value) { return value == 77; }));
}

TEST_CASE("a wide raster keeps square cells: 2000 by 500 gives 1000 by 250", "[placement][raster]") {
    // The longer side is 2000, so the box is 2 on both axes. A white 2 by 2 block at the bottom right
    // (pixels 1998 and 1999 by 498 and 499) fills exactly one cell, the last one of the grid.
    Raster wide = make_raster(2000, 500, 0);
    for (std::size_t y = 498; y < 500; ++y)
        for (std::size_t x = 1998; x < 2000; ++x)
            wide.luma[y * 2000 + x] = 255;
    const Raster grid = working_grid(wide);
    REQUIRE(grid.width == 1000);
    REQUIRE(grid.height == 250);
    REQUIRE(grid.luma.size() == static_cast<std::size_t>(1000) * 250);
    REQUIRE(grid.luma[249 * 1000 + 999] == 255);
    REQUIRE(grid.luma[249 * 1000 + 998] == 0);
    REQUIRE(grid.luma[248 * 1000 + 999] == 0);
}

TEST_CASE("box filter takes the mean of its pixels, rounded half up", "[placement][raster]") {
    // Width 2048, one row, so each cell covers two pixels. Left half: pairs (255, 0), mean 127.5,
    // which rounds up to 128. Right half: pairs (1, 0), mean 0.5, which rounds up to 1.
    Raster row;
    row.width = 2048;
    row.height = 1;
    row.luma.resize(2048);
    for (std::uint32_t x = 0; x < 2048; ++x) {
        const bool even = (x % 2) == 0;
        if (x < 1024)
            row.luma[x] = static_cast<std::uint8_t>(even ? 255 : 0);
        else
            row.luma[x] = static_cast<std::uint8_t>(even ? 1 : 0);
    }
    const Raster grid = working_grid(row);
    REQUIRE(grid.width == 1024);
    REQUIRE(grid.height == 1);
    REQUIRE(grid.luma[0] == 128);
    REQUIRE(grid.luma[511] == 128);
    REQUIRE(grid.luma[512] == 1);
    REQUIRE(grid.luma[1023] == 1);
}

TEST_CASE("a partial last column of cells is a cell too", "[placement][raster]") {
    // Width 1025, height 1: box 2, so the grid is 513 by 1. The last cell covers pixel 1024 alone,
    // and the cell before it covers pixels 1022 and 1023. A white last pixel on black gives the last
    // cell 255 and leaves the cell before it at 0.
    Raster row = make_raster(1025, 1, 0);
    row.luma[1024] = 255;
    const Raster grid = working_grid(row);
    REQUIRE(grid.width == 513);
    REQUIRE(grid.height == 1);
    REQUIRE(grid.luma[512] == 255);
    REQUIRE(grid.luma[511] == 0);
    REQUIRE(grid.luma[0] == 0);
}

TEST_CASE("a partial last row and column meet in the corner cell", "[placement][raster]") {
    // 1025 by 1025: box 2, so the grid is 513 by 513. Only the corner pixel (1024, 1024) is white, so
    // only the corner cell, partial in both directions, is 255.
    Raster square = make_raster(1025, 1025, 0);
    square.luma[static_cast<std::size_t>(1024) * 1025 + 1024] = 255;
    const Raster grid = working_grid(square);
    REQUIRE(grid.width == 513);
    REQUIRE(grid.height == 513);
    REQUIRE(grid.luma[static_cast<std::size_t>(512) * 513 + 512] == 255);
    REQUIRE(grid.luma[static_cast<std::size_t>(512) * 513 + 511] == 0);
    REQUIRE(grid.luma[static_cast<std::size_t>(511) * 513 + 512] == 0);
}

TEST_CASE("a pixel maps to the centre of its cell, the top row at +height/2",
          "[placement][raster]") {
    // 4 by 2 cells over a 40 mm by 20 mm frame box: each cell is 10 mm wide and 10 mm high. The
    // values are exact in binary, so the comparisons are exact.
    const Point top_left = cell_centre(0, 0, 4, 2, 40.0, 20.0);
    REQUIRE(top_left.x == -15.0);
    REQUIRE(top_left.y == 5.0);

    const Point top_right = cell_centre(3, 0, 4, 2, 40.0, 20.0);
    REQUIRE(top_right.x == 15.0);
    REQUIRE(top_right.y == 5.0);

    const Point bottom_left = cell_centre(0, 1, 4, 2, 40.0, 20.0);
    REQUIRE(bottom_left.x == -15.0);
    REQUIRE(bottom_left.y == -5.0);

    const Point bottom_right = cell_centre(3, 1, 4, 2, 40.0, 20.0);
    REQUIRE(bottom_right.x == 15.0);
    REQUIRE(bottom_right.y == -5.0);

    // One cell covering the whole box is centred on the origin.
    const Point only = cell_centre(0, 0, 1, 1, 40.0, 20.0);
    REQUIRE(only.x == 0.0);
    REQUIRE(only.y == 0.0);
}

TEST_CASE("darkness is 1 for black and 0 for white", "[placement][raster]") {
    REQUIRE(darkness(0) == 1.0);
    REQUIRE(darkness(255) == 0.0);
}

TEST_CASE("a raster is valid when its sides are in range and its bytes match them",
          "[placement][raster]") {
    REQUIRE(is_valid_raster(make_raster(3, 2, 0)));
    REQUIRE(is_valid_raster(make_raster(4096, 1, 0)));
    REQUIRE_FALSE(is_valid_raster(make_raster(4097, 1, 0)));
    REQUIRE_FALSE(is_valid_raster(make_raster(0, 2, 0)));

    Raster short_bytes = make_raster(3, 2, 0);
    short_bytes.luma.pop_back();
    REQUIRE_FALSE(is_valid_raster(short_bytes));
}
