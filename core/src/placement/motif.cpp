// Motif rules of the vector mode (spec 010, data-model.md sections 2 and 3): the reason-text table
// of the refusal codes, the parsing of the motif members, the shared rule checks V1 to V6 and the
// placement of the nails of a motif (hatching, triangulation, the three lattices and the Eulerian
// outline, research R-03
// to R-07). Every function is pure: it takes a text, values or counts, never a file, and reads no
// clock and no project seed.
#include "placement/motif.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "placement/delaunay_refine.hpp"
#include "placement/limits.hpp"
#include "placement/prng.hpp"

#include <rapidjson/document.h>

namespace loomora {
namespace placement {

namespace {

// The bounds of the parameter table (data-model.md section 2).
const double kAngleMinDeg = 0.0;
const double kAngleMaxDeg = 180.0;
const double kLengthMinMm = 1.0;
const double kLengthMaxMm = 100.0;

// A number is a whole count of micrometers when it lies this close to one, once scaled to
// micrometers. The slack absorbs the error of the double nearest to a decimal text.
const double kMicrometerSlack = 1e-7;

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

// A length in micrometers as millimeters with no trailing zero: 5000 gives "5", 1500 gives "1.5".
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
    case MotifPattern::kEulerianPath:
        return "eulerian_path";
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

// Rounds a length in mm to integer micrometers, to the nearest, once (research R-13). The value is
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
        if (std::fabs(scaled - std::floor(scaled + 0.5)) > kMicrometerSlack)
            return refuse(refusal, RefusalCode::kTooManyDecimals,
                          member + " has more than 3 decimals");
    }
    out = number;
    return true;
}

// Reads a length member in mm and converts it to micrometers.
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

bool parse_eulerian(const rapidjson::Value &params, EulerianParams &out, Refusal &refusal) {
    static const char *const members[] = {"spacing_mm"};
    if (!check_members(params, members, 1, "eulerian_path", refusal))
        return false;
    EulerianParams defaults;
    EulerianParams result;
    if (!read_length(params, "eulerian_path", "spacing_mm", defaults.spacing_um, result.spacing_um,
                     refusal))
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
        return "the image is not solid shapes.";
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
    static const char *const kPatternList =
        "hatching, triangulation, polygonal_patterns, eulerian_path";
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
    else if (token == "eulerian_path")
        result.pattern = MotifPattern::kEulerianPath;
    else
        return refuse(refusal, RefusalCode::kUnknownToken,
                      "pattern value " + token + " is not one of " + kPatternList);

    // The motif object is closed: `pattern` and the four pattern objects. Every present object is
    // parsed, so that each stored value is valid. The object named by `pattern` is the one the run
    // uses.
    const char *const members[] = {"pattern", "hatching", "triangulation", "polygonal_patterns",
                                   "eulerian_path"};
    if (!check_members(doc, members, 5, "motif", refusal))
        return false;
    const rapidjson::Value *hatching = 0;
    const rapidjson::Value *triangulation = 0;
    const rapidjson::Value *polygonal = 0;
    const rapidjson::Value *eulerian = 0;
    if (!find_params(doc, "hatching", hatching, refusal) ||
        !find_params(doc, "triangulation", triangulation, refusal) ||
        !find_params(doc, "polygonal_patterns", polygonal, refusal) ||
        !find_params(doc, "eulerian_path", eulerian, refusal))
        return false;
    // An absent object is read as empty, so its members take their defaults.
    const rapidjson::Value none(rapidjson::kObjectType);
    if (!parse_hatching(hatching != 0 ? *hatching : none, result.hatching, refusal) ||
        !parse_triangulation(triangulation != 0 ? *triangulation : none, result.triangulation,
                             refusal) ||
        !parse_polygonal(polygonal != 0 ? *polygonal : none, result.polygonal, refusal) ||
        !parse_eulerian(eulerian != 0 ? *eulerian : none, result.eulerian, refusal))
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
    case MotifPattern::kEulerianPath:
        member = "eulerian_path.spacing_mm";
        value_um = motif.eulerian.spacing_um;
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
    case MotifPattern::kEulerianPath:
        if (stored.eulerian.spacing_um != run.eulerian.spacing_um) {
            member = "spacing_mm";
            stored_value = format_mm(stored.eulerian.spacing_um);
            run_value = format_mm(run.eulerian.spacing_um);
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

// ---- Placement of a motif (research R-03 to R-07, R-13, R-14) ----

namespace {

// A closed outline cycle in micrometers (the Point type of geometry.hpp, holding micrometers here).
typedef std::vector<Point> Cycle;

// The seed of the Poisson disk of the triangulation (research R-14). It is a fixed constant: the
// same shape and motif always give the same nails, and the project seed is never read.
const std::uint64_t kTriangulationSeed = 0x4C6F6F6D6F726131ULL;

// The most nails a motif may place before the placement refuses it (the same bound as the cell cap
// of the Delaunay refinement: four times the count limit of the placement).
const double kMaxMotifNails = 4.0 * static_cast<double>(kMaxCount);

// Contact with the outline: a point within this many micrometers of a side counts as on it (R-13).
const double kOutlineToleranceUm = 1.0;
// The margin added to the spacing around the box of an image with several outer rings, for the
// layout box of the triangulation, so that no ring comes within a micrometer of it.
const double kTriangulationMarginUm = 1000.0;

// Micrometers in a millimeter.
const double kUmPerMm = 1000.0;

const double kPi = 3.14159265358979323846;

// The bounding box of a cycle, in micrometers.
struct Box {
    double min_x;
    double min_y;
    double max_x;
    double max_y;
};

// Rounds a value in micrometers to the nearest integer micrometer, ties away from zero (R-13).
std::int64_t round_um_value(double um) {
    return um < 0.0 ? -static_cast<std::int64_t>(std::floor(-um + 0.5))
                    : static_cast<std::int64_t>(std::floor(um + 0.5));
}

// The length of the segment ab in whole micrometers, computed from the rounded ends.
std::int64_t segment_length_um(std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by) {
    const double dx = static_cast<double>(bx - ax);
    const double dy = static_cast<double>(by - ay);
    return static_cast<std::int64_t>(std::floor(std::sqrt(dx * dx + dy * dy) + 0.5));
}

// True when the distance from a to b is below `limit_um`, in exact integer arithmetic. Every
// distance of a frame is below 3e9 um, so a larger limit is clamped without changing the result,
// and the squares stay below 2^63.
bool nearer_than(std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by,
                 std::int64_t limit_um) {
    const std::int64_t kClamp = 3000000000LL;
    if (limit_um <= 0)
        return false;
    const std::int64_t limit = limit_um > kClamp ? kClamp : limit_um;
    const std::int64_t dx = bx - ax;
    const std::int64_t dy = by - ay;
    return dx * dx + dy * dy < limit * limit;
}

// True when a coordinate in millimeters is finite and within the frame limit.
bool coordinate_ok(double mm) {
    return mm >= -kMaxFrameCoordinateMm && mm <= kMaxFrameCoordinateMm; // false for NaN
}

bool cycle_ok(const std::vector<Point> &cycle) {
    if (cycle.size() < kMinPolygonVertices)
        return false;
    for (std::size_t i = 0; i < cycle.size(); ++i) {
        if (!coordinate_ok(cycle[i].x) || !coordinate_ok(cycle[i].y))
            return false;
    }
    return true;
}

// The rings of an image in micrometers: every outer ring first, in their order, then every hole in
// its order. `outer_count` is the number of outer rings, so cycles[0 .. outer_count - 1] are the
// outer rings and the others are the holes.
struct Image {
    Image() : outer_count(0) {}
    std::vector<Cycle> cycles;
    std::size_t outer_count;
};

Cycle cycle_um(const std::vector<Point> &ring) {
    Cycle cycle;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const Point p = {ring[i].x * kUmPerMm, ring[i].y * kUmPerMm};
        cycle.push_back(p);
    }
    return cycle;
}

// The rings of a shape in micrometers. False when there is no outer ring, or when an outer ring or
// a hole is not usable.
bool image_of(const SolidShape &shape, Image &image) {
    if (shape.outers.empty())
        return false;
    for (std::size_t o = 0; o < shape.outers.size(); ++o) {
        if (!cycle_ok(shape.outers[o]))
            return false;
    }
    for (std::size_t h = 0; h < shape.holes.size(); ++h) {
        if (!cycle_ok(shape.holes[h]))
            return false;
    }
    image.cycles.clear();
    for (std::size_t o = 0; o < shape.outers.size(); ++o)
        image.cycles.push_back(cycle_um(shape.outers[o]));
    for (std::size_t h = 0; h < shape.holes.size(); ++h)
        image.cycles.push_back(cycle_um(shape.holes[h]));
    image.outer_count = shape.outers.size();
    return true;
}

// The bounding box of the outer rings of an image.
Box outer_box_of(const Image &image) {
    Box box = {image.cycles[0][0].x, image.cycles[0][0].y, image.cycles[0][0].x,
               image.cycles[0][0].y};
    for (std::size_t c = 0; c < image.outer_count; ++c) {
        const Cycle &cycle = image.cycles[c];
        for (std::size_t i = 0; i < cycle.size(); ++i) {
            box.min_x = std::min(box.min_x, cycle[i].x);
            box.min_y = std::min(box.min_y, cycle[i].y);
            box.max_x = std::max(box.max_x, cycle[i].x);
            box.max_y = std::max(box.max_y, cycle[i].y);
        }
    }
    return box;
}

// True when a point lies inside the image by the even-odd rule over all its rings, outer rings and
// holes together.
bool inside_image(const Image &image, double x, double y) {
    bool inside = false;
    for (std::size_t c = 0; c < image.cycles.size(); ++c) {
        if (point_in_polygon(x, y, image.cycles[c]))
            inside = !inside;
    }
    return inside;
}

// Refuses a motif that would need more nails than the placement bound. `estimate` is a count of
// nails or lattice nodes, possibly huge, so it is compared as a double.
bool within_nail_bound(double estimate, Refusal &refusal) {
    if (!(estimate > kMaxMotifNails))
        return true;
    const double shown = estimate > 1e15 ? 1e15 : std::ceil(estimate);
    return check_nail_cap(static_cast<std::size_t>(shown), static_cast<std::size_t>(kMaxMotifNails),
                          refusal);
}

// The nail list of a placement. A nail at an equal micrometer position is the same nail (R-13), and
// the nails are numbered in the order they are first added. The ordered map keeps it deterministic.
class NailTable {
public:
    std::size_t add(std::int64_t x, std::int64_t y) {
        const std::pair<std::int64_t, std::int64_t> key(x, y);
        const std::map<std::pair<std::int64_t, std::int64_t>, std::size_t>::const_iterator it =
            index_.find(key);
        if (it != index_.end())
            return it->second;
        const Nail nail = {nails_.size(), x, y};
        nails_.push_back(nail);
        index_[key] = nail.index;
        return nail.index;
    }
    const std::vector<Nail> &nails() const { return nails_; }

private:
    std::vector<Nail> nails_;
    std::map<std::pair<std::int64_t, std::int64_t>, std::size_t> index_;
};

// ---- Hatching (R-03, R-04) ----

// The direction (cos, sin) of a line at `angle_deg`. The right angles are exact, so a horizontal or
// vertical line has an exactly horizontal or vertical normal.
void line_direction(double angle_deg, double &dx, double &dy) {
    if (angle_deg == 0.0) {
        dx = 1.0;
        dy = 0.0;
    } else if (angle_deg == 90.0) {
        dx = 0.0;
        dy = 1.0;
    } else if (angle_deg == 180.0) {
        dx = -1.0;
        dy = 0.0;
    } else {
        const double radians = angle_deg * kPi / 180.0;
        dx = std::cos(radians);
        dy = std::sin(radians);
    }
}

// The offset of line k of n along the normal: (k - (n - 1) / 2) * step from the center c (R-03).
double line_offset(double c, double step, std::size_t n, std::size_t k) {
    return c + (static_cast<double>(k) - (static_cast<double>(n) - 1.0) / 2.0) * step;
}

// Adds to `crossings` the crossing of every line with the side ab of a cycle. A line at offset s
// crosses the side when min(sa, sb) <= s < max(sa, sb), which is the half-open rule of an even-odd
// scanline: a crossing at a vertex counts once. `sa` and `sb` are the offsets of the ends along the
// normal, `ta` and `tb` their positions along the line direction.
void add_side_crossings(double sa, double sb, double ta, double tb, double c, double step,
                        std::size_t n, std::vector<std::vector<double> > &crossings) {
    if (sa == sb)
        return;
    const double low = std::min(sa, sb);
    const double high = std::max(sa, sb);
    // A first guess from the arithmetic, one line back to absorb the rounding, then the exact scan
    // on the offsets that the lines really have.
    const double guess = (low - c) / step + (static_cast<double>(n) - 1.0) / 2.0;
    if (guess >= static_cast<double>(n))
        return;
    std::size_t k = 0;
    if (guess > 1.0)
        k = static_cast<std::size_t>(guess) - 1;
    while (k < n && line_offset(c, step, n, k) < low)
        ++k;
    for (; k < n; ++k) {
        const double s = line_offset(c, step, n, k);
        if (!(s < high))
            break;
        const double u = (s - sa) / (sb - sa);
        crossings[k].push_back(ta + u * (tb - ta));
    }
}

bool place_hatching(const Image &image, const HatchingParams &params,
                    std::int64_t min_distance_um, MotifPlacement &out, Refusal &refusal) {
    double dx = 0.0;
    double dy = 0.0;
    line_direction(params.angle_deg, dx, dy);
    const double nx = -dy;
    const double ny = dx;

    // The bounding box of all the outer rings projected on the normal: width W and center c (R-03).
    const Box box = outer_box_of(image);
    const double corners[4][2] = {{box.min_x, box.min_y},
                                  {box.max_x, box.min_y},
                                  {box.max_x, box.max_y},
                                  {box.min_x, box.max_y}};
    double low = nx * corners[0][0] + ny * corners[0][1];
    double high = low;
    for (int i = 1; i < 4; ++i) {
        const double value = nx * corners[i][0] + ny * corners[i][1];
        low = std::min(low, value);
        high = std::max(high, value);
    }
    const double step = static_cast<double>(params.step_um);
    const double centre = (low + high) / 2.0;
    const double count = std::floor((high - low) / step);
    if (!within_nail_bound(2.0 * count, refusal))
        return false;
    const std::size_t lines = count > 0.0 ? static_cast<std::size_t>(count) : 0;

    // The crossings of every line with every cycle, outer rings and holes together, in the order of
    // the cycles and of their sides. The rings do not overlap, so the even-odd rule pairs them.
    std::vector<std::vector<double> > crossings(lines);
    for (std::size_t c = 0; c < image.cycles.size(); ++c) {
        const Cycle &cycle = image.cycles[c];
        for (std::size_t i = 0; i < cycle.size(); ++i) {
            const Point &a = cycle[i];
            const Point &b = cycle[(i + 1) % cycle.size()];
            add_side_crossings(nx * a.x + ny * a.y, nx * b.x + ny * b.y, dx * a.x + dy * a.y,
                               dx * b.x + dy * b.y, centre, step, lines, crossings);
        }
    }

    // Each interval from an entry crossing to the next exit crossing is one part (R-04).
    NailTable table;
    std::vector<GraphEdge> edges;
    std::size_t dropped = 0;
    for (std::size_t k = 0; k < lines; ++k) {
        std::vector<double> &along = crossings[k];
        std::sort(along.begin(), along.end());
        const double s = line_offset(centre, step, lines, k);
        for (std::size_t i = 0; i + 1 < along.size(); i += 2) {
            const std::int64_t ax = round_um_value(nx * s + dx * along[i]);
            const std::int64_t ay = round_um_value(ny * s + dy * along[i]);
            const std::int64_t bx = round_um_value(nx * s + dx * along[i + 1]);
            const std::int64_t by = round_um_value(ny * s + dy * along[i + 1]);
            if ((ax == bx && ay == by) || nearer_than(ax, ay, bx, by, min_distance_um)) {
                ++dropped;
                continue;
            }
            const std::size_t from = table.add(ax, ay);
            const std::size_t to = table.add(bx, by);
            const GraphEdge edge = {from, to, segment_length_um(ax, ay, bx, by)};
            edges.push_back(edge);
        }
    }
    // Lines cross the shape, but every chord is shorter than the minimum distance: no nail lies in the shape.
    if (edges.empty() && dropped > 0)
        return refuse(refusal, RefusalCode::kNoNailInShape, kNoNailInShapeReason);
    if (!check_hatching_lines(edges.size(), refusal))
        return false;
    out.nails = table.nails();
    out.edges = edges;
    out.dropped_lines = dropped;
    return true;
}

// ---- Triangulation (R-06, R-14) ----

// The nails of one outline cycle at the spacing: every corner, and on a side of length L the points
// that cut it into floor(L / spacing) equal parts. Each part is at least the spacing long, so the
// minimum-distance rule of the refinement never drops a nail of a side. A side shorter than the
// spacing has no point of its own. The points are in millimeters, as the refinement takes them.
std::vector<Point> outline_points(const Cycle &cycle, double spacing_um) {
    std::vector<Point> points;
    for (std::size_t i = 0; i < cycle.size(); ++i) {
        const Point &a = cycle[i];
        const Point &b = cycle[(i + 1) % cycle.size()];
        const double length = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
        const double parts = std::floor(length / spacing_um);
        const std::size_t m = parts < 1.0 ? 1 : static_cast<std::size_t>(parts);
        for (std::size_t j = 0; j < m; ++j) {
            const double f = static_cast<double>(j) / static_cast<double>(m);
            const Point p = {static_cast<double>(round_um_value(a.x + (b.x - a.x) * f)) / kUmPerMm,
                             static_cast<double>(round_um_value(a.y + (b.y - a.y) * f)) / kUmPerMm};
            points.push_back(p);
        }
    }
    return points;
}

// The distance in micrometers from (px, py) to the segment ab. `along` receives the position of the
// nearest point on the segment, from 0 at a to 1 at b.
double distance_to_side(double px, double py, const Point &a, const Point &b, double &along) {
    const double ex = b.x - a.x;
    const double ey = b.y - a.y;
    const double len2 = ex * ex + ey * ey;
    double t = len2 > 0.0 ? ((px - a.x) * ex + (py - a.y) * ey) / len2 : 0.0;
    t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    along = t;
    const double qx = a.x + ex * t - px;
    const double qy = a.y + ey * t - py;
    return std::sqrt(qx * qx + qy * qy);
}

// A nail of an outline cycle, with its place along the cycle.
struct CycleNail {
    std::size_t side;
    double along;
    std::size_t nail;
    bool operator<(const CycleNail &other) const {
        if (side != other.side)
            return side < other.side;
        if (along != other.along)
            return along < other.along;
        return nail < other.nail;
    }
};

// Adds to `edges` one edge between each two consecutive nails of the cycle (FR-005). The nails of
// the cycle are those within 1 um of one of its sides, taken in the order along the cycle.
void add_cycle_edges(const Cycle &cycle, const std::vector<Nail> &nails,
                     std::vector<GraphEdge> &edges) {
    std::vector<CycleNail> on_cycle;
    for (std::size_t n = 0; n < nails.size(); ++n) {
        const double px = static_cast<double>(nails[n].x_um);
        const double py = static_cast<double>(nails[n].y_um);
        bool found = false;
        double best = 0.0;
        CycleNail entry = {0, 0.0, n};
        for (std::size_t i = 0; i < cycle.size(); ++i) {
            double along = 0.0;
            const Point &next = cycle[(i + 1) % cycle.size()];
            const double d = distance_to_side(px, py, cycle[i], next, along);
            if (!found || d < best) {
                found = true;
                best = d;
                entry.side = i;
                entry.along = along;
            }
        }
        if (found && best <= kOutlineToleranceUm)
            on_cycle.push_back(entry);
    }
    std::sort(on_cycle.begin(), on_cycle.end());
    if (on_cycle.size() < 2)
        return;
    const std::size_t pairs = on_cycle.size() == 2 ? 1 : on_cycle.size();
    for (std::size_t i = 0; i < pairs; ++i) {
        const Nail &a = nails[on_cycle[i].nail];
        const Nail &b = nails[on_cycle[(i + 1) % on_cycle.size()].nail];
        const GraphEdge edge = {a.index, b.index,
                                segment_length_um(a.x_um, a.y_um, b.x_um, b.y_um)};
        edges.push_back(edge);
    }
}

// The outline cycle in whole micrometers, as the contour mode of the refinement reads a loop.
std::vector<PointUm> loop_um(const Cycle &cycle, double spacing_um) {
    const std::vector<Point> points = outline_points(cycle, spacing_um);
    std::vector<PointUm> loop;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const PointUm p = {round_um_value(points[i].x * kUmPerMm), round_um_value(points[i].y * kUmPerMm)};
        loop.push_back(p);
    }
    return loop;
}

bool place_triangulation(const Image &image, const TriangulationParams &params,
                         MotifPlacement &out, Refusal &refusal) {
    const std::vector<Cycle> &cycles = image.cycles;
    const double spacing = static_cast<double>(params.spacing_um);
    const Box box = outer_box_of(image);
    const double width = box.max_x - box.min_x;
    const double height = box.max_y - box.min_y;
    double perimeter = 0.0;
    for (std::size_t c = 0; c < cycles.size(); ++c) {
        for (std::size_t i = 0; i < cycles[c].size(); ++i) {
            const Point &a = cycles[c][i];
            const Point &b = cycles[c][(i + 1) % cycles[c].size()];
            perimeter += std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
        }
    }
    if (!within_nail_bound((width / spacing + 2.0) * (height / spacing + 2.0) + perimeter / spacing,
                           refusal))
        return false;

    // The flat refinement. The existing delaunay_refine takes a density field only as an option:
    // with none it draws the Poisson points at the constant radius of the spacing over the whole
    // frame, and the target size below is the same constant everywhere, so the image is never
    // read. The input is the outline with its nails already cut at the spacing, the minimum angle
    // stays at 20 degrees (fixed in delaunay_refine), and the seed is the fixed constant of R-14.
    // With one outer ring the outline is that ring and the holes are exclusion zones. With several
    // outer rings the layout is the box of the image, grown by a margin, and the rings of the
    // image (every outer ring and every hole) are the loops of the contour mode: one refinement
    // over all of them, with the nails kept inside the image by the even-odd rule.
    DelaunayInput input;
    if (image.outer_count == 1) {
        input.frame = FrameBox(width / kUmPerMm, height / kUmPerMm,
                               (box.min_x + box.max_x) / 2.0 / kUmPerMm,
                               (box.min_y + box.max_y) / 2.0 / kUmPerMm);
        input.outline = outline_points(cycles[0], spacing);
        for (std::size_t c = 1; c < cycles.size(); ++c)
            input.exclusions.push_back(outline_points(cycles[c], spacing));
    } else {
        const double margin = spacing + kTriangulationMarginUm;
        const double x0 = (box.min_x - margin) / kUmPerMm, x1 = (box.max_x + margin) / kUmPerMm;
        const double y0 = (box.min_y - margin) / kUmPerMm, y1 = (box.max_y + margin) / kUmPerMm;
        input.frame = FrameBox(x1 - x0, y1 - y0, (x0 + x1) / 2.0, (y0 + y1) / 2.0);
        const Point corners[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        input.outline.assign(corners, corners + 4);
        input.contour_domain = true;
        for (std::size_t c = 0; c < cycles.size(); ++c)
            input.shape_loops.push_back(ShapeLoop{loop_um(cycles[c], spacing), true});
        const Image *whole = &image;
        input.shape_inside = [whole](const PointUm &p) -> bool {
            return inside_image(*whole, static_cast<double>(p.x), static_cast<double>(p.y));
        };
    }
    input.spacing_um = params.spacing_um;
    input.density = NULL;
    const double target = spacing * spacing;
    input.target_squared_um2 = [target](double, double) -> double { return target; };
    Prng prng(kTriangulationSeed);
    DelaunayResult refined;
    try {
        refined = delaunay_refine(input, prng);
    } catch (const std::invalid_argument &error) {
        return refuse(refusal, RefusalCode::kNoStringFits,
                      std::string("no string of the pattern fits the shape: ") + error.what());
    }

    std::vector<Nail> nails;
    for (std::size_t i = 0; i < refined.nails.size(); ++i) {
        const Nail nail = {nails.size(), refined.nails[i].x, refined.nails[i].y};
        nails.push_back(nail);
    }
    if (!check_triangulation_nails(nails.size(), refusal))
        return false;
    // The sides of every outline cycle between two consecutive nails are edges (FR-005). The other
    // edges of the triangulation come from the Delaunay triangulation of these nails in the path
    // module.
    std::vector<GraphEdge> edges;
    for (std::size_t c = 0; c < cycles.size(); ++c)
        add_cycle_edges(cycles[c], nails, edges);
    out.nails = nails;
    out.edges = edges;
    out.dropped_lines = 0;
    return true;
}

// ---- Eulerian path: the outline nails ----

// The nails of one outline cycle in whole micrometers, thinned to `threshold_um`. A nail is kept
// when it is not nearer than the threshold to the last kept nail. The last kept nail is dropped
// while it is nearer than the threshold to the first one, so the closing pair is kept apart too.
std::vector<PointUm> thin_cycle(const std::vector<PointUm> &loop, std::int64_t threshold_um) {
    std::vector<PointUm> kept;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        if (kept.empty() ||
            !nearer_than(loop[i].x, loop[i].y, kept.back().x, kept.back().y, threshold_um))
            kept.push_back(loop[i]);
    }
    while (kept.size() >= 2 &&
           nearer_than(kept.back().x, kept.back().y, kept.front().x, kept.front().y, threshold_um))
        kept.pop_back();
    return kept;
}

// The nails of the outline of the image, cut as the triangulation cuts its outline
// (outline_points), then thinned by thin_cycle to max(spacing, min_distance_um). The sides between
// two consecutive nails of each cycle are the edges. No nail lies inside the shape. The count is
// bounded before the nails are made, as for the triangulation.
bool place_eulerian(const Image &image, const EulerianParams &params, std::int64_t min_distance_um,
                    MotifPlacement &out, Refusal &refusal) {
    const double spacing = static_cast<double>(params.spacing_um);
    const std::int64_t threshold_um = std::max(params.spacing_um, min_distance_um);
    // A side of length L gives max(1, floor(L / spacing)) nails, at most L / spacing + 1.
    double estimate = 0.0;
    for (std::size_t c = 0; c < image.cycles.size(); ++c) {
        const Cycle &cycle = image.cycles[c];
        for (std::size_t i = 0; i < cycle.size(); ++i) {
            const Point &a = cycle[i];
            const Point &b = cycle[(i + 1) % cycle.size()];
            const double length = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
            estimate += length / spacing + 1.0;
        }
    }
    if (!within_nail_bound(estimate, refusal))
        return false;

    std::vector<Nail> nails;
    for (std::size_t c = 0; c < image.cycles.size(); ++c) {
        const std::vector<PointUm> loop =
            thin_cycle(loop_um(image.cycles[c], spacing), threshold_um);
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Nail nail = {nails.size(), loop[i].x, loop[i].y};
            nails.push_back(nail);
        }
    }
    if (!check_outline_nails(nails.size(), refusal))
        return false;
    std::vector<GraphEdge> edges;
    for (std::size_t c = 0; c < image.cycles.size(); ++c)
        add_cycle_edges(image.cycles[c], nails, edges);
    out.nails = nails;
    out.edges = edges;
    out.dropped_lines = 0;
    return true;
}

// ---- Polygonal patterns (R-07) ----

// The test of a lattice point against the image: inside it (even-odd rule over every outer ring
// and every hole) or on an outline within 1 um.
class ShapeTest {
public:
    explicit ShapeTest(const Image &image)
        : cycles_(image.cycles), image_(image), box_(outer_box_of(image)) {}

