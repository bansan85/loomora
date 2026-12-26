// Polygon geometry of the placement (spec 005, research R4 and R5): arc length of a closed polyline
// or an open one and the even-odd point-in-polygon test, in millimetres, and the rounding of a millimetre
// coordinate to the integer micrometre grid, half away from zero. Only + - * / and sqrt are used:
// no transcendental function (research R4, rule 1). Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_GEOMETRY_HPP
#define LOOMORA_PLACEMENT_GEOMETRY_HPP

#include <cstdint>
#include <vector>

namespace loomora {
namespace placement {

// A point in millimetres, frame convention (spec 002 FR-015: origin at the centre of the bounding
// box, X to the right, Y up).
struct Point {
    double x;
    double y;
};

// A position in integer micrometres, frame convention (research R9). The positions of the nails are
// rounded to it before any distance check (research R4, rule 4).
struct PointUm {
    std::int64_t x;
    std::int64_t y;
};

// A loop of a solid shape in micrometres (ADR 0036), its vertices in order. A closed loop has a
// side from its last vertex back to its first one. An open chain (closed false) has the sides
// between consecutive vertices only, so its arc runs from its first vertex to its last one.
struct ShapeLoop {
    std::vector<PointUm> points;
    bool closed;
};

// Length of the closed polyline in millimetres: the last vertex is joined to the first one. A
// polygon with fewer than two vertices has length 0.
double closed_arc_length(const std::vector<Point> &polygon);

// Length of the open polyline in millimetres: the sum of its segments from the first vertex to the last one,
// with no closing segment. A polyline with fewer than two vertices has length 0.
double open_arc_length(const std::vector<Point> &chain);

// Area of the closed polygon in square millimetres (shoelace formula, the absolute value, so the orientation
// does not matter). A polygon with fewer than three vertices has area 0.
double closed_polygon_area(const std::vector<Point> &polygon);

// Even-odd rule: true when (x, y) is inside the closed polygon, whatever its orientation. A polygon
// with fewer than three vertices contains no point. The result for a point on the boundary is not
// specified.
bool point_in_polygon(double x, double y, const std::vector<Point> &polygon);

// Distance in millimetres from (x, y) to the outline of the closed polygon, the least
// distance to one of its sides. A huge value for a polygon with no side.
double distance_to_contour_mm(double x, double y, const std::vector<Point> &polygon);

// True when the position lies at least min_um micrometres from the outline of the support, measured as
// distance_to_contour_mm. The outline is the support before its clip to a nailing area, so a nailing area that
// shares an edge with the support does not lower the distance. Positions and min_um in micrometres.
bool clear_of_outer_contour(const std::vector<Point> &outline, std::int64_t min_um, const PointUm &p);

// Rounds a coordinate in millimetres to the nearest micrometre, ties away from zero (research R4,
// rule 4): 62.5 um gives 63 and -62.5 um gives -63. The value must be finite and its magnitude in
// micrometres below 2^63; the frame limit of 1,000,000 mm (research R5) is far below that.
std::int64_t round_to_um(double mm);

} // namespace placement
} // namespace loomora

#endif
