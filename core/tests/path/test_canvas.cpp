// The canvas of the path computation (spec 006, T034): the canvas size per resolution level (research D2, D9),
// the box resampling of the target, the luma, the transmittance of a target and the string layers a pixel needs
// (the layer model, photographs and solid shapes), the support colour (from frame.background), the contrast with its
// clamp, and the mask of a region (outline minus exclusions, as the Clipper2 difference gives it). Every expected
// value is written by hand from these definitions.
//
// Luma (research D2): the integer weights of the grayscale adjustment, (2126 r + 7152 g + 722 b + 5000) / 10000.
// Transmittance T: the share of the paper (the support colour) that must stay visible. A photograph: T = L / 255. A
// solid shape: T = 1 from L = 250, else L / 255. T is clamped to [1/255, 1].
// Layers: a layer of transparency a multiplies T by (1 - a), so a pixel needs k = ln(T) / ln(1 - a) layers (T = 1
// gives 0). k is in Q16 fixed point (1.0 = 65536). The contrast checks start from Q16 values that are exact.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "../../include/loomora.h"
#include "path/canvas.hpp"

namespace lp = loomora::path;

namespace {

// The target of a picture is adjusted by the public image operation, as the job does before the transmittance.
std::uint8_t adjusted_luma(std::uint8_t r, std::uint8_t g, std::uint8_t b, double brightness, std::uint32_t flags) {
    const std::uint8_t rgba[4] = {r, g, b, 255};
    std::uint8_t out[4] = {0, 0, 0, 0};
    const std::int64_t written = loomora_image_adjust(rgba, 1, 1, brightness, 0.0, 1.0, 0.0, 0, flags, out, sizeof out,
                                                 nullptr, 0);
    REQUIRE(written == 4);
    return lp::luma_of(out[0], out[1], out[2]);
}

} // namespace

TEST_CASE("path canvas: size per resolution level", "[path]") {
    SECTION("500 mm at 0.2 mm: 2500 px standard, 5000 px high quality, 1250 px low memory") {
        // Lengths in micrometres: 500 mm = 500000, string diameter 0.2 mm = 200.
        const lp::CanvasSize standard = lp::canvas_size(500000, 500000, 200, lp::kStandard);
        REQUIRE(standard.nx == 2500);
        REQUIRE(standard.ny == 2500);
        REQUIRE(standard.pixel_um == 200);

        const lp::CanvasSize high = lp::canvas_size(500000, 500000, 200, lp::kHighQuality);
        REQUIRE(high.nx == 5000);
        REQUIRE(high.ny == 5000);
        REQUIRE(high.pixel_um == 100);

        const lp::CanvasSize low = lp::canvas_size(500000, 500000, 200, lp::kLowMemory);
        REQUIRE(low.nx == 1250);
        REQUIRE(low.ny == 1250);
        REQUIRE(low.pixel_um == 400);
    }
    SECTION("600 mm at 0.2 mm: 3000 px standard") {
        const lp::CanvasSize size = lp::canvas_size(600000, 600000, 200, lp::kStandard);
        REQUIRE(size.nx == 3000);
        REQUIRE(size.ny == 3000);
    }
    SECTION("each side is counted on its own: 500 mm by 300 mm gives 2500 by 1500 px") {
        const lp::CanvasSize size = lp::canvas_size(500000, 300000, 200, lp::kStandard);
        REQUIRE(size.nx == 2500);
        REQUIRE(size.ny == 1500);
    }
    SECTION("an extent that is not a multiple of the pixel is rounded up: 500.1 mm gives 2501 px") {
        // 500100 / 200 = 2500.5, so Nx = ceil(2500.5) = 2501 (data-model.md, memory estimate).
        const lp::CanvasSize size = lp::canvas_size(500100, 500100, 200, lp::kStandard);
        REQUIRE(size.nx == 2501);
        REQUIRE(size.ny == 2501);
    }
}

