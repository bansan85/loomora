// The fill rules of the nails wizard (spec 011, contracts/nails-format.md section 2, ADR 0044): the fills an image
// type allows, the fills that read the image, and the reason of a refusal. Values only, no I/O. Internal header,
// never installed.
#ifndef LOOMORA_PLACEMENT_FILL_RULES_HPP
#define LOOMORA_PLACEMENT_FILL_RULES_HPP

namespace loomora {
namespace placement {

// The image a fill reads. kNone is a fill without an image.
enum class ImageKind {
    kPhotograph,  // adjustments.type "photograph"
    kSolidShapes, // adjustments.type "solid_shapes"
    kNone         // no image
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

// True when `fill` is allowed for `image` (contracts/nails-format.md section 2).
bool fill_allowed(ImageKind image, FillKind fill);

// True when `fill` reads the image, so its nails are computed and not stored (edge, density, motif and mesh with
// contours).
bool fill_is_dependent(FillKind fill);

// The reason `fill` is refused for `image`: "a fill needs an image" without an image, "needs a
// photograph" for density on solid shapes, otherwise "needs solid shapes" (the notice of the Nails
// page reads "Motif needs solid shapes"). Returns nullptr when the fill is allowed. The string is a
// literal, never freed.
const char *fill_refusal_reason(ImageKind image, FillKind fill);

} // namespace placement
} // namespace loomora

#endif
