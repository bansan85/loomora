// Density field (spec 005, T045; research R7): rho = (1 - s) + s * d on the working grid. Checked here:
// the dependence on the darkness at 100 % (SC-006: the dark half gets at least twice the rho of the
// light half), the uniform field at 0 %, the formula between the two ends, the all-zero rule (a white
// picture at 100 % gives rho 1 everywhere), the floor 0.02 for the radii, and the grid size of the box
// rule.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>

#include "placement/density.hpp"
#include "placement/raster.hpp"

using loomora::placement::DensityField;
using loomora::placement::Raster;
using loomora::placement::density_field;
using loomora::placement::density_for_radius;
using loomora::placement::kDensityFloor;

namespace {

// A raster of width x height pixels, all of the same luma.
Raster make_raster(std::uint32_t width, std::uint32_t height, std::uint8_t luma) {
    Raster raster;
    raster.width = width;
    raster.height = height;
    raster.luma.assign(static_cast<std::size_t>(width) * height, luma);
    return raster;
}

// A picture of 8 by 2 pixels: the left four columns have luma dark, the right four have luma light.
Raster two_halves(std::uint8_t dark, std::uint8_t light) {
    Raster raster = make_raster(8, 2, dark);
    for (std::size_t y = 0; y < 2; ++y)
        for (std::size_t x = 4; x < 8; ++x)
            raster.luma[y * 8 + x] = light;
    return raster;
}

// Mean of the field over the columns [first, last), every row.
double mean_over_columns(const DensityField &field, std::uint32_t first, std::uint32_t last) {
    double sum = 0.0;
    std::size_t count = 0;
    for (std::uint32_t row = 0; row < field.height; ++row)
        for (std::uint32_t column = first; column < last; ++column) {
            sum += field.rho[static_cast<std::size_t>(row) * field.width + column];
            ++count;
        }
    return sum / static_cast<double>(count);
}

} // namespace

TEST_CASE("at density 100 % a dark picture has a higher rho than a light one", "[placement][density]") {
    const DensityField dark = density_field(make_raster(4, 4, 0), 100.0);
    const DensityField light = density_field(make_raster(4, 4, 200), 100.0);
    REQUIRE_FALSE(dark.no_detail);
    REQUIRE_FALSE(light.no_detail);
    REQUIRE(dark.rho[0] == Approx(1.0));
    REQUIRE(light.rho[0] == Approx(1.0 - 200.0 / 255.0));
    REQUIRE(dark.rho[0] > light.rho[0]);
    REQUIRE(dark.rho[0] >= 2.0 * light.rho[0]);
}

TEST_CASE("at density 100 % the dark half gets at least twice the rho of the light half (SC-006)",
          "[placement][density]") {
    // Dark half luma 40 (d = 0.843), light half luma 200 (d = 0.216): the ratio of means is about 3.9.
    const DensityField field = density_field(two_halves(40, 200), 100.0);
    REQUIRE(field.width == 8);
    REQUIRE(field.height == 2);
    const double dark_half = mean_over_columns(field, 0, 4);
    const double light_half = mean_over_columns(field, 4, 8);
    REQUIRE(dark_half >= 2.0 * light_half);
}

TEST_CASE("at density 0 % rho is 1 everywhere, whatever the picture", "[placement][density]") {
    const DensityField halves = density_field(two_halves(0, 255), 0.0);
    REQUIRE_FALSE(halves.no_detail);
    for (double value : halves.rho)
        REQUIRE(value == 1.0);

    const DensityField white = density_field(make_raster(3, 2, 255), 0.0);
    REQUIRE_FALSE(white.no_detail);
    for (double value : white.rho)
        REQUIRE(value == 1.0);
}

TEST_CASE("between the two ends rho is (1 - s) + s d", "[placement][density]") {
    // Density 50 %: luma 200 gives rho = 0.5 + 0.5 * (55 / 255); luma 255 (d = 0) gives 0.5.
    const DensityField mid = density_field(make_raster(2, 2, 200), 50.0);
    REQUIRE(mid.rho[0] == Approx(0.5 + 0.5 * (1.0 - 200.0 / 255.0)));
    REQUIRE_FALSE(mid.no_detail);

    const DensityField white = density_field(make_raster(2, 2, 255), 50.0);
    REQUIRE(white.rho[0] == Approx(0.5));
    REQUIRE_FALSE(white.no_detail);
}

TEST_CASE("a white picture at 100 % gives rho 1 everywhere and no_detail (all-zero rule)",
          "[placement][density]") {
    const DensityField field = density_field(make_raster(3, 2, 255), 100.0);
    REQUIRE(field.no_detail);
    REQUIRE(field.rho.size() == 6);
    for (double value : field.rho)
        REQUIRE(value == 1.0);
}

TEST_CASE("the floor 0.02 applies to the radii, and the field keeps its zeros", "[placement][density]") {
    REQUIRE(kDensityFloor == 0.02);
    REQUIRE(density_for_radius(0.0) == 0.02);
    REQUIRE(density_for_radius(0.01) == 0.02);
    REQUIRE(density_for_radius(0.5) == 0.5);
    REQUIRE(density_for_radius(1.0) == 1.0);

    // Dark left half, white right half, density 100 %: the white cells are 0 in the field (not all
    // zero, so no all-zero rule), and the floor is applied only where a radius is computed.
    const DensityField field = density_field(two_halves(0, 255), 100.0);
    REQUIRE_FALSE(field.no_detail);
    REQUIRE(field.rho[0] == 1.0);
    REQUIRE(field.rho[4] == 0.0);
    REQUIRE(density_for_radius(field.rho[4]) == 0.02);
}

TEST_CASE("the field is sampled on the working grid of the box rule", "[placement][density]") {
    // 2048 by 1030: box 2, so the grid is 1024 by 515.
    const DensityField wide = density_field(make_raster(2048, 1030, 77), 100.0);
    REQUIRE(wide.width == 1024);
    REQUIRE(wide.height == 515);
    REQUIRE(wide.rho.size() == static_cast<std::size_t>(1024) * 515);
    REQUIRE(wide.rho[0] == Approx(1.0 - 77.0 / 255.0));

    // 1025 by 1025: box 2, so the grid is 513 by 513, partial last row and column included.
    const DensityField square = density_field(make_raster(1025, 1025, 0), 100.0);
    REQUIRE(square.width == 513);
    REQUIRE(square.height == 513);
    REQUIRE(square.rho.size() == static_cast<std::size_t>(513) * 513);

    // At most 1024 by 1024: the picture is its own grid.
    const DensityField own = density_field(make_raster(300, 200, 0), 100.0);
    REQUIRE(own.width == 300);
    REQUIRE(own.height == 200);

    // Each cell holds the mean of its box, rounded half up, before the darkness is taken: pairs
    // (255, 0) give luma 128 (127.5 rounded up), so the first cell has d = 1 - 128 / 255.
    Raster row = make_raster(2048, 1, 0);
    for (std::uint32_t x = 0; x < 1024; x += 2)
        row.luma[x] = 255;
    const DensityField pairs = density_field(row, 100.0);
    REQUIRE(pairs.width == 1024);
    REQUIRE(pairs.height == 1);
    REQUIRE(pairs.rho[0] == Approx(1.0 - 128.0 / 255.0));
}