    bool fits(double x, double y) const {
        if (x < box_.min_x - kOutlineToleranceUm || x > box_.max_x + kOutlineToleranceUm ||
            y < box_.min_y - kOutlineToleranceUm || y > box_.max_y + kOutlineToleranceUm)
            return false;
        if (inside_image(image_, x, y))
            return true;
        for (std::size_t c = 0; c < cycles_.size(); ++c) {
            const Cycle &cycle = cycles_[c];
            for (std::size_t i = 0; i < cycle.size(); ++i) {
                double along = 0.0;
                if (distance_to_side(x, y, cycle[i], cycle[(i + 1) % cycle.size()], along) <=
                    kOutlineToleranceUm)
                    return true;
            }
        }
        return false;
    }

private:
    const std::vector<Cycle> &cycles_;
    const Image &image_;
    Box box_;
};

// The nodes and edges of a lattice, limited to the box of the outer outline. A node is created the
// first time an edge needs it, so the numbering follows the order of the edges. Nodes at an equal
// micrometer position are one node, and an edge appears once.
class LatticeBuilder {
public:
    explicit LatticeBuilder(const Box &box)
        : min_x_(round_um_value(std::floor(box.min_x)) - 1),
          min_y_(round_um_value(std::floor(box.min_y)) - 1),
          max_x_(round_um_value(std::ceil(box.max_x)) + 1),
          max_y_(round_um_value(std::ceil(box.max_y)) + 1) {}

