// The solid shapes of a picture (spec 010, research R-04), shared by the vector run (path/job.cpp) and the motif
// method of Compute nails (c_api_placement.cpp): the dark pixels of an adjusted luma raster traced as outer rings and
// holes in integer micrometres. One tracer, so that the run and the placement see the same shapes. Internal header,
// never installed.
#ifndef LOOMORA_PATH_PICTURE_SHAPES_HPP
#define LOOMORA_PATH_PICTURE_SHAPES_HPP

#include <cstdint>
#include <vector>

#include "path/canvas.hpp"
#include "placement/motif.hpp"

namespace loomora {
namespace path {

// One solid component of the picture: an outer ring, counter-clockwise, and its holes, clockwise. Every point is in
// integer micrometres in the frame (origin at the centre, X right, Y up).
struct VectorShape {
    Polygon outer;
    std::vector<Polygon> holes;
};

// Crossing test of the point (x, y) against a closed ring.
bool inside_ring(const Polygon &ring, double x, double y);

// The solid shapes of the picture (research R-04): the dark pixels of the adjusted luma (luma below 128, row 0 at the
// bottom, w by h pixels laid over the frame box), as outer rings and holes. The sides between a dark pixel and a light
// one are walked with the dark pixel on the left, so an outer ring is counter-clockwise and a hole is clockwise. At a
// vertex where two dark pixels touch by a corner, the walk turns left first, so such pixels are two shapes (4
// connectivity). Collinear points are dropped. A hole belongs to the smallest outer ring that holds it. The order of
// the shapes is the order of the lowest, then leftmost, vertex of their rings, so the result is deterministic. The
// box is width_um by height_um and its lower left corner is (origin_x, origin_y), in micrometres. Returns no shape
// when w or h is 0 or luma does not hold w * h values.
std::vector<VectorShape> trace_shapes(const std::vector<std::uint8_t> &luma, std::uint32_t w, std::uint32_t h,
                                      std::int64_t width_um, std::int64_t height_um, std::int64_t origin_x,
                                      std::int64_t origin_y);

// A shape of the picture in millimetres, as placement::place_motif reads it: the rings divided by 1000.
placement::SolidShape solid_shape_of(const VectorShape &shape);

} // namespace path
} // namespace loomora

#endif
