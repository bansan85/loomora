// Reason-text table of the refusal codes of the vector mode (spec 010, data-model.md section 3).
// The parsing and the checks that fill the placeholders are added by the later tasks of the spec.
#include "placement/motif.hpp"

namespace loomora {
namespace placement {

const char *refusal_token(RefusalCode code) {
    switch (code) {
    case RefusalCode::kGpuEngine:
        return "gpu_engine";
    case RefusalCode::kNotSolidShapes:
        return "not_solid_shapes";
    case RefusalCode::kNoSolidShape:
        return "no_solid_shape";
    case RefusalCode::kNoNailInShape:
        return "no_nail_in_shape";
    case RefusalCode::kPatternNotVector:
        return "pattern_not_vector";
    case RefusalCode::kParameterOutOfRange:
        return "parameter_out_of_range";
    case RefusalCode::kTooManyDecimals:
        return "too_many_decimals";
    case RefusalCode::kForeignMember:
        return "foreign_member";
    case RefusalCode::kStepBelowStringDiameter:
        return "step_below_string_diameter";
    case RefusalCode::kCellBelowMinDistance:
        return "cell_below_min_distance";
    case RefusalCode::kNailCapExceeded:
        return "nail_cap_exceeded";
    case RefusalCode::kNoStringFits:
        return "no_string_fits";
    case RefusalCode::kParameterMismatch:
        return "parameter_mismatch";
    case RefusalCode::kMotifOfOtherPattern:
        return "motif_of_other_pattern";
    case RefusalCode::kStartNailMissing:
        return "start_nail_missing";
    case RefusalCode::kUnknownToken:
        return "unknown_token";
    }
    return "";
}

const char *refusal_text(RefusalCode code) {
    switch (code) {
    case RefusalCode::kGpuEngine:
        return "vector runs on the CPU only.";
    case RefusalCode::kNotSolidShapes:
        return "the picture is not solid shapes.";
    case RefusalCode::kNoSolidShape:
        return "no solid shape lies in the layout.";
    case RefusalCode::kNoNailInShape:
        return "no nail of the layout lies in the shape.";
    case RefusalCode::kPatternNotVector:
        return "fill_pattern <token> is not a vector pattern: choose hatching, triangulation, "
               "polygonal_patterns or eulerian_path.";
    case RefusalCode::kParameterOutOfRange:
        return "<member> (<value> <unit>) is outside the range <min> to <max> <unit>.";
    case RefusalCode::kTooManyDecimals:
        return "<member> has more than 3 decimals.";
    case RefusalCode::kForeignMember:
        return "<member> is not a member of <pattern>.";
    case RefusalCode::kStepBelowStringDiameter:
        return "hatching.step_mm (<step> mm) is below the spool string diameter (<d> mm)";
    case RefusalCode::kCellBelowMinDistance:
        return "<member> (<value> mm) is below the layout minimum distance (<d> mm)";
    case RefusalCode::kNailCapExceeded:
        return "the motif needs <n> nails, above the limit of <cap>";
    case RefusalCode::kNoStringFits:
        return "no string of the pattern fits the shape: <detail>";
    case RefusalCode::kParameterMismatch:
        return "the motif was made with <member> = <motif value>, the run asks for <run value>: "
               "make a new motif in Compute nails";
    case RefusalCode::kMotifOfOtherPattern:
        return "the layout is the motif of <p>, not of <q>";
    case RefusalCode::kStartNailMissing:
        return "start nail <i> is not a nail of the layout";
    case RefusalCode::kUnknownToken:
        return "<member> value <value> is not one of <list>.";
    }
    return "";
}

} // namespace placement
} // namespace loomora