    // Adds the edge between two positions given in micrometers, each rounded once here. An end
    // outside the box of the outline cannot lie in the shape, so such an edge is left out.
    void add_edge(double x0, double y0, double x1, double y1) {
        const std::int64_t ax = round_um_value(x0);
        const std::int64_t ay = round_um_value(y0);
        const std::int64_t bx = round_um_value(x1);
        const std::int64_t by = round_um_value(y1);
        if (!in_box(ax, ay) || !in_box(bx, by) || (ax == bx && ay == by))
            return;
        const std::size_t a = table_.add(ax, ay);
        const std::size_t b = table_.add(bx, by);
        if (!seen_.insert(std::make_pair(std::min(a, b), std::max(a, b))).second)
            return;
        const GraphEdge edge = {a, b, segment_length_um(ax, ay, bx, by)};
        edges_.push_back(edge);
    }

    const std::vector<Nail> &nodes() const { return table_.nails(); }
    const std::vector<GraphEdge> &edges() const { return edges_; }

private:
    bool in_box(std::int64_t x, std::int64_t y) const {
        return x >= min_x_ && x <= max_x_ && y >= min_y_ && y <= max_y_;
    }

    std::int64_t min_x_;
    std::int64_t min_y_;
    std::int64_t max_x_;
    std::int64_t max_y_;
    NailTable table_;
    std::vector<GraphEdge> edges_;
    std::set<std::pair<std::size_t, std::size_t> > seen_;
};

// The integer range [first, last] of the indices i with lo <= c + i * unit <= hi.
void index_range(double lo, double hi, double c, double unit, std::int64_t &first,
                 std::int64_t &last) {
    first = static_cast<std::int64_t>(std::ceil((lo - c) / unit));
    last = static_cast<std::int64_t>(std::floor((hi - c) / unit));
}

// Squares: nodes at (i s, j s) from the center, edges to (i + 1, j) and (i, j + 1).
void build_squares(const Box &box, double cx, double cy, double s, LatticeBuilder &lattice) {
    std::int64_t i0 = 0, i1 = 0, j0 = 0, j1 = 0;
    index_range(box.min_x - 1.0, box.max_x + 1.0, cx, s, i0, i1);
    index_range(box.min_y - 1.0, box.max_y + 1.0, cy, s, j0, j1);
    for (std::int64_t j = j0; j <= j1; ++j) {
        for (std::int64_t i = i0; i <= i1; ++i) {
            const double x = cx + static_cast<double>(i) * s;
            const double y = cy + static_cast<double>(j) * s;
            lattice.add_edge(x, y, cx + static_cast<double>(i + 1) * s, y);
            lattice.add_edge(x, y, x, cy + static_cast<double>(j + 1) * s);
        }
    }
}

// Diamonds: the basis (a, a) and (-a, a), with a = s / sqrt(2) rounded to a whole micrometer. In
// the coordinates (u, v) of the nodes (u a, v a), the nodes are the pairs with u + v even, and the
// edges go to (u + 1, v + 1) and (u - 1, v + 1). The rounded basis keeps every edge within 1 um of
// s.
void build_diamonds(const Box &box, double cx, double cy, double s, LatticeBuilder &lattice) {
    const double a = static_cast<double>(round_um_value(s / std::sqrt(2.0)));
    std::int64_t u0 = 0, u1 = 0, v0 = 0, v1 = 0;
    index_range(box.min_x - 1.0, box.max_x + 1.0, cx, a, u0, u1);
    index_range(box.min_y - 1.0, box.max_y + 1.0, cy, a, v0, v1);
    for (std::int64_t v = v0; v <= v1; ++v) {
        for (std::int64_t u = u0; u <= u1; ++u) {
            if ((u + v) % 2 != 0)
                continue;
            const double x = cx + static_cast<double>(u) * a;
            const double y = cy + static_cast<double>(v) * a;
            const double up = cy + static_cast<double>(v + 1) * a;
            lattice.add_edge(x, y, cx + static_cast<double>(u + 1) * a, up);
            lattice.add_edge(x, y, cx + static_cast<double>(u - 1) * a, up);
        }
    }
}

// Honeycomb: hexagons of edge s with a horizontal top side, the center of one hexagon at the center
// of the box. The hexagon (i, j) has its center at (1.5 s i, h (i + 2 j)) with h = s sqrt(3) / 2.
// Its corners are given by kCorner as twice the x offset in units of s / 2 and the y offset in
// units of h. A corner shared by two hexagons gets the same numbers from both, so it is one node.
void build_honeycomb(const Box &box, double cx, double cy, double s, LatticeBuilder &lattice) {
    static const int kCorner[6][2] = {{2, 0}, {1, 1}, {-1, 1}, {-2, 0}, {-1, -1}, {1, -1}};
    const double h = std::sqrt(3.0) / 2.0 * s;
    std::int64_t i0 = 0, i1 = 0, m0 = 0, m1 = 0;
    index_range(box.min_x - 1.0 - s, box.max_x + 1.0 + s, cx, 1.5 * s, i0, i1);
    index_range(box.min_y - 1.0 - h, box.max_y + 1.0 + h, cy, h, m0, m1);
    for (std::int64_t i = i0; i <= i1; ++i) {
        // m = i + 2 j runs from m0 to m1, one hexagon more at each end absorbs the integer
        // division.
        const std::int64_t j0 = (m0 - i) / 2 - 1;
        const std::int64_t j1 = (m1 - i) / 2 + 1;
        for (std::int64_t j = j0; j <= j1; ++j) {
            const std::int64_t m = i + 2 * j;
            double x[6];
            double y[6];
            for (int k = 0; k < 6; ++k) {
                const double twice_x =
                    3.0 * s * static_cast<double>(i) + s * static_cast<double>(kCorner[k][0]);
                x[k] = cx + twice_x / 2.0;
                y[k] = cy + static_cast<double>(m + kCorner[k][1]) * h;
            }
            for (int k = 0; k < 6; ++k)
                lattice.add_edge(x[k], y[k], x[(k + 1) % 6], y[(k + 1) % 6]);
        }
    }
}

bool place_polygonal(const Image &image, const PolygonalParams &params,
                     MotifPlacement &out, Refusal &refusal) {
    const double s = static_cast<double>(params.cell_size_um);
    const Box box = outer_box_of(image);
    const double cx = (box.min_x + box.max_x) / 2.0;
    const double cy = (box.min_y + box.max_y) / 2.0;
    const double columns = (box.max_x - box.min_x) / s + 3.0;
    const double rows = (box.max_y - box.min_y) / s + 3.0;
    if (!within_nail_bound(columns * rows, refusal))
        return false;

    LatticeBuilder lattice(box);
    switch (params.shape) {
    case PolygonShape::kSquares:
        build_squares(box, cx, cy, s, lattice);
        break;
    case PolygonShape::kDiamonds:
        build_diamonds(box, cx, cy, s, lattice);
        break;
    case PolygonShape::kHoneycomb:
        build_honeycomb(box, cx, cy, s, lattice);
        break;
    }

    // An edge is kept when both ends and its middle lie in the shape or on its outline. The nails
    // are the ends of the kept edges, numbered in the order of the nodes.
    const std::vector<Nail> &nodes = lattice.nodes();
    const ShapeTest shape(image);
    std::vector<signed char> fits(nodes.size(), 0); // 0 not known yet, 1 fits, 2 does not fit
    std::vector<bool> used(nodes.size(), false);
    std::vector<bool> kept(lattice.edges().size(), false);
    std::size_t kept_count = 0;
    for (std::size_t e = 0; e < lattice.edges().size(); ++e) {
        const GraphEdge &edge = lattice.edges()[e];
        const std::size_t ends[2] = {edge.from, edge.to};
        bool ok = true;
        for (int k = 0; k < 2 && ok; ++k) {
            if (fits[ends[k]] == 0) {
                const Nail &node = nodes[ends[k]];
                const bool inside =
                    shape.fits(static_cast<double>(node.x_um), static_cast<double>(node.y_um));
                fits[ends[k]] = inside ? 1 : 2;
            }
            ok = fits[ends[k]] == 1;
        }
        if (ok) {
            const Nail &a = nodes[edge.from];
            const Nail &b = nodes[edge.to];
            ok = shape.fits((static_cast<double>(a.x_um) + static_cast<double>(b.x_um)) / 2.0,
                            (static_cast<double>(a.y_um) + static_cast<double>(b.y_um)) / 2.0);
        }
        if (ok) {
            kept[e] = true;
            used[edge.from] = true;
            used[edge.to] = true;
            ++kept_count;
        }
    }
    if (!check_lattice_edges(kept_count, refusal))
        return false;

    std::vector<std::size_t> renumbered(nodes.size(), 0);
    std::vector<Nail> nails;
    for (std::size_t n = 0; n < nodes.size(); ++n) {
        if (!used[n])
            continue;
        renumbered[n] = nails.size();
        const Nail nail = {nails.size(), nodes[n].x_um, nodes[n].y_um};
        nails.push_back(nail);
    }
    std::vector<GraphEdge> edges;
    for (std::size_t e = 0; e < lattice.edges().size(); ++e) {
        if (!kept[e])
            continue;
        const GraphEdge &edge = lattice.edges()[e];
        const GraphEdge renumbered_edge = {renumbered[edge.from], renumbered[edge.to],
                                           edge.length_um};
        edges.push_back(renumbered_edge);
    }
    out.nails = nails;
    out.edges = edges;
    out.dropped_lines = 0;
    return true;
}

} // namespace

