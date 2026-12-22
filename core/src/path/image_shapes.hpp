// The solid shapes of an image (spec 010, research R-04), shared by the vector run and the motif
// fills (path/job.cpp, the motif method of Compute nails in c_api_placement.cpp): the dark pixels
// of an adjusted luma raster traced as outer rings and holes in integer micrometres. One tracer, so
// that the run and the placement see the same shapes. Internal header, never installed.
#ifndef LOOMORA_PATH_IMAGE_SHAPES_HPP
#define LOOMORA_PATH_IMAGE_SHAPES_HPP

#include <cstdint>
#include <vector>

#include "path/canvas.hpp"
#include "placement/motif.hpp"
#include "placement/placement.hpp"

namespace loomora {
namespace path {

// One solid component of the image: an outer ring, counter-clockwise, and its holes, clockwise.
// Every point is in integer micrometres in the frame (origin at the centre, X right, Y up).
struct VectorShape {
    Polygon outer;
    std::vector<Polygon> holes;
};

// Crossing test of the point (x, y) against a closed ring.
bool inside_ring(const Polygon &ring, double x, double y);

// The solid shapes of the image (research R-04): the dark pixels of the adjusted luma (luma below
// 128, row 0 at the bottom, w by h pixels laid over the frame box), as outer rings and holes. The
// sides between a dark pixel and a light one are walked with the dark pixel on the left, so an
// outer ring is counter-clockwise and a hole is clockwise. At a vertex where two dark pixels touch
// by a corner, the walk turns left first, so such pixels are two shapes (4 connectivity). Collinear
// points are dropped. A hole belongs to the smallest outer ring that holds it. The order of the
// shapes is the order of the lowest, then leftmost, vertex of their rings, so the result is
// deterministic. The box is width_um by height_um and its lower left corner is (origin_x,
// origin_y), in micrometres. Returns no shape when w or h is 0 or luma does not hold w * h values.
std::vector<VectorShape> trace_shapes(const std::vector<std::uint8_t> &luma, std::uint32_t w,
                                      std::uint32_t h, std::int64_t width_um,
                                      std::int64_t height_um, std::int64_t origin_x,
                                      std::int64_t origin_y);

// The solid shapes of an image with the sharp corners of their outlines (spec 010, corner nails of
// the motif placement). `shapes` is the result of trace_shapes. The corners are the sharp corners
// of placement/singular.hpp, found on the pixel loops of the same walk before the collinear
// vertices are dropped, so a staircase gives no corner. `outer_corners` holds the corners of the
// outer rings and `hole_corners` those of the holes that belong to a shape, each in the order of
// the rings and along each ring. The points are in micrometres of the frame.
struct TracedImage {
    std::vector<VectorShape> shapes;
    std::vector<Point> outer_corners;
    std::vector<Point> hole_corners;
};

// The shapes of trace_shapes and their corners, from the same arguments.
TracedImage trace_image(const std::vector<std::uint8_t> &luma, std::uint32_t w, std::uint32_t h,
                        std::int64_t width_um, std::int64_t height_um, std::int64_t origin_x,
                        std::int64_t origin_y);

// The solid shapes and corners of a placement geometry, as the motif run reads them. With a raster,
// the raster is traced as trace_image traces it over the frame box of width_mm by height_mm.
// Without one, the outline is the one shape, its exclusions are the holes, and there is no corner.
TracedImage trace_geometry(const placement::Geometry &geometry);

// The corners of a traced image as corner points of a motif run: those of the outer rings, then
// those of the holes.
std::vector<placement::CornerPoint> corner_points_of(const TracedImage &image);

// The shape that holds the point (x, y): inside its outer ring or on it (within 1 um, research
// R-13, K-2), and not inside one of its holes beyond 1 um of the hole's ring. Returns shapes.size()
// when no shape holds it.
std::size_t shape_holding(const std::vector<VectorShape> &shapes, double x, double y);

// The solid shapes of an image as one image in millimetres, as placement::place_motif reads it:
// every outer ring in `outers` and every hole in `holes`, the rings divided by 1000. The image is
// placed as a whole (research R-03, R-07), not shape by shape.
placement::SolidShape solid_image_of(const std::vector<VectorShape> &shapes);

} // namespace path
} // namespace loomora

#endif