TEST_CASE("path canvas: box resampling of a 2 by 2 raster to 1 by 1", "[path]") {
    // The four pixels 0, 100, 100 and 200 give their mean, (0 + 100 + 100 + 200) / 4 = 100.
    const std::vector<std::uint8_t> source = {0, 100, 100, 200};
    const std::vector<std::uint8_t> target = lp::box_resample(source, 2, 2, 1, 1);
    REQUIRE(target.size() == 1);
    REQUIRE(target[0] == 100);
}

TEST_CASE("path canvas: the window of a picture has the frame's proportions, centred on the picture", "[path]") {
    // A square frame on a portrait picture of 480 by 719 pixels: the largest square, centred vertically
    // (y = (719 - 480) / 2 = 119).
    lp::PictureWindow win = lp::frame_window(480, 719, 200000, 200000);
    CHECK(win.x == 0u);
    CHECK(win.y == 119u);
    CHECK(win.w == 480u);
    CHECK(win.h == 480u);

    // The crop of a free composition on that picture, 306 by 458 pixels: the square of 306 pixels, centred vertically.
    win = lp::frame_window(306, 458, 200000, 200000);
    CHECK(win.x == 0u);
    CHECK(win.y == 76u);
    CHECK(win.w == 306u);
    CHECK(win.h == 306u);

    // A square frame on a landscape picture of 600 by 300 pixels: the largest square, centred horizontally.
    win = lp::frame_window(600, 300, 200000, 200000);
    CHECK(win.x == 150u);
    CHECK(win.y == 0u);
    CHECK(win.w == 300u);
    CHECK(win.h == 300u);

    // A picture of the frame's proportions (3 by 2) is kept whole.
    win = lp::frame_window(300, 200, 3000, 2000);
    CHECK(win.x == 0u);
    CHECK(win.y == 0u);
    CHECK(win.w == 300u);
    CHECK(win.h == 200u);

    // A 2 by 1 frame on a square picture of 100 pixels: 100 by 50, centred vertically.
    win = lp::frame_window(100, 100, 400000, 200000);
    CHECK(win.x == 0u);
    CHECK(win.y == 25u);
    CHECK(win.w == 100u);
    CHECK(win.h == 50u);

    // A picture far thinner than the frame keeps at least one pixel a side.
    win = lp::frame_window(1, 1000, 200000, 200000);
    CHECK(win.x == 0u);
    CHECK(win.y == 499u);
    CHECK(win.w == 1u);
    CHECK(win.h == 1u);
}

TEST_CASE("path canvas: luma uses the grayscale weights of the image operations", "[path]") {
    // Grey pixels keep their value (the weights sum to 10000). Pure colours: 2126 * 255 + 5000 = 547130, so 54;
    // 7152 * 255 + 5000 = 1828760, so 182; 722 * 255 + 5000 = 189110, so 18.
    REQUIRE(lp::luma_of(0, 0, 0) == 0);
    REQUIRE(lp::luma_of(255, 255, 255) == 255);
    REQUIRE(lp::luma_of(128, 128, 128) == 128);
    REQUIRE(lp::luma_of(255, 0, 0) == 54);
    REQUIRE(lp::luma_of(0, 255, 0) == 182);
    REQUIRE(lp::luma_of(0, 0, 255) == 18);
}

TEST_CASE("path canvas: the support colour is read as RGB, white when the text is not #rrggbb", "[path]") {
    std::uint8_t rgb[3] = {0, 0, 0};
    lp::background_rgb_of("#ff8000", rgb);
    REQUIRE(rgb[0] == 255);
    REQUIRE(rgb[1] == 128);
    REQUIRE(rgb[2] == 0);
    lp::background_rgb_of("red", rgb);
    REQUIRE(rgb[0] == 255);
    REQUIRE(rgb[1] == 255);
    REQUIRE(rgb[2] == 255);
}