bool place_motif(const SolidShape &shape, const Motif &motif, std::int64_t min_distance_um,
                 MotifPlacement &out, Refusal &refusal) {
    Image image;
    if (!image_of(shape, image))
        return refuse(refusal, RefusalCode::kNoSolidShape, "no solid shape lies in the layout");
    if (!check_min_distance(motif, min_distance_um, refusal))
        return false;

    MotifPlacement result;
    bool placed = false;
    switch (motif.pattern) {
    case MotifPattern::kHatching:
        placed = place_hatching(image, motif.hatching, min_distance_um, result, refusal);
        break;
    case MotifPattern::kTriangulation:
        placed = place_triangulation(image, motif.triangulation, result, refusal);
        break;
    case MotifPattern::kPolygonalPatterns:
        placed = place_polygonal(image, motif.polygonal, result, refusal);
        break;
    case MotifPattern::kEulerianPath:
        placed = place_eulerian(image, motif.eulerian, min_distance_um, result, refusal);
        break;
    }
    if (!placed)
        return false;
    out = result;
    return true;
}

std::vector<CornerPoint> keep_corners(const std::vector<CornerPoint> &corners, const std::vector<Nail> &ends,
                                      std::int64_t min_distance_um) {
    std::vector<CornerPoint> kept;
    for (std::size_t c = 0; c < corners.size(); ++c) {
        // shortcut: every corner is compared with every end, O(corners x ends). A grid of the ends is the upgrade when an
        // image has thousands of corners.
        bool near = false;
        for (std::size_t e = 0; e < ends.size() && !near; ++e)
            near = nearer_than(corners[c].x_um, corners[c].y_um, ends[e].x_um, ends[e].y_um, min_distance_um);
        for (std::size_t k = 0; k < kept.size() && !near; ++k)
            near = nearer_than(corners[c].x_um, corners[c].y_um, kept[k].x_um, kept[k].y_um, min_distance_um);
        if (!near)
            kept.push_back(corners[c]);
    }
    return kept;
}

