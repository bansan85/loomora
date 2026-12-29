// Path computation, preview (spec 006, FR-008, research D4, D10): the RGBA8 drawing of the string on the support
// colour, in the spool colour, over the nails in grey, with the longer side at most max_side pixels, rasterised with
// integer lines. The input is the minimal set the drawing needs (the nail and the rotation of each step, the nails,
// the string diameter and the frame box), so the drawing does not depend on the job (T051).
#ifndef LOOMORA_PATH_PREVIEW_HPP
#define LOOMORA_PATH_PREVIEW_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include "path/geometry.hpp"

namespace loomora {
namespace path {

// A nail in millimetres: the frame centre is the origin, X to the right, Y up (requirements §4). The radius is half
// the nail diameter.
struct PreviewPoint {
    double x;
    double y;
    double radius;
};

// One step of the string: the nail, the rotation of the string on it (geometry.hpp), and the spool that draws it: its
// index in PreviewInput::inks (0 with fewer than two inks).
struct PreviewVisit {
    PreviewPoint nail;
    Rotation rotation;
    std::size_t spool = 0;
};

// The colour of one ink, the spool colour of the drawing with two or more spools (PreviewInput::inks).
struct PreviewInk {
    std::uint8_t rgb[3];
};

// What the preview draws. The string joins consecutive steps: between two of them it is the tangent of their nail
// circles (radius nail radius + string_diameter_mm / 2), on the side given by the rotation of each step. `visits`
// holds the steps in order (visits[0] is the start). `nails` holds every nail of the job, each drawn as a disc of its
// radius. Empty means no nail. The frame bounding box fills the drawing; `alpha` is the coverage of one layer of string
// (the opacity of the spool, research D4), 0 to 1. `background_rgb` is the support colour: the paper the drawing starts
// from.
//
// The drawing rule, for each pixel of the grid (see make_preview). A nail is an opaque grey disc, 128 in each channel. A
// pixel is on a nail when its centre lies within the radius of a nail centre. What lies under a string is the nail colour
// on a nail pixel and the support colour elsewhere. Each string layer lets (1 - alpha) of it through: a pixel crossed by
// k layers has the transmittance T = (1 - alpha)^k, and its channel is under * T + spool * (1 - T), rounded half up. A
// pixel that no string and no nail covers keeps the support colour.
//
// With two or more inks (`inks`, one per spool in weaving order), the inks mix per channel instead: a pixel crossed by
// n_s layers of ink s keeps T_c = exp(-sum_s n_s d_s,c) of what lies under it, where d_s,c is the absorbance of one
// layer of ink s in channel c (ink_absorbance_q32, canvas.hpp). The single-ink rule above does not change.
struct PreviewInput {
    std::vector<PreviewVisit> visits;
    std::vector<PreviewPoint> nails;
    double string_diameter_mm;
    double half_width_mm;
    double half_height_mm;
    // The job's canvas in pixels: the grid the strings are drawn on. A drawing smaller than it is the mean of the canvas pixels
    // it covers (make_preview). Zero, or a canvas that is not larger than the drawing, gives the drawing at its own size.
    std::uint32_t canvas_width = 0;
    std::uint32_t canvas_height = 0;
    std::uint8_t spool_rgb[3];
    std::uint8_t background_rgb[3];
    double alpha;
    // The colour of each spool in weaving order. Two or more inks give the mixed drawing. Fewer than two use the
    // single-ink rule with spool_rgb.
    std::vector<PreviewInk> inks;
};

// An opaque RGBA8 drawing: width * height * 4 bytes, the top row first.
struct PreviewImage {
    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::uint8_t> rgba;
};

// One piece of the string in millimetres, in the frame of the support (the centre is the origin, X to the right, Y up):
// from (ax, ay), where the string leaves the effective circle of the first nail, to (bx, by), where it reaches the second.
struct PreviewSegment {
    double ax;
    double ay;
    double bx;
    double by;
    std::size_t spool = 0; // the spool that draws the segment
};

// The string of the drawing: one segment per pair of consecutive visits, in visit order, as PreviewInput defines it. A pair
// without a tangent gives the segment between the two nail centres. Fewer than two visits give no segment.
std::vector<PreviewSegment> string_segments(const PreviewInput &input);

// The drawing with its longer side equal to max_side pixels (at least 1; a zero is taken as 1) and the other side
// rounded. Each pixel is the mean of the canvas pixels it covers, so that the strings of a canvas are not stacked on
// a smaller pixel. Over the canvas pixels i that it covers, a channel is
// floor(mean_i(under_i * T_i) + spool * (1 - mean_i(T_i)) + 0.5), with T_i the transmittance of pixel i and under_i
// what lies under it (PreviewInput). A canvas not larger than the drawing gives the drawing at its own size, where one
// layer of #101010 at alpha 0.6 on a white support gives 112.
PreviewImage make_preview(const PreviewInput &input, std::uint32_t max_side);

// The drawing with exactly `width` by `height` pixels (a zero is taken as 1), the frame box filling it, no averaging: a
// pixel crossed by k segments takes k layers, as make_preview does at its own size. The job uses it for its computation
// size: its canvas at the resolution level.
PreviewImage make_preview_at(const PreviewInput &input, std::uint32_t width, std::uint32_t height);

} // namespace path
} // namespace loomora

#endif
