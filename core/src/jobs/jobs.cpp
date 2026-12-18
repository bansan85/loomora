#include "jobs/jobs.hpp"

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
const char *const kPictureTypes[] = {"solid_shapes", "photograph", nullptr};
const char *const kColourModes[] = {"gray", "color", nullptr};
const char *const kPlacements[] = {"outline", "edge", "density", "mesh", "motif", nullptr};
const char *const kFillPatterns[] = {"none", "hatching", "triangulation", "polygonal_patterns", "eulerian_path", nullptr};
const char *const kResolutions[] = {"standard", "high_quality", "low_memory", nullptr};
// The pairing of the doubled strings of a vector run (spec 010, FR-021): the closed list of compute_path.pairing.
const char *const kPairings[] = {"greedy_local", "exact", nullptr};
const char *const kPathModes[] = {"photo", "vector", nullptr};
const char *const kAlgorithms[] = {"greedy", "least_squares", "metaheuristic", nullptr};
const char *const kEngines[] = {"auto", "cpu", "gpu", nullptr};
const char *const kStrategies[] = {"sequential", "interleaved", nullptr};
const char *const kDetectors[] = {"canny", "sobel", nullptr};
const char *const kDensityMethods[] = {"blue_noise", "voronoi_halftoning", "poisson_disk_sampling", nullptr};
const char *const kMeshMethods[] = {"adaptive_grid", "delaunay_triangulation", nullptr};
const char *const kPolygonShapes[] = {"squares", "diamonds", "honeycomb", nullptr};
const char *const kVariants[] = {"genetic_algorithm", "simulated_annealing", nullptr};
const char *const kFits[] = {"rectangular", "circular", nullptr};
const char *const kCentrings[] = {"subject", "frame", "manual", nullptr};

const std::int64_t kMaxId = 4294967295LL;
const char *const kCompositionIncomplete = "jobs.composition_incomplete";
// The longest composition name, in Unicode characters (code points).
const std::size_t kMaxNameCharacters = 256;
// The tolerance of the comparisons of a crop with the edges of its picture (fractions), and the minimum size of a crop
// in pixels of the source picture (spec 007, FR-013).
const double kEpsilon = 1e-9;
const double kMinCropPx = 16.0;

// The three item ids of compute_path (optional there, ADR 0028, point 3), in the order they are pruned.
struct ItemId {
    const char *name;
    format::ItemKind kind;
};
const ItemId kItemIds[3] = {{"frame", format::kItemFrame}, {"layout", format::kItemLayout}, {"image", format::kItemImage}};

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

// The mesh object: method and grid_spacing_mm are required, contours (ADR 0036, optional, a boolean) may be absent: an
// older file is read as yes on a solid shape by the placement (contours_on).
void check_mesh(const Value &v, const std::string &path) {
    static const char *const required_names[] = {"method", "grid_spacing_mm", nullptr};
    static const char *const names[] = {"method", "grid_spacing_mm", "contours", nullptr};
    object_at(v, path);
    for (const char *const *n = required_names; *n != nullptr; ++n)
        required(v, *n, path);
    unknown_members(v, path, names);
    token_in(*find(v, "method"), join(path, "method"), kMeshMethods);
    number_in(*find(v, "grid_spacing_mm"), join(path, "grid_spacing_mm"), 1, 100);
    if (const Value *contours = find(v, "contours"))
        boolean_at(*contours, join(path, "contours"));
}

// A string of 1 to `max` bytes (the parser has checked that it is UTF-8, so its length is in bytes).
void text_in(const Value &v, const std::string &path, std::size_t max) {
    if (!v.IsString())
        refuse("jobs.type", path, "must be a string, found " + type_name(v));
    if (v.GetStringLength() == 0 || v.GetStringLength() > max)
        refuse("jobs.value", path, "must be from 1 to " + format::json::dec(max) + " bytes of UTF-8");
}

std::string str_of(const Value &v) { return std::string(v.GetString(), v.GetStringLength()); }

// The name of a composition (data-model.md, Composition): required, at most kMaxNameCharacters Unicode characters
// (code points, the unit of maxLength in compute.schema.json), and valid UTF-8.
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

