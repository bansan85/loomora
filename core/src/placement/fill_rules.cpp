#include "placement/fill_rules.hpp"

namespace loomora {
namespace placement {

bool fill_is_dependent(FillKind fill) {
    return fill == FillKind::kEdge || fill == FillKind::kDensity || fill == FillKind::kMotif ||
           fill == FillKind::kMeshContours;
}

bool fill_allowed(PictureKind picture, FillKind fill) {
    if (!fill_is_dependent(fill))
        return true;
    switch (picture) {
    case PictureKind::kSolidShapes:
        return true;
    case PictureKind::kPhotograph:
        return fill == FillKind::kEdge || fill == FillKind::kDensity;
    case PictureKind::kNone:
        return false;
    }
    return false;
}

const char *fill_refusal_reason(PictureKind picture, FillKind fill) {
    if (fill_allowed(picture, fill))
        return nullptr;
    return picture == PictureKind::kNone ? "a fill needs a picture" : "the picture is not solid shapes";
}

} // namespace placement
} // namespace loomora