TEST_CASE("path canvas: the transmittance of a photograph is linear in the luma", "[path]") {
    // T = L / 255 for every luma from 1 to 255, so each level adds 1/255. Black is the clamp (see the next case).
    for (std::uint32_t l = 1; l <= 255; ++l)
        REQUIRE(lp::transmittance_of(static_cast<std::uint8_t>(l), false) == Approx(l / 255.0).margin(1e-12));
    REQUIRE(lp::transmittance_of(255, false) == 1.0);
}

TEST_CASE("path canvas: the transmittance is clamped to 1/255, black is not fully opaque", "[path]") {
    REQUIRE(lp::transmittance_of(0, false) == Approx(1.0 / 255.0).margin(1e-12));
    REQUIRE(lp::transmittance_of(0, true) == Approx(1.0 / 255.0).margin(1e-12));
}

TEST_CASE("path canvas: a solid shape counts a clean white, from 250, as fully transparent", "[path]") {
    REQUIRE(lp::transmittance_of(255, true) == 1.0);
    REQUIRE(lp::transmittance_of(250, true) == 1.0);
    // Below 250 the solid shape follows the photograph rule, T = L / 255.
    REQUIRE(lp::transmittance_of(249, true) == Approx(249.0 / 255.0).margin(1e-12));
    REQUIRE(lp::transmittance_of(249, true) < 1.0);
}

TEST_CASE("path canvas: a fully transparent target needs no string layer", "[path]") {
    // k = ln(1) / ln(1 - a) = 0, whatever the transparency.
    REQUIRE(lp::layers_q16(1.0, 0.5) == 0);
    REQUIRE(lp::layers_q16(1.0, 0.001) == 0);
    REQUIRE(lp::layers_q16(1.0, 0.999) == 0);
}

TEST_CASE("path canvas: the solid shape rule, L = 250 needs no layer and L = 249 needs one", "[path]") {
    REQUIRE(lp::layers_q16(lp::transmittance_of(250, true), 0.5) == 0);
    REQUIRE(lp::layers_q16(lp::transmittance_of(249, true), 0.5) > 0);
}

TEST_CASE("path canvas: one layer of transparency 0.5 covers a transmittance of 0.5", "[path]") {
    // k = ln(0.5) / ln(0.5) = 1, that is 65536 in Q16; a transmittance of 0.25 needs two layers.
    REQUIRE(lp::layers_q16(0.5, 0.5) == 65536);
    REQUIRE(lp::layers_q16(0.25, 0.5) == 131072);
}

TEST_CASE("path canvas: the layers of a photograph are the logarithm of its linear transmittance", "[path]") {
    // k = ln(L / 255) / ln(1 - a) for a = 0.2, in Q16. The transmittance is linear in L, the layers are not.
    const double a = 0.2;
    for (std::uint32_t l = 1; l <= 255; ++l) {
        const double expected = std::log(l / 255.0) / std::log(1.0 - a) * 65536.0;
        const std::int64_t layers = lp::layers_q16(lp::transmittance_of(static_cast<std::uint8_t>(l), false), a);
        REQUIRE(std::fabs(static_cast<double>(layers) - expected) <= 1.0);
    }
}

TEST_CASE("path canvas: black needs the most layers, and the layers fall as the luma rises", "[path]") {
    // Black is T = 1/255 after the clamp: k = ln(255) / ln(2), about 7.994, that is about 523918 in Q16.
    const double a = 0.5;
    const std::int64_t black = lp::layers_q16(lp::transmittance_of(0, false), a);
    REQUIRE(std::fabs(static_cast<double>(black) - std::log(255.0) / std::log(2.0) * 65536.0) <= 1.0);
    for (std::uint32_t l = 0; l <= 255; ++l) {
        const std::uint8_t luma = static_cast<std::uint8_t>(l);
        REQUIRE(lp::layers_q16(lp::transmittance_of(luma, false), a) <= black);
        REQUIRE(lp::layers_q16(lp::transmittance_of(luma, true), a) <= black);
        if (l > 0) {
            const std::uint8_t darker = static_cast<std::uint8_t>(l - 1);
            REQUIRE(lp::layers_q16(lp::transmittance_of(darker, false), a) >=
                    lp::layers_q16(lp::transmittance_of(luma, false), a));
        }
    }
}

