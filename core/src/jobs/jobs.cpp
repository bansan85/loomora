#include "jobs/jobs.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <vector>

#include "loomora.h"
#include "errors.hpp"
#include "format/json/json_in.hpp"
#include "format/json/json_out.hpp"
#include "placement/fill_rules.hpp"
#include "placement/motif.hpp"
#include "shape/shape.hpp"
#include "utf8.hpp"

namespace loomora {
namespace jobs {

const char *const kEntryName = "compute.json";

namespace {

using format::FormatError;
using format::Issue;
using format::Report;
using format::json::Value;
typedef format::json::Document::AllocatorType Allocator;

// Throws the refusal of a field: LOOMORA_ERR_INVALID_ITEM, code `code`, message "<field>: <why>".
[[noreturn]] void refuse(const char *code, const std::string &field, const std::string &why) {
    Issue issue;
    issue.severity = format::kError;
    issue.code = code;
    issue.entry = kEntryName;
    issue.message = field + ": " + why;
    throw FormatError(LOOMORA_ERR_INVALID_ITEM, issue);
}

std::string type_name(const Value &v) {
    switch (v.GetType()) {
    case rapidjson::kNullType: return "null";
    case rapidjson::kFalseType:
    case rapidjson::kTrueType: return "a boolean";
    case rapidjson::kObjectType: return "an object";
    case rapidjson::kArrayType: return "an array";
    case rapidjson::kStringType: return "a string";
    default: return "a number";
    }
}

std::string join(const std::string &parent, const std::string &name) {
    return parent.empty() ? name : parent + "." + name;
}

// The member `name` of `obj`, or null.
const Value *find(const Value &obj, const char *name) {
    Value::ConstMemberIterator it = obj.FindMember(name);
    return it == obj.MemberEnd() ? nullptr : &it->value;
}

const Value &object_at(const Value &v, const std::string &path) {
    if (!v.IsObject())
        refuse("jobs.type", path, "must be an object, found " + type_name(v));
    return v;
}

const Value &required(const Value &obj, const char *name, const std::string &parent) {
    const Value *v = find(obj, name);
    if (v == nullptr)
        refuse("jobs.missing", join(parent, name), "required member is missing");
    return *v;
}

std::string show(double d) { return format::json::format_double(d); }

// A finite number in [lo, hi], or in (lo, hi] when `lo_open`.
void number_in(const Value &v, const std::string &path, double lo, double hi, bool lo_open = false) {
    if (!v.IsNumber())
        refuse("jobs.type", path, "must be a number, found " + type_name(v));
    const double d = v.GetDouble();
    if (!std::isfinite(d))
        refuse("jobs.value", path, "must be a finite number");
    if (d > hi || (lo_open ? d <= lo : d < lo))
        refuse("jobs.value", path,
               std::string("must be ") + (lo_open ? "greater than " : "from ") + show(lo) +
                   (lo_open ? " and at most " : " to ") + show(hi));
}

// An integer in [lo, hi] (a JSON number written with a fraction or an exponent is not one).
std::int64_t integer_in(const Value &v, const std::string &path, std::int64_t lo, std::int64_t hi) {
    if (!v.IsInt64() && !v.IsUint64())
        refuse("jobs.type", path, v.IsNumber() ? "must be an integer" : "must be an integer, found " + type_name(v));
    if (!v.IsInt64() || v.GetInt64() < lo || v.GetInt64() > hi)
        refuse("jobs.value", path, "must be an integer from " + format::json::dec(static_cast<std::uint64_t>(lo)) +
                                       " to " + format::json::dec(static_cast<std::uint64_t>(hi)));
    return v.GetInt64();
}

void boolean_at(const Value &v, const std::string &path) {
    if (!v.IsBool())
        refuse("jobs.type", path, "must be true or false, found " + type_name(v));
}

// A string that is one of the NULL-ended list `allowed` (the closed lists of ADR 0025).
std::string token_in(const Value &v, const std::string &path, const char *const *allowed) {
    if (!v.IsString())
        refuse("jobs.type", path, "must be a string, found " + type_name(v));
    const std::string s(v.GetString(), v.GetStringLength());
    std::string list;
    for (const char *const *a = allowed; *a != nullptr; ++a) {
        if (s == *a)
            return s;
        list += std::string(list.empty() ? "" : ", ") + *a;
    }
    refuse("jobs.token", path, "must be one of " + list);
}

const char *const kNetworkModes[] = {"local", nullptr};
const char *const kInvertModes[] = {"auto", "manual", nullptr};
const char *const kImageTypes[] = {"solid_shapes", "photograph", nullptr};
const char *const kColourModes[] = {"gray", "color", nullptr};
// The placements of the anchored rules of an image (data-model.md, Anchored rules). The outline is
// a fixed nail fill.
const char *const kAnchoredPlacements[] = {"edge", "density", "mesh", "motif", nullptr};
const char *const kFillPatterns[] = {"none", "hatching", "triangulation", "polygonal_patterns", "eulerian_path", nullptr};
const char *const kResolutions[] = {"standard", "high_quality", "low_memory", nullptr};
// The pairing of the doubled strings of a vector run (spec 010, FR-021): the closed list of
// compute.pairing.
const char *const kPairings[] = {"greedy_local", "exact", nullptr};
const char *const kPathModes[] = {"photo", "vector", nullptr};
const char *const kAlgorithms[] = {"greedy", "least_squares", "metaheuristic", nullptr};
const char *const kEngines[] = {"auto", "cpu", "gpu", nullptr};
const char *const kStrategies[] = {"sequential", "interleaved", nullptr};
const char *const kDetectors[] = {"canny", "sobel", nullptr};
const char *const kDensityMethods[] = {"blue_noise", "voronoi_halftoning", "poisson_disk_sampling", nullptr};
const char *const kMeshMethods[] = {"adaptive_grid", "delaunay_triangulation", nullptr};
// The interior placement of a layout (spec 011, data-model.md, nailing area table): absent is grid.
const char *const kLayoutMethods[] = {"delaunay", "grid", nullptr};
// The fill of a layout (spec 011, data-model.md, nailing area table): absent is outline.
const char *const kLayoutFills[] = {"interior", "outline", nullptr};
const char *const kPolygonShapes[] = {"squares", "diamonds", "honeycomb", nullptr};
const char *const kVariants[] = {"genetic_algorithm", "simulated_annealing", nullptr};

const std::int64_t kMaxId = 4294967295LL;
// The largest next_string_id: 2^32, the highest value usable on 32-bit platforms (research.md D2,
// as ADR 0030).
const std::uint64_t kMaxStringCounter = 4294967296ULL;
// The highest line count of a String (line_count, and its default of contracts/c-api.md
// section 7.1).
const std::int64_t kMaxLineCount = 100000;
const char *const kStringIncomplete = "jobs.string_incomplete";
// The longest name of a String, in Unicode characters (code points).
const std::size_t kMaxNameCharacters = 256;
// The tolerance of the comparisons of a crop with the edges of its image (fractions), and the minimum size of a crop
// in pixels of the source image (spec 007, FR-013).
const double kEpsilon = 1e-9;
const double kMinCropPx = 16.0;
// The Edge defaults of a reset anchored fill (spec 014, research R18): the values the UI gives to
// Edge.
const char *const kEdgeDetector = "canny";
const std::int64_t kEdgeLowThreshold = 50;
const std::int64_t kEdgeHighThreshold = 150;

// Any member of `obj` that is not in `names` is refused.
void unknown_members(const Value &obj, const std::string &path, const char *const *names) {
    for (Value::ConstMemberIterator it = obj.MemberBegin(); it != obj.MemberEnd(); ++it) {
        const std::string name(it->name.GetString(), it->name.GetStringLength());
        bool known = false;
        for (const char *const *n = names; *n != nullptr; ++n)
            known = known || name == *n;
        if (!known)
            refuse("jobs.unknown", join(path, name), "unknown member of a closed object");
    }
}

// The members of an object that is closed: every member of `names` is required, any other is refused.
void closed_members(const Value &obj, const std::string &path, const char *const *names) {
    for (const char *const *n = names; *n != nullptr; ++n)
        required(obj, *n, path);
    unknown_members(obj, path, names);
}

// The thresholds are both required, from 0 to 255, and high_threshold is at least low_threshold for both detectors
// (ADR 0025, point 6; ADR 0033, point 4). black_white_threshold (spec 008, FR-010) is optional, from 0 to 255: an older
// file lacks it, and then the Otsu default is used.
void check_edge(const Value &v, const std::string &path) {
    static const char *const required_names[] = {"detector", "low_threshold", "high_threshold", nullptr};
    static const char *const names[] = {"detector", "low_threshold", "high_threshold", "black_white_threshold",
                                        nullptr};
    object_at(v, path);
    for (const char *const *n = required_names; *n != nullptr; ++n)
        required(v, *n, path);
    unknown_members(v, path, names);
    token_in(*find(v, "detector"), join(path, "detector"), kDetectors);
    const std::int64_t low = integer_in(*find(v, "low_threshold"), join(path, "low_threshold"), 0, 255);
    const std::int64_t high = integer_in(*find(v, "high_threshold"), join(path, "high_threshold"), 0, 255);
    if (high < low)
        refuse("jobs.value", join(path, "high_threshold"), "must be at least low_threshold");
    if (const Value *bw = find(v, "black_white_threshold"))
        integer_in(*bw, join(path, "black_white_threshold"), 0, 255);
}

void check_density(const Value &v, const std::string &path) {
    static const char *const names[] = {"method", "percent", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    token_in(*find(v, "method"), join(path, "method"), kDensityMethods);
    number_in(*find(v, "percent"), join(path, "percent"), 0, 100);
}

// The mesh object of an anchored fill: method and grid_spacing_mm are required, and there is no
// contours member, as an anchored mesh always follows the contours (ADR 0044).
void check_mesh(const Value &v, const std::string &path) {
    static const char *const names[] = {"method", "grid_spacing_mm", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    token_in(*find(v, "method"), join(path, "method"), kMeshMethods);
    number_in(*find(v, "grid_spacing_mm"), join(path, "grid_spacing_mm"), 1, 100);
}

// A string of 1 to `max` bytes (the parser has checked that it is UTF-8, so its length is in bytes).
void text_in(const Value &v, const std::string &path, std::size_t max) {
    if (!v.IsString())
        refuse("jobs.type", path, "must be a string, found " + type_name(v));
    if (v.GetStringLength() == 0 || v.GetStringLength() > max)
        refuse("jobs.value", path, "must be from 1 to " + format::json::dec(max) + " bytes of UTF-8");
}

std::string str_of(const Value &v) { return std::string(v.GetString(), v.GetStringLength()); }

// The name of a String (data-model.md, String): required, at most kMaxNameCharacters Unicode
// characters (code points, the unit of maxLength in compute.schema.json), and valid UTF-8.
void name_in(const Value &v, const std::string &path) {
    if (!v.IsString())
        refuse("jobs.type", path, "must be a string, found " + type_name(v));
    std::size_t characters = 0;
    try {
        characters = loomora::decode_utf8(str_of(v)).size();
    } catch (const loomora::InvalidUtf8 &) {
        refuse("jobs.value", path, "must be valid UTF-8");
    }
    if (characters == 0)
        refuse("jobs.value", path, "required before Save");
    if (characters > kMaxNameCharacters)
        refuse("jobs.value", path, "must be at most " + format::json::dec(kMaxNameCharacters) + " characters");
}

// hatching: a closed object (ADR 0028, point 2).
void check_hatching(const Value &v, const std::string &path) {
    static const char *const names[] = {"angle_deg", "step_mm", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    number_in(*find(v, "angle_deg"), join(path, "angle_deg"), 0, 180);
    number_in(*find(v, "step_mm"), join(path, "step_mm"), 1, 100);
}

// polygonal_patterns: a closed object (ADR 0028, point 2).
void check_polygonal(const Value &v, const std::string &path) {
    static const char *const names[] = {"shape", "cell_size_mm", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    token_in(*find(v, "shape"), join(path, "shape"), kPolygonShapes);
    number_in(*find(v, "cell_size_mm"), join(path, "cell_size_mm"), 1, 100);
}

// least_squares: a closed object (ADR 0028, point 2).
void check_least_squares(const Value &v, const std::string &path) {
    static const char *const names[] = {"regularisation_lambda", "non_negative", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    number_in(*find(v, "regularisation_lambda"), join(path, "regularisation_lambda"), 0, 1000);
    boolean_at(*find(v, "non_negative"), join(path, "non_negative"));
}

// metaheuristic: a closed object (ADR 0028, point 2).
void check_metaheuristic(const Value &v, const std::string &path) {
    static const char *const names[] = {"variant", "iterations", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    token_in(*find(v, "variant"), join(path, "variant"), kVariants);
    integer_in(*find(v, "iterations"), join(path, "iterations"), 1, 1000000);
}

// spools: an array of distinct spool ids, each an integer from 0 to 4294967295 (ADR 0028, point 2),
// with at least one entry. The entries that name no spool of the project are removed afterwards, by
// validate (ADR 0028, point 3).
void check_spools(const Value &v, const std::string &path) {
    if (!v.IsArray())
        refuse("jobs.type", path, "must be an array, found " + type_name(v));
    if (v.Size() == 0)
        refuse("jobs.value", path, "must list at least one spool");
    std::set<std::int64_t> seen;
    for (rapidjson::SizeType i = 0; i < v.Size(); ++i) {
        const std::int64_t id = integer_in(v[i], path + "[" + format::json::dec(i) + "]", 0, kMaxId);
        if (!seen.insert(id).second)
            refuse("jobs.value", path, "spool " + format::json::dec(static_cast<std::uint64_t>(id)) + " is listed twice");
    }
}

// An object of compute named like a choice (the fill_pattern or the algorithm token `value`):
// checked when it is present, refused when the choice `taken` is not the one it is for (ADR 0028,
// point 2). When it is absent it is supplied with the defaults of the page by
// complete_compute_path.
typedef void (*Check)(const Value &, const std::string &);
void choice_object(const Value &p, const std::string &path, const char *name, bool taken, const char *field,
                   const std::string &value, Check check) {
    const Value *o = find(p, name);
    if (o == nullptr)
        return;
    if (!taken)
        refuse("jobs.value", join(path, name), std::string("not allowed for ") + field + " " + value);
    check(*o, join(path, name));
}

// A key of `layouts`, `images` or `strings`: a canonical decimal integer (digits only, no leading
// zero except "0" itself) of at most 4294967295.
std::uint32_t id_key(const Value &name, const std::string &parent) {
    const std::string key(name.GetString(), name.GetStringLength());
    const std::string path = join(parent, key);
    if (key.empty() || key.size() > 10)
        refuse("jobs.key", path, "the key must be an item id (decimal digits, at most 4294967295)");
    std::uint64_t id = 0;
    for (std::size_t i = 0; i < key.size(); ++i) {
        if (key[i] < '0' || key[i] > '9')
            refuse("jobs.key", path, "the key must be an item id (decimal digits, at most 4294967295)");
        id = id * 10 + static_cast<std::uint64_t>(key[i] - '0');
    }
    if (id > static_cast<std::uint64_t>(kMaxId))
        refuse("jobs.key", path, "the key must be an item id (decimal digits, at most 4294967295)");
    if (key.size() > 1 && key[0] == '0')
        refuse("jobs.key", path, "the key must be a canonical item id (no leading zero)");
    return static_cast<std::uint32_t>(id);
}

// The member name of `name` as a string.
std::string key_of(const Value &name) {
    return std::string(name.GetString(), name.GetStringLength());
}

// The image adjustments (ADR 0025): every member is optional and range-checked when present.
void check_adjustments(const Value &adj, const std::string &path) {
    object_at(adj, path);
    const Value *v;
    if ((v = find(adj, "brightness")) != nullptr)
        number_in(*v, join(path, "brightness"), -100, 100);
    if ((v = find(adj, "contrast")) != nullptr)
        number_in(*v, join(path, "contrast"), -100, 100);
    if ((v = find(adj, "gamma")) != nullptr)
        number_in(*v, join(path, "gamma"), 0.1, 3);
    if ((v = find(adj, "blur")) != nullptr)
        number_in(*v, join(path, "blur"), 0, 100);
    if ((v = find(adj, "threshold")) != nullptr)
        integer_in(*v, join(path, "threshold"), 0, 255);
    if ((v = find(adj, "grayscale")) != nullptr)
        boolean_at(*v, join(path, "grayscale"));
    if ((v = find(adj, "invert")) != nullptr)
        boolean_at(*v, join(path, "invert"));
    if ((v = find(adj, "invert_mode")) != nullptr)
        token_in(*v, join(path, "invert_mode"), kInvertModes);
    if ((v = find(adj, "type")) != nullptr)
        token_in(*v, join(path, "type"), kImageTypes);
    if ((v = find(adj, "mode")) != nullptr)
        token_in(*v, join(path, "mode"), kColourModes);
}

// Checks the compute object of a String at `path` (strings.<id>.compute). It keeps the rules of ADR
// 0025 as amended by ADR 0026 and ADR 0028, and the members of spec 014 (research R5). `nail_count`
// and `transparency` are not stored: a file that holds them keeps them as unknown members, never
// read (the opacity of a job is the spool's). `start_nail` is a nail id or null: check_string
// refuses a value other than null for an anchored String. The members of ADR 0028 are checked when
// present, and the ones a file lacks are supplied by complete_compute_path.
void check_compute_path(const Value &p, const std::string &path) {
    object_at(p, path);
    token_in(required(p, "mode", path), join(path, "mode"), kPathModes);
    token_in(required(p, "algorithm", path), join(path, "algorithm"), kAlgorithms);
    token_in(required(p, "fill_pattern", path), join(path, "fill_pattern"), kFillPatterns);
    number_in(required(p, "max_length_m", path), join(path, "max_length_m"), 0, 100000, true);
    number_in(required(p, "error_threshold_pct", path), join(path, "error_threshold_pct"), 0, 100);
    const Value &start = required(p, "start_nail", path);
    if (!start.IsNull())
        integer_in(start, join(path, "start_nail"), 0, kMaxId);
    integer_in(required(p, "line_count", path), join(path, "line_count"), 1, kMaxLineCount);
    // The string is the diameter of the spool of the job (path computation, research D15), and the contrast is not used
    // by the computation (ADR 0039): both members are optional, and range-checked when a file still holds them.
    if (const Value *diameter = find(p, "string_diameter_mm"))
        number_in(*diameter, join(path, "string_diameter_mm"), 0, 100, true);
    if (const Value *contrast = find(p, "contrast"))
        number_in(*contrast, join(path, "contrast"), -100, 100);
    token_in(required(p, "resolution", path), join(path, "resolution"), kResolutions);
    token_in(required(p, "engine", path), join(path, "engine"), kEngines);
    token_in(required(p, "strategy", path), join(path, "strategy"), kStrategies);
    // The object of the chosen pattern and of the chosen algorithm (ADR 0028, point 2).
    const std::string fill = str_of(*find(p, "fill_pattern"));
    const std::string algorithm = str_of(*find(p, "algorithm"));
    choice_object(p, path, "hatching", fill == "hatching", "fill_pattern", fill, check_hatching);
    choice_object(p, path, "polygonal_patterns", fill == "polygonal_patterns", "fill_pattern", fill, check_polygonal);
    choice_object(p, path, "least_squares", algorithm == "least_squares", "algorithm", algorithm, check_least_squares);
    choice_object(p, path, "metaheuristic", algorithm == "metaheuristic", "algorithm", algorithm, check_metaheuristic);
    // pairing (spec 010, FR-021, D3): read by triangulation and polygonal_patterns only. Another pattern refuses it as a
    // member of another pattern. complete_compute_path supplies greedy_local when it is absent.
    if (const Value *pairing = find(p, "pairing")) {
        if (fill != "triangulation" && fill != "polygonal_patterns")
            refuse("jobs.value", join(path, "pairing"), "not allowed for fill_pattern " + fill);
        token_in(*pairing, join(path, "pairing"), kPairings);
    }
    if (const Value *seed = find(p, "seed"))
        integer_in(*seed, join(path, "seed"), 0, 2147483647);
    if (const Value *compare = find(p, "compare_strategies"))
        boolean_at(*compare, join(path, "compare_strategies"));
    if (const Value *name = find(p, "result_name"))
        text_in(*name, join(path, "result_name"), 256);
}

// A seed: exactly 16 lowercase hexadecimal digits (ADR 0033, point 1).
bool is_seed(const Value &v) {
    if (v.GetStringLength() != 16)
        return false;
    for (rapidjson::SizeType i = 0; i < v.GetStringLength(); ++i) {
        const char c = v.GetString()[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return false;
    }
    return true;
}

// The image kind of an image's adjustments: its type, or kNone when it has none (no fill is checked
// then).
loomora::placement::ImageKind kind_of(const Value &adjustments) {
    const Value *type = find(adjustments, "type");
    if (type == nullptr)
        return loomora::placement::ImageKind::kNone;
    return str_of(*type) == "solid_shapes" ? loomora::placement::ImageKind::kSolidShapes
                                           : loomora::placement::ImageKind::kPhotograph;
}

// The fill that an anchored placement is (ADR 0044). A mesh always follows the contours.
loomora::placement::FillKind fill_of(const std::string &placement) {
    using loomora::placement::FillKind;
    if (placement == "edge")
        return FillKind::kEdge;
    if (placement == "density")
        return FillKind::kDensity;
    if (placement == "motif")
        return FillKind::kMotif;
    return FillKind::kMeshContours;
}

// The motif object (spec 011, Q13): an object that placement::parse_motif accepts. A refusal is
// jobs.value at `path`, with the reason of the parser.
void check_motif(const Value &v, const std::string &path) {
    object_at(v, path);
    std::string text;
    format::json::JsonWriter writer(text);
    writer.value(v);
    loomora::placement::Motif motif;
    loomora::placement::Refusal refusal;
    if (!loomora::placement::parse_motif(text, motif, refusal))
        refuse("jobs.value", path, refusal.reason);
}

// The parameter objects of a fill (ADR 0025, decision 6): the object of the placement is required
// and each other is refused. The motif object is checked by check_motif.
void check_placement_objects(const Value &f, const std::string &placement,
                             const std::string &path) {
    static const char *const names[] = {"edge", "density", "mesh", "motif", nullptr};
    for (const char *const *name = names; *name != nullptr; ++name) {
        const std::string field = join(path, *name);
        const Value *o = find(f, *name);
        const bool needed = placement == *name;
        if (needed && o == nullptr)
            refuse("jobs.missing", field, std::string("required by the placement ") + *name);
        if (!needed && o != nullptr)
            refuse("jobs.value", field, "not allowed for the placement " + placement);
        if (o == nullptr)
            continue;
        const std::string kind = *name;
        if (kind == "edge")
            check_edge(*o, field);
        else if (kind == "density")
            check_density(*o, field);
        else if (kind == "mesh")
            check_mesh(*o, field);
        else
            check_motif(*o, field);
    }
}

// The anchored set `a` at `path` (anchored.<set>, data-model.md, Anchored rules, ADR 0048). It is a
// closed object. Its member image is checked by check_anchored_sets. Its nails member is refused
// first (jobs.nails_not_allowed). Its required members are checked before the members it does not
// know. `image` is the kind of the owning image, which decides the fills it allows (ADR 0044).
// kNone checks no fill.
void check_anchored(const Value &a, const std::string &path, loomora::placement::ImageKind image) {
    static const char *const required_names[] = {"placement",       "max_nails",        "seed",
                                                 "min_distance_mm", "nail_diameter_mm", nullptr};
    static const char *const names[] = {
        "image",   "placement", "max_nails", "seed", "min_distance_mm", "nail_diameter_mm", "edge",
        "density", "mesh",      "motif",     nullptr};
    object_at(a, path);
    if (find(a, "nails") != nullptr)
        refuse("jobs.nails_not_allowed", join(path, "nails"),
               "not allowed in the anchored rules of an image");
    for (const char *const *n = required_names; *n != nullptr; ++n)
        required(a, *n, path);
    unknown_members(a, path, names);
    const std::string placement =
        token_in(*find(a, "placement"), join(path, "placement"), kAnchoredPlacements);
    integer_in(*find(a, "max_nails"), join(path, "max_nails"), 5, 100000);
    const Value &seed = *find(a, "seed");
    if (!seed.IsString())
        refuse("jobs.type", join(path, "seed"), "must be a string, found " + type_name(seed));
    if (!is_seed(seed))
        refuse("jobs.value", join(path, "seed"),
               "must be a string of 16 lowercase hexadecimal digits");
    number_in(*find(a, "min_distance_mm"), join(path, "min_distance_mm"), 0, 1000, true);
    number_in(*find(a, "nail_diameter_mm"), join(path, "nail_diameter_mm"), 0, 100, true);
    check_placement_objects(a, placement, path);
    if (image != loomora::placement::ImageKind::kNone) {
        if (const char *reason = loomora::placement::fill_refusal_reason(image, fill_of(placement)))
            refuse("jobs.fill_not_allowed", join(path, placement), reason);
    }
}

// The geometry of an image (images.<id>.geometry, data-model.md, Image). It is a closed object
// whose members are optional, an absent one taking its default (complete_geometry). The rotation is
// finite here and normalised when the document is returned.
void check_geometry(const Value &g, const std::string &path) {
    static const char *const names[] = {"rotation", "flip_horizontal", "flip_vertical", nullptr};
    object_at(g, path);
    unknown_members(g, path, names);
    if (const Value *rotation = find(g, "rotation")) {
        if (!rotation->IsNumber())
            refuse("jobs.type", join(path, "rotation"),
                   "must be a number, found " + type_name(*rotation));
        if (!std::isfinite(rotation->GetDouble()))
            refuse("jobs.value", join(path, "rotation"), "must be a finite number");
    }
    if (const Value *flip = find(g, "flip_horizontal"))
        boolean_at(*flip, join(path, "flip_horizontal"));
    if (const Value *flip = find(g, "flip_vertical"))
        boolean_at(*flip, join(path, "flip_vertical"));
}

// The layouts of compute.json (ADR 0025, ADR 0033): each entry is refused here, by validate and by
// loomora_editor_set_compute alike. Its min_distance_mm and nail_diameter_mm are required.
void check_layouts(const Value &layouts) {
    object_at(layouts, "layouts");
    for (Value::ConstMemberIterator it = layouts.MemberBegin(); it != layouts.MemberEnd(); ++it) {
        id_key(it->name, "layouts");
        const std::string path = join("layouts", key_of(it->name));
        object_at(it->value, path);
        number_in(required(it->value, "min_distance_mm", path), join(path, "min_distance_mm"), 0, 1000, true);
        number_in(required(it->value, "nail_diameter_mm", path), join(path, "nail_diameter_mm"), 0, 100, true);
        // The interior fill combined with the outline of the nailing area (spec 011): absent is
        // false.
        if (const Value *outline = find(it->value, "outline"))
            boolean_at(*outline, join(path, "outline"));
        // The interior placement, apart from the outline: absent is grid.
        if (const Value *method = find(it->value, "method"))
            token_in(*method, join(path, "method"), kLayoutMethods);
        // The fill of the set: absent is outline.
        if (const Value *fill = find(it->value, "fill"))
            token_in(*fill, join(path, "fill"), kLayoutFills);
        // The grid spacing of the set, in mm: absent means that none is stored.
        if (const Value *spacing = find(it->value, "grid_spacing_mm"))
            number_in(*spacing, join(path, "grid_spacing_mm"), 0, 100, true);
        // The nailing area and the number of nails the layout allows (optional; the same shape
        // parameters as a frame).
        if (const Value *max_nails = find(it->value, "max_nails"))
            integer_in(*max_nails, join(path, "max_nails"), 1, 100000);
        if (const Value *nailing_area = find(it->value, "shape")) {
            const std::string nailing_area_path = join(path, "shape");
            object_at(*nailing_area, nailing_area_path);
            shape::resolve_nailing_area(*nailing_area, nailing_area_path);
        }
    }
}

// One image record of compute.json at `path` (images.<id>): its adjustments and its geometry.
// Returns the kind of the image, which decides the fills of its anchored sets. The record is open,
// but it holds no anchored rules (ADR 0048, point 5): an anchored member is refused.
loomora::placement::ImageKind check_image_record(const Value &record, const std::string &path) {
    object_at(record, path);
    const Value &adjustments = required(record, "adjustments", path);
    check_adjustments(adjustments, join(path, "adjustments"));
    if (const Value *geometry = find(record, "geometry"))
        check_geometry(*geometry, join(path, "geometry"));
    if (find(record, "anchored") != nullptr)
        refuse("jobs.unknown", join(path, "anchored"),
               "the anchored rules belong to the anchored object, the image holds none");
    return kind_of(adjustments);
}

// The anchored sets of compute.json (ADR 0048, point 3): each key is a canonical set id. An entry
// that names no set item is pruned by validate, with a warning, and is not checked: a removed image
// leaves its sets behind, and their image is gone. Any other set names an image of the project.
// `kinds` gives the kind of each image record.
void check_anchored_sets(const Value &sets, const ItemIds &items,
                         const std::map<std::uint32_t, loomora::placement::ImageKind> &kinds) {
    object_at(sets, "anchored");
    for (Value::ConstMemberIterator it = sets.MemberBegin(); it != sets.MemberEnd(); ++it) {
        if (items.anchored_image.count(id_key(it->name, "anchored")) == 0)
            continue;
        const std::string path = join("anchored", key_of(it->name));
        object_at(it->value, path);
        const std::string image_path = join(path, "image");
        const std::uint32_t image = static_cast<std::uint32_t>(
            integer_in(required(it->value, "image", path), image_path, 1, kMaxId));
        if (items.images.count(image) == 0)
            refuse("jobs.value", image_path,
                   "no image " + format::json::dec(image) + " in the project");
        const loomora::placement::ImageKind kind =
            kinds.count(image) != 0 ? kinds.at(image) : loomora::placement::ImageKind::kNone;
        check_anchored(it->value, path, kind);
    }
}

// ---- Strings (spec 014, data-model.md String and Nail source, ADR 0035)
// ----------------------------------------- A String is kept whatever it names: a reference to an
// item that does not exist is a warning, never a pruning. A reference to an item of another kind, a
// 3D frame as support, a layout of another frame, a duplicate name, two nail sources at once, a
// solid shape image with no anchored set, or a fill the image type does not allow is refused, with
// the field of the member.

// A number that is finite (the parser reads a literal beyond the range of a double as an infinite number).
void finite_at(const Value &v, const std::string &path) {
    if (!v.IsNumber())
        refuse("jobs.type", path, "must be a number, found " + type_name(v));
    if (!std::isfinite(v.GetDouble()))
        refuse("jobs.value", path, "must be a finite number");
}

// An unsigned integer from `lo` to kMaxStringCounter (next_string_id, next_anchored_id).
std::uint64_t uint64_at(const Value &v, const std::string &path, std::uint64_t lo) {
    if (!v.IsUint64() && !v.IsInt64())
        refuse("jobs.type", path, "must be an integer, found " + type_name(v));
    if (!v.IsUint64() || v.GetUint64() < lo || v.GetUint64() > kMaxStringCounter)
        refuse("jobs.value", path,
               "must be an integer from " + format::json::dec(lo) + " to " +
                   format::json::dec(kMaxStringCounter));
    return v.GetUint64();
}

// A closed object {x, y} of finite numbers: the pan of the placement of a String.
void check_xy(const Value &v, const std::string &path) {
    static const char *const names[] = {"x", "y", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    finite_at(*find(v, "x"), join(path, "x"));
    finite_at(*find(v, "y"), join(path, "y"));
}

// The crop, as fractions of the image: left and top from -10 to 10, width and height above 0 and at
// most 10. Their size in pixels is checked against the image by check_crop_in_image. The origin of
// the crop may lie outside the image, and so may its frame: the part of the frame that is not on
// the image is transparent, and gives no nail (spec 007).
constexpr double kMaxCropFraction = 10.0;

void check_crop(const Value &c, const std::string &path) {
    static const char *const names[] = {"left", "top", "width", "height", nullptr};
    object_at(c, path);
    closed_members(c, path, names);
    number_in(*find(c, "left"), join(path, "left"), -kMaxCropFraction, kMaxCropFraction);
    number_in(*find(c, "top"), join(path, "top"), -kMaxCropFraction, kMaxCropFraction);
    number_in(*find(c, "width"), join(path, "width"), 0, kMaxCropFraction, true);
    number_in(*find(c, "height"), join(path, "height"), 0, kMaxCropFraction, true);
}

// The crop against its image: width and height at least 16 px of the source image.
void check_crop_in_image(const Value &c, const std::string &path, const ImageSize &size) {
    const double width = find(c, "width")->GetDouble();
    const double height = find(c, "height")->GetDouble();
    if (width * static_cast<double>(size.width) < kMinCropPx - kEpsilon)
        refuse("jobs.value", join(path, "width"), "must be at least 16 px of the image");
    if (height * static_cast<double>(size.height) < kMinCropPx - kEpsilon)
        refuse("jobs.value", join(path, "height"), "must be at least 16 px of the image");
}

// The placement of a String: a closed object (research R6). zoom is a percentage from 5 to 2000.
void check_placement(const Value &p, const std::string &path) {
    static const char *const names[] = {"zoom", "pan", "crop", nullptr};
    object_at(p, path);
    closed_members(p, path, names);
    number_in(*find(p, "zoom"), join(path, "zoom"), 5, 2000);
    check_xy(*find(p, "pan"), join(path, "pan"));
    check_crop(*find(p, "crop"), join(path, "crop"));
}

// The id of a required reference member `name` of the String object `obj` (a decimal id, see
// integer_in).
std::uint32_t reference_at(const Value &obj, const char *name, const std::string &parent) {
    const std::string path = join(parent, name);
    return static_cast<std::uint32_t>(integer_in(required(obj, name, parent), path, 0, kMaxId));
}

// The reason of the String kept with a missing item: the first one found is the one reported (one
// reason).
void note_missing(std::string &missing, const std::string &path, const char *what, std::uint32_t id) {
    if (missing.empty())
        missing = path + ": no " + what + " " + format::json::dec(id) +
                  " in the project, the String is kept";
}

// The support: a 2D frame. Ids are numbered per kind (project-format.md, next_id), so a number is checked against the
// frames only: a number of no frame is a missing support (kept with a warning), a 3D frame is refused. Returns true when
// the 2D frame exists (so that its layout can be checked against it).
bool check_frame(std::uint32_t id, const std::string &path, const ItemIds &items, std::string &missing) {
    if (items.frames_3d.count(id) != 0)
        refuse("jobs.value", path, "a 3D frame cannot be the support of a String");
    if (items.frames.count(id) != 0)
        return true;
    note_missing(missing, path, "frame", id);
    return false;
}

// The layout that belongs to the support, when the support exists (`frame_known`). A layout of another frame is refused;
// a number of no layout is a missing layout (kept with a warning).
void check_layout(std::uint32_t id, std::uint32_t frame, bool frame_known, const std::string &path, const ItemIds &items,
                  std::string &missing) {
    if (items.layouts.count(id) == 0) {
        note_missing(missing, path, "layout", id);
        return;
    }
    std::map<std::uint32_t, std::uint32_t>::const_iterator owner = items.layout_frame.find(id);
    if (frame_known && owner != items.layout_frame.end() && owner->second != frame)
        refuse("jobs.value", path, "layout " + format::json::dec(id) + " does not belong to frame " +
                                       format::json::dec(frame));
}

// The anchored set that a String names (ADR 0048, point 6): a set item of the project, or a missing
// set (kept with a warning), which must belong to the image of the String. The owner is checked when
// the image exists (`image_known`).
void check_anchored_set(std::uint32_t id, std::uint32_t image, bool image_known, const std::string &path,
                        const ItemIds &items, std::string &missing) {
    const std::map<std::uint32_t, std::uint32_t>::const_iterator owner = items.anchored_image.find(id);
    if (owner == items.anchored_image.end()) {
        note_missing(missing, path, "anchored set", id);
        return;
    }
    if (image_known && owner->second != image)
        refuse("jobs.value", path,
               "anchored set " + format::json::dec(id) + " does not belong to image " +
                   format::json::dec(image));
}

// The image: the id of an image of the project, or a missing image (kept with a warning). Returns true when it
// exists.
bool check_image(std::uint32_t id, const std::string &path, const ItemIds &items, std::string &missing) {
    if (items.images.count(id) != 0)
        return true;
    note_missing(missing, path, "image", id);
    return false;
}

// True when a layout of the project belongs to the frame `frame`: the support has fixed nails.
bool frame_has_layouts(const ItemIds &items, std::uint32_t frame) {
    for (std::map<std::uint32_t, std::uint32_t>::const_iterator it = items.layout_frame.begin();
         it != items.layout_frame.end(); ++it)
        if (it->second == frame)
            return true;
    return false;
}

// The kind of each image of compute.json, by image id (check_image_record).
using ImageKinds = std::map<std::uint32_t, loomora::placement::ImageKind>;

// True when the image `image` is a solid shape. An image that is not in `kinds` is not.
bool is_solid_shape(const ImageKinds &kinds, std::uint32_t image) {
    const ImageKinds::const_iterator kind = kinds.find(image);
    return kind != kinds.end() && kind->second == loomora::placement::ImageKind::kSolidShapes;
}

// One String `s` at `path` (strings.<id>): its members, its closed objects, its ranges and its
// references. `missing` gets the reason of the first missing item, or of a String that has no nail
// source (empty when the String is complete). A complete String has one nail source (data-model.md,
// Nail source): its fixed nail set, or an anchored set of its image (ADR 0048, point 6). A String
// on a solid shape image needs an anchored set, or it is refused.
void check_string(const Value &s, const std::string &path, const ItemIds &items,
                  const ImageKinds &kinds, std::string &missing) {
    object_at(s, path);
    name_in(required(s, "name", path), join(path, "name"));
    const std::uint32_t frame = reference_at(s, "frame", path);
    const bool has_layout = find(s, "layout") != nullptr;
    const bool has_set = find(s, "anchored") != nullptr;
    const std::uint32_t image = reference_at(s, "image", path);
    check_placement(required(s, "placement", path), join(path, "placement"));
    if (const Value *spools = find(s, "spools"))
        check_spools(*spools, join(path, "spools"));
    check_compute_path(required(s, "compute", path), join(path, "compute"));

    const bool frame_known = check_frame(frame, join(path, "frame"), items, missing);
    const std::uint32_t layout = has_layout ? reference_at(s, "layout", path) : 0;
    if (has_layout)
        check_layout(layout, frame, frame_known, join(path, "layout"), items, missing);
    const bool image_known = check_image(image, join(path, "image"), items, missing);
    const std::uint32_t set_id = has_set ? reference_at(s, "anchored", path) : 0;
    if (has_set)
        check_anchored_set(set_id, image, image_known, join(path, "anchored"), items, missing);
    if (image_known) {
        std::map<std::uint32_t, ImageSize>::const_iterator size = items.image_size.find(image);
        if (size != items.image_size.end())
            check_crop_in_image(*find(*find(s, "placement"), "crop"),
                                join(join(path, "placement"), "crop"), size->second);
    }

    const bool frame_fixed = frame_known && frame_has_layouts(items, frame);
    const std::string name = str_of(*find(s, "name"));
    if (has_layout && has_set)
        refuse("string.nail_source_conflict", path,
               "String " + name + ": a layout and an anchored set are both named");
    if (frame_fixed && has_set)
        refuse("string.nail_source_conflict", path,
               "String " + name + ": support " + format::json::dec(frame) +
                   " has fixed nails and the String uses an anchored set");
    if (image_known && !has_set && is_solid_shape(kinds, image))
        refuse("string.solid_needs_anchored", path,
               "String " + name + ": image " + format::json::dec(image) +
                   " is a solid shape image, which needs an anchored nail set");
    if (!missing.empty())
        return;
    if (frame_fixed) {
        if (!has_layout)
            missing = join(path, "layout") +
                      ": the support has fixed nails and no layout is named, the String is kept";
        return;
    }
    if (!has_set) {
        missing = join(path, "anchored") +
                  ": no nail source, the support has no fixed nails and no anchored set is named, "
                  "the String is kept";
        return;
    }
    const Value &start = *find(*find(s, "compute"), "start_nail");
    if (!start.IsNull())
        refuse("jobs.value", join(join(path, "compute"), "start_nail"),
               "must be null with anchored nails");
}

// The Strings object: each key a canonical id (ADR 0026, point 5), each String checked. Two Strings
// never share a name (string.duplicate_name, at the name of the later one). `ids` gets the ids,
// `incomplete` the reason of each String that is kept incomplete.
void check_strings(const Value &list, const ItemIds &items, const ImageKinds &kinds,
                   std::set<std::uint32_t> &ids, std::vector<std::string> &incomplete) {
    // shortcut: names are compared byte for byte, so the NFC and NFD spellings of one name are two names, upgrade when
    // names are normalised on input.
    std::set<std::string> names;
    for (Value::ConstMemberIterator it = list.MemberBegin(); it != list.MemberEnd(); ++it) {
        const std::uint32_t id = id_key(it->name, "strings");
        const std::string path = join("strings", key_of(it->name));
        std::string missing;
        check_string(it->value, path, items, kinds, missing);
        if (!names.insert(str_of(*find(it->value, "name"))).second)
            refuse("string.duplicate_name", join(path, "name"),
                   "a String of the project already has this name");
        ids.insert(id);
        if (!missing.empty())
            incomplete.push_back(missing);
    }
}

// True when an anchored set of the project belongs to the image `image`.
bool image_has_set(const ItemIds &items, std::uint32_t image) {
    for (std::map<std::uint32_t, std::uint32_t>::const_iterator it = items.anchored_image.begin();
         it != items.anchored_image.end(); ++it)
        if (it->second == image)
            return true;
    return false;
}

// A solid shape image of the project needs an anchored set. Each image of `kinds` that is in the
// project and is a solid shape must have one, or it is refused. Images with no record are not checked.
void check_solid_images_have_sets(const ImageKinds &kinds, const ItemIds &items) {
    for (ImageKinds::const_iterator it = kinds.begin(); it != kinds.end(); ++it) {
        if (it->second != loomora::placement::ImageKind::kSolidShapes ||
            items.images.count(it->first) == 0)
            continue;
        if (image_has_set(items, it->first))
            continue;
        const std::string id = format::json::dec(it->first);
        refuse("image.solid_needs_anchored", join(join("images", id), "adjustments.type"),
               "image " + id + " is a solid shape image, which needs an anchored nail set");
    }
}

// The member `name` of `obj` is erased, when present.
void erase_member(Value &obj, const char *name) {
    Value::MemberIterator it = obj.FindMember(name);
    if (it != obj.MemberEnd())
        obj.EraseMember(it, it + 1);
}

void warn(Report &warnings, const std::string &path, const char *what, format::ItemKind kind, std::uint32_t id) {
    warnings.add(format::kWarning, "jobs.pruned", kEntryName,
                 path + ": no " + what + " " + format::json::dec(id) + ", pruned", kind, id);
}

// Removes from `table` (layouts, images or anchored sets) the entries whose key names no item of
// `ids`. `ids` is a set or a map keyed by the item id.
template <typename Ids>
void prune_table(Value &table, const Ids &ids, const char *table_name, const char *what, format::ItemKind kind,
                 Report &warnings) {
    Value::MemberIterator it = table.MemberBegin();
    while (it != table.MemberEnd()) {
        const std::uint32_t id = id_key(it->name, table_name);
        if (ids.count(id) != 0) {
            ++it;
            continue;
        }
        warn(warnings, join(table_name, key_of(it->name)), what, kind, id);
        it = table.EraseMember(it, it + 1);
    }
}

// Removes from the array `spools` of a String the entries that name no spool of `ids`, one warning
// each (ADR 0028, point 3). `path` is the field of the array. The other entries keep their order.
// The warning gives the position of the entry in the array as it was given, and the array stays
// even when it is left empty.
void prune_spools(Value &spools, const std::set<std::uint32_t> &ids, const std::string &path,
                  Report &warnings) {
    rapidjson::SizeType index = 0;
    Value::ValueIterator it = spools.Begin();
    while (it != spools.End()) {
        const std::uint32_t id = static_cast<std::uint32_t>(it->GetInt64());
        if (ids.count(id) == 0) {
            warn(warnings, path + "[" + format::json::dec(index) + "]", "spool", format::kItemSpool,
                 id);
            it = spools.Erase(it);
        } else {
            ++it;
        }
        ++index;
    }
}

// ---- the defaults of an entry saved before ADR 0028 (ADR 0028, point 4) -------------------------------------------
// They are added at the end of their object, in the order below, once every check has passed; the text validate
// returns is then complete. A member that is present is never replaced.

void put_bool(Value &obj, const char *name, bool b, Allocator &a) {
    Value key, v(b);
    key.SetString(name, a);
    obj.AddMember(key, v, a);
}

void put_int(Value &obj, const char *name, std::int64_t n, Allocator &a) {
    Value key, v(n);
    key.SetString(name, a);
    obj.AddMember(key, v, a);
}

void put_double(Value &obj, const char *name, double d, Allocator &a) {
    Value key, v(d);
    key.SetString(name, a);
    obj.AddMember(key, v, a);
}

void put_string(Value &obj, const char *name, const char *s, Allocator &a) {
    Value key, v;
    key.SetString(name, a);
    v.SetString(s, a);
    obj.AddMember(key, v, a);
}

void put_object(Value &obj, const char *name, Value &o, Allocator &a) {
    Value key;
    key.SetString(name, a);
    obj.AddMember(key, o, a);
}

// The targets member of a compute object is dropped here: the nailing areas follow the placement
// and nothing stores them (FR-013).
void drop_targets(Value &compute) { erase_member(compute, "targets"); }

// The object of the chosen pattern and of the chosen algorithm, the pairing of a graph pattern, and seed and
// compare_strategies, when the file lacks them: the defaults of the page. The object of a choice that is not made is
// never added.
void complete_compute_path(Value &p, Allocator &a) {
    const std::string fill = str_of(*find(p, "fill_pattern"));
    const std::string algorithm = str_of(*find(p, "algorithm"));
    if (fill == "hatching" && find(p, "hatching") == nullptr) {
        Value o(rapidjson::kObjectType);
        put_int(o, "angle_deg", 45, a);
        put_int(o, "step_mm", 5, a);
        put_object(p, "hatching", o, a);
    }
    if (fill == "polygonal_patterns" && find(p, "polygonal_patterns") == nullptr) {
        Value o(rapidjson::kObjectType);
        put_string(o, "shape", "squares", a);
        put_int(o, "cell_size_mm", 10, a);
        put_object(p, "polygonal_patterns", o, a);
    }
    if ((fill == "triangulation" || fill == "polygonal_patterns") && find(p, "pairing") == nullptr)
        put_string(p, "pairing", "greedy_local", a);
    if (algorithm == "least_squares" && find(p, "least_squares") == nullptr) {
        Value o(rapidjson::kObjectType);
        put_double(o, "regularisation_lambda", 0.1, a);
        put_bool(o, "non_negative", false, a);
        put_object(p, "least_squares", o, a);
    }
    if (algorithm == "metaheuristic" && find(p, "metaheuristic") == nullptr) {
        Value o(rapidjson::kObjectType);
        put_string(o, "variant", "genetic_algorithm", a);
        put_int(o, "iterations", 10000, a);
        put_object(p, "metaheuristic", o, a);
    }
    if (find(p, "seed") == nullptr)
        put_int(p, "seed", 42, a);
    if (find(p, "compare_strategies") == nullptr)
        put_bool(p, "compare_strategies", false, a);
}

// The geometry of an image (data-model.md, Image): an absent geometry takes the defaults (rotation
// 0, no flip), and an absent member of it too. The rotation is normalised to [0, 360)
// (data-model.md). A value already in range keeps its text.
void complete_geometry(Value &record, Allocator &a) {
    Value::MemberIterator m = record.FindMember("geometry");
    if (m == record.MemberEnd()) {
        Value g(rapidjson::kObjectType);
        put_int(g, "rotation", 0, a);
        put_bool(g, "flip_horizontal", false, a);
        put_bool(g, "flip_vertical", false, a);
        put_object(record, "geometry", g, a);
        return;
    }
    Value &g = m->value;
    if (find(g, "rotation") == nullptr)
        put_int(g, "rotation", 0, a);
    if (find(g, "flip_horizontal") == nullptr)
        put_bool(g, "flip_horizontal", false, a);
    if (find(g, "flip_vertical") == nullptr)
        put_bool(g, "flip_vertical", false, a);
    Value &rotation = g["rotation"];
    double r = std::fmod(rotation.GetDouble(), 360.0);
    if (r < 0.0)
        r += 360.0;
    if (r >= 360.0)
        r = 0.0; // a negative remainder too small to be kept by the addition above
    if (r != rotation.GetDouble())
        rotation.SetDouble(r);
}

// The Edge object of a reset anchored fill (contracts/c-api.md section 7.2).
void put_edge_defaults(Value &o, Allocator &a) {
    put_string(o, "detector", kEdgeDetector, a);
    put_int(o, "low_threshold", kEdgeLowThreshold, a);
    put_int(o, "high_threshold", kEdgeHighThreshold, a);
}

} // namespace

std::string validate(const char *json, std::size_t len, const ItemIds &items, Report &warnings) {
    format::json::Document doc;
    try {
        format::json::parse_document(json, len, doc, kEntryName);
    } catch (const FormatError &e) {
        if (e.has_issue())
            throw FormatError(LOOMORA_ERR_INVALID_ITEM, e.issue());
        throw FormatError(LOOMORA_ERR_INVALID_ITEM, e.what());
    }
    object_at(doc, "compute.json");

    // 1. Everything is checked first: a refusal wins over a pruning.
    integer_in(required(doc, "version", ""), "version", 1, 1);
    if (const Value *network = find(doc, "network")) {
        object_at(*network, "network");
        token_in(required(*network, "mode", "network"), "network.mode", kNetworkModes);
    }
    if (const Value *layouts = find(doc, "layouts"))
        check_layouts(*layouts);
    // The image records, with the kind of each one (their keys are canonical ids, checked here as
    // well).
    std::map<std::uint32_t, loomora::placement::ImageKind> image_kinds;
    if (const Value *images = find(doc, "images")) {
        object_at(*images, "images");
        for (Value::ConstMemberIterator it = images->MemberBegin(); it != images->MemberEnd(); ++it) {
            const std::uint32_t id = id_key(it->name, "images");
            const std::string path = join("images", key_of(it->name));
            image_kinds[id] = check_image_record(it->value, path);
        }
    }
    // The anchored sets (ADR 0048): next_anchored_id is required when there is an object, and
    // greater than every set id of the project, as next_string_id is for the Strings.
    const Value *anchored = find(doc, "anchored");
    const Value *next_set = find(doc, "next_anchored_id");
    if (anchored != nullptr) {
        check_anchored_sets(*anchored, items, image_kinds);
        if (next_set == nullptr)
            refuse("jobs.missing", "next_anchored_id",
                   "required member is missing when anchored is present");
    }
    if (next_set != nullptr) {
        const std::uint64_t next = uint64_at(*next_set, "next_anchored_id", 1);
        for (std::map<std::uint32_t, std::uint32_t>::const_iterator it = items.anchored_image.begin();
             it != items.anchored_image.end(); ++it)
            if (static_cast<std::uint64_t>(it->first) >= next)
                refuse("jobs.value", "next_anchored_id",
                       "must be greater than every anchored set id");
    }
    // The Strings (spec 014): the object, then next_string_id, which is required when there is an
    // object and greater than every id of it (data-model.md, rule 2). `incomplete` keeps the reason
    // of each String that is kept incomplete, added with the other warnings below.
    std::set<std::uint32_t> string_ids;
    std::vector<std::string> incomplete;
    const Value *strings = find(doc, "strings");
    const Value *next = find(doc, "next_string_id");
    if (strings != nullptr) {
        object_at(*strings, "strings");
        if (next == nullptr)
            refuse("jobs.missing", "next_string_id",
                   "required member is missing when strings is present");
    }
    std::uint64_t next_id = 0;
    if (next != nullptr)
        next_id = uint64_at(*next, "next_string_id", 1);
    if (strings != nullptr)
        check_strings(*strings, items, image_kinds, string_ids, incomplete);
    if (next != nullptr)
        for (std::set<std::uint32_t>::const_iterator id = string_ids.begin();
             id != string_ids.end(); ++id)
            if (static_cast<std::uint64_t>(*id) >= next_id)
                refuse("jobs.value", "next_string_id", "must be greater than every String id");

    // The solid shape images need an anchored set. This runs after the Strings, so a String's
    // refusal wins.
    check_solid_images_have_sets(image_kinds, items);

    // 2. The members an entry saved before ADR 0028 lacks get the defaults of the page (ADR 0028,
    // point 4), and the image geometry its defaults. Nothing here can refuse: every check above has
    // passed.
    Allocator &alloc = doc.GetAllocator();
    {
        Value::MemberIterator m = doc.FindMember("images");
        if (m != doc.MemberEnd())
            for (Value::MemberIterator it = m->value.MemberBegin(); it != m->value.MemberEnd();
                 ++it)
                complete_geometry(it->value, alloc);
    }
    {
        Value::MemberIterator m = doc.FindMember("strings");
        if (m != doc.MemberEnd())
            for (Value::MemberIterator it = m->value.MemberBegin(); it != m->value.MemberEnd();
                 ++it) {
                drop_targets(it->value["compute"]);
                complete_compute_path(it->value["compute"], alloc);
            }
    }

    // 3. Ids that name no item are pruned, each with a warning (ADR 0026, point 2; ADR 0028, point
    // 3). This runs here, when the caller validates, and not on save: loomora_editor_set_compute
    // stores the bytes it is given and prunes nothing. A String is never pruned (ADR 0035): the
    // ones that name a missing item are kept, and each one is reported here.
    for (std::size_t i = 0; i < incomplete.size(); ++i)
        warnings.add(format::kWarning, kStringIncomplete, kEntryName, incomplete[i]);
    if (doc.HasMember("layouts"))
        prune_table(doc["layouts"], items.layouts, "layouts", "layout", format::kItemLayout, warnings);
    if (doc.HasMember("images"))
        prune_table(doc["images"], items.images, "images", "image", format::kItemImage, warnings);
    if (doc.HasMember("anchored"))
        prune_table(doc["anchored"], items.anchored_image, "anchored", "anchored set", format::kItemAnchored,
                    warnings);
    {
        Value::MemberIterator m = doc.FindMember("strings");
        if (m != doc.MemberEnd())
            for (Value::MemberIterator it = m->value.MemberBegin(); it != m->value.MemberEnd();
                 ++it) {
                Value::MemberIterator spools = it->value.FindMember("spools");
                if (spools != it->value.MemberEnd())
                    prune_spools(spools->value, items.spools,
                                 join(join("strings", key_of(it->name)), "spools"), warnings);
            }
    }

    std::string out;
    format::json::JsonWriter writer(out);
    writer.value(doc);
    return out;
}

// Parses `json` into `doc` and tells whether it is a well-formed JSON object (a text that is not is
// not an error here: the caller refuses it with its own code).
namespace {
bool parse_object(const char *json, std::size_t len, format::json::Document &doc) {
    if (json == nullptr)
        return false;
    try {
        format::json::parse_document(json, len, doc, kEntryName);
    } catch (const FormatError &) {
        return false;
    }
    return doc.IsObject();
}

// The item id of a JSON integer from 0 to 4294967295 (false for any other value).
bool id_value(const Value &v, std::uint32_t &id) {
    if (!v.IsInt64() || v.GetInt64() < 0 || v.GetInt64() > kMaxId)
        return false;
    id = static_cast<std::uint32_t>(v.GetInt64());
    return true;
}

// The item id that the key `name` spells (canonical decimal, at most kMaxId): false for any other key.
bool id_of_key(const Value &name, std::uint32_t &id) {
    const std::string key(name.GetString(), name.GetStringLength());
    if (key.empty() || key.size() > 10 || (key.size() > 1 && key[0] == '0'))
        return false;
    std::int64_t value = 0;
    for (std::size_t i = 0; i < key.size(); ++i) {
        if (key[i] < '0' || key[i] > '9')
            return false;
        value = value * 10 + (key[i] - '0');
    }
    if (value > kMaxId)
        return false;
    id = static_cast<std::uint32_t>(value);
    return true;
}

// The name member of a String, "" when it has none.
std::string name_of(const Value &string) {
    const Value *name = find(string, "name");
    return name != nullptr && name->IsString() ? str_of(*name) : std::string();
}

// The side of the entry `id` of `sides`, when it is greater than 0.
bool positive_side(const std::map<std::uint32_t, double> &sides, std::uint32_t id, double &side) {
    std::map<std::uint32_t, double>::const_iterator it = sides.find(id);
    if (it == sides.end() || !(it->second > 0))
        return false;
    side = it->second;
    return true;
}

// Writes the Strings of a nail source: each one's id and name.
void write_refs(format::json::JsonWriter &w, const std::vector<StringRef> &refs) {
    w.begin_array();
    for (std::size_t i = 0; i < refs.size(); ++i) {
        w.begin_object();
        w.field_uint("string", refs[i].id);
        w.key("name");
        w.string(refs[i].name);
        w.end_object();
    }
    w.end_array();
}

// A String of the text, as the nail sources read it: its frame, its image, its anchored set when it
// names one (has_set), and its name.
struct Use {
    std::uint32_t id;
    std::uint32_t frame;
    std::uint32_t image;
    bool has_set;
    std::uint32_t set;
    std::string name;
};

// Writes the anchored sets of an image: each one's id and the Strings that use it.
void write_sets(format::json::JsonWriter &w, const std::vector<AnchoredSetSource> &sets) {
    w.begin_array();
    for (std::size_t i = 0; i < sets.size(); ++i) {
        w.begin_object();
        w.field_uint("id", sets[i].id);
        w.key("blocked_by");
        write_refs(w, sets[i].blocked_by);
        w.end_object();
    }
    w.end_array();
}

// The anchored set `id` of `image`, or null when the image has no such set.
AnchoredSetSource *set_of(ImageSource &image, std::uint32_t id) {
    for (std::vector<AnchoredSetSource>::iterator it = image.sets.begin(); it != image.sets.end();
         ++it)
        if (it->id == id)
            return &*it;
    return nullptr;
}

// The anchored set that the String `string_id` of `doc` names. False when the String names none.
bool chosen_set(const Value &doc, std::uint32_t string_id, std::uint32_t &set) {
    const Value *strings = find(doc, "strings");
    if (strings == nullptr || !strings->IsObject())
        return false;
    const Value *entry = find(*strings, format::json::dec(string_id).c_str());
    if (entry == nullptr || !entry->IsObject())
        return false;
    const Value *ref = find(*entry, "anchored");
    return ref != nullptr && id_value(*ref, set);
}

// The reason that the image kind `kind` refuses the anchored placement `placement`, or null when it
// allows it.
const char *refused_placement(const std::string &placement, loomora::placement::ImageKind kind) {
    for (const char *const *p = kAnchoredPlacements; *p != nullptr; ++p)
        if (placement == *p)
            return loomora::placement::fill_refusal_reason(kind, fill_of(placement));
    return nullptr;
}

// The anchored set `set` (its object in anchored.<id>) becomes edge with the Edge defaults when the
// new type `new_type` does not allow its placement (ADR 0044, spec 014 FR-016). Its other rules are
// kept. The warning "jobs.fill_reset" names the set by its id.
void reset_anchored_set(Value &set, std::uint32_t id, const std::string &new_type, Allocator &alloc,
                        Report &warnings) {
    const Value *placement = find(set, "placement");
    if (placement == nullptr || !placement->IsString())
        return;
    const std::string previous = str_of(*placement);
    const loomora::placement::ImageKind kind = new_type == "solid_shapes"
                                                   ? loomora::placement::ImageKind::kSolidShapes
                                                   : loomora::placement::ImageKind::kPhotograph;
    const char *reason = refused_placement(previous, kind);
    if (reason == nullptr)
        return;
    erase_member(set, "edge");
    erase_member(set, "density");
    erase_member(set, "mesh");
    erase_member(set, "motif");
    set.FindMember("placement")->value.SetString("edge", alloc);
    Value edge(rapidjson::kObjectType);
    put_edge_defaults(edge, alloc);
    put_object(set, "edge", edge, alloc);
    warnings.add(format::kWarning, "jobs.fill_reset", kEntryName,
                 "anchored." + format::json::dec(id) + ".placement: " + previous +
                     " is not allowed for " + new_type + ": " + reason,
                 format::kItemAnchored, id);
}
} // namespace

std::uint64_t next_string_id(const char *json, std::size_t len) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        return 0;
    Value::ConstMemberIterator m = doc.FindMember("next_string_id");
    return m != doc.MemberEnd() && m->value.IsUint64() ? m->value.GetUint64() : 0;
}

bool lowers_next_string_id(const char *json, std::size_t len, std::uint64_t than) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        return false;
    Value::ConstMemberIterator m = doc.FindMember("next_string_id");
    if (m == doc.MemberEnd())
        return true; // the counter would be lost
    return !m->value.IsUint64() || m->value.GetUint64() < than;
}

void check_layouts_text(const char *json, std::size_t len) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        return;
    if (const Value *layouts = find(doc, "layouts"))
        check_layouts(*layouts);
}

std::vector<StringRef> strings_using(const char *json, std::size_t len, ItemKind kind,
                                     std::uint32_t id) {
    std::vector<StringRef> used;
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        return used;
    const Value *strings = find(doc, "strings");
    if (strings == nullptr || !strings->IsObject())
        return used;
    const char *member = kind == ItemKind::frame    ? "frame"
                         : kind == ItemKind::layout ? "layout"
                                                    : "image";
    std::map<std::uint32_t, std::string> named;
    for (Value::ConstMemberIterator it = strings->MemberBegin(); it != strings->MemberEnd(); ++it) {
        std::uint32_t string_id = 0;
        std::uint32_t referenced = 0;
        const Value *ref = it->value.IsObject() ? find(it->value, member) : nullptr;
        if (!id_of_key(it->name, string_id) || ref == nullptr || !id_value(*ref, referenced) ||
            referenced != id)
            continue;
        named[string_id] = name_of(it->value);
    }
    for (std::map<std::uint32_t, std::string>::const_iterator it = named.begin(); it != named.end();
         ++it) {
        StringRef ref = {it->first, it->second};
        used.push_back(ref);
    }
    return used;
}

std::string without_strings(const char *json, std::size_t len, const std::set<std::uint32_t> &ids) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        refuse("jobs.type", kEntryName, "must be a JSON object");
    Value::MemberIterator m = doc.FindMember("strings");
    if (m != doc.MemberEnd() && m->value.IsObject()) {
        Value::MemberIterator it = m->value.MemberBegin();
        while (it != m->value.MemberEnd()) {
            std::uint32_t id = 0;
            if (id_of_key(it->name, id) && ids.count(id) != 0)
                it = m->value.EraseMember(it, it + 1);
            else
                ++it;
        }
    }
    std::string out;
    format::json::JsonWriter writer(out);
    writer.value(doc);
    return out;
}

NailSources nail_sources(const char *json, std::size_t len, const ItemIds &items) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        refuse("jobs.type", kEntryName, "must be a JSON object");
    std::set<std::uint32_t> fixed;
    for (std::map<std::uint32_t, std::uint32_t>::const_iterator it = items.layout_frame.begin();
         it != items.layout_frame.end(); ++it)
        fixed.insert(it->second);
    NailSources sources;
    for (std::set<std::uint32_t>::const_iterator id = items.frames.begin();
         id != items.frames.end(); ++id) {
        FrameSource frame = {fixed.count(*id) != 0, {}};
        sources.frames[*id] = frame;
    }
    for (std::set<std::uint32_t>::const_iterator id = items.images.begin();
         id != items.images.end(); ++id) {
        ImageSource image = {false, {}, {}};
        sources.images[*id] = image;
    }
    // Each set of the project is listed in its image, in ascending id order, and makes the image
    // anchored (ADR 0048, point 3). A set of an image that is not in the project is in no list.
    for (std::map<std::uint32_t, std::uint32_t>::const_iterator it = items.anchored_image.begin();
         it != items.anchored_image.end(); ++it) {
        std::map<std::uint32_t, ImageSource>::iterator image = sources.images.find(it->second);
        if (image == sources.images.end())
            continue;
        AnchoredSetSource set = {it->first, {}};
        image->second.sets.push_back(set);
        image->second.anchored = true;
    }
    // The Strings that name a frame and an image, in ascending id order. A String that names no
    // frame or no image is in no list.
    std::map<std::uint32_t, Use> uses;
    if (const Value *strings = find(doc, "strings")) {
        if (strings->IsObject())
            for (Value::ConstMemberIterator it = strings->MemberBegin(); it != strings->MemberEnd();
                 ++it) {
                std::uint32_t id = 0;
                Use use = {0, 0, 0, false, 0, std::string()};
                const Value *frame = it->value.IsObject() ? find(it->value, "frame") : nullptr;
                const Value *image = it->value.IsObject() ? find(it->value, "image") : nullptr;
                const Value *set = it->value.IsObject() ? find(it->value, "anchored") : nullptr;
                if (!id_of_key(it->name, id) || frame == nullptr || image == nullptr ||
                    !id_value(*frame, use.frame) || !id_value(*image, use.image))
                    continue;
                use.id = id;
                use.has_set = set != nullptr && id_value(*set, use.set);
                use.name = name_of(it->value);
                uses[id] = use;
            }
    }
    // A String that names an anchored set of its image blocks that set, its image and its frame
    // (ADR 0048, point 7). A String whose set is not in its image blocks nothing.
    for (std::map<std::uint32_t, Use>::const_iterator it = uses.begin(); it != uses.end(); ++it) {
        const Use &use = it->second;
        std::map<std::uint32_t, ImageSource>::iterator image = sources.images.find(use.image);
        AnchoredSetSource *set =
            use.has_set && image != sources.images.end() ? set_of(image->second, use.set) : nullptr;
        if (set == nullptr)
            continue;
        const StringRef ref = {use.id, use.name};
        set->blocked_by.push_back(ref);
        image->second.blocked_by.push_back(ref);
        std::map<std::uint32_t, FrameSource>::iterator frame = sources.frames.find(use.frame);
        if (frame != sources.frames.end())
            frame->second.blocked_by.push_back(ref);
    }
    return sources;
}

std::string nail_sources_json(const NailSources &sources) {
    std::string out;
    format::json::JsonWriter w(out);
    w.begin_object();
    w.key("frames");
    w.begin_object();
    for (std::map<std::uint32_t, FrameSource>::const_iterator it = sources.frames.begin();
         it != sources.frames.end(); ++it) {
        w.key(format::json::dec(it->first));
        w.begin_object();
        w.field_bool("fixed", it->second.fixed);
        w.key("blocked_by");
        write_refs(w, it->second.blocked_by);
        w.end_object();
    }
    w.end_object();
    w.key("images");
    w.begin_object();
    for (std::map<std::uint32_t, ImageSource>::const_iterator it = sources.images.begin();
         it != sources.images.end(); ++it) {
        w.key(format::json::dec(it->first));
        w.begin_object();
        w.field_bool("anchored", it->second.anchored);
        w.key("blocked_by");
        write_refs(w, it->second.blocked_by);
        w.key("sets");
        write_sets(w, it->second.sets);
        w.end_object();
    }
    w.end_object();
    w.end_object();
    return out;
}

std::string anchored_rules_of_string(const char *json, std::size_t len, std::uint32_t string_id) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        refuse("jobs.type", kEntryName, "must be a JSON object");
    std::uint32_t set = 0;
    if (!chosen_set(doc, string_id, set))
        return std::string();
    Value::MemberIterator sets = doc.FindMember("anchored");
    if (sets == doc.MemberEnd() || !sets->value.IsObject())
        return std::string();
    Value::MemberIterator rules = sets->value.FindMember(format::json::dec(set).c_str());
    if (rules == sets->value.MemberEnd() || !rules->value.IsObject())
        return std::string();
    erase_member(rules->value, "image");
    std::string out;
    format::json::JsonWriter writer(out);
    writer.value(rules->value);
    return out;
}

std::string string_defaults(const char *json, std::size_t len, const StringSizes &sizes) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        refuse("jobs.type", "string", "must be a JSON object");
    // The length of the first spool of the String, in metres: null without a spool or without a
    // length.
    bool has_length = false;
    double length_mm = 0;
    if (const Value *spools = find(doc, "spools")) {
        std::uint32_t spool = 0;
        if (spools->IsArray() && spools->Size() > 0 &&
            id_value((*spools)[rapidjson::SizeType(0)], spool)) {
            std::map<std::uint32_t, double>::const_iterator length =
                sizes.spool_length_mm.find(spool);
            if (length != sizes.spool_length_mm.end()) {
                has_length = true;
                length_mm = length->second;
            }
        }
    }
    // The lines: the length over the smaller side of the layout nails when the String names a
    // layout, else over the smaller side of the support outline. Null when the support or the
    // layout is missing, or the side is 0.
    bool has_lines = false;
    std::int64_t lines = 0;
    std::uint32_t frame = 0;
    std::uint32_t layout_id = 0;
    double side = 0;
    const Value *frame_member = find(doc, "frame");
    const Value *layout_member = find(doc, "layout");
    if (has_length && frame_member != nullptr && id_value(*frame_member, frame) &&
        sizes.frame_side_mm.count(frame) != 0) {
        const bool has_side = layout_member == nullptr
                                  ? positive_side(sizes.frame_side_mm, frame, side)
                                  : (id_value(*layout_member, layout_id) &&
                                     positive_side(sizes.layout_side_mm, layout_id, side));
        if (has_side) {
            const double ratio = std::round(length_mm / side);
            lines = static_cast<std::int64_t>(
                std::min(std::max(ratio, 1.0), static_cast<double>(kMaxLineCount)));
            has_lines = true;
        }
    }
    std::string out;
    format::json::JsonWriter w(out);
    w.begin_object();
    w.key("max_length_m");
    if (has_length)
        w.number(length_mm / 1000.0);
    else
        w.null_value();
    w.key("line_count");
    if (has_lines)
        w.integer(lines);
    else
        w.null_value();
    w.end_object();
    return out;
}

bool is_solid_image(const char *json, std::size_t len, std::uint32_t image) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        refuse("jobs.type", kEntryName, "must be a JSON object");
    const Value *images = find(doc, "images");
    if (images == nullptr || !images->IsObject())
        return false;
    const std::string key = format::json::dec(image);
    const Value *record = find(*images, key.c_str());
    if (record == nullptr || !record->IsObject())
        return false;
    const Value *adjustments = find(*record, "adjustments");
    return adjustments != nullptr && adjustments->IsObject() &&
           kind_of(*adjustments) == loomora::placement::ImageKind::kSolidShapes;
}

std::string set_image_type(const char *json, std::size_t len, std::uint32_t image, const char *type,
                           Report &warnings) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        refuse("jobs.type", kEntryName, "must be a JSON object");
    Allocator &alloc = doc.GetAllocator();
    Value type_value;
    type_value.SetString(type, alloc);
    const std::string new_type = token_in(type_value, "adjustments.type", kImageTypes);

