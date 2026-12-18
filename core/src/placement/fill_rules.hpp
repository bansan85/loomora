// The fill rules of the nails wizard (spec 011, contracts/nails-format.md section 2, ADR 0044): the fills a picture
// type allows, the fills that read the picture, and the reason of a refusal. Values only, no I/O. Internal header,
// never installed.
#ifndef LOOMORA_PLACEMENT_FILL_RULES_HPP
#define LOOMORA_PLACEMENT_FILL_RULES_HPP

namespace loomora {
namespace placement {

// The picture a composition reads. kNone is a fill without composition.
enum class PictureKind {
    kPhotograph,  // adjustments.type "photograph"
    kSolidShapes, // adjustments.type "solid_shapes"
    kNone         // no picture
};

// The fill of a compute_nails object (spec 011, fixed names A). The grid is the mesh without
// contours, so kGrid is nailing area only. kMeshContours is the mesh with contours, the grid
// following the contours.
enum class FillKind {
    kOutline,
    kGrid,
    kEdge,
    kDensity,
    kMotif,
    kMeshContours
};

// True when `fill` is allowed for `picture` (contracts/nails-format.md section 2).
bool fill_allowed(PictureKind picture, FillKind fill);

// True when `fill` reads the picture, so its nails are computed and not stored (edge, density, motif and mesh with
// contours).
bool fill_is_dependent(FillKind fill);

// The reason `fill` is refused for `picture`: "a fill needs a picture" without a picture, otherwise "needs solid
// shapes" (the notice of the Nails page reads "Motif needs solid shapes"). Returns nullptr when the fill is allowed.
// The string is a literal, never freed.
const char *fill_refusal_reason(PictureKind picture, FillKind fill);

} // namespace placement
} // namespace loomora

#endif
