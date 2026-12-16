// Path computation, geometry (spec 006): integer micrometre points, the millimetre conversion, the tangents
// of two effective circles, the arc lengths and the point-to-segment distance (research D3, D5, D6). The
// declarations used by the path tests are here; the definitions come with the implementation (T036).
#ifndef LOOMORA_PATH_GEOMETRY_HPP
#define LOOMORA_PATH_GEOMETRY_HPP

#include <cstdint>

namespace loomora {
namespace path {

// A point in integer micrometres (research D3).
struct Point {
    std::int64_t x;
    std::int64_t y;
};

// Winding direction of the string around a nail, read from the nail tip (requirements §6.3).
enum Rotation { kClockwise, kCounterClockwise };

// An effective circle: the nail centre and its winding radius R_nail + e / 2, in micrometres (research D5).
struct Circle {
    Point centre;
    std::int64_t radius;
};

// A tangent from one nail to the next: the point where the string leaves the first circle, the point where it
// reaches the second one, and the tangent length rounded to whole micrometres (research D3, D5).
struct Tangent {
    Point leave;
    Point arrive;
    std::int64_t length_um;
};

// The nearest integer to `value`, halves rounded away from zero (research D3). Precondition: `value` is finite
// and its magnitude fits in int64.
std::int64_t round_half_away(double value);

// Millimetres to micrometres, rounded half away from zero (research D3).
std::int64_t mm_to_um(double mm);

// The tangent of the string that leaves `from` with rotation `from_rotation` and reaches `to` with rotation
// `to_rotation` (research D5): external when the rotations are equal, internal otherwise. Returns false when the
// pair has no such tangent: an internal tangent exists only when the centres are farther apart than the sum of
// the two radii.
bool tangent(const Circle &from, Rotation from_rotation, const Circle &to, Rotation to_rotation, Tangent &out);

// The angle, in radians in [0, 2 pi), swept around `centre` in `rotation` from the arrival point to the departure
// point of the string on that nail (research D5).
double arc_angle(const Point &centre, const Point &arrival, const Point &departure, Rotation rotation);

// The safety margin of the geometric predicates, in micrometres (research D3, D6).
const std::int64_t kMarginUm = 1;

// The distance, in micrometres, from `p` to the segment from `a` to `b`, computed in double (research D3). A
// degenerate segment (a equal to b) gives the distance to that point.
double point_segment_distance(const Point &p, const Point &a, const Point &b);

// True when `p` lies within `reach` micrometres of the segment from `a` to `b`, with the safety margin included: a
// point at a distance up to reach + kMarginUm counts as within (research D3, D6). The test is conservative, so a
// rounding difference cannot admit a segment that a nail or an exclusion should block.
bool within_segment(const Point &p, const Point &a, const Point &b, std::int64_t reach);

} // namespace path
} // namespace loomora

#endif