// spools: an array of distinct spool ids, each an integer from 0 to 4294967295 (ADR 0028, point 2). The entries that
// name no spool of the project are pruned afterwards, by validate (ADR 0028, point 3).
void check_spools(const Value &v, const std::string &path) {
    if (!v.IsArray())
        refuse("jobs.type", path, "must be an array, found " + type_name(v));
    std::set<std::int64_t> seen;
    for (rapidjson::SizeType i = 0; i < v.Size(); ++i) {
        const std::int64_t id = integer_in(v[i], path + "[" + format::json::dec(i) + "]", 0, kMaxId);
        if (!seen.insert(id).second)
            refuse("jobs.value", path, "spool " + format::json::dec(static_cast<std::uint64_t>(id)) + " is listed twice");
    }
}

// An object of compute_path named like a choice (the fill_pattern or the algorithm token `value`): checked when it is
// present, refused when the choice `taken` is not the one it is for (ADR 0028, point 2). When it is absent it is
// supplied with the defaults of the page by complete_compute_path.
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

// A key of `layouts` or `images`: a canonical decimal integer (digits only, no leading zero except "0"
// itself) of at most 4294967295.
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
        token_in(*v, join(path, "type"), kPictureTypes);
    if ((v = find(adj, "mode")) != nullptr)
        token_in(*v, join(path, "mode"), kColourModes);
}

// Checks compute_path (ADR 0025 as amended by ADR 0026 and ADR 0028). `mode` is the drawing mode (photo or vector) and
// `algorithm` the computation algorithm. `nail_count` and `transparency` are no longer stored: an old file that holds
// them keeps them as unknown members, which are never read (the opacity of a job is the spool's). `start_nail` is a
// nail id or null; it names a nail of the layout chosen on the
// page, so it is not checked here against the project and never pruned (the computation checks it when it starts).
// The members of ADR 0028 are checked when present; the ones an old file lacks are supplied by complete_compute_path.
// The composition (ADR 0035) is an id here; validate prunes it when no composition has that id.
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
    integer_in(required(p, "line_count", path), join(path, "line_count"), 1, 100000);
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
    // The optional item ids of a computation (ADR 0028, point 3): validate prunes the ones that name no item.
    for (int i = 0; i < 3; ++i)
        if (const Value *id = find(p, kItemIds[i].name))
            integer_in(*id, join(path, kItemIds[i].name), 0, kMaxId);
    if (const Value *spools = find(p, "spools"))
        check_spools(*spools, join(path, "spools"));
    if (const Value *name = find(p, "result_name"))
        text_in(*name, join(path, "result_name"), 256);
    if (const Value *composition = find(p, "composition"))
        integer_in(*composition, join(path, "composition"), 0, kMaxId);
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

// ---- compositions (spec 007, data-model.md; ADR 0035) ----------------------------------------------------------
// A composition is kept whatever it names: a reference to an item that does not exist is a warning, never a pruning
// (D4). A reference to an item of another kind, a 3D frame as support, a layout of another frame, a duplicate name or
// a number that is out of range is refused, with the field of the member.

// A number that is finite (the parser reads a literal beyond the range of a double as an infinite number).
void finite_at(const Value &v, const std::string &path) {
    if (!v.IsNumber())
        refuse("jobs.type", path, "must be a number, found " + type_name(v));
    if (!std::isfinite(v.GetDouble()))
        refuse("jobs.value", path, "must be a finite number");
}

// The composition counter next_composition_id is at most 2^32: the highest value usable on 32-bit platforms, so a file
// is the same on 32-bit and 64-bit builds (research.md D2, as ADR 0030 next_id).
const std::uint64_t kMaxCompositionCounter = 4294967296ULL;

// An unsigned integer from `lo` to kMaxCompositionCounter (next_composition_id).
std::uint64_t uint64_at(const Value &v, const std::string &path, std::uint64_t lo) {
    if (!v.IsUint64() && !v.IsInt64())
        refuse("jobs.type", path, "must be an integer, found " + type_name(v));
    if (!v.IsUint64() || v.GetUint64() < lo || v.GetUint64() > kMaxCompositionCounter)
        refuse("jobs.value", path,
               "must be an integer from " + format::json::dec(lo) + " to " + format::json::dec(kMaxCompositionCounter));
    return v.GetUint64();
}

