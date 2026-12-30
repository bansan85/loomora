// The canvas of the path computation (spec 006, T034, ADR 0039): the canvas size per resolution level (research D2,
// D9), the box resampling of the target, the luma, the string layers a pixel needs (the layer model, photographs and
// solid shapes), the support colour (from frame.background), and the mask of a region
// (outline minus exclusions, as the Clipper2 difference gives it). Every expected value is written by hand from these
// definitions, or from the formula in double where the test says so.
//
// Luma (research D2): the integer weights of the grayscale adjustment, (2126 r + 7152 g + 722 b + 5000) / 10000.
// Layer model (ADR 0039): the target of a photograph is T = L / 255 (L clamped to [1, 255]); a solid shape has T = 1
// from L = 250. A layer of transparency a multiplies T by (1 - a), so a pixel needs k = ln(T) / ln(1 - a) layers,
// that is k = 256 ln(255 / L) / c units in Q8 (1 layer = 256 units) with c = -ln(1 - a) in Q32. The counts come from
// the integer logs of fixed_math.hpp, so they are the same on every platform.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "../../include/loomora.h"
#include "path/canvas.hpp"

namespace lp = loomora::path;

namespace {

// The target of an image is adjusted by the public image operation, as the job does before the transmittance.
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

TEST_CASE("path canvas: the window of an image has the frame's proportions, centred on the image", "[path]") {
    // A square frame on a portrait image of 480 by 719 pixels: the largest square, centred vertically
    // (y = (719 - 480) / 2 = 119).
    lp::ImageWindow win = lp::frame_window(480, 719, 200000, 200000);
    CHECK(win.x == 0u);
    CHECK(win.y == 119u);
    CHECK(win.w == 480u);
    CHECK(win.h == 480u);

    // The crop of a free String on that image, 306 by 458 pixels: the square of 306 pixels, centred
    // vertically.
    win = lp::frame_window(306, 458, 200000, 200000);
    CHECK(win.x == 0u);
    CHECK(win.y == 76u);
    CHECK(win.w == 306u);
    CHECK(win.h == 306u);

    // A square frame on a landscape image of 600 by 300 pixels: the largest square, centred horizontally.
    win = lp::frame_window(600, 300, 200000, 200000);
    CHECK(win.x == 150u);
    CHECK(win.y == 0u);
    CHECK(win.w == 300u);
    CHECK(win.h == 300u);

    // An image of the frame's proportions (3 by 2) is kept whole.
    win = lp::frame_window(300, 200, 3000, 2000);
    CHECK(win.x == 0u);
    CHECK(win.y == 0u);
    CHECK(win.w == 300u);
    CHECK(win.h == 200u);

    // A 2 by 1 frame on a square image of 100 pixels: 100 by 50, centred vertically.
    win = lp::frame_window(100, 100, 400000, 200000);
    CHECK(win.x == 0u);
    CHECK(win.y == 25u);
    CHECK(win.w == 100u);
    CHECK(win.h == 50u);

    // An image far thinner than the frame keeps at least one pixel a side.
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

TEST_CASE("path canvas: a fully transparent target needs no string layer", "[path]") {
    // T = 1 (L = 255 of a photograph) is 0 layers, whatever the transparency, and so is a clean white of a solid shape.
    const double transparencies[3] = {0.001, 0.5, 0.999};
    for (std::size_t i = 0; i < 3; ++i) {
        REQUIRE(lp::luma_layers_q8(transparencies[i], false)[255] == 0);
        REQUIRE(lp::luma_layers_q8(transparencies[i], true)[255] == 0);
    }
}

TEST_CASE("path canvas: the solid shape rule, from L = 250 no layer, below it the photograph rule", "[path]") {
    const std::vector<std::int64_t> solid = lp::luma_layers_q8(0.5, true);
    const std::vector<std::int64_t> photo = lp::luma_layers_q8(0.5, false);
    for (std::size_t l = 250; l <= 255; ++l)
        REQUIRE(solid[l] == 0);
    for (std::size_t l = 0; l < 250; ++l)
        REQUIRE(solid[l] == photo[l]);
    REQUIRE(solid[249] > 0);
    REQUIRE(photo[250] > 0);
}

TEST_CASE("path canvas: the layers of black and of mid grey at a = 0.5, by hand", "[path]") {
    // k = 256 ln(255 / L) / ln 2 units (1 layer = 256 units), from the layer model of canvas.hpp. Computed by hand:
    // L = 1 (black, T = 1/255): 256 x 7.994353 = 2046.47 units. L = 128 (T = 128/255): 256 x 0.994353 = 254.55 units.
    // Both are checked within one unit.
    const std::vector<std::int64_t> photo = lp::luma_layers_q8(0.5, false);
    REQUIRE(std::fabs(static_cast<double>(photo[1]) - 2046.47) <= 1.0);
    REQUIRE(std::fabs(static_cast<double>(photo[128]) - 254.55) <= 1.0);
    REQUIRE(lp::max_layers_q8(0.5) == photo[1]);
}

TEST_CASE("path canvas: the layers fall as the luma rises, and black is the most layers", "[path]") {
    const double transparencies[3] = {0.5, 0.2, 0.001};
    for (std::size_t i = 0; i < 3; ++i) {
        const std::vector<std::int64_t> photo = lp::luma_layers_q8(transparencies[i], false);
        REQUIRE(photo.size() == 256u);
        // Black is T = 1/255 after the clamp (0 is read as 1): it has the most layers, and no count is above it.
        REQUIRE(photo[0] == photo[1]);
        REQUIRE(photo[1] == lp::max_layers_q8(transparencies[i]));
        for (std::size_t l = 1; l < 256; ++l)
            REQUIRE(photo[l] <= photo[l - 1]);
    }
}

TEST_CASE("path canvas: the Q8 layer counts follow the formula within the rounding and the log bound", "[path]") {
    // Reference in double (tests only): k = 256 ln(255 / L) / c with c = -ln(1 - a). The integer count is off by the
    // rounding of the unit (0.5) and by the errors of the integer logs (fixed_math.hpp: at most 32 Q32 units on c and
    // on ln(L / 255), plus the rounding of a to Q32). The tolerance is 1 + (40 k + 256 x 160) / c_q32 units, with
    // c_q32 = c 2^32: one unit at a = 0.5 and at a = 0.2, but up to about 14 units for the largest count at a = 0.001
    // (the absolute error of c is about 2^-27, a relative 7e-6 on a c of 0.001).
    const double transparencies[4] = {0.5, 0.2, 0.01, 0.001};
    for (std::size_t i = 0; i < 4; ++i) {
        const double a = transparencies[i];
        const double c = -std::log1p(-a);
        const double c_q32 = c * 4294967296.0;
        const std::vector<std::int64_t> photo = lp::luma_layers_q8(a, false);
        for (std::size_t l = 1; l <= 255; ++l) {
            const double k = 256.0 * std::log(255.0 / static_cast<double>(l)) / c;
            const double tolerance = 1.0 + (40.0 * k + 256.0 * 160.0) / c_q32;
            REQUIRE(std::fabs(static_cast<double>(photo[l]) - k) <= tolerance);
        }
    }
}

TEST_CASE("path canvas: a layer transparency is clamped to [0.001, 0.999] for the layer counts", "[path]") {
    REQUIRE(lp::layer_transparency(0.5) == 0.5);
    REQUIRE(lp::layer_transparency(0.999) == 0.999);
    REQUIRE(lp::layer_transparency(1.0) == 0.999);
    REQUIRE(lp::layer_transparency(0.001) == 0.001);
    // Below the floor of the request (jobs.cpp accepts 0.001 to 1) the transparency is 0.001: ln(1 - a) is then never
    // close to 0, so the count is finite and bounded.
    REQUIRE(lp::layer_transparency(0.0) == 0.001);
    REQUIRE(lp::layer_transparency(1e-30) == 0.001);
    REQUIRE(lp::luma_layers_q8(1e-30, false) == lp::luma_layers_q8(0.001, false));
    // a = 1 is read as 0.999: ln(1 - 1) is undefined, so the same counts.
    REQUIRE(lp::luma_layers_q8(1.0, true) == lp::luma_layers_q8(0.999, true));
}

TEST_CASE("path canvas: the transparency in Q32 and the coefficient c = -ln(1 - a) in Q32", "[path]") {
    // a = 0.5 is exactly 2^31 in Q32, and 0.999 rounds to 4290672329 (0.999 x 2^32 = 4290672328.704).
    REQUIRE(lp::layer_transparency_q32(0.5) == (std::uint64_t(1) << 31));
    REQUIRE(lp::layer_transparency_q32(0.999) == 4290672329u);
    REQUIRE(lp::layer_transparency_q32(1.0) == 4290672329u);
    // c for a = 0.5 is ln 2 in Q32: ln_q32(2^31) is -ln 2 with no series term, so the value is exact (2977044472).
    REQUIRE(lp::layer_coefficient_q32(std::uint64_t(1) << 31) == 2977044472u);
    // c for a = 0.001 is 0.0010005003, about 4297116 units of 2^-32, within the bound of the log.
    const double c = -std::log1p(-0.001) * 4294967296.0;
    const double got = static_cast<double>(lp::layer_coefficient_q32(lp::layer_transparency_q32(0.001)));
    REQUIRE(std::fabs(got - c) <= 40.0);
}

TEST_CASE("path canvas: the Q8 layer count is saturated at the count of the transmittance 1/255", "[path]") {
    // The largest count is the count of black (T = 1/255), so no target exceeds it.
    for (std::uint32_t l = 0; l <= 255; ++l)
        REQUIRE(lp::luma_layers_q8(0.5, false)[l] <= lp::max_layers_q8(0.5));
    REQUIRE(lp::luma_layers_q8(0.5, true)[0] == lp::max_layers_q8(0.5));
}

TEST_CASE("path canvas: manual inversion and brightness are applied once, before the layers", "[path]") {
    SECTION("brightness and inversion give black: the most layers") {
        // A black target with brightness +100 becomes white, then the manual inversion makes it black again.
        const std::uint8_t luma = adjusted_luma(0, 0, 0, 100.0, LOOMORA_IMAGE_ADJ_INVERT);
        REQUIRE(luma == 0);
        REQUIRE(lp::luma_layers_q8(0.5, false)[luma] == lp::max_layers_q8(0.5));
    }
    SECTION("inversion alone: a black target becomes white, so no layer") {
        // Without the brightness step the inversion gives 255, which shows that the step above was applied.
        const std::uint8_t luma = adjusted_luma(0, 0, 0, 0.0, LOOMORA_IMAGE_ADJ_INVERT);
        REQUIRE(luma == 255);
        REQUIRE(lp::luma_layers_q8(0.5, false)[luma] == 0);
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

TEST_CASE("path canvas: the convex hull of the nails is counter-clockwise and drops the inner points", "[path]") {
    const lp::Point nails[] = {{0, 0}, {1000, 0}, {500, 500}, {1000, 1000}, {0, 1000}, {500, 0}};
    const lp::Polygon hull = lp::convex_hull(lp::Polygon(nails, nails + 6));
    // Counter-clockwise from the lowest, then leftmost, point; the point (500, 500) is inside and (500, 0) lies on an
    // edge, so both are dropped.
    const lp::Point expected[] = {{0, 0}, {1000, 0}, {1000, 1000}, {0, 1000}};
    REQUIRE(hull.size() == 4u);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(hull[i].x == expected[i].x);
        CHECK(hull[i].y == expected[i].y);
    }
}

TEST_CASE("path canvas: the hull of collinear nails is their two end points", "[path]") {
    const lp::Point nails[] = {{0, 0}, {500, 0}, {1000, 0}};
    CHECK(lp::convex_hull(lp::Polygon(nails, nails + 3)).size() == 2u);
}

TEST_CASE("path canvas: the nail outline mask holds the centres inside and within half a string", "[path]") {
    // Nails at the corners of the square 200..800 um, string diameter 100 um: a centre counts when it is inside the
    // square, or at most 50 um from one of its edges (half a string). The centre (150, 150) is 70 um from the corner.
    const lp::Point nails[] = {{200, 200}, {800, 200}, {800, 800}, {200, 800}};
    // A 10 by 10 grid of 100 um pixels from the origin: the centres are 50, 150, ..., 950 on both axes.
    const lp::Grid grid = {0, 0, 100, 10, 10};
    const std::vector<bool> mask = lp::outline_mask(std::vector<lp::Point>(nails, nails + 4), 100, grid);
    REQUIRE(mask.size() == 100u);

    // Inside: the centres 250 to 750 on both axes, 6 by 6 = 36. On the edges: 6 centres on each of the four sides
    // (150 or 850 on one axis, 250 to 750 on the other), 24. Total 60.
    std::size_t count = 0;
    for (std::size_t i = 0; i < mask.size(); ++i)
        if (mask[i])
            ++count;
    REQUIRE(count == 60u);

    CHECK(mask[2 * 10 + 2] == true);  // (250, 250): inside
    CHECK(mask[2 * 10 + 1] == true);  // (150, 250): 50 um outside the edge x = 200, on the edge
    CHECK(mask[1 * 10 + 1] == false); // (150, 150): 70 um from the corner
    CHECK(mask[0] == false);          // (50, 50)
    CHECK(mask[9 * 10 + 9] == false); // (950, 950)
}

// The colour model (colour separation): the absorbance of an ink and of a target in each channel,
// in Q32 (canvas.hpp). The expected values are ln 2 and ln 255 times 2^32, written in double
// (allowed in the tests), with a tolerance of 64 units, twice the error of ln_q32 (fixed_math.hpp).

TEST_CASE("path colour: a pure red ink absorbs in green and blue, not in red", "[path][colour]") {
    const std::uint8_t red[3] = {255, 0, 0};
    std::uint64_t d[3] = {1, 1, 1};
    lp::ink_absorbance_q32(red, 0.5, d);
    const double ln2 = std::log(2.0) * 4294967296.0;
    CHECK(d[0] == 0u); // red over white: the red channel of the layer is white, T = 1
    CHECK(std::fabs(static_cast<double>(d[1]) - ln2) <= 64.0);
    CHECK(std::fabs(static_cast<double>(d[2]) - ln2) <= 64.0);
    CHECK(d[1] > d[0]);
    CHECK(d[2] > d[0]);
}

TEST_CASE("path colour: a black ink absorbs -ln(1 - a) in each channel, a white ink nothing",
          "[path][colour]") {
    const std::uint8_t black[3] = {0, 0, 0};
    const std::uint8_t white[3] = {255, 255, 255};
    std::uint64_t d[3] = {1, 1, 1};
    lp::ink_absorbance_q32(black, 0.5, d);
    const double ln2 = std::log(2.0) * 4294967296.0;
    for (int c = 0; c < 3; ++c)
        CHECK(std::fabs(static_cast<double>(d[c]) - ln2) <= 64.0);
    lp::ink_absorbance_q32(white, 0.5, d);
    CHECK(d[0] == 0u);
    CHECK(d[1] == 0u);
    CHECK(d[2] == 0u);
}

TEST_CASE("path colour: a black layer at a = 0.999 is clamped to the transmittance 1/255",
          "[path][colour]") {
    // 1 - a is 0.001 below the floor 1/255, so the layer absorbs ln 255, the largest absorbance of
    // the model.
    const std::uint8_t black[3] = {0, 0, 0};
    std::uint64_t d[3] = {0, 0, 0};
    lp::ink_absorbance_q32(black, 0.999, d);
    const double ln255 = std::log(255.0) * 4294967296.0;
    for (int c = 0; c < 3; ++c)
        CHECK(std::fabs(static_cast<double>(d[c]) - ln255) <= 64.0);
}

TEST_CASE("path colour: the target absorbance of a channel is -ln(channel / 255)",
          "[path][colour]") {
    const double ln255 = std::log(255.0) * 4294967296.0;
    CHECK(lp::target_absorbance_q32(255, false) == 0u);
    // Channel 0 is read as 1: T = 1/255.
    CHECK(std::fabs(static_cast<double>(lp::target_absorbance_q32(0, false)) - ln255) <= 64.0);
    const double half = -std::log(128.0 / 255.0) * 4294967296.0;
    CHECK(std::fabs(static_cast<double>(lp::target_absorbance_q32(128, false)) - half) <= 64.0);
}

TEST_CASE("path colour: a solid shape takes no absorbance from 250 up, a photograph does",
          "[path][colour]") {
    CHECK(lp::target_absorbance_q32(250, true) == 0u);
    CHECK(lp::target_absorbance_q32(255, true) == 0u);
    CHECK(lp::target_absorbance_q32(249, true) > 0u);
    const double at250 = -std::log(250.0 / 255.0) * 4294967296.0;
    CHECK(std::fabs(static_cast<double>(lp::target_absorbance_q32(250, false)) - at250) <= 64.0);
}

TEST_CASE("path canvas: a target pixel is composited over the support colour before its luma", "[path][canvas]") {
    // A transparent pixel is the support colour, so its luma is the luma of the support.
    const std::uint8_t dark[3] = {16, 16, 16};
    const std::uint8_t black[3] = {0, 0, 0};
    const std::uint8_t white[3] = {255, 255, 255};
    const std::uint8_t transparent[4] = {255, 0, 0, 0};
    CHECK(lp::luma_over(transparent, dark) == 16);
    CHECK(lp::luma_over(transparent, white) == 255);
    // Half-transparent white over black: each channel is 255 * 128 / 255 = 128, and the luma of grey 128 is 128.
    const std::uint8_t half_white[4] = {255, 255, 255, 128};
    CHECK(lp::luma_over(half_white, black) == 128);
    CHECK(lp::composite_channel(0, 0, 200) == 200);
    CHECK(lp::composite_channel(255, 255, 7) == 255);
}
