#include "composition/fit.hpp"

#include "format/validate/geometry.hpp"

namespace loomora {
namespace composition {

namespace {

// Whether the nail centered at (x, y) fits: the center is inside the outline, or at most `tolerance`
// beyond its edge. This is the center test of the nails-within-frame rule of the format; the disc of
// the nail may cross the edge. The outline is a Polygon of the format validator: contains() is the
// even-odd test, near_boundary() the distance from the center to the closest edge.
bool nail_fits(const format::Polygon &outline, double x, double y, double tolerance) {
    return outline.contains(x, y) || outline.near_boundary(x, y, tolerance);
}

} // namespace

std::size_t first_nail_outside(const std::vector<format::model::Point> &outline,
                               const format::model::NailTable &nails, double offset_x_mm,
                               double offset_y_mm, double tolerance_mm) {
    const format::Polygon polygon(outline);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const double x = nails.x[i] + offset_x_mm;
        const double y = nails.y[i] + offset_y_mm;
        if (!nail_fits(polygon, x, y, tolerance_mm))
            return i;
    }
    return nails.size();
}

} // namespace composition
} // namespace loomora
