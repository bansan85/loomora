#include "placement/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace loomora {
namespace placement {

namespace {

// Sum of the lengths of the first `segments` segments, in order: segment i runs from polygon[i] to
// polygon[(i + 1) % n].
double sum_of_segments(const std::vector<Point> &polygon, std::size_t segments) {
    const std::size_t n = polygon.size();
    double total = 0.0;
    for (std::size_t i = 0; i < segments; ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % n];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        total += std::sqrt(dx * dx + dy * dy);
    }
    return total;
}

} // namespace

double closed_arc_length(const std::vector<Point> &polygon) {
    if (polygon.size() < 2)
        return 0.0;
    return sum_of_segments(polygon, polygon.size());
}

double open_arc_length(const std::vector<Point> &chain) {
    if (chain.size() < 2)
        return 0.0;
    return sum_of_segments(chain, chain.size() - 1);
}

double closed_polygon_area(const std::vector<Point> &polygon) {
    const std::size_t n = polygon.size();
    if (n < 3)
        return 0.0;
    double twice = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % n];
        twice += a.x * b.y - b.x * a.y;
    }
    return std::fabs(twice) / 2.0;
}

bool point_in_polygon(double x, double y, const std::vector<Point> &polygon) {
    const std::size_t n = polygon.size();
    if (n < 3)
        return false;
    // Crossing count with the half-open rule: an edge counts when its ends lie on different sides
    // of the horizontal line through y, so a vertex on that line is counted once. The two ends then
    // differ in y, so the division never divides by zero.
    bool inside = false;
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const Point &a = polygon[i];
        const Point &b = polygon[j];
        if ((a.y > y) != (b.y > y)) {
            const double x_cross = (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x;
            if (x < x_cross)
                inside = !inside;
        }
    }
    return inside;
}

double distance_to_contour_mm(double x, double y, const std::vector<Point> &polygon) {
    double best = 1.0e30;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % polygon.size()];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len2 = dx * dx + dy * dy;
        double t = len2 > 0.0 ? ((x - a.x) * dx + (y - a.y) * dy) / len2 : 0.0;
        t = std::max(0.0, std::min(1.0, t));
        const double px = a.x + t * dx - x;
        const double py = a.y + t * dy - y;
        best = std::min(best, px * px + py * py);
    }
    return best < 1.0e30 ? std::sqrt(best) : best;
}

bool clear_of_outer_contour(const std::vector<Point> &outline, std::int64_t min_um, const PointUm &p) {
    const double x_mm = static_cast<double>(p.x) / 1000.0;
    const double y_mm = static_cast<double>(p.y) / 1000.0;
    const double distance_um = 1000.0 * distance_to_contour_mm(x_mm, y_mm, outline);
    return distance_um >= static_cast<double>(min_um);
}

std::int64_t round_to_um(double mm) {
    // The scaled value is exact in the cases of the tests (halves of a micrometre are binary
    // fractions). Truncation of a non-negative value is the floor, and the fraction left after it
    // is exact, so the comparison with one half is exact too.
    const double scaled = mm * 1000.0;
    const bool negative = scaled < 0.0;
    const double magnitude = negative ? -scaled : scaled;
    std::int64_t whole = static_cast<std::int64_t>(magnitude);
    const double fraction = magnitude - static_cast<double>(whole);
    if (fraction >= 0.5)
        ++whole;
    return negative ? -whole : whole;
}

} // namespace placement
} // namespace loomora