TEST_CASE("path canvas: a layer transparency of 1 is read as 0.999", "[path]") {
    // ln(1 - 1) is undefined, so the layer transparency is clamped to 0.999: a = 1 gives the same finite value.
    const std::int64_t clamped = lp::layers_q16(0.5, 0.999);
    REQUIRE(lp::layers_q16(0.5, 1.0) == clamped);
    REQUIRE(clamped > 0);
    // ln(0.5) / ln(0.001) = 0.1003 layers, about 6577 in Q16.
    REQUIRE(std::fabs(static_cast<double>(clamped) - std::log(0.5) / std::log(0.001) * 65536.0) <= 1.0);
    REQUIRE(lp::layers_q16(1.0, 1.0) == 0);
}

TEST_CASE("path canvas: a tiny layer transparency gives a finite, saturated layer count", "[path]") {
    // 1 - a rounds to 1 for such a transparency: the layer maths keeps it finite (log1p) and saturates the result.
    REQUIRE(lp::layers_q16(1.0 / 255.0, 1e-30) > 0);
    REQUIRE(lp::layers_q16(1.0 / 255.0, 1e-30) == lp::layers_q16(1.0 / 255.0, 1e-31));
}

TEST_CASE("path canvas: a layer transparency is clamped to 0.999 for the layer counts", "[path]") {
    REQUIRE(lp::layer_transparency(0.5) == 0.5);
    REQUIRE(lp::layer_transparency(0.999) == 0.999);
    REQUIRE(lp::layer_transparency(1.0) == 0.999);
}

TEST_CASE("path canvas: the layer count in Q8 is the Q16 count rounded half up (256 units = 1 layer)", "[path]") {
    // One layer at a = 0.5 covers T = 1/2 (256 units); two layers cover T = 1/4 (512 units).
    REQUIRE(lp::layers_q8(0.5, 0.5) == 256);
    REQUIRE(lp::layers_q8(0.25, 0.5) == 512);
    REQUIRE(lp::layers_q8(1.0, 0.5) == 0);
    // log2(1/0.3) = 1.737 layers, 444.6 units, rounded to 445.
    REQUIRE(lp::layers_q8(0.3, 0.5) == 445);
}

TEST_CASE("path canvas: the Q8 layer count is saturated at the count of the transmittance 1/255", "[path]") {
    const double a = 0.5;
    const std::int64_t most = lp::max_layers_q8(a);
    REQUIRE(most == lp::layers_q8(1.0 / 255.0, a));
    // A zero transmittance has an infinite count: it saturates, and so does any count above the lightest target.
    REQUIRE(lp::layers_q8(0.0, a) == most);
    for (std::uint32_t l = 0; l <= 255; ++l)
        REQUIRE(lp::layers_q8(lp::transmittance_of(static_cast<std::uint8_t>(l), false), a) <= most);
    // A tiny transparency keeps a finite count: the Q16 count saturates at 2^50, that is 2^42 units in Q8.
    REQUIRE(lp::max_layers_q8(1e-30) == (std::int64_t(1) << 42));
}

TEST_CASE("path canvas: manual inversion and brightness are applied once, before the transmittance", "[path]") {
    // A black target with brightness +100 becomes white, then the manual inversion makes it black again.
    SECTION("brightness and inversion give black: T = 1/255, the most layers") {
        const std::uint8_t luma = adjusted_luma(0, 0, 0, 100.0, LOOMORA_IMAGE_ADJ_INVERT);
        REQUIRE(luma == 0);
        REQUIRE(lp::transmittance_of(luma, false) == Approx(1.0 / 255.0).margin(1e-12));
    }
    SECTION("inversion alone: a black target becomes white, so T = 1 and no layer") {
        // Without the brightness step the inversion gives 255, which shows that the step above was applied.
        const std::uint8_t luma = adjusted_luma(0, 0, 0, 0.0, LOOMORA_IMAGE_ADJ_INVERT);
        REQUIRE(luma == 255);
        REQUIRE(lp::layers_q16(lp::transmittance_of(luma, false), 0.5) == 0);
    }
}

