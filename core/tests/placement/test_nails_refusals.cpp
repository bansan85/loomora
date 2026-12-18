// Refusals of the values that the Nails page shows (spec 011, US4). Each case checks the code and
// the reason text of one refusal: a count of 4, a minimum distance of 0, a nailing area with no
// nail inside its shape, and a motif step outside 1 to 100 mm (spec 010). Written before the run,
// not run yet.
#include <catch2/catch.hpp>

#include <string>

#include "../../include/loomora.h"
#include "format/report.hpp"
#include "placement/motif.hpp"
#include "placement/params.hpp"

namespace placement = loomora::placement;
using loomora::format::FormatError;

namespace {

// The compute_nails block of an outline placement, with the count and the minimum distance as JSON text.
std::string outline_params(const std::string &count, const std::string &min_distance_mm) {
    return "{\"frame\":1,\"layout\":2,\"placement\":\"outline\",\"computed_name\":\"Nails\",\"count\":" + count +
           ",\"seed\":\"0123456789abcdef\",\"min_distance_mm\":" + min_distance_mm + ",\"nail_diameter_mm\":3}";
}

// The code and the message of a refusal of parse_params.
struct ParamsRefusal {
    int code;
    std::string message;
};

// The refusal of a parameters text. Fails the test when the parameters are accepted.
ParamsRefusal params_refusal(const std::string &text) {
    try {
        placement::parse_params(text.c_str(), text.size());
    } catch (const FormatError &e) {
        ParamsRefusal refusal = {e.code(), e.what()};
        return refusal;
    }
    FAIL("the parameters were accepted: " << text);
    return ParamsRefusal();
}

// Checks that the parameters text is accepted.
void accepted(const std::string &text) {
    INFO("expected an acceptance for " << text);
    CHECK_NOTHROW(placement::parse_params(text.c_str(), text.size()));
}

// A hatching motif whose step is the JSON text `step_mm`.
std::string hatching_step(const std::string &step_mm) {
    return "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":" + step_mm + "}}";
}

} // namespace

TEST_CASE("test_nails_refuses_count_of_4_with_range_5_to_100000", "[placement][nails]") {
    const ParamsRefusal refusal = params_refusal(outline_params("4", "2.5"));
    CHECK(refusal.code == LOOMORA_ERR_INVALID_ITEM);
    CHECK(refusal.message == "count: must be an integer from 5 to 100000");
    accepted(outline_params("5", "2.5"));
    accepted(outline_params("100000", "2.5"));
}

TEST_CASE("test_nails_refuses_zero_minimum_distance", "[placement][nails]") {
    const ParamsRefusal refusal = params_refusal(outline_params("200", "0"));
    CHECK(refusal.code == LOOMORA_ERR_INVALID_ITEM);
    CHECK(refusal.message.find("min_distance_mm: must be greater than 0") == 0);
}

TEST_CASE("test_nails_nailing_area_without_nail_has_no_nail_in_shape_reason",
          "[placement][nails]") {
    CHECK(std::string(placement::refusal_token(placement::RefusalCode::kNoNailInShape)) == "no_nail_in_shape");
    // The vector run gives this reason without its final period (core/src/path/job.cpp, checked end to end by
    // test_vector_run.cpp). The table text keeps the period of spec 010.
    const std::string reason(placement::refusal_text(placement::RefusalCode::kNoNailInShape));
    CHECK(reason.find("no nail of the layout lies in the shape") == 0);
}

TEST_CASE("test_nails_refuses_motif_step_outside_1_to_100_mm", "[placement][nails]") {
    placement::Motif motif;
    placement::Refusal refusal;
    REQUIRE_FALSE(placement::parse_motif(hatching_step("0.5"), motif, refusal));
    CHECK(refusal.code == placement::RefusalCode::kParameterOutOfRange);
    CHECK(refusal.reason == "hatching.step_mm (0.5 mm) is outside the range 1 to 100 mm");
    REQUIRE_FALSE(placement::parse_motif(hatching_step("100.5"), motif, refusal));
    CHECK(refusal.reason == "hatching.step_mm (100.5 mm) is outside the range 1 to 100 mm");
    CHECK(placement::parse_motif(hatching_step("1"), motif, refusal));
    CHECK(placement::parse_motif(hatching_step("100"), motif, refusal));
}
