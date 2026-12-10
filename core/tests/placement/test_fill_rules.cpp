// The fill rules of the nails wizard (spec 011, contracts/nails-format.md section 2, ADR 0044): the fills a
// picture type allows, the fills that read the picture, and the reason of a refusal, in
// core/src/placement/fill_rules.hpp. Written before that code (test first), not run yet.
#include <catch2/catch.hpp>

#include <cstddef>
#include <string>

#include "placement/fill_rules.hpp"

using loomora::placement::FillKind;
using loomora::placement::PictureKind;
using loomora::placement::fill_allowed;
using loomora::placement::fill_is_dependent;
using loomora::placement::fill_refusal_reason;

namespace {

const PictureKind kPictures[] = {PictureKind::kPhotograph, PictureKind::kSolidShapes, PictureKind::kNone};
const FillKind kFills[] = {FillKind::kOutline, FillKind::kGrid,  FillKind::kEdge,
                           FillKind::kDensity, FillKind::kMotif, FillKind::kMeshContours};

} // namespace

TEST_CASE("fill_rules: a photograph allows outline, grid, edge and density only", "[placement][fill_rules]") {
    CHECK(fill_allowed(PictureKind::kPhotograph, FillKind::kOutline));
    CHECK(fill_allowed(PictureKind::kPhotograph, FillKind::kGrid));
    CHECK(fill_allowed(PictureKind::kPhotograph, FillKind::kEdge));
    CHECK(fill_allowed(PictureKind::kPhotograph, FillKind::kDensity));
    CHECK_FALSE(fill_allowed(PictureKind::kPhotograph, FillKind::kMotif));
    CHECK_FALSE(fill_allowed(PictureKind::kPhotograph, FillKind::kMeshContours));
}

TEST_CASE("fill_rules: solid shapes allow every fill", "[placement][fill_rules]") {
    for (std::size_t i = 0; i < sizeof kFills / sizeof kFills[0]; ++i) {
        INFO("fill " << static_cast<int>(kFills[i]));
        CHECK(fill_allowed(PictureKind::kSolidShapes, kFills[i]));
    }
}

TEST_CASE("fill_rules: no picture allows outline and grid only", "[placement][fill_rules]") {
    CHECK(fill_allowed(PictureKind::kNone, FillKind::kOutline));
    CHECK(fill_allowed(PictureKind::kNone, FillKind::kGrid));
    CHECK_FALSE(fill_allowed(PictureKind::kNone, FillKind::kEdge));
    CHECK_FALSE(fill_allowed(PictureKind::kNone, FillKind::kDensity));
    CHECK_FALSE(fill_allowed(PictureKind::kNone, FillKind::kMotif));
    CHECK_FALSE(fill_allowed(PictureKind::kNone, FillKind::kMeshContours));
}

TEST_CASE("fill_rules: edge, density, motif and mesh with contours are the fills that read the picture",
          "[placement][fill_rules]") {
    CHECK_FALSE(fill_is_dependent(FillKind::kOutline));
    CHECK_FALSE(fill_is_dependent(FillKind::kGrid));
    CHECK(fill_is_dependent(FillKind::kEdge));
    CHECK(fill_is_dependent(FillKind::kDensity));
    CHECK(fill_is_dependent(FillKind::kMotif));
    CHECK(fill_is_dependent(FillKind::kMeshContours));
}

TEST_CASE("fill_rules: a refusal has a reason and an allowed fill has none", "[placement][fill_rules]") {
    for (std::size_t p = 0; p < sizeof kPictures / sizeof kPictures[0]; ++p) {
        for (std::size_t f = 0; f < sizeof kFills / sizeof kFills[0]; ++f) {
            INFO("picture " << static_cast<int>(kPictures[p]) << ", fill " << static_cast<int>(kFills[f]));
            const char *reason = fill_refusal_reason(kPictures[p], kFills[f]);
            if (fill_allowed(kPictures[p], kFills[f]))
                CHECK(reason == nullptr);
            else
                CHECK(reason != nullptr);
        }
    }
}

TEST_CASE("fill_rules: a dependent fill with no picture gives the reason 'a fill needs a picture'",
          "[placement][fill_rules]") {
    REQUIRE(fill_refusal_reason(PictureKind::kNone, FillKind::kEdge) != nullptr);
    CHECK(std::string(fill_refusal_reason(PictureKind::kNone, FillKind::kEdge)) == "a fill needs a picture");
    CHECK(std::string(fill_refusal_reason(PictureKind::kNone, FillKind::kMeshContours)) == "a fill needs a picture");
}

TEST_CASE("fill_rules: a photograph refused for solid shapes gives 'the picture is not solid shapes'",
          "[placement][fill_rules]") {
    REQUIRE(fill_refusal_reason(PictureKind::kPhotograph, FillKind::kMotif) != nullptr);
    CHECK(std::string(fill_refusal_reason(PictureKind::kPhotograph, FillKind::kMotif)) ==
          "the picture is not solid shapes");
    CHECK(std::string(fill_refusal_reason(PictureKind::kPhotograph, FillKind::kMeshContours)) ==
          "the picture is not solid shapes");
}