TEST_CASE("path canvas: contrast -100, 0 and +100 with the clamp", "[path]") {
    // Q16 darkness values: 8192 = 0.125, 16384 = 0.25, 24576 = 0.375, 49152 = 0.75, 57344 = 0.875.
    // The multiplier c = 1 + p / 100 maps p = -100, 0, +100 to 0, 1 and 2; the result is clamp(32768 + c (d - 32768)).
    SECTION("-100: multiplier 0, every darkness becomes 0.5 (32768)") {
        REQUIRE(lp::contrast_q16(8192, -100) == 32768);
        REQUIRE(lp::contrast_q16(57344, -100) == 32768);
    }
    SECTION("0: the darkness is unchanged") {
        REQUIRE(lp::contrast_q16(8192, 0) == 8192);
        REQUIRE(lp::contrast_q16(57344, 0) == 57344);
    }
    SECTION("+100: multiplier 2, 2d - 0.5 clamped to [0, 1]") {
        REQUIRE(lp::contrast_q16(8192, 100) == 0);     // 2 * 0.125 - 0.5 = -0.25, clamped to 0
        REQUIRE(lp::contrast_q16(16384, 100) == 0);    // 2 * 0.25 - 0.5 = 0
        REQUIRE(lp::contrast_q16(24576, 100) == 16384); // 2 * 0.375 - 0.5 = 0.25
        REQUIRE(lp::contrast_q16(49152, 100) == 65536); // 2 * 0.75 - 0.5 = 1
        REQUIRE(lp::contrast_q16(57344, 100) == 65536); // 2 * 0.875 - 0.5 = 1.25, clamped to 1
    }
    SECTION("+50: multiplier 1.5, between the neutral and the maximum") {
        REQUIRE(lp::contrast_q16(16384, 50) == 8192); // 0.5 + 1.5 * (0.25 - 0.5) = 0.125
    }
}

TEST_CASE("path canvas: mask of a square with a square hole, from the Clipper2 region", "[path]") {
    // The outline is the square 0..1000 um on both axes (counter-clockwise); the exclusion is the square
    // 300..700 um (clockwise, the orientation the difference gives a hole). The region is outline minus exclusion.
    const lp::Point outline_points[] = {{0, 0}, {1000, 0}, {1000, 1000}, {0, 1000}};
    const lp::Point hole_points[] = {{300, 300}, {300, 700}, {700, 700}, {700, 300}};
    const lp::Polygon outline(outline_points, outline_points + 4);
    const lp::Region exclusions(1, lp::Polygon(hole_points, hole_points + 4));
    const lp::Region region = lp::allowed_region(outline, exclusions);

    // A 14 by 14 grid of 100 um pixels whose top-left corner is at (-200, -200), so the outline covers pixels
    // 2 to 11 on each axis. The pixel centres are at -150, -50, 50, ... on both axes.
    lp::Grid grid = {-200, -200, 100, 14, 14};
    const std::vector<bool> mask = lp::region_mask(region, grid);
    REQUIRE(mask.size() == 14u * 14u);

    // The outline holds 10 by 10 pixel centres (50 to 950). The hole holds the centres 350, 450, 550 and 650 on
    // each axis, so 4 by 4 of them are excluded: 100 - 16 = 84 pixels.
    std::size_t count = 0;
    for (std::size_t i = 0; i < mask.size(); ++i)
        if (mask[i])
            ++count;
    REQUIRE(count == 84);

    // Spot checks: the centre (50, 50) is pixel (2, 2), inside; the centre (350, 350) is pixel (5, 5), in the hole;
    // the centre (-150, -150) is pixel (0, 0), outside the outline.
    REQUIRE(mask[2 * 14 + 2] == true);
    REQUIRE(mask[5 * 14 + 5] == false);
    REQUIRE(mask[0] == false);
}
