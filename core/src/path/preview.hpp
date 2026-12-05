// Path computation, preview (spec 006, FR-008, research D4, D10): the RGBA8 drawing of the string on the support
// colour, in the spool colour, with the longer side at most max_side pixels, rasterised with integer lines. The
// input is the minimal set the drawing needs (the nail and the rotation of each step, the string diameter and the
// frame box), so the drawing does not depend on the job (T051).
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

// One step of the string: the nail, and the rotation of the string on it (geometry.hpp).
struct PreviewVisit {
    PreviewPoint nail;
    Rotation rotation;
};

// What the preview draws. The string joins consecutive steps: between two of them it is the tangent of their nail
// circles (radius nail radius + string_diameter_mm / 2), on the side given by the rotation of each step. `visits`
// holds the steps in order (visits[0] is the start). The frame bounding box fills the drawing; `alpha` is the
// coverage of one layer of string (the opacity of the spool, research D4), 0 to 1. `background_rgb` is the support
// colour: the paper the string is drawn on.
struct PreviewInput {
    std::vector<PreviewVisit> visits;
    double string_diameter_mm;
    double half_width_mm;
    double half_height_mm;
    std::uint8_t spool_rgb[3];
    std::uint8_t background_rgb[3];
    double alpha;
};

// An opaque RGBA8 drawing: width * height * 4 bytes, the top row first.
struct PreviewImage {
    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::uint8_t> rgba;
};

// The drawing with its longer side equal to max_side pixels (at least 1; a zero is taken as 1) and the other side
// rounded. A pixel crossed by k string segments takes k layers of string: the channel is
// background - (1 - (1 - alpha)^k) (background - spool), rounded half up, so one layer of #101010 at alpha 0.6 on a
// white support gives 112. Pixels no segment crosses take the support colour.
PreviewImage make_preview(const PreviewInput &input, std::uint32_t max_side);

// The drawing with exactly `width` by `height` pixels (a zero is taken as 1), the frame box filling it and the same layer
// model as make_preview. The job uses it for its computation size: its canvas at the resolution level.
PreviewImage make_preview_at(const PreviewInput &input, std::uint32_t width, std::uint32_t height);

} // namespace path
} // namespace loomora

#endif
