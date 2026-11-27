// Edge detection of the edge placement (spec 005, T054; research R6): the integer pipeline on the 8-bit
// luminance raster, with no floating-point operation. A separable 5-tap Gaussian [1 4 6 4 1] (the
// horizontal sums are exact, the vertical pass is shifted by 8 with rounding half up, borders clamped to
// the edge pixel); the Sobel gradients of the blurred picture; the edge strength m = min(255, (|gx| + |gy|)
// >> 2); the Sobel detector, which keeps m where m >= 16 and does not use the thresholds; and the Canny
// detector (non-maximum suppression with integer sectors, hysteresis on m with the low and high thresholds).
// The outline weight of outline.hpp reads the edge map of edge_map(). Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_EDGES_HPP
#define LOOMORA_PLACEMENT_EDGES_HPP

#include <cstdint>
#include <vector>

#include "placement/params.hpp"
#include "placement/raster.hpp"

namespace loomora {
namespace placement {

// The Sobel strengths below this value are dropped (research R6, a documented constant).
constexpr std::uint32_t kSobelEdgeFloor = 16;

// The Sobel gradients of a picture, row-major, row 0 at the top: gx = right - left and gy = bottom - top
// (y grows downwards). Each lies in -1020 to 1020, so 16 bits hold them.
struct Gradients {
    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::int16_t> gx;
    std::vector<std::int16_t> gy;
};

// The horizontal pass of the Gaussian: the exact sums of the five taps, one per pixel (no shift).
std::vector<std::uint32_t> gaussian_horizontal_sums(const std::vector<std::uint8_t> &luma,
                                                    std::uint32_t width, std::uint32_t height);

// The Gaussian blur of a picture: the horizontal sums, then the vertical pass with one shift of 8 and
// rounding half up, (sum + 128) >> 8. Borders are clamped to the edge pixel. A picture of width and
// height pixels (luma holds width times height bytes).
std::vector<std::uint8_t> gaussian_blur(const std::vector<std::uint8_t> &luma, std::uint32_t width,
                                        std::uint32_t height);

// The Sobel gradients of the blurred picture (the Gaussian output, never of the raw picture).
Gradients sobel_gradients(const std::vector<std::uint8_t> &blur, std::uint32_t width, std::uint32_t height);

// The edge strength m = min(255, (|gx| + |gy|) >> 2) of each pixel of the gradients.
std::vector<std::uint8_t> sobel_strength(const Gradients &gradients);

// The Sobel detector: the strength m where m >= kSobelEdgeFloor, 0 elsewhere. It has no threshold.
std::vector<std::uint8_t> sobel_detector_edges(const std::vector<std::uint8_t> &strength);

// Non-maximum suppression of the Canny detector (research R6): 255 where the pixel is kept, 0 elsewhere. A
// pixel is a candidate when m > 0. Its sector is horizontal when 2|gy| < |gx|, vertical when 2|gx| < |gy|,
// and otherwise diagonal, down-right when gx * gy > 0 and up-right when gx * gy < 0. The neighbour on the
// plus side is at +d, d being (1, 0), (0, 1), (1, 1) or (1, -1) for these sectors (x to the right, y down),
// and the other one at -d. The pixel is kept when m >= the neighbour at -d and m > the neighbour at +d. A
// neighbour outside the picture counts as 0.
std::vector<std::uint8_t> non_maximum_suppression(const Gradients &gradients,
                                                  const std::vector<std::uint8_t> &strength);

// The Canny detector: 255 on an edge, 0 elsewhere. A pixel kept by the suppression is strong when m >= high;
// a kept pixel with m >= low is an edge when it is 8-connected to an edge, the growth being breadth-first
// from the strong pixels. The thresholds are 0 to 255, low at most high.
std::vector<std::uint8_t> canny_edges(const Gradients &gradients, const std::vector<std::uint8_t> &strength,
                                      std::uint32_t low, std::uint32_t high);

// The edge map of a raster for the outline weight (research R6): for Sobel, the floored strength (0 to 255,
// the thresholds are not used); for Canny, the hysteresis output (0 or 255). The raster must be valid
// (is_valid_raster); the result holds width times height values, row-major.
std::vector<std::uint8_t> edge_map(const Raster &raster, Detector detector, std::uint32_t low,
                                   std::uint32_t high);

} // namespace placement
} // namespace loomora

#endif