    // images.<image>, created when absent, and its adjustments with the new type.
    Value::MemberIterator images = doc.FindMember("images");
    if (images == doc.MemberEnd()) {
        Value table(rapidjson::kObjectType);
        put_object(doc, "images", table, alloc);
        images = doc.FindMember("images");
    }
    if (!images->value.IsObject())
        refuse("jobs.type", "images", "must be an object, found " + type_name(images->value));
    const std::string key = format::json::dec(image);
    Value::MemberIterator entry = images->value.FindMember(key.c_str());
    if (entry == images->value.MemberEnd()) {
        Value record(rapidjson::kObjectType);
        put_object(images->value, key.c_str(), record, alloc);
        entry = images->value.FindMember(key.c_str());
    }
    Value &record = entry->value;
    object_at(record, join("images", key));
    Value::MemberIterator adjustments = record.FindMember("adjustments");
    if (adjustments == record.MemberEnd()) {
        Value a(rapidjson::kObjectType);
        put_object(record, "adjustments", a, alloc);
        adjustments = record.FindMember("adjustments");
    }
    Value::MemberIterator type_member = adjustments->value.FindMember("type");
    if (type_member == adjustments->value.MemberEnd())
        put_string(adjustments->value, "type", new_type.c_str(), alloc);
    else
        type_member->value.SetString(new_type.c_str(), alloc);

    // Each anchored set of the image (ADR 0048, point 10) must keep a placement that the new type
    // allows (ADR 0044, spec 014 FR-016). The sets of other images are not touched.
    Value::MemberIterator sets = doc.FindMember("anchored");
    if (sets != doc.MemberEnd() && sets->value.IsObject())
        for (Value::MemberIterator it = sets->value.MemberBegin(); it != sets->value.MemberEnd();
             ++it) {
            const Value *owner = it->value.IsObject() ? find(it->value, "image") : nullptr;
            std::uint32_t set_image = 0;
            if (owner == nullptr || !id_value(*owner, set_image) || set_image != image)
                continue;
            reset_anchored_set(it->value, id_key(it->name, "anchored"), new_type, alloc, warnings);
        }

    std::string out;
    format::json::JsonWriter writer(out);
    writer.value(doc);
    return out;
}

} // namespace jobs
} // namespace loomora
