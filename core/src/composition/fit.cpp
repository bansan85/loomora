#include "composition/fit.hpp"

#include "format/validate/geometry.hpp"

namespace loomora {
namespace composition {

namespace {

// Whether a nail of the given radius, centred at (x, y), protrudes from the outline by at most
// `tolerance`. The outline is a Polygon of the format validator: contains() is the even-odd test,
// near_boundary() the distance from the centre to the closest edge.
bool nail_fits(const format::Polygon &outline, double x, double y, double radius,
               double tolerance) {
    if (outline.contains(x, y)) {
        // Inside: the disc crosses the edge by radius - distance, so the centre must be at least
        // radius - tolerance from the edge. A non-positive reach needs no test (the distance is
        // never negative).
        const double reach = radius - tolerance;
        return !(reach > 0.0 && outline.near_boundary(x, y, reach));
    }
    // Outside: the disc crosses the edge by radius + distance, so the centre must be at most
    // tolerance - radius from the edge. A negative bound refuses every outside centre.
    const double reach = tolerance - radius;
    return reach >= 0.0 && outline.near_boundary(x, y, reach);
}

} // namespace

std::size_t first_nail_outside(const std::vector<format::model::Point> &outline,
                               const format::model::NailTable &nails, double offset_x_mm,
                               double offset_y_mm, double tolerance_mm) {
    const format::Polygon polygon(outline);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const double x = nails.x[i] + offset_x_mm;
        const double y = nails.y[i] + offset_y_mm;
        const double radius = nails.diameter[i] / 2.0;
        if (!nail_fits(polygon, x, y, radius, tolerance_mm))
            return i;
    }
    return nails.size();
}

} // namespace composition
} // namespace loomora
