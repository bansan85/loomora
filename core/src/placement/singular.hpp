// Singular points of the image for the placement "Along the singular points of the image" (spec 008, T008 to
// T026; research R2 to R4, R9, R10): the detection on a Solid shapes image (flat colours, FR-002b), the detection
// on a Photograph (corners of the edge map, research R3), the selection by strength with the minimum distance
// (FR-006, FR-007), the layout test with the nail kinds (FR-004, FR-005), and the Otsu threshold of the 8-bit
// luminance histogram. The image type comes only from params (image_type), never from the raster. Everything is
// integer arithmetic on the pixel grid, so the same image gives the same points on every platform; the only
// floating-point step is the conversion of a pixel to millimetres and micrometres at the output of the detection.
// Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_SINGULAR_HPP
#define LOOMORA_PLACEMENT_SINGULAR_HPP

#include <cstdint>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/placement.hpp"
#include "placement/raster.hpp"

namespace loomora {
namespace placement {

// Arm of the sharp corner test, in pixels (research R2): a = p[i] - p[i - kCornerArm] and
// b = p[i + kCornerArm] - p[i] along the traced outline. The arm is four pixels so that a staircase of a straight
// edge, whose windows turn by at most 26.6 degrees, is not taken for a corner.
constexpr std::uint32_t kCornerArm = 4;

// Sharp corner angle, in degrees, and its integer test (research R2): the outline turns by at most the angle when
// dot >= 0 and kCornerCos2Den * dot^2 >= kCornerCos2Num * |a|^2 |b|^2, that is cos^2(angle) = 3/4 for 30 degrees.
// A point that fails the test is a sharp corner.
constexpr std::int64_t kCornerAngleDeg = 30;
constexpr std::int64_t kCornerCos2Num = 3;
constexpr std::int64_t kCornerCos2Den = 4;

// A sharp corner ranks above every curvature extremum (FR-007): its strength is kCornerClassBase plus -dot, and the
// strength of an extremum is its turn measure -dot, far below the base (a turn measure is at most 144 with the arms
// of the extremum test).
constexpr std::int64_t kCornerClassBase = 1000000;

// Curvature extrema (research R2): the outline is sampled every kCurveStep pixel steps along the traced chain, and
// the turn is measured over kCurveArm samples on each side of a sample. The smoothing scale is fixed by these two
// constants, not by the image.
constexpr std::uint32_t kCurveStep = 4;
constexpr std::uint32_t kCurveArm = 3;

// Floor of a curvature extremum (research R2): the turn over its arms must be above 15 degrees, tested as
// kCurvatureCos2Den * dot^2 > kCurvatureCos2Num * |a|^2 |b|^2 for dot >= 0 (cos^2(15 degrees) is about 0.9330).
constexpr std::int64_t kCurvatureFloorDeg = 15;
constexpr std::int64_t kCurvatureCos2Num = 933;
constexpr std::int64_t kCurvatureCos2Den = 1000;

// Floor of a Photograph corner (research R3, T025): a candidate needs a response R = 25 det - trace^2 above this value,
// R being computed on the Sobel gradients of the blurred image (gx and gy in -1020 to 1020, sums over 5x5 windows).
// The scale is that of a corner whose two edges step by about 13 grey levels (R about 1e9); a corner of a 160-level
// step gives R about 2e13, a flat or a noisy area gives R below the floor. Fixed as a named constant, not per image.
constexpr std::int64_t kPhotoCornerFloor = 1000000000;

// Where a singular point comes from (the source of the candidate). Fill nails of FR-007a are not singular points.
enum SingularSource {
    kSourceNone = 0,
    kOutlineCorner = 1,    // Solid shapes: sharp corner of the outline
    kOutlineExtremum = 2,  // Solid shapes: curvature extremum of a smooth part of the outline
    kEdgeCorner = 3        // Photograph: corner of the edge map (research R3)
};

// A candidate singular point: integer micrometres in the frame convention, the strength (larger is stronger) and
// the source.
struct SingularPoint {
    std::int64_t x_um;
    std::int64_t y_um;
    std::int64_t strength;
    std::uint32_t source;
};

// A corner of the pixel grid of the raster: x from 0 to the width, y from 0 to the height, row 0 at the top.
struct PixelPoint {
    std::int32_t x;
    std::int32_t y;
};

// One traced piece of the outline of the shape (research R2): a closed loop (an outer contour or a hole) or an open
// chain that meets the image border, which is not traced. The points are in order along the outline.
struct Outline {
    std::vector<PixelPoint> points;
    bool closed;
};

// The sharp corners of a pixel outline: the points that pass the corner test of solid_singular_candidates, in the order
// of the outline. A run of corners within kCornerArm pixels keeps its strongest point. A closed outline is tested all
// round. An open chain is tested only at the points that have kCornerArm points on each side inside the chain.
std::vector<PixelPoint> sharp_corners(const Outline &outline);

// The frame of a raster laid over the layout frame (research R3): the pixel corner (x, y) lies at
// centre_x - width / 2 + x * (width / columns) on X and at centre_y + height / 2 - y * (height / rows) on Y, in
// millimetres, frame convention.
struct RasterFrame {
    std::uint32_t columns;
    std::uint32_t rows;
    double centre_x_mm;
    double centre_y_mm;
    double width_mm;
    double height_mm;
};

// The millimetre position of a pixel corner in the frame.
Point corner_mm(const RasterFrame &frame, const PixelPoint &corner);

// The Otsu threshold of the 8-bit luminance histogram (research R2, R10): the value t in 1 to 255 that maximises the
// between-class variance of the classes "luma < t" and "luma >= t", the smallest t when several are best. The
// maximisation is exact: the criterion (S0 N - S N0)^2 / (N0 N1) is compared with 32-bit limbs, no rounding. An
// image with one value only (no split) gives 128.
std::uint32_t otsu_threshold(const std::vector<std::uint8_t> &luma);

// The black-and-white conversion at a threshold: 255 where luma >= threshold, 0 elsewhere.
std::vector<std::uint8_t> binarize(const std::vector<std::uint8_t> &luma, std::uint32_t threshold);

// The outlines of the shape of a Solid shapes raster (research R2, FR-002b): the background is the class (luma at or
// above the Otsu threshold, or below it) that covers the image border, the shape is the other class, and the
// outlines are traced on the pixel grid between the shape and the background pixels. The image border is not
// traced: a shape that meets it gives open chains. A uniform image gives no outline.
std::vector<Outline> trace_solid_outlines(const Raster &raster);

// The outlines of the shape of a raster at a black-and-white threshold (research R10): 255 where luma >= threshold is
// one class, the other class is the shape or the background as trace_solid_outlines decides (the class covering the
// image border is the background). The fill outline of a Photograph uses it with edge.black_white_threshold, or the
// Otsu value when the member is absent. A raster that is not valid gives no outline.
std::vector<Outline> trace_threshold_outlines(const Raster &raster, std::uint32_t threshold);

// The shape mask of a raster at a black-and-white threshold (ADR 0036): 1 for a pixel of the shape, 0 for a pixel of the
// background, row-major, with the classes of trace_threshold_outlines (the background is the class covering the image
// border). Empty for a raster that is not valid. The outlines are the sides between the two classes.
std::vector<std::uint8_t> shape_mask(const Raster &raster, std::uint32_t threshold);

// The shape mask of a Solid shapes image, at its Otsu threshold, as trace_solid_outlines traces it (ADR 0036).
std::vector<std::uint8_t> solid_shape_mask(const Raster &raster);

// The candidate singular points of the outlines of a Solid shapes image (research R2): the sharp corners (arm
// kCornerArm, the strength -dot, the corners of one run of a turn kept once, the strongest), then the curvature
// extrema of the closed loops and the open chains (sampled every kCurveStep steps, turn over kCurveArm samples, local
// maxima above the floor), those within kCornerArm pixels of a corner dropped. The points are in micrometres.
std::vector<SingularPoint> solid_singular_candidates(const std::vector<Outline> &outlines,
                                                     const RasterFrame &frame);

// The candidate singular points of a Photograph (research R3, FR-002): the pixels set in `edges` (the edge map of the
// chosen detector, edge_map of edges.hpp, which is the only source of candidates) whose response R = 25 det - trace^2
// is above kPhotoCornerFloor and the largest of its 5x5 window; an equal response keeps the first pixel in raster
// order. det and trace come from the 5x5 sums of the products of the Sobel gradients of the blurred image. The
// strength is R, and the points are the pixel centres, in micrometres. `edges` holds width times height values.
std::vector<SingularPoint> photograph_singular_candidates(const Raster &raster, const std::vector<std::uint8_t> &edges,
                                                          const RasterFrame &frame);

// The outline of a closed loop in millimetres, for the fill of FR-007a (place_on_contour of outline.hpp).
std::vector<Point> outline_polygon(const Outline &outline, const RasterFrame &frame);

// The loops of the outline fill (FR-007a, FR-002b): a closed outline as it is. An open chain whose
// two ends lie on the image border is closed along its walk on the border (the shorter one, the
// clockwise one on a tie) when every pixel of the walk belongs to the shape. `shape` is the shape
// mask of the raster the outlines were traced from (shape_mask: width times height values,
// row-major). The other chains are left out, and so is every chain when `shape` has another size.
// The singular points keep the traced outlines.
std::vector<Outline> closed_fill_outlines(const std::vector<Outline> &outlines,
                                          const std::vector<std::uint8_t> &shape,
                                          std::uint32_t width, std::uint32_t height);

// The selection (research R4, FR-006, FR-007): the candidates sorted by strength, largest first, ties by reading order
// (the top row first, then the left column, as in the image),
// and each kept when its squared distance to every kept point is at least the squared minimum distance, until count
// points are kept. The input is not sorted by the caller.
std::vector<SingularPoint> select_singular(std::vector<SingularPoint> candidates, std::int64_t min_distance_um,
                                           std::uint32_t count);

// The distance, in millimetres, under which a point lies on a contour: one micrometre, the rounding
// of a node of the mesh (delaunay_refine.cpp). A point on the outer contour within it has the kind
// kKindBoundary with layout_kind.
constexpr double kOnContourMm = 1.0e-3;

// The nail kind of a point of the layout, in micrometres (research R5, FR-004, FR-005):
// kKindBoundary when the point lies within the contour tolerance of the outer contour,
// kKindExclusionBoundary when it lies within it of an exclusion contour, kKindInterior otherwise.
// The contour tolerance is half_pixel_mm, or kOnContourMm when that is larger. The singular points
// pass half a raster pixel. The mesh passes half its grid spacing, since a support has no raster
// (mesh_band_mm). A point outside the outer contour, or strictly inside an exclusion zone, is not
// in the layout and gives 0.
std::uint32_t layout_kind(const Geometry &geometry, double half_pixel_mm, std::int64_t x_um, std::int64_t y_um);

} // namespace placement
} // namespace loomora

#endif
