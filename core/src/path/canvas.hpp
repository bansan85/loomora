// Path computation, canvas (spec 006): the canvas size per resolution level, the RGBA8 to luma conversion,
// the box resampling, the darkness with its contrast, the Q16 fixed point and the region mask of the frame
// (research D2, D9). The declarations used by the path tests are here; the definitions come with the
// implementation (T037).
#ifndef LOOMORA_PATH_CANVAS_HPP
#define LOOMORA_PATH_CANVAS_HPP

#include <cstdint>
#include <string>
#include <vector>

#include "path/geometry.hpp"

namespace loomora {
namespace path {

// Resolution level (requirements §6.1, research D2): 1, 2 and 0.5 pixels per string diameter.
enum Resolution { kStandard, kHighQuality, kLowMemory };

// Canvas size in pixels, and the pixel size in micrometres (pixel = string diameter / pixels per string).
struct CanvasSize {
    std::uint32_t nx;
    std::uint32_t ny;
    std::int64_t pixel_um;
};

// Canvas of a frame bounding box of width_um by height_um micrometres: Nx = ceil(width / pixel), likewise Ny
// (research D2, data-model "Memory estimate").
CanvasSize canvas_size(std::int64_t width_um, std::int64_t height_um, std::int64_t string_diameter_um,
                       Resolution level);

// Box resampling of an 8-bit plane of sw by sh pixels to dw by dh pixels: each target pixel is the mean of the
// source pixels it covers (research D2).
std::vector<std::uint8_t> box_resample(const std::vector<std::uint8_t> &src, std::uint32_t sw, std::uint32_t sh,
                                       std::uint32_t dw, std::uint32_t dh);

// A rectangle of a picture in pixels: its top-left corner (x, y) and its size (w, h).
struct PictureWindow {
    std::uint32_t x;
    std::uint32_t y;
    std::uint32_t w;
    std::uint32_t h;
};

// The part of a picture of tw by th pixels that fills a frame box of width_um by height_um micrometres without
// distortion: the largest rectangle of the box's proportions, centred on the picture. The rest of the picture lies
// outside the box, and is ignored as the parts outside the support are. Each side is at least 1 pixel.
PictureWindow frame_window(std::uint32_t tw, std::uint32_t th, std::int64_t width_um, std::int64_t height_um);

// Luma of an RGBA8 pixel (research D2): the integer weights of the grayscale adjustment of the image operations
// (LOOMORA_IMAGE_ADJ_GRAYSCALE): (2126 r + 7152 g + 722 b + 5000) / 10000.
std::uint8_t luma_of(std::uint8_t r, std::uint8_t g, std::uint8_t b);

// The support colour: the RGB of frame.background ("#rrggbb"). A text that is not that form gives white (the frame is
// validated by the caller). The support is the paper of the drawing: the canvas colour (research D2, requirements
// §4.2).
void background_rgb_of(const std::string &background, std::uint8_t rgb[3]);

// Darkness of an 8-bit luma L in Q16 (1.0 = 65536) on a support of luma Lbg (research D2), the darkness being the
// distance from the paper, relative to the room left on that side of the scale:
//   - L < Lbg (the target is darker than the support): darkness = (Lbg - L) / Lbg;
//   - L >= Lbg (the target is lighter): darkness = (L - Lbg) / (255 - Lbg), and 0 when L = 255 = Lbg.
// A target as light as the support is blank, and the darkness is never above 1. For a white support (Lbg = 255) it
// is 1 - L / 255; for a black one (Lbg = 0) it is L / 255. Lbg is the luma_of of the support colour.
std::int32_t darkness_q16(std::uint8_t luma, std::uint8_t background_luma);

// Transmittance T of an 8-bit adjusted luma L (the layer model): the share of the paper (the support colour) that must
// stay visible through the string. A photograph: T = L / 255. A solid shape (`solid`): a clean white is fully
// transparent, so T = 1 from L = 250, else L / 255. T is clamped to [1/255, 1], so that black is not infinitely opaque.
double transmittance_of(std::uint8_t luma, bool solid);

// Number of string layers a pixel needs, k = ln(T) / ln(1 - a), in Q16 (1.0 = 65536, rounded half up), for a target
// transmittance T in (0, 1] and the transparency a of one layer in (0, 1]. T = 1 gives 0, and k grows as T falls. a is
// clamped to 0.999 first: at a = 1 a layer holds nothing and ln(1 - a) is undefined. ln(1 - a) is computed as
// log1p(-a), so a small a keeps its precision. A count above 2^50 (Q16) is saturated, so that the conversion is defined.
std::int64_t layers_q16(double transmittance, double transparency);

// Contrast of a Q16 darkness with the page value p (-100 to 100, research D2): d' = clamp(0.5 + c (d - 0.5), 0,
// 1) with the multiplier c = 1 + p / 100, the result in Q16.
std::int32_t contrast_q16(std::int32_t darkness, std::int32_t contrast);

// A closed polygon in integer micrometres (the first point is not repeated), and a region as the polygon library
// returns it: outer contours and holes, filled with the nonzero rule (research D2, D17).
typedef std::vector<Point> Polygon;
typedef std::vector<Polygon> Region;

// The allowed region of a frame: the outline minus the exclusions, computed with the Clipper2 difference of the
// port (research D2, D6).
Region allowed_region(const Polygon &outline, const Region &exclusions);

// The grid of a canvas: the position of the top-left corner of pixel (0, 0) in micrometres, the pixel size, and
// the size in pixels. The centre of pixel (x, y) is at (left + (x + 1/2) pixel, top + (y + 1/2) pixel).
struct Grid {
    std::int64_t left_um;
    std::int64_t top_um;
    std::int64_t pixel_um;
    std::uint32_t nx;
    std::uint32_t ny;
};

// The mask of a region on a grid (research D2): true where the pixel centre lies inside the region, found by a
// scanline fill. The result has nx * ny entries, row by row: index y * nx + x.
std::vector<bool> region_mask(const Region &region, const Grid &grid);

} // namespace path
} // namespace loomora

#endif