bool check_motif_request(const MotifRequest &request, Motif &motif, Refusal &refusal) {
    if (request.photograph) {
        refusal.code = RefusalCode::kNotSolidShapes;
        refusal.reason = "the image is not solid shapes";
        return false;
    }
    if (!parse_motif(request.motif_json, motif, refusal))
        return false;
    if (request.has_string_diameter &&
        !check_string_diameter(motif, round_to_um(request.string_diameter_mm), refusal))
        return false;
    return check_min_distance(motif, round_to_um(request.min_distance_mm), refusal);
}

std::vector<bool> nails_clear_of_edge(const std::vector<Point> &outline,
                                      std::int64_t min_distance_um,
                                      const std::vector<Nail> &nails) {
    std::vector<bool> clear(nails.size());
    for (std::size_t n = 0; n < nails.size(); ++n)
        clear[n] = clear_of_outer_contour(outline, min_distance_um,
                                          PointUm{nails[n].x_um, nails[n].y_um});
    return clear;
}

namespace {

// The index of a nail that is dropped, in the renumbering of drop_nails_on_edge.
const std::size_t kDroppedNail = static_cast<std::size_t>(-1);

// Drops the nails of `placement` that lie closer than `min_distance_um` to the support outline
// (nails_clear_of_edge). The kept nails keep their order and are renumbered from 0. An edge with
// a dropped end is dropped too. Returns the count of dropped nails.
std::size_t drop_nails_on_edge(const std::vector<Point> &outline, std::int64_t min_distance_um,
                               MotifPlacement &placement) {
    const std::vector<bool> clear = nails_clear_of_edge(outline, min_distance_um, placement.nails);
    std::vector<std::size_t> renumbered(placement.nails.size(), kDroppedNail);
    std::vector<Nail> nails;
    for (std::size_t n = 0; n < placement.nails.size(); ++n) {
        const Nail &nail = placement.nails[n];
        if (!clear[n])
            continue;
        renumbered[n] = nails.size();
        const Nail kept = {nails.size(), nail.x_um, nail.y_um};
        nails.push_back(kept);
    }
    std::vector<GraphEdge> edges;
    for (std::size_t e = 0; e < placement.edges.size(); ++e) {
        const GraphEdge &edge = placement.edges[e];
        if (renumbered[edge.from] == kDroppedNail || renumbered[edge.to] == kDroppedNail)
            continue;
        const GraphEdge kept = {renumbered[edge.from], renumbered[edge.to], edge.length_um};
        edges.push_back(kept);
    }
    const std::size_t dropped = placement.nails.size() - nails.size();
    placement.nails = nails;
    placement.edges = edges;
    return dropped;
}

} // namespace

