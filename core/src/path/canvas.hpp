// Path computation, canvas (spec 006): the canvas size per resolution level, the RGBA8 to luma conversion,
// the box resampling, the support colour, the string layers each pixel needs (the layer model of ADR 0039, in
// integers) the region mask of the frame and the outline mask of the nails (research D2, D9).
// The declarations used by the path tests are here; the definitions come with the implementation (T037).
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

// A rectangle of an image in pixels: its top-left corner (x, y) and its size (w, h).
struct ImageWindow {
    std::uint32_t x;
    std::uint32_t y;
    std::uint32_t w;
    std::uint32_t h;
};

// The part of an image of tw by th pixels that fills a frame box of width_um by height_um micrometres without
// distortion: the largest rectangle of the box's proportions, centred on the image. The rest of the image lies
// outside the box, and is ignored as the parts outside the support are. Each side is at least 1 pixel.
ImageWindow frame_window(std::uint32_t tw, std::uint32_t th, std::int64_t width_um, std::int64_t height_um);

// Luma of an RGBA8 pixel (research D2): the integer weights of the grayscale adjustment of the image operations
// (LOOMORA_IMAGE_ADJ_GRAYSCALE): (2126 r + 7152 g + 722 b + 5000) / 10000.
std::uint8_t luma_of(std::uint8_t r, std::uint8_t g, std::uint8_t b);

// One channel over the support colour (straight alpha): c a / 255 + b (255 - a) / 255, rounded to the nearest integer,
// where c is the channel of the pixel, a its alpha and b the channel of the support.
std::uint8_t composite_channel(std::uint8_t c, std::uint8_t alpha, std::uint8_t background);

// Luma of an RGBA8 pixel over the support colour (straight alpha, 4 bytes read): each channel is composite_channel over
// background[k], then luma_of. A transparent pixel is the support colour. Pre: background has three values.
std::uint8_t luma_over(const std::uint8_t *rgba, const std::uint8_t background[3]);

// The support colour: the RGB of frame.background ("#rrggbb"). A text that is not that form gives white (the frame is
// validated by the caller). The support is the paper of the drawing: the canvas colour (research D2, requirements
// §4.2).
void background_rgb_of(const std::string &background, std::uint8_t rgb[3]);

// Transparency a of one string layer as the layer model uses it (ADR 0039): clamped to [0.001, 0.999]. A value below
// 0.001 is read as 0.001 (the floor of the request, jobs.cpp), and 1 as 0.999 (ln(1 - 1) is undefined).
double layer_transparency(double transparency);

// The transparency a in Q32 (1.0 = 2^32): round(a 2^32) for a = layer_transparency(transparency). This is the one
// conversion of the layer model from double.
std::uint64_t layer_transparency_q32(double transparency);

// The coefficient c = -ln(1 - a) of the layer model in Q32, from a in Q32 (clamped to the range of layer_transparency).
// The transmittance of k units (Q8) is exp(-c k / 256). c is positive; its error is the one of ln_q32 (fixed_math.hpp).
std::uint64_t layer_coefficient_q32(std::uint64_t transparency_q32);

// Number of string layers each adjusted luma needs, for the transparency a: entry L (0 to 255) is the count in Q8
// (1 layer = 256 units), k = round(256 ln(255 / L') / c) with L' = L clamped to [1, 255], so T = L' / 255 and T >= 1/255.
// A solid shape (`solid`) has T = 1, that is 0 layers, from L = 250. The counts are at most max_layers_q8(a). Built once
// per target (256 integer logarithms).
std::vector<std::int64_t> luma_layers_q8(double transparency, bool solid);

// Largest layer count of the layer model at the transparency a, in Q8: the count of black, T = 1/255. Every count is at
// most it, so the sums of the greedy stay bounded (greedy.cpp). At a = 0.01 it is 551 layers, about 141,000 units; at
// a = 0.001 it is 5538 layers, about 1.418e6 units.
std::int64_t max_layers_q8(double transparency);

// Absorbance of one layer of an ink in each channel, Q32: d_c = -ln(tau_c), tau_c = 1 - a (1 -
// rgb_c / 255), the transmittance of a layer over white. tau_c is clamped to [1/255, 1], the floor
// of the luma model. a is clamped by layer_transparency. A white channel gives 0, and a black ink
// gives -ln(1 - a) in every channel (the luma coefficient).
/// @pre absorbance has room for three values.
/// @return absorbance[c] for c = 0 to 2, non-negative.
void ink_absorbance_q32(const std::uint8_t rgb[3], double transparency,
                        std::uint64_t absorbance[3]);

// Target absorbance of one channel of a pixel, Q32: -ln(T), T = channel / 255 with the channel read
// as 1 when it is 0 (T >= 1/255, as luma_layers_q8). A solid shape (`solid`) has T = 1, that is 0,
// from 250 up.
/// @return a value in [0, ln 255] in Q32.
std::uint64_t target_absorbance_q32(std::uint8_t channel, bool solid);

// The residual error of a vector run (FR-011, ADR 0039 point 4): the transmittance error in percent, 100 times the mean
// over the pixels of the shape (mask true) of |T_target - T_reached|, between 0 and 100. target holds the layer count of
// each pixel (Q8, as luma_layers_q8) and residual what is left of it after the strings placed. It uses the error
// code of the photographic run (gap_q32 and percent_q32 of greedy_internal.hpp). The three arrays have the same size,
// row by row, otherwise the result is 0, and a shape with no pixel gives 0. The pixels outside the mask do not count.
double vector_residual_percent(const std::vector<std::int64_t> &target, const std::vector<std::int64_t> &residual,
                               const std::vector<bool> &mask, double transparency);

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

// The convex hull of points in integer micrometres, counter-clockwise from the lowest then leftmost point, without the
// points on its edges. Duplicate points are merged; collinear points give their two end points.
Polygon convex_hull(const std::vector<Point> &points);

// The mask of the outline of the nails (the convex hull of their centres) on a grid: true where the pixel centre lies
// inside the hull or within half a string diameter of one of its edges, the centres a string on the outline can cover.
// The layout is that of region_mask. A hull of fewer than three points has no inside, only its edges.
std::vector<bool> outline_mask(const std::vector<Point> &nails, std::int64_t string_diameter_um, const Grid &grid);

} // namespace path
} // namespace loomora

#endif
