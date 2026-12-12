// The no-picture plane of the placement raster (spec 012, FR-013, research R4, Q10): Raster::picture_mask marks the pixels
// that count as no picture. The working grid, the density field, the edge map, the threshold of the black-and-white
// conversion and the shape mask read it, so no nail, edge or shape comes from a pixel outside the picture. Internal
// units of placement/raster.hpp, density.hpp, edges.hpp and singular.hpp. Tagged [placement][raster_mask].
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/density.hpp"
#include "placement/edges.hpp"
#include "placement/params.hpp"
#include "placement/raster.hpp"
#include "placement/singular.hpp"

namespace {

using loomora::placement::Raster;

// A picture of width by height pixels, all of one luma and all picture (no mask).
Raster uniform(std::uint32_t width, std::uint32_t height, std::uint8_t luma) {
    Raster raster = Raster();
    raster.width = width;
    raster.height = height;
    raster.luma.assign(static_cast<std::size_t>(width) * height, luma);
    return raster;
}

} // namespace

TEST_CASE("test_raster_without_mask_is_all_picture", "[placement][raster_mask]") {
    const Raster raster = uniform(4, 3, 10);
    REQUIRE(loomora::placement::is_valid_raster(raster));
    for (std::size_t i = 0; i < raster.luma.size(); ++i)
        CHECK(loomora::placement::has_picture(raster, i));
    CHECK(loomora::placement::picture_luma(raster).size() == 12);
}

TEST_CASE("test_mask_with_the_wrong_size_is_not_a_valid_raster", "[placement][raster_mask]") {
    Raster raster = uniform(4, 3, 10);
    raster.picture_mask.assign(11, 1);
    CHECK_FALSE(loomora::placement::is_valid_raster(raster));
}

TEST_CASE("test_picture_luma_keeps_only_the_pixels_of_the_picture_in_order", "[placement][raster_mask]") {
    Raster raster = uniform(4, 1, 0);
    raster.luma[1] = 200;
    raster.luma[2] = 40;
    raster.luma[3] = 255;
    raster.picture_mask.assign(4, 1);
    raster.picture_mask[1] = 0;
    raster.picture_mask[3] = 0;
    const std::vector<std::uint8_t> luma = loomora::placement::picture_luma(raster);
    REQUIRE(luma.size() == 2);
    CHECK(luma[0] == 0);
    CHECK(luma[1] == 40);
}

TEST_CASE("test_circular_crop_clears_the_mask_outside_the_ellipse", "[placement][raster_mask]") {
    const Raster raster = uniform(64, 40, 0);
    const Raster cropped = loomora::placement::circular_crop(raster, 200.0, 120.0);
    REQUIRE(cropped.picture_mask.size() == 64u * 40u);
    // The centre lies inside the ellipse, the corner outside it.
    CHECK(loomora::placement::has_picture(cropped, 20u * 64u + 32u));
    CHECK_FALSE(loomora::placement::has_picture(cropped, 0));
    CHECK(cropped.luma[0] == loomora::placement::kNoPictureLuma);
    CHECK(loomora::placement::is_valid_raster(cropped));
}

TEST_CASE("test_working_grid_cell_without_picture_is_no_picture", "[placement][raster_mask]") {
    // 2048 by 1 pixels: the box is 2, so the grid is 1024 by 1. The first 1024 pixels are picture, the others are not.
    Raster raster = uniform(2048, 1, 0);
    raster.picture_mask.assign(2048, 0);
    for (std::size_t i = 0; i < 1024; ++i)
        raster.picture_mask[i] = 1;
    const Raster grid = loomora::placement::working_grid(raster);
    REQUIRE(grid.width == 1024);
    CHECK(grid.picture_mask[0] == 1);
    CHECK(grid.picture_mask[511] == 1);
    CHECK(grid.picture_mask[512] == 0);
    CHECK(grid.luma[512] == loomora::placement::kNoPictureLuma);
}

