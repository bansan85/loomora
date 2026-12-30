// Containment of the nails of a layout on the outline of its support, shifted by an offset
// (spec 007; contracts/c-api.md, section 1; research D1 and D6). Internal header,
// never installed.
#ifndef LOOMORA_COMPOSITION_FIT_HPP
#define LOOMORA_COMPOSITION_FIT_HPP

#include <cstddef>
#include <vector>

#include "format/model/frame.hpp"
#include "format/model/layout.hpp"

namespace loomora {
namespace composition {

// The index, in `nails`, of the first nail that would leave the support once every nail is shifted
// by (offset_x_mm, offset_y_mm), or nails.size() when every nail fits. `outline` is the closed
// polygon of the support in millimeters, origin at the center of the support; the nails are stored
// relative to that center. A nail fits when its center is inside the outline or at most `tolerance_mm`
// beyond its edge: the center test of the nails-within-frame rule of the format. So a layout that is
// valid on its frame is valid at offset zero, and a layout of the size of its support, whose nails
// touch the edges, fits. The disc of a nail may cross the edge.
std::size_t first_nail_outside(const std::vector<format::model::Point> &outline,
                               const format::model::NailTable &nails, double offset_x_mm,
                               double offset_y_mm, double tolerance_mm);

} // namespace composition
} // namespace loomora

#endif
