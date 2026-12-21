#include "placement/fill_rules.hpp"

namespace loomora {
namespace placement {

bool fill_is_dependent(FillKind fill) {
    return fill == FillKind::kEdge || fill == FillKind::kDensity || fill == FillKind::kMotif ||
           fill == FillKind::kMeshContours;
}

bool fill_allowed(ImageKind image, FillKind fill) {
    if (!fill_is_dependent(fill))
        return true;
    switch (image) {
    case ImageKind::kSolidShapes:
        return true;
    case ImageKind::kPhotograph:
        return fill == FillKind::kEdge || fill == FillKind::kDensity;
    case ImageKind::kNone:
        return false;
    }
    return false;
}

const char *fill_refusal_reason(ImageKind image, FillKind fill) {
    if (fill_allowed(image, fill))
        return nullptr;
    return image == ImageKind::kNone ? "a fill needs an image" : "needs solid shapes";
}

} // namespace placement
} // namespace loomora
