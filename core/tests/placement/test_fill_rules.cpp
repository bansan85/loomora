// The fill rules of the nails wizard (spec 011, contracts/nails-format.md section 2, ADR 0044): the fills an
// image type allows, the fills that read the image, and the reason of a refusal, in
// core/src/placement/fill_rules.hpp. Written before that code (test first), not run yet.
#include <catch2/catch.hpp>

#include <cstddef>
#include <string>

#include "placement/fill_rules.hpp"

using loomora::placement::fill_allowed;
using loomora::placement::fill_is_dependent;
using loomora::placement::fill_refusal_reason; using loomora::placement::FillKind; using loomora::placement::ImageKind;

namespace {

const ImageKind kImages[] = {ImageKind::kPhotograph, ImageKind::kSolidShapes, ImageKind::kNone};
const FillKind kFills[] = {FillKind::kOutline, FillKind::kInterior, FillKind::kEdge,
                           FillKind::kDensity, FillKind::kMotif,    FillKind::kMeshContours};

} // namespace

TEST_CASE("fill_rules: a photograph allows outline, interior, edge and density only",
          "[placement][fill_rules]") {
    CHECK(fill_allowed(ImageKind::kPhotograph, FillKind::kOutline));
    CHECK(fill_allowed(ImageKind::kPhotograph, FillKind::kInterior));
    CHECK(fill_allowed(ImageKind::kPhotograph, FillKind::kEdge));
    CHECK(fill_allowed(ImageKind::kPhotograph, FillKind::kDensity));
    CHECK_FALSE(fill_allowed(ImageKind::kPhotograph, FillKind::kMotif));
    CHECK_FALSE(fill_allowed(ImageKind::kPhotograph, FillKind::kMeshContours));
}

TEST_CASE("fill_rules: solid shapes allow outline, interior, edge, motif and mesh, not density",
          "[placement][fill_rules]") {
    CHECK(fill_allowed(ImageKind::kSolidShapes, FillKind::kOutline));
    CHECK(fill_allowed(ImageKind::kSolidShapes, FillKind::kInterior));
    CHECK(fill_allowed(ImageKind::kSolidShapes, FillKind::kEdge));
    CHECK_FALSE(fill_allowed(ImageKind::kSolidShapes, FillKind::kDensity));
    CHECK(fill_allowed(ImageKind::kSolidShapes, FillKind::kMotif));
    CHECK(fill_allowed(ImageKind::kSolidShapes, FillKind::kMeshContours));
}

TEST_CASE("fill_rules: no image allows outline and interior only", "[placement][fill_rules]") {
    CHECK(fill_allowed(ImageKind::kNone, FillKind::kOutline));
    CHECK(fill_allowed(ImageKind::kNone, FillKind::kInterior));
    CHECK_FALSE(fill_allowed(ImageKind::kNone, FillKind::kEdge));
    CHECK_FALSE(fill_allowed(ImageKind::kNone, FillKind::kDensity));
    CHECK_FALSE(fill_allowed(ImageKind::kNone, FillKind::kMotif));
    CHECK_FALSE(fill_allowed(ImageKind::kNone, FillKind::kMeshContours));
}

TEST_CASE("fill_rules: edge, density, motif and mesh with contours are the fills that read the image",
          "[placement][fill_rules]") {
    CHECK_FALSE(fill_is_dependent(FillKind::kOutline));
    CHECK_FALSE(fill_is_dependent(FillKind::kInterior));
    CHECK(fill_is_dependent(FillKind::kEdge));
    CHECK(fill_is_dependent(FillKind::kDensity));
    CHECK(fill_is_dependent(FillKind::kMotif));
    CHECK(fill_is_dependent(FillKind::kMeshContours));
}

TEST_CASE("fill_rules: a refusal has a reason and an allowed fill has none", "[placement][fill_rules]") {
    for (std::size_t p = 0; p < sizeof kImages / sizeof kImages[0]; ++p) {
        for (std::size_t f = 0; f < sizeof kFills / sizeof kFills[0]; ++f) {
            INFO("image " << static_cast<int>(kImages[p]) << ", fill " << static_cast<int>(kFills[f]));
            const char *reason = fill_refusal_reason(kImages[p], kFills[f]);
            if (fill_allowed(kImages[p], kFills[f]))
                CHECK(reason == nullptr);
            else
                CHECK(reason != nullptr);
        }
    }
}

TEST_CASE("fill_rules: a dependent fill with no image gives the reason 'a fill needs an image'",
          "[placement][fill_rules]") {
    REQUIRE(fill_refusal_reason(ImageKind::kNone, FillKind::kEdge) != nullptr);
    CHECK(std::string(fill_refusal_reason(ImageKind::kNone, FillKind::kEdge)) == "a fill needs an image");
    CHECK(std::string(fill_refusal_reason(ImageKind::kNone, FillKind::kMeshContours)) == "a fill needs an image");
}

TEST_CASE("fill_rules: a photograph refused for solid shapes gives 'needs solid shapes'",
          "[placement][fill_rules]") {
    REQUIRE(fill_refusal_reason(ImageKind::kPhotograph, FillKind::kMotif) != nullptr);
    CHECK(std::string(fill_refusal_reason(ImageKind::kPhotograph, FillKind::kMotif)) == "needs solid shapes");
    CHECK(std::string(fill_refusal_reason(ImageKind::kPhotograph, FillKind::kMeshContours)) == "needs solid shapes");
}

TEST_CASE("fill_rules: density refused for solid shapes gives 'needs a photograph'",
          "[placement][fill_rules]") {
    REQUIRE(fill_refusal_reason(ImageKind::kSolidShapes, FillKind::kDensity) != nullptr);
    CHECK(std::string(fill_refusal_reason(ImageKind::kSolidShapes, FillKind::kDensity)) ==
          "needs a photograph");
}