bool run_motif(const MotifRequest &request, const SolidShape &image,
               const std::vector<CornerPoint> &corners, MotifRun &out, Refusal &refusal) {
    const std::int64_t min_distance_um = round_to_um(request.min_distance_mm);
    MotifRun run;
    if (!check_motif_request(request, run.motif, refusal))
        return false;
    if (image.outers.empty()) {
        refusal.code = RefusalCode::kNoSolidShape;
        refusal.reason = "no solid shape lies in the image";
        return false;
    }
    if (!place_motif(image, run.motif, min_distance_um, run.placement, refusal))
        return false;
    // The corners are compared with the kept nails only, so a dropped nail blocks no corner. With
    // the support edge rule off, neither the nails nor the corners are dropped for the outline.
    if (request.support_edge_rule)
        run.dropped_min_distance =
            drop_nails_on_edge(request.outline, min_distance_um, run.placement);
    std::vector<CornerPoint> clear_corners;
    for (std::size_t c = 0; c < corners.size(); ++c) {
        const PointUm corner = {corners[c].x_um, corners[c].y_um};
        if (!request.support_edge_rule ||
            clear_of_outer_contour(request.outline, min_distance_um, corner))
            clear_corners.push_back(corners[c]);
        else
            ++run.dropped_min_distance;
    }
    run.corners = keep_corners(clear_corners, run.placement.nails, min_distance_um);
    const std::size_t nail_count = run.placement.nails.size() + run.corners.size();
    if (request.max_nails != 0 && !check_nail_cap(nail_count, request.max_nails, refusal))
        return false;
    out = std::move(run);
    return true;
}

} // namespace placement
} // namespace loomora
