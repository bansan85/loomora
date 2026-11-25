// Path computation, preview (spec 006, FR-008, research D4, D10): the RGBA8 drawing of the string on white, in
// the spool colour, with the longer side at most max_side pixels, rasterised with integer lines. The input is
// the minimal set the drawing needs (the nail of each step and the frame box), so the drawing does not depend on
// the job (T051).
#ifndef LOOMORA_PATH_PREVIEW_HPP
#define LOOMORA_PATH_PREVIEW_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

namespace loomora {
namespace path {

// A nail position in millimetres: the frame centre is the origin, X to the right, Y up (requirements §4).
struct PreviewPoint {
    double x;
    double y;
};

// What the preview draws. The string joins consecutive steps: `visits` holds the nail of each step in order
// (visits[0] is the start). The frame bounding box fills the drawing; `alpha` is the coverage of one layer of
// string (the page transparency, research D4), 0 to 1.
struct PreviewInput {
    std::vector<PreviewPoint> visits;
    double half_width_mm;
    double half_height_mm;
    std::uint8_t spool_rgb[3];
    double alpha;
};

// An opaque RGBA8 drawing: width * height * 4 bytes, the top row first.
struct PreviewImage {
    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::uint8_t> rgba;
};

// The drawing with its longer side equal to max_side pixels (at least 1; a zero is taken as 1) and the other side
// rounded. A pixel crossed by k chords takes k layers of string: the channel is 255 - (1 - (1 - alpha)^k) (255 -
// spool), rounded half up, so one layer of #101010 at alpha 0.6 gives 112. Pixels no chord crosses are white.
PreviewImage make_preview(const PreviewInput &input, std::uint32_t max_side);

} // namespace path
} // namespace loomora

#endif
