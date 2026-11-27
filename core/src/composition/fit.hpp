// Containment of the nails of a layout on the outline of its support, shifted by the composition
// offset (spec 007, T027; contracts/c-api.md, section 1; research D1 and D6). Internal header,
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
// polygon of the support in millimetres, origin at the centre of the support; the nails are stored
// relative to that centre. A nail of radius r fits when its disc protrudes from the outline by at
// most `tolerance_mm`: its centre is inside and at least r - tolerance_mm from the edge, or its
// centre is outside and at most tolerance_mm - r from the edge. The centre alone is not enough: the
// radius is part of the rule (the validator of the format tests the centre only).
std::size_t first_nail_outside(const std::vector<format::model::Point> &outline,
                               const format::model::NailTable &nails, double offset_x_mm,
                               double offset_y_mm, double tolerance_mm);

} // namespace composition
} // namespace loomora

#endif