// A closed object {x, y} of finite numbers: the pan of the geometry of a composition.
void check_xy(const Value &v, const std::string &path) {
    static const char *const names[] = {"x", "y", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    finite_at(*find(v, "x"), join(path, "x"));
    finite_at(*find(v, "y"), join(path, "y"));
}

// The crop, as fractions of the picture: left and top from 0 to 1, width and height above 0 and at most 1. Their size in
// pixels and their place in the picture are checked against the picture by check_crop_in_picture.
// The crop is a fraction of its picture. Its origin may lie outside the picture, and so may its frame: the part of the frame
// that is not on the picture is transparent, and gives no nail (the picture is then shorter than the frame, spec 007).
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

// The crop against its picture: width and height at least 16 px of the source picture. Only checked when the picture exists
// (a composition that names no picture is kept, not checked). The crop may extend beyond the picture.
void check_crop_in_picture(const Value &c, const std::string &path, const PictureSize &size) {
    const double width = find(c, "width")->GetDouble();
    const double height = find(c, "height")->GetDouble();
    if (width * static_cast<double>(size.width) < kMinCropPx - kEpsilon)
        refuse("jobs.value", join(path, "width"), "must be at least 16 px of the picture");
    if (height * static_cast<double>(size.height) < kMinCropPx - kEpsilon)
        refuse("jobs.value", join(path, "height"), "must be at least 16 px of the picture");
}

// geometry: a closed object, every member required. The rotation is finite here and normalised when the document is
// returned (normalise_rotations).
void check_geometry(const Value &g, const std::string &path) {
    static const char *const names[] = {"rotation", "flip_horizontal", "flip_vertical", "zoom",
                                        "pan",      "crop",          "fit",           "centring", nullptr};
    object_at(g, path);
    closed_members(g, path, names);
    finite_at(*find(g, "rotation"), join(path, "rotation"));
    boolean_at(*find(g, "flip_horizontal"), join(path, "flip_horizontal"));
    boolean_at(*find(g, "flip_vertical"), join(path, "flip_vertical"));
    number_in(*find(g, "zoom"), join(path, "zoom"), 5, 2000);
    check_xy(*find(g, "pan"), join(path, "pan"));
    check_crop(*find(g, "crop"), join(path, "crop"));
    token_in(*find(g, "fit"), join(path, "fit"), kFits);
    token_in(*find(g, "centring"), join(path, "centring"), kCentrings);
}

// adjustments: a closed object with the keys and ranges of images.<id>.adjustments (ADR 0025). The threshold is present
// only while its step is on; the other members are required.
void check_composition_adjustments(const Value &a, const std::string &path) {
    static const char *const required_names[] = {"brightness", "contrast", "gamma", "blur",
                                                 "grayscale",  "invert",   "invert_mode", nullptr};
    static const char *const names[] = {"brightness", "contrast", "gamma",   "blur",   "threshold", "grayscale",
                                        "invert",     "invert_mode", nullptr};
    object_at(a, path);
    for (const char *const *n = required_names; *n != nullptr; ++n)
        required(a, *n, path);
    unknown_members(a, path, names);
    number_in(*find(a, "brightness"), join(path, "brightness"), -100, 100);
    number_in(*find(a, "contrast"), join(path, "contrast"), -100, 100);
    number_in(*find(a, "gamma"), join(path, "gamma"), 0.1, 3);
    number_in(*find(a, "blur"), join(path, "blur"), 0, 100);
    if (const Value *threshold = find(a, "threshold"))
        integer_in(*threshold, join(path, "threshold"), 0, 255);
    boolean_at(*find(a, "grayscale"), join(path, "grayscale"));
    boolean_at(*find(a, "invert"), join(path, "invert"));
    token_in(*find(a, "invert_mode"), join(path, "invert_mode"), kInvertModes);
}

// The id of a required reference member `name` of the composition object `obj` (a decimal id, see integer_in).
std::uint32_t reference_at(const Value &obj, const char *name, const std::string &parent) {
    const std::string path = join(parent, name);
    return static_cast<std::uint32_t>(integer_in(required(obj, name, parent), path, 0, kMaxId));
}

// The reason of the composition kept with a missing item: the first one found is the one reported (one reason).
void note_missing(std::string &missing, const std::string &path, const char *what, std::uint32_t id) {
    if (missing.empty())
        missing = path + ": no " + what + " " + format::json::dec(id) + " in the project, the composition is kept";
}

// The support: a 2D frame. Ids are numbered per kind (project-format.md, next_id), so a number is checked against the
// frames only: a number of no frame is a missing support (kept with a warning), a 3D frame is refused. Returns true when
// the 2D frame exists (so that its layout can be checked against it).
bool check_frame(std::uint32_t id, const std::string &path, const ItemIds &items, std::string &missing) {
    if (items.frames_3d.count(id) != 0)
        refuse("jobs.value", path, "a 3D frame cannot be the support of a composition");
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

// The picture: a number of an image of the project, or a missing picture (kept with a warning). Returns true when it
// exists.
bool check_picture(std::uint32_t id, const std::string &path, const ItemIds &items, std::string &missing) {
    if (items.images.count(id) != 0)
        return true;
    note_missing(missing, path, "picture", id);
    return false;
}

// One composition `c`, named `path` (compositions.<id>): its members, its closed objects, its ranges and its references.
// `missing` gets the reason of the first reference to a missing item (empty when none).
void check_composition(const Value &c, const std::string &path, const ItemIds &items, std::string &missing) {
    object_at(c, path);
    name_in(required(c, "name", path), join(path, "name"));
    const std::uint32_t frame = reference_at(c, "frame", path);
    const std::uint32_t layout = reference_at(c, "layout", path);
    const std::uint32_t image = reference_at(c, "image", path);
    check_geometry(required(c, "geometry", path), join(path, "geometry"));
    check_composition_adjustments(required(c, "adjustments", path), join(path, "adjustments"));
    const bool frame_known = check_frame(frame, join(path, "frame"), items, missing);
    check_layout(layout, frame, frame_known, join(path, "layout"), items, missing);
    if (check_picture(image, join(path, "image"), items, missing)) {
        std::map<std::uint32_t, PictureSize>::const_iterator size = items.image_size.find(image);
        if (size != items.image_size.end())
            check_crop_in_picture(*find(*find(c, "geometry"), "crop"), join(join(path, "geometry"), "crop"), size->second);
    }
}

// The compositions object: each key a canonical id (ADR 0026, point 5), and each composition checked. Two compositions
// of this object never share a name (composition.duplicate_name, at the name of the later one). Only this object is
// compared, so a composition that the editor stores and this text lacks does not count. `ids` gets the ids.
// `incomplete` gets the warning of each composition that names a missing item. `incomplete_ids` gets their ids.
void check_compositions(const Value &list, const ItemIds &items, std::set<std::uint32_t> &ids,
                        std::vector<std::string> &incomplete, std::set<std::uint32_t> &incomplete_ids) {
    // shortcut: names are compared byte for byte, so the NFC and NFD spellings of one name are two names, upgrade when
    // names are normalised on input.
    std::set<std::string> names;
    for (Value::ConstMemberIterator it = list.MemberBegin(); it != list.MemberEnd(); ++it) {
        const std::uint32_t id = id_key(it->name, "compositions");
        const std::string path = join("compositions", std::string(it->name.GetString(), it->name.GetStringLength()));
        std::string missing;
        check_composition(it->value, path, items, missing);
        if (missing.empty() && find(it->value, "fill") == nullptr)
            missing = join(path, "fill") + ": the fill is missing, the composition is kept";
        if (!names.insert(str_of(*find(it->value, "name"))).second)
            refuse("composition.duplicate_name", join(path, "name"),
                   "a composition of the project already has this name");
        ids.insert(id);
        if (!missing.empty()) {
            incomplete.push_back(missing);
            incomplete_ids.insert(id);
        }
    }
}

// The picture kind of each complete composition whose picture has a type (ADR 0044): the type of its picture, in
// images.<id>.adjustments.type (ADR 0025). A composition in `incomplete_ids` (ADR 0035, point 3), or one whose picture
// has no type, has no entry.
typedef std::map<std::uint32_t, loomora::placement::PictureKind> PictureKinds;

// The member of `table` keyed by the canonical decimal id `id`, or null.
const Value *member_of_id(const Value *table, std::uint64_t id) {
    if (table == nullptr)
        return nullptr;
    const std::string key = format::json::dec(id);
    Value::ConstMemberIterator it = table->FindMember(key.c_str());
    return it == table->MemberEnd() ? nullptr : &it->value;
}

PictureKinds picture_kinds(const Value &doc, const std::set<std::uint32_t> &incomplete_ids) {
    PictureKinds kinds;
    const Value *compositions = find(doc, "compositions");
    if (compositions == nullptr)
        return kinds;
    for (Value::ConstMemberIterator it = compositions->MemberBegin(); it != compositions->MemberEnd(); ++it) {
        const std::uint32_t id = id_key(it->name, "compositions");
        if (incomplete_ids.count(id) != 0)
            continue;
        // The image of a complete composition is a picture of the project (checked by check_composition).
        const std::uint64_t image = static_cast<std::uint64_t>(find(it->value, "image")->GetInt64());
        const Value *picture = member_of_id(find(doc, "images"), image);
        const Value *adjustments = picture == nullptr ? nullptr : find(*picture, "adjustments");
        const Value *type = adjustments == nullptr ? nullptr : find(*adjustments, "type");
        if (type == nullptr)
            continue;
        kinds[id] = str_of(*type) == "solid_shapes" ? loomora::placement::PictureKind::kSolidShapes
                                                    : loomora::placement::PictureKind::kPhotograph;
    }
    return kinds;
}

// The fill of a composition (spec 011, section H): its placement against the picture type. An absent `contours` member
// means yes on a solid shape and no on a photograph (ADR 0033, point 6). Without a picture the mesh is the grid.
loomora::placement::FillKind fill_of(const Value &f, const std::string &placement,
                                     loomora::placement::PictureKind picture) {
    using loomora::placement::FillKind;
    if (placement == "outline")
        return FillKind::kOutline;
    if (placement == "edge")
        return FillKind::kEdge;
    if (placement == "density")
        return FillKind::kDensity;
    if (placement == "motif")
        return FillKind::kMotif;
    const Value *mesh = find(f, "mesh");
    const Value *contours = mesh == nullptr ? nullptr : find(*mesh, "contours");
    const bool on = contours != nullptr ? contours->GetBool() : picture == loomora::placement::PictureKind::kSolidShapes;
    return on ? FillKind::kMeshContours : FillKind::kGrid;
}

// The motif object (spec 011, Q13): an object that placement::parse_motif accepts. A refusal is jobs.value at `path`,
// with the reason of the parser.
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

// The parameter objects of a fill (ADR 0025, decision 6): the object of the placement is required and each other is
// refused. The motif object is checked by check_motif.
void check_placement_objects(const Value &f, const std::string &placement, const std::string &path) {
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

// One fill `f` of the composition at `path` (spec 011, section H), checked against the picture kind of its composition
// (ADR 0044, contracts/nails-format.md section 2): the placement, the count and the seed, the object the placement
// needs, no nails member, and a fill the picture kind allows.
void check_fill(const Value &f, const std::string &path, loomora::placement::PictureKind picture) {
    object_at(f, path);
    const std::string placement = token_in(required(f, "placement", path), join(path, "placement"), kPlacements);
    integer_in(required(f, "count", path), join(path, "count"), 5, 100000);
    const Value &seed = required(f, "seed", path);
    if (!seed.IsString())
        refuse("jobs.type", join(path, "seed"), "must be a string, found " + type_name(seed));
    if (!is_seed(seed))
        refuse("jobs.value", join(path, "seed"), "must be a string of 16 lowercase hexadecimal digits");
    check_placement_objects(f, placement, path);
    if (find(f, "nails") != nullptr)
        refuse("jobs.nails_not_allowed", join(path, "nails"), "not allowed for the placement " + placement);
    const loomora::placement::FillKind fill = fill_of(f, placement, picture);
    if (const char *reason = loomora::placement::fill_refusal_reason(picture, fill))
        refuse("jobs.fill_not_allowed", join(path, placement), reason);
}

// The fill of each composition whose picture has a type (spec 011, section H). A composition without a fill, or one
// that is incomplete or has no picture type (not in `kinds`), is not checked here (ADR 0035).
void check_fills(const Value &compositions, const PictureKinds &kinds) {
    for (Value::ConstMemberIterator it = compositions.MemberBegin(); it != compositions.MemberEnd(); ++it) {
        const std::uint32_t id = id_key(it->name, "compositions");
        const Value *fill = find(it->value, "fill");
        PictureKinds::const_iterator kind = kinds.find(id);
        if (fill == nullptr || kind == kinds.end())
            continue;
        const std::string key(it->name.GetString(), it->name.GetStringLength());
        check_fill(*fill, join(join("compositions", key), "fill"), kind->second);
    }
}

void warn(Report &warnings, const std::string &path, const char *what, format::ItemKind kind, std::uint32_t id) {
    warnings.add(format::kWarning, "jobs.pruned", kEntryName,
                 path + ": no " + what + " " + format::json::dec(id) + ", pruned", kind, id);
}

// Erases the member `name` of `obj`, keeping the order of the others.
void erase_member(Value &obj, const char *name) {
    Value::MemberIterator it = obj.FindMember(name);
    if (it != obj.MemberEnd())
        obj.EraseMember(it, it + 1);
}

// Removes from `table` (layouts or images) the entries whose key names no item of `ids`.
void prune_table(Value &table, const std::set<std::uint32_t> &ids, const char *table_name, const char *what,
                 format::ItemKind kind, Report &warnings) {
    Value::MemberIterator it = table.MemberBegin();
    while (it != table.MemberEnd()) {
        const std::uint32_t id = id_key(it->name, table_name);
        if (ids.count(id) != 0) {
            ++it;
            continue;
        }
        warn(warnings, join(table_name, std::string(it->name.GetString(), it->name.GetStringLength())), what, kind, id);
        it = table.EraseMember(it, it + 1);
    }
}

// Removes from the array `spools` of compute_path the entries that name no spool of `ids`, one warning each (ADR 0028,
// point 3). The other entries keep their order. The warning gives the position of the entry in the array as it was
// given, and the array stays even when it is left empty.
void prune_spools(Value &spools, const std::set<std::uint32_t> &ids, Report &warnings) {
    rapidjson::SizeType index = 0;
    Value::ValueIterator it = spools.Begin();
    while (it != spools.End()) {
        const std::uint32_t id = static_cast<std::uint32_t>(it->GetInt64());
        if (ids.count(id) == 0) {
            warn(warnings, "compute_path.spools[" + format::json::dec(index) + "]", "spool", format::kItemSpool, id);
            it = spools.Erase(it);
        } else {
            ++it;
        }
        ++index;
    }
}

// Removes the member composition of the object `name` of `doc` (compute_path) when no composition
// of `ids` has that id, with one warning (ADR 0035; decision C of spec 007). The object stays without its composition.
void prune_composition(Value &doc, const char *name, const std::set<std::uint32_t> &ids, Report &warnings) {
    Value::MemberIterator job = doc.FindMember(name);
    if (job == doc.MemberEnd())
        return;
    Value::MemberIterator m = job->value.FindMember("composition");
    if (m == job->value.MemberEnd())
        return;
    const std::uint32_t id = static_cast<std::uint32_t>(m->value.GetInt64());
    if (ids.count(id) == 0) {
        warn(warnings, join(name, "composition"), "composition", format::kItemNone, id);
        erase_member(job->value, "composition");
    }
}

// True when the job object `job` (compute_path) names a composition that is incomplete (ADR 0035,
// point 3). The job takes its frame, layout and image from that composition, so it is kept as it is: its ids are not
// pruned nor dropped, and the warning of the composition is the only report. The UI does not run it.
bool names_incomplete(const Value &job, const std::set<std::uint32_t> &incomplete_ids) {
    const Value *composition = find(job, "composition");
    return composition != nullptr && incomplete_ids.count(static_cast<std::uint32_t>(composition->GetInt64())) != 0;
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

// A targets member of a fill, written by a file before spec 008, is dropped here: the zones follow the placement and
// nothing stores them (FR-013).
void drop_targets(Value &compositions) {
    for (Value::MemberIterator it = compositions.MemberBegin(); it != compositions.MemberEnd(); ++it) {
        Value::MemberIterator fill = it->value.FindMember("fill");
        if (fill != it->value.MemberEnd())
            erase_member(fill->value, "targets");
    }
}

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

// ---- the rotation of a composition, normalised when the document is returned (data-model.md) -----------------------
// The value is in [0, 360). It is written only when it changes, so a value already in range keeps its text.
void normalise_rotations(Value &compositions) {
    for (Value::MemberIterator it = compositions.MemberBegin(); it != compositions.MemberEnd(); ++it) {
        Value &rotation = it->value["geometry"]["rotation"];
        double r = std::fmod(rotation.GetDouble(), 360.0);
        if (r < 0.0)
            r += 360.0;
        if (r >= 360.0)
            r = 0.0; // a negative remainder too small to be kept by the addition above
        if (r != rotation.GetDouble())
            rotation.SetDouble(r);
    }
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
    if (const Value *layouts = find(doc, "layouts")) {
        object_at(*layouts, "layouts");
        for (Value::ConstMemberIterator it = layouts->MemberBegin(); it != layouts->MemberEnd(); ++it) {
            id_key(it->name, "layouts");
            const std::string path =
                join("layouts", std::string(it->name.GetString(), it->name.GetStringLength()));
            object_at(it->value, path);
            number_in(required(it->value, "min_distance_mm", path), join(path, "min_distance_mm"), 0, 1000, true);
            number_in(required(it->value, "nail_diameter_mm", path), join(path, "nail_diameter_mm"), 0, 100, true);
            // The zone and the number of nails the layout allows (optional; the same shape parameters as a frame).
            if (const Value *max_nails = find(it->value, "max_nails"))
                integer_in(*max_nails, join(path, "max_nails"), 1, 100000);
            if (const Value *zone = find(it->value, "shape")) {
                const std::string zone_path = join(path, "shape");
                object_at(*zone, zone_path);
                shape::resolve_zone(*zone, zone_path);
            }
        }
    }
    if (const Value *images = find(doc, "images")) {
        object_at(*images, "images");
        for (Value::ConstMemberIterator it = images->MemberBegin(); it != images->MemberEnd(); ++it) {
            id_key(it->name, "images");
            const std::string path =
                join("images", std::string(it->name.GetString(), it->name.GetStringLength()));
            object_at(it->value, path);
            check_adjustments(required(it->value, "adjustments", path), join(path, "adjustments"));
        }
    }
    // The compositions (spec 007): the object, then next_composition_id, which is required when there is an object and
    // greater than every id of it (data-model.md, rule 2). `incomplete` keeps the warning of each composition that
    // names a missing item, added with the other warnings below; `incomplete_ids` names those compositions.
    std::set<std::uint32_t> composition_ids;
    std::set<std::uint32_t> incomplete_ids;
    std::vector<std::string> incomplete;
    const Value *compositions = find(doc, "compositions");
    const Value *next = find(doc, "next_composition_id");
    if (compositions != nullptr) {
        object_at(*compositions, "compositions");
        if (next == nullptr)
            refuse("jobs.missing", "next_composition_id", "required member is missing when compositions is present");
    }
    std::uint64_t next_id = 0;
    if (next != nullptr)
        next_id = uint64_at(*next, "next_composition_id", 1);
    if (compositions != nullptr)
        check_compositions(*compositions, items, composition_ids, incomplete, incomplete_ids);
    if (next != nullptr)
        for (std::set<std::uint32_t>::const_iterator id = composition_ids.begin(); id != composition_ids.end(); ++id)
            if (static_cast<std::uint64_t>(*id) >= next_id)
                refuse("jobs.value", "next_composition_id", "must be greater than every composition id");

    if (compositions != nullptr)
        check_fills(*compositions, picture_kinds(doc, incomplete_ids));
    if (const Value *path = find(doc, "compute_path"))
        check_compute_path(*path, "compute_path");

    // 2. The members an entry saved before ADR 0028 lacks get the defaults of the page (ADR 0028, point 4). Nothing
    // here can refuse: every check above has passed.
    Allocator &alloc = doc.GetAllocator();
    {
        Value::MemberIterator m = doc.FindMember("compositions");
        if (m != doc.MemberEnd()) {
            normalise_rotations(m->value);
            drop_targets(m->value);
        }
    }
    {
        Value::MemberIterator m = doc.FindMember("compute_path");
        if (m != doc.MemberEnd())
            complete_compute_path(m->value, alloc);
    }

    // 3. Ids that name no item are pruned, each with a warning (ADR 0026, point 2; ADR 0028, point 3). This runs here,
    // when the caller validates, and not on save: loomora_editor_set_compute stores the bytes it is given and prunes
    // nothing. compute_path.start_nail is never pruned. A composition is never pruned (ADR 0035): the ones that name a
    // missing item are kept, and each one is reported here; the jobs that name one keep their ids (names_incomplete).
    for (std::size_t i = 0; i < incomplete.size(); ++i)
        warnings.add(format::kWarning, kCompositionIncomplete, kEntryName, incomplete[i]);
    if (doc.HasMember("layouts"))
        prune_table(doc["layouts"], items.layouts, "layouts", "layout", format::kItemLayout, warnings);
    if (doc.HasMember("images"))
        prune_table(doc["images"], items.images, "images", "image", format::kItemImage, warnings);
    {
        // compute_path loses only the dangling id; the other members of the object stay. A job that names an incomplete
        // composition keeps all of them (ADR 0035, point 3).
        const std::set<std::uint32_t> *known[3] = {&items.frames, &items.layouts, &items.images};
        Value::MemberIterator m = doc.FindMember("compute_path");
        const bool kept = m != doc.MemberEnd() && names_incomplete(m->value, incomplete_ids);
        for (int i = 0; m != doc.MemberEnd() && !kept && i < 3; ++i) {
            Value &p = m->value;
            Value::MemberIterator id = p.FindMember(kItemIds[i].name);
            if (id == p.MemberEnd())
                continue;
            const std::uint32_t value = static_cast<std::uint32_t>(id->value.GetInt64());
            if (known[i]->count(value) == 0) {
                warn(warnings, join("compute_path", kItemIds[i].name), kItemIds[i].name, kItemIds[i].kind, value);
                erase_member(p, kItemIds[i].name);
            }
        }
    }
    // The spools of compute_path that name no spool are removed from the array; the others keep their order.
    if (doc.HasMember("compute_path") && doc["compute_path"].HasMember("spools"))
        prune_spools(doc["compute_path"]["spools"], items.spools, warnings);
    // A composition of compute_path that names no composition loses that member only (ADR 0035).
    prune_composition(doc, "compute_path", composition_ids, warnings);

    std::string out;
    format::json::JsonWriter writer(out);
    writer.value(doc);
    return out;
}

// Parses `json` into `doc` and tells whether it is a well-formed JSON object (a text that is not is not an error here:
// the store refuses it with its own code).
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
} // namespace

std::uint64_t next_composition_id(const char *json, std::size_t len) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        return 0;
    Value::ConstMemberIterator m = doc.FindMember("next_composition_id");
    return m != doc.MemberEnd() && m->value.IsUint64() ? m->value.GetUint64() : 0;
}

bool lowers_next_composition_id(const char *json, std::size_t len, std::uint64_t than) {
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        return false;
    Value::ConstMemberIterator m = doc.FindMember("next_composition_id");
    if (m == doc.MemberEnd())
        return true; // the counter would be lost
    return !m->value.IsUint64() || m->value.GetUint64() < than;
}

namespace {
// The layout of a composition as an item id: false when the composition is not an object, or when its "layout"
// member is missing or is not an item id.
bool layout_of_composition(const Value &composition, std::uint32_t &layout) {
    if (!composition.IsObject())
        return false;
    const Value *member = find(composition, "layout");
    if (member == nullptr || !member->IsInt64() || member->GetInt64() < 0 || member->GetInt64() > kMaxId)
        return false;
    layout = static_cast<std::uint32_t>(member->GetInt64());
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
} // namespace

std::set<std::uint32_t> composition_layouts(const char *json, std::size_t len) {
    std::set<std::uint32_t> layouts;
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        return layouts;
    const Value *compositions = find(doc, "compositions");
    if (compositions == nullptr || !compositions->IsObject())
        return layouts;
    for (Value::ConstMemberIterator it = compositions->MemberBegin(); it != compositions->MemberEnd(); ++it) {
        std::uint32_t layout = 0;
        if (layout_of_composition(it->value, layout))
            layouts.insert(layout);
    }
    return layouts;
}

std::map<std::uint32_t, std::string> compositions_using_layout(const char *json, std::size_t len,
                                                               std::uint32_t layout) {
    std::map<std::uint32_t, std::string> named;
    format::json::Document doc;
    if (!parse_object(json, len, doc))
        return named;
    const Value *compositions = find(doc, "compositions");
    if (compositions == nullptr || !compositions->IsObject())
        return named;
    for (Value::ConstMemberIterator it = compositions->MemberBegin(); it != compositions->MemberEnd(); ++it) {
        std::uint32_t id = 0;
        std::uint32_t used = 0;
        if (!id_of_key(it->name, id) || !layout_of_composition(it->value, used) || used != layout)
            continue;
        const Value *name = find(it->value, "name");
        const bool has_name = name != nullptr && name->IsString();
        named[id] = has_name ? std::string(name->GetString(), name->GetStringLength()) : std::string();
    }
    return named;
}

} // namespace jobs
} // namespace loomora
