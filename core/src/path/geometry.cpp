// Path computation, geometry (spec 006): see geometry.hpp.
//
// Positions and radii are integer micrometres; the tangent points and the tangent lengths are computed in double
// and rounded to whole micrometres (research D3). Only <cmath> is used.
#include "path/geometry.hpp"

#include <cmath>

namespace loomora {
namespace path {

namespace {

const double kPi = 3.14159265358979323846;
const double kTwoPi = 2.0 * kPi;

// Rounds half away from zero (research D3). `value` is finite and its magnitude fits in int64.
std::int64_t round_half_away(double value) {
    const double magnitude = std::fabs(value);
    double whole = std::floor(magnitude);
    // The fraction of a double is exact, so this test is exact too (no 0.5 + x rounding).
    if (magnitude - whole >= 0.5)
        whole += 1.0;
    const std::int64_t rounded = static_cast<std::int64_t>(whole);
    return value < 0.0 ? -rounded : rounded;
}

} // namespace

std::int64_t mm_to_um(double mm) { return round_half_away(mm * 1000.0); }

bool tangent(const Circle &from, Rotation from_rotation, const Circle &to, Rotation to_rotation, Tangent &out) {
    // Equal rotations give the external tangents, different rotations the internal ones (research D5, requirements
    // section 6.2).
    const bool external = from_rotation == to_rotation;

    const double dx = static_cast<double>(to.centre.x - from.centre.x);
    const double dy = static_cast<double>(to.centre.y - from.centre.y);
    const double r1 = static_cast<double>(from.radius);
    const double r2 = static_cast<double>(to.radius);
    const double d2 = dx * dx + dy * dy;

    // Unit normal m of the tangent line at the departure point: m . u = s / D with s = r1 - r2 (external) or
    // r1 + r2 (internal), and the sine of the tangent angle h = +L / D for a clockwise departure, -L / D for a
    // counter-clockwise one, where L is the tangent length. A tangent exists only when L^2 = D^2 - s^2 is positive:
    // an internal tangent needs the centres farther apart than the sum of the radii (research D5).
    const double s = external ? r1 - r2 : r1 + r2;
    const double length2 = d2 - s * s;
    if (!(length2 > 0.0))
        return false;

    const double dist = std::sqrt(d2);
    const double ux = dx / dist;
    const double uy = dy / dist;
    const double k = s / dist;
    const double h = (from_rotation == kClockwise ? 1.0 : -1.0) * std::sqrt(length2) / dist;
    const double mx = k * ux - h * uy;
    const double my = k * uy + h * ux;

    // The string leaves the first circle at c1 + r1 m. It reaches the second circle at c2 + r2 m (external, same
    // normal) or at c2 - r2 m (internal, opposite normal).
    const double sign2 = external ? 1.0 : -1.0;
    out.leave.x = from.centre.x + round_half_away(r1 * mx);
    out.leave.y = from.centre.y + round_half_away(r1 * my);
    out.arrive.x = to.centre.x + round_half_away(sign2 * r2 * mx);
    out.arrive.y = to.centre.y + round_half_away(sign2 * r2 * my);
    out.length_um = round_half_away(std::sqrt(length2));
    return true;
}

double arc_angle(const Point &centre, const Point &arrival, const Point &departure, Rotation rotation) {
    const double ax = static_cast<double>(arrival.x - centre.x);
    const double ay = static_cast<double>(arrival.y - centre.y);
    const double bx = static_cast<double>(departure.x - centre.x);
    const double by = static_cast<double>(departure.y - centre.y);

    // The counter-clockwise angle from the arrival direction to the departure direction, in [0, 2 pi).
    double turn = std::atan2(ax * by - ay * bx, ax * bx + ay * by);
    if (turn < 0.0)
        turn += kTwoPi;
    if (turn >= kTwoPi)
        turn -= kTwoPi;

    // Clockwise is the complement, and a zero sweep stays zero (the range is [0, 2 pi)).
    if (rotation == kClockwise && turn > 0.0)
        turn = kTwoPi - turn;
    return turn;
}

double point_segment_distance(const Point &p, const Point &a, const Point &b) {
    const double px = static_cast<double>(p.x - a.x);
    const double py = static_cast<double>(p.y - a.y);
    const double vx = static_cast<double>(b.x - a.x);
    const double vy = static_cast<double>(b.y - a.y);
    const double len2 = vx * vx + vy * vy;

    // Parameter of the closest point on the segment, clamped to the segment.
    double t = 0.0;
    if (len2 > 0.0) {
        t = (px * vx + py * vy) / len2;
        if (t < 0.0)
            t = 0.0;
        else if (t > 1.0)
            t = 1.0;
    }
    const double ex = px - t * vx;
    const double ey = py - t * vy;
    return std::sqrt(ex * ex + ey * ey);
}

bool within_segment(const Point &p, const Point &a, const Point &b, std::int64_t reach) {
    return point_segment_distance(p, a, b) <= static_cast<double>(reach + kMarginUm);
}

} // namespace path
} // namespace loomora