TEST_CASE("test_working_grid_mean_counts_the_picture_pixels_only", "[placement][raster_mask]") {
    // One cell of 2 by 2 pixels: only the first pixel is picture, so the mean is that pixel's luma.
    Raster raster = uniform(2048, 2, 255);
    raster.picture_mask.assign(2048 * 2, 0);
    raster.luma[0] = 100;
    raster.picture_mask[0] = 1;
    const Raster grid = loomora::placement::working_grid(raster);
    REQUIRE(grid.width == 1024);
    REQUIRE(grid.height == 1);
    CHECK(grid.picture_mask[0] == 1);
    CHECK(grid.luma[0] == 100);
}

TEST_CASE("test_density_field_gives_no_density_on_a_pixel_without_picture", "[placement][raster_mask]") {
    Raster raster = uniform(8, 1, 0);
    raster.picture_mask.assign(8, 1);
    for (std::size_t i = 4; i < 8; ++i)
        raster.picture_mask[i] = 0;
    const loomora::placement::DensityField field = loomora::placement::density_field(raster, 50.0);
    REQUIRE(field.rho.size() == 8);
    for (std::size_t i = 0; i < 4; ++i)
        CHECK(field.rho[i] > 0.0);
    for (std::size_t i = 4; i < 8; ++i)
        CHECK(field.rho[i] == 0.0);
}

TEST_CASE("test_density_all_zero_rule_keeps_zero_on_a_pixel_without_picture", "[placement][raster_mask]") {
    // A white picture at 100 % is all zero, so the all-zero rule gives rho 1 to the picture cells only.
    Raster raster = uniform(4, 1, 255);
    raster.picture_mask.assign(4, 1);
    raster.picture_mask[3] = 0;
    const loomora::placement::DensityField field = loomora::placement::density_field(raster, 100.0);
    REQUIRE(field.rho.size() == 4);
    CHECK(field.rho[3] == 0.0);
    CHECK(field.rho[0] == 1.0);
}

TEST_CASE("test_edge_map_makes_no_edge_outside_the_mask", "[placement][raster_mask]") {
    // Dark on the left, light on the right: a step at column 8. Columns 12 to 15 are no picture.
    Raster raster = uniform(16, 16, 0);
    for (std::uint32_t y = 0; y < 16; ++y)
        for (std::uint32_t x = 8; x < 16; ++x)
            raster.luma[static_cast<std::size_t>(y) * 16 + x] = 255;
    raster.picture_mask.assign(16 * 16, 1);
    for (std::uint32_t y = 0; y < 16; ++y)
        for (std::uint32_t x = 12; x < 16; ++x)
            raster.picture_mask[static_cast<std::size_t>(y) * 16 + x] = 0;
    const std::vector<std::uint8_t> edges =
        loomora::placement::edge_map(raster, loomora::placement::kCanny, 40, 80);
    REQUIRE(edges.size() == 16u * 16u);
    std::size_t inside = 0;
    for (std::size_t i = 0; i < edges.size(); ++i) {
        if (!loomora::placement::has_picture(raster, i)) {
            CHECK(edges[i] == 0);
        } else if (edges[i] != 0) {
            ++inside;
        }
    }
    CHECK(inside > 0);
}

TEST_CASE("test_shape_mask_is_never_shape_outside_the_mask", "[placement][raster_mask]") {
    // Every pixel is dark, so the picture is shape. Outside the mask the pixels are no picture, never shape.
    Raster raster = uniform(16, 16, 0);
    raster.picture_mask.assign(16 * 16, 0);
    for (std::uint32_t y = 4; y < 12; ++y)
        for (std::uint32_t x = 4; x < 12; ++x)
            raster.picture_mask[static_cast<std::size_t>(y) * 16 + x] = 1;
    const std::vector<std::uint8_t> shape = loomora::placement::shape_mask(raster, 128);
    REQUIRE(shape.size() == 16u * 16u);
    CHECK(shape[static_cast<std::size_t>(8) * 16 + 8] == 1);
    CHECK(shape[0] == 0);
    CHECK(shape[static_cast<std::size_t>(15) * 16 + 15] == 0);
}
