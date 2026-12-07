// Motif rules of the vector mode (spec 010, data-model.md sections 2 and 3): the reason-text table
// of the refusal codes, the parsing of the motif members and the shared rule checks V1 to V6. Every
// function is pure: it takes a text, values or counts, never a file, and reads no clock and no seed.
#include "placement/motif.hpp"

#include <cmath>
#include <locale>
#include <sstream>

#include <rapidjson/document.h>

namespace loomora {
namespace placement {

namespace {

// The bounds of the parameter table (data-model.md section 2).
const double kAngleMinDeg = 0.0;
const double kAngleMaxDeg = 180.0;
const double kLengthMinMm = 1.0;
const double kLengthMaxMm = 100.0;

// A number is a whole count of micrometres when it lies this close to one, once scaled to
// micrometres. The slack absorbs the error of the double nearest to a decimal text.
const double kMicrometreSlack = 1e-7;

// Sets the refusal and returns false, so a check can write `return refuse(...)`.
bool refuse(Refusal &refusal, RefusalCode code, const std::string &reason) {
    refusal.code = code;
    refusal.reason = reason;
    return false;
}

// The text of a double without exponent for the usual values, in the C locale (never a comma).
std::string format_double(double value) {
    if (value == 0.0)
        value = 0.0; // turns -0 into 0
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(15);
    out << value;
    return out.str();
}

std::string format_count(std::size_t value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << value;
    return out.str();
}

// A length in micrometres as millimetres with no trailing zero: 5000 gives "5", 1500 gives "1.5".
std::string format_mm(std::int64_t um) {
    std::string text;
    std::uint64_t magnitude =
        um < 0 ? static_cast<std::uint64_t>(-(um + 1)) + 1u : static_cast<std::uint64_t>(um);
    if (um < 0)
        text += '-';
    std::ostringstream whole;
    whole.imbue(std::locale::classic());
    whole << (magnitude / 1000u);
    text += whole.str();
    std::uint64_t fraction = magnitude % 1000u;
    if (fraction != 0) {
        char digits[3];
        digits[0] = static_cast<char>('0' + fraction / 100u);
        digits[1] = static_cast<char>('0' + (fraction / 10u) % 10u);
        digits[2] = static_cast<char>('0' + fraction % 10u);
        std::size_t used = 3;
        while (used > 0 && digits[used - 1] == '0')
            --used;
        text += '.';
        text.append(digits, used);
    }
    return text;
}

// The token of a pattern.
const char *pattern_token(MotifPattern pattern) {
    switch (pattern) {
    case MotifPattern::kHatching:
        return "hatching";
    case MotifPattern::kTriangulation:
        return "triangulation";
    case MotifPattern::kPolygonalPatterns:
        return "polygonal_patterns";
    }
    return "";
}

// The token of a cell shape.
const char *shape_token(PolygonShape shape) {
    switch (shape) {
    case PolygonShape::kSquares:
        return "squares";
    case PolygonShape::kDiamonds:
        return "diamonds";
    case PolygonShape::kHoneycomb:
        return "honeycomb";
    }
    return "";
}

// Rounds a length in mm to integer micrometres, to the nearest, once (research R-13). The value is
// in the range 1 to 100 mm when this is called.
std::int64_t mm_to_um(double mm) { return static_cast<std::int64_t>(std::floor(mm * 1000.0 + 0.5)); }

// Whether the key of a JSON member is the text `token`.
bool key_is(const rapidjson::Value &name, const char *token) {
    const std::string key(name.GetString(), name.GetStringLength());
    return key == token;
}

// Refuses every member of `object` that is not in `allowed`. `owner` names the pattern or the motif
// in the reason.
bool check_members(const rapidjson::Value &object, const char *const *allowed, std::size_t count,
                   const char *owner, Refusal &refusal) {
    for (rapidjson::Value::ConstMemberIterator it = object.MemberBegin(); it != object.MemberEnd();
         ++it) {
        bool known = false;
        for (std::size_t i = 0; i < count; ++i) {
            if (key_is(it->name, allowed[i]))
                known = true;
        }
        if (!known) {
            const std::string key(it->name.GetString(), it->name.GetStringLength());
            return refuse(refusal, RefusalCode::kForeignMember,
                          key + " is not a member of " + owner);
        }
    }
    return true;
}

// The member `key` of `object`, or null when it is absent.
const rapidjson::Value *find_member(const rapidjson::Value &object, const char *key) {
    for (rapidjson::Value::ConstMemberIterator it = object.MemberBegin(); it != object.MemberEnd();
         ++it) {
        if (key_is(it->name, key))
            return &it->value;
    }
    return 0;
}

// Reads the numeric member `key` of the parameter object `params` of `pattern`, in the range
// min to max of `unit`. An absent member gives `fallback`. When `whole_um` is set, the value is a
// length in mm with at most 3 decimals. Sets `out` to the value as written (mm or degrees).
bool read_number(const rapidjson::Value &params, const char *pattern, const char *key, double min,
                 double max, const char *unit, bool whole_um, double fallback, double &out,
                 Refusal &refusal) {
    const std::string member = std::string(pattern) + "." + key;
    const rapidjson::Value *value = find_member(params, key);
    if (value == 0) {
        out = fallback;
        return true;
    }
    const std::string range = format_double(min) + " to " + format_double(max) + " " + unit;
    if (!value->IsNumber())
        return refuse(refusal, RefusalCode::kParameterOutOfRange,
                      member + " is not a number, it must be in the range " + range);
    const double number = value->GetDouble();
    if (!(number >= min && number <= max))
        return refuse(refusal, RefusalCode::kParameterOutOfRange,
                      member + " (" + format_double(number) + " " + unit +
                          ") is outside the range " + range);
    if (whole_um) {
        const double scaled = number * 1000.0;
        if (std::fabs(scaled - std::floor(scaled + 0.5)) > kMicrometreSlack)
            return refuse(refusal, RefusalCode::kTooManyDecimals,
                          member + " has more than 3 decimals");
    }
    out = number;
    return true;
}

// Reads a length member in mm and converts it to micrometres.
bool read_length(const rapidjson::Value &params, const char *pattern, const char *key,
                 std::int64_t fallback_um, std::int64_t &out_um, Refusal &refusal) {
    double mm = 0.0;
    if (!read_number(params, pattern, key, kLengthMinMm, kLengthMaxMm, "mm", true,
                     static_cast<double>(fallback_um) / 1000.0, mm, refusal))
        return false;
    out_um = mm_to_um(mm);
    return true;
}

// The parameter object of `pattern` in the motif object: the object itself, or null when absent.
// A member that is not an object is refused.
bool find_params(const rapidjson::Value &motif, const char *pattern, const rapidjson::Value *&params,
                 Refusal &refusal) {
    params = find_member(motif, pattern);
    if (params != 0 && !params->IsObject())
        return refuse(refusal, RefusalCode::kParameterOutOfRange,
                      std::string(pattern) + " is not an object");
    return true;
}

bool parse_hatching(const rapidjson::Value &params, HatchingParams &out, Refusal &refusal) {
    static const char *const members[] = {"angle_deg", "step_mm"};
    if (!check_members(params, members, 2, "hatching", refusal))
        return false;
    HatchingParams defaults;
    HatchingParams result;
    if (!read_number(params, "hatching", "angle_deg", kAngleMinDeg, kAngleMaxDeg, "degree", false,
                     defaults.angle_deg, result.angle_deg, refusal))
        return false;
    if (result.angle_deg == 0.0)
        result.angle_deg = 0.0; // turns -0 into 0
    if (!read_length(params, "hatching", "step_mm", defaults.step_um, result.step_um, refusal))
        return false;
    out = result;
    return true;
}

bool parse_triangulation(const rapidjson::Value &params, TriangulationParams &out,
                         Refusal &refusal) {
    static const char *const members[] = {"spacing_mm"};
    if (!check_members(params, members, 1, "triangulation", refusal))
        return false;
    TriangulationParams defaults;
    TriangulationParams result;
    if (!read_length(params, "triangulation", "spacing_mm", defaults.spacing_um, result.spacing_um,
                     refusal))
        return false;
    out = result;
    return true;
}

bool parse_polygonal(const rapidjson::Value &params, PolygonalParams &out, Refusal &refusal) {
    static const char *const members[] = {"shape", "cell_size_mm"};
    if (!check_members(params, members, 2, "polygonal_patterns", refusal))
        return false;
    PolygonalParams defaults;
    PolygonalParams result;
    const rapidjson::Value *shape = find_member(params, "shape");
    if (shape != 0) {
        const std::string list = "squares, diamonds, honeycomb";
        if (!shape->IsString())
            return refuse(refusal, RefusalCode::kUnknownToken,
                          "polygonal_patterns.shape value is not a text, it must be one of " +
                              list);
        const std::string token(shape->GetString(), shape->GetStringLength());
        if (token == "squares")
            result.shape = PolygonShape::kSquares;
        else if (token == "diamonds")
            result.shape = PolygonShape::kDiamonds;
        else if (token == "honeycomb")
            result.shape = PolygonShape::kHoneycomb;
        else
            return refuse(refusal, RefusalCode::kUnknownToken,
                          "polygonal_patterns.shape value " + token + " is not one of " + list);
    }
    if (!read_length(params, "polygonal_patterns", "cell_size_mm", defaults.cell_size_um,
                     result.cell_size_um, refusal))
        return false;
    out = result;
    return true;
}

} // namespace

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

bool parse_motif(const std::string &json, Motif &out, Refusal &refusal) {
    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseIterativeFlag |
              rapidjson::kParseValidateEncodingFlag>(json.c_str());
    if (doc.HasParseError() || !doc.IsObject())
        return refuse(refusal, RefusalCode::kParameterOutOfRange,
                      "the motif is not a valid JSON object");

    // The pattern token comes first, since the other members depend on it.
    static const char *const kPatternList = "hatching, triangulation, polygonal_patterns";
    const rapidjson::Value *pattern_value = find_member(doc, "pattern");
    if (pattern_value == 0)
        return refuse(refusal, RefusalCode::kUnknownToken,
                      std::string("pattern value absent is not one of ") + kPatternList);
    if (!pattern_value->IsString())
        return refuse(refusal, RefusalCode::kUnknownToken,
                      std::string("pattern value is not a text, it must be one of ") +
                          kPatternList);
    const std::string token(pattern_value->GetString(), pattern_value->GetStringLength());
    Motif result;
    if (token == "hatching")
        result.pattern = MotifPattern::kHatching;
    else if (token == "triangulation")
        result.pattern = MotifPattern::kTriangulation;
    else if (token == "polygonal_patterns")
        result.pattern = MotifPattern::kPolygonalPatterns;
    else
        return refuse(refusal, RefusalCode::kUnknownToken,
                      "pattern value " + token + " is not one of " + kPatternList);

    // The motif object is closed: `pattern` and the object named after the pattern.
    const char *const owner = pattern_token(result.pattern);
    const char *const members[] = {"pattern", owner};
    if (!check_members(doc, members, 2, owner, refusal))
        return false;
    const rapidjson::Value *params = 0;
    if (!find_params(doc, owner, params, refusal))
        return false;
    const rapidjson::Value none(rapidjson::kObjectType);
    const rapidjson::Value &object = params != 0 ? *params : none;

    bool parsed = false;
    switch (result.pattern) {
    case MotifPattern::kHatching:
        parsed = parse_hatching(object, result.hatching, refusal);
        break;
    case MotifPattern::kTriangulation:
        parsed = parse_triangulation(object, result.triangulation, refusal);
        break;
    case MotifPattern::kPolygonalPatterns:
        parsed = parse_polygonal(object, result.polygonal, refusal);
        break;
    }
    if (!parsed)
        return false;
    out = result;
    return true;
}

bool check_string_diameter(const Motif &motif, std::int64_t diameter_um, Refusal &refusal) {
    if (motif.pattern != MotifPattern::kHatching || motif.hatching.step_um >= diameter_um)
        return true;
    return refuse(refusal, RefusalCode::kStepBelowStringDiameter,
                  "hatching.step_mm (" + format_mm(motif.hatching.step_um) +
                      " mm) is below the spool string diameter (" + format_mm(diameter_um) +
                      " mm)");
}

bool check_min_distance(const Motif &motif, std::int64_t min_distance_um, Refusal &refusal) {
    std::string member;
    std::int64_t value_um = 0;
    switch (motif.pattern) {
    case MotifPattern::kHatching:
        member = "hatching.step_mm";
        value_um = motif.hatching.step_um;
        break;
    case MotifPattern::kTriangulation:
        member = "triangulation.spacing_mm";
        value_um = motif.triangulation.spacing_um;
        break;
    case MotifPattern::kPolygonalPatterns:
        member = "polygonal_patterns.cell_size_mm";
        value_um = motif.polygonal.cell_size_um;
        break;
    }
    if (value_um >= min_distance_um)
        return true;
    return refuse(refusal, RefusalCode::kCellBelowMinDistance,
                  member + " (" + format_mm(value_um) +
                      " mm) is below the layout minimum distance (" + format_mm(min_distance_um) +
                      " mm)");
}

bool check_nail_cap(std::size_t nails, std::size_t cap, Refusal &refusal) {
    if (nails <= cap)
        return true;
    return refuse(refusal, RefusalCode::kNailCapExceeded,
                  "the motif needs " + format_count(nails) + " nails, above the limit of " +
                      format_count(cap));
}

bool check_run_nail_cap(std::size_t nails, std::size_t cap, Refusal &refusal) {
    if (nails <= cap)
        return true;
    return refuse(refusal, RefusalCode::kNailCapExceeded,
                  "the run needs " + format_count(nails) + " nails, above the limit of " +
                      format_count(cap));
}

bool check_hatching_lines(std::size_t lines, Refusal &refusal) {
    if (lines > 0)
        return true;
    return refuse(refusal, RefusalCode::kNoStringFits,
                  "no string of the pattern fits the shape: no line of hatching crosses the "
                  "shape at this step");
}

bool check_lattice_edges(std::size_t edges, Refusal &refusal) {
    if (edges > 0)
        return true;
    return refuse(refusal, RefusalCode::kNoStringFits,
                  "no string of the pattern fits the shape: no lattice edge lies inside the "
                  "shape");
}

bool check_triangulation_nails(std::size_t nails, Refusal &refusal) {
    if (nails >= 3)
        return true;
    return refuse(refusal, RefusalCode::kNoStringFits,
                  "no string of the pattern fits the shape: triangulation needs at least 3 "
                  "nails, found " +
                      format_count(nails));
}

bool check_outline_nails(std::size_t nails, Refusal &refusal) {
    if (nails >= 2)
        return true;
    return refuse(refusal, RefusalCode::kNoStringFits,
                  "no string of the pattern fits the shape: an outline has fewer than 2 nails");
}

bool check_run_matches(const Motif &stored, const Motif &run, Refusal &refusal) {
    if (stored.pattern != run.pattern)
        return refuse(refusal, RefusalCode::kMotifOfOtherPattern,
                      std::string("the layout is the motif of ") + pattern_token(stored.pattern) +
                          ", not of " + pattern_token(run.pattern));
    std::string member;
    std::string stored_value;
    std::string run_value;
    switch (stored.pattern) {
    case MotifPattern::kHatching:
        if (stored.hatching.angle_deg != run.hatching.angle_deg) {
            member = "angle_deg";
            stored_value = format_double(stored.hatching.angle_deg);
            run_value = format_double(run.hatching.angle_deg);
        } else if (stored.hatching.step_um != run.hatching.step_um) {
            member = "step_mm";
            stored_value = format_mm(stored.hatching.step_um);
            run_value = format_mm(run.hatching.step_um);
        }
        break;
    case MotifPattern::kTriangulation:
        if (stored.triangulation.spacing_um != run.triangulation.spacing_um) {
            member = "spacing_mm";
            stored_value = format_mm(stored.triangulation.spacing_um);
            run_value = format_mm(run.triangulation.spacing_um);
        }
        break;
    case MotifPattern::kPolygonalPatterns:
        if (stored.polygonal.shape != run.polygonal.shape) {
            member = "shape";
            stored_value = shape_token(stored.polygonal.shape);
            run_value = shape_token(run.polygonal.shape);
        } else if (stored.polygonal.cell_size_um != run.polygonal.cell_size_um) {
            member = "cell_size_mm";
            stored_value = format_mm(stored.polygonal.cell_size_um);
            run_value = format_mm(run.polygonal.cell_size_um);
        }
        break;
    }
    if (member.empty())
        return true;
    return refuse(refusal, RefusalCode::kParameterMismatch,
                  "the motif was made with " + member + " = " + stored_value +
                      ", the run asks for " + run_value + ": make a new motif in Compute nails");
}

bool check_start_nail(std::size_t start, std::size_t nail_count, Refusal &refusal) {
    if (start < nail_count)
        return true;
    return refuse(refusal, RefusalCode::kStartNailMissing,
                  "start nail " + format_count(start) + " is not a nail of the layout");
}

} // namespace placement
} // namespace loomora
