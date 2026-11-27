#include "jobs/jobs.hpp"

#include <cmath>

#include "loomora.h"
#include "format/json/json_in.hpp"
#include "format/json/json_out.hpp"
#include "shape/shape.hpp"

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
const char *const kPlacements[] = {"outline", "edge", "density", "mesh", nullptr};
const char *const kFillPatterns[] = {"none", "hatching", "triangulation", "polygonal_patterns", "eulerian_path", nullptr};
const char *const kResolutions[] = {"standard", "high_quality", "low_memory", nullptr};
const char *const kPathModes[] = {"photo", "vector", nullptr};
const char *const kAlgorithms[] = {"greedy", "least_squares", "metaheuristic", nullptr};
const char *const kEngines[] = {"auto", "cpu", "gpu", nullptr};
const char *const kStrategies[] = {"sequential", "interleaved", nullptr};
const char *const kDetectors[] = {"canny", "sobel", nullptr};
const char *const kDensityMethods[] = {"blue_noise", "voronoi_halftoning", "poisson_disk_sampling", nullptr};
const char *const kMeshMethods[] = {"adaptive_grid", "delaunay_triangulation", nullptr};
const char *const kPolygonShapes[] = {"squares", "diamonds", "honeycomb", nullptr};
const char *const kVariants[] = {"genetic_algorithm", "simulated_annealing", nullptr};

const std::int64_t kMaxId = 4294967295LL;

// The three item ids of compute_nails (frame and layout required there, image required by its placement, ADR 0033) and
// of compute_path (optional there, ADR 0028, point 3), in the order they are checked and pruned.
struct ItemId {
    const char *name;
    format::ItemKind kind;
};
const ItemId kItemIds[3] = {{"frame", format::kItemFrame}, {"layout", format::kItemLayout}, {"image", format::kItemImage}};

// The members of an object that is closed: every member of `names` is required, any other is refused.
void closed_members(const Value &obj, const std::string &path, const char *const *names) {
    for (const char *const *n = names; *n != nullptr; ++n)
        required(obj, *n, path);
    for (Value::ConstMemberIterator it = obj.MemberBegin(); it != obj.MemberEnd(); ++it) {
        const std::string name(it->name.GetString(), it->name.GetStringLength());
        bool known = false;
        for (const char *const *n = names; *n != nullptr; ++n)
            known = known || name == *n;
        if (!known)
            refuse("jobs.unknown", join(path, name), "unknown member of a closed object");
    }
}

// The thresholds are both required, from 0 to 255, and high_threshold is at least low_threshold for both detectors
// (ADR 0025, point 6; ADR 0033, point 4).
void check_edge(const Value &v, const std::string &path) {
    static const char *const names[] = {"detector", "low_threshold", "high_threshold", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    token_in(*find(v, "detector"), join(path, "detector"), kDetectors);
    const std::int64_t low = integer_in(*find(v, "low_threshold"), join(path, "low_threshold"), 0, 255);
    const std::int64_t high = integer_in(*find(v, "high_threshold"), join(path, "high_threshold"), 0, 255);
    if (high < low)
        refuse("jobs.value", join(path, "high_threshold"), "must be at least low_threshold");
}

void check_density(const Value &v, const std::string &path) {
    static const char *const names[] = {"method", "percent", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    token_in(*find(v, "method"), join(path, "method"), kDensityMethods);
    number_in(*find(v, "percent"), join(path, "percent"), 0, 100);
}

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

// targets: a closed object of three required booleans. interior may be true only for the placements density and
// mesh (ADR 0028, point 1).
void check_targets(const Value &v, const std::string &path, const std::string &placement) {
    static const char *const names[] = {"outer", "exclusions", "interior", nullptr};
    object_at(v, path);
    closed_members(v, path, names);
    for (const char *const *n = names; *n != nullptr; ++n)
        boolean_at(*find(v, *n), join(path, *n));
    if (find(v, "interior")->GetBool() && placement != "density" && placement != "mesh")
        refuse("jobs.value", join(path, "interior"), "must be false unless the placement is density or mesh");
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
        number_in(*v, join(path, "blur"), 0, 10);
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
// `algorithm` the computation algorithm. `nail_count` is no longer stored: an old file that holds it keeps it as an
// unknown member, which is never read. `start_nail` is a nail id or null; it names a nail of the layout chosen on the
// page, so it is not checked here against the project and never pruned (the computation checks it when it starts).
// The members of ADR 0028 are checked when present; the ones an old file lacks are supplied by complete_compute_path.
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
    number_in(required(p, "transparency", path), join(path, "transparency"), 0, 1, true);
    number_in(required(p, "string_diameter_mm", path), join(path, "string_diameter_mm"), 0, 100, true);
    number_in(required(p, "contrast", path), join(path, "contrast"), -100, 100);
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

// Checks compute_nails: the ids, the count and the seed, the placement, the picture and the object the placement needs,
// the targets and the computed name (ADR 0025, 0026, 0028 and 0033). The members an old file lacks are supplied by
// complete_compute_nails, except count and seed, which are never supplied (ADR 0033, point 6).
void check_compute_nails(const Value &n, const std::string &path) {
    object_at(n, path);
    integer_in(required(n, kItemIds[0].name, path), join(path, kItemIds[0].name), 0, kMaxId);
    integer_in(required(n, kItemIds[1].name, path), join(path, kItemIds[1].name), 0, kMaxId);
    // The number of nails requested and the 64-bit seed (ADR 0033, point 1): both required.
    integer_in(required(n, "count", path), join(path, "count"), 5, 100000);
    const Value &seed = required(n, "seed", path);
    if (!seed.IsString())
        refuse("jobs.type", join(path, "seed"), "must be a string, found " + type_name(seed));
    if (!is_seed(seed))
        refuse("jobs.value", join(path, "seed"), "must be a string of 16 lowercase hexadecimal digits");
    const std::string placement = token_in(required(n, "placement", path), join(path, "placement"), kPlacements);
    // The picture is required by the placements that use one, and optional for outline (ADR 0033, point 2).
    if (const Value *image = find(n, kItemIds[2].name))
        integer_in(*image, join(path, kItemIds[2].name), 0, kMaxId);
    else if (placement != "outline")
        refuse("jobs.missing", join(path, kItemIds[2].name), "required by the placement " + placement);
    // Each of edge, density and mesh is required by its placement and refused for any other (ADR 0025,
    // decision 6): what is stored is what is used.
    static const char *const names[3] = {"edge", "density", "mesh"};
    for (int i = 0; i < 3; ++i) {
        const Value *o = find(n, names[i]);
        const bool needed = placement == names[i];
        if (needed && o == nullptr)
            refuse("jobs.missing", join(path, names[i]), std::string("required by the placement ") + names[i]);
        if (!needed && o != nullptr)
            refuse("jobs.value", join(path, names[i]), "not allowed for the placement " + placement);
        if (o == nullptr)
            continue;
        if (i == 0)
            check_edge(*o, join(path, names[i]));
        else if (i == 1)
            check_density(*o, join(path, names[i]));
        else
            check_mesh(*o, join(path, names[i]));
    }
    if (const Value *targets = find(n, "targets"))
        check_targets(*targets, join(path, "targets"), placement);
    if (const Value *name = find(n, "computed_name"))
        text_in(*name, join(path, "computed_name"), 256);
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

// The members of compute_nails the page gives when the file lacks them: the targets (outer edge checked, the other two
// not) and the name of the computed nails.
void complete_compute_nails(Value &n, Allocator &a) {
    if (find(n, "targets") == nullptr) {
        Value t(rapidjson::kObjectType);
        put_bool(t, "outer", true, a);
        put_bool(t, "exclusions", false, a);
        put_bool(t, "interior", false, a);
        put_object(n, "targets", t, a);
    }
    if (find(n, "computed_name") == nullptr)
        put_string(n, "computed_name", "Computed nails", a);
}

// The object of the chosen pattern and of the chosen algorithm, and seed and compare_strategies, when the file lacks
// them: the defaults of the page. The object of a choice that is not made is never added.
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
    if (const Value *nails = find(doc, "compute_nails"))
        check_compute_nails(*nails, "compute_nails");
    if (const Value *path = find(doc, "compute_path"))
        check_compute_path(*path, "compute_path");

    // 2. The members an entry saved before ADR 0028 lacks get the defaults of the page (ADR 0028, point 4). Nothing
    // here can refuse: every check above has passed.
    Allocator &alloc = doc.GetAllocator();
    {
        Value::MemberIterator m = doc.FindMember("compute_nails");
        if (m != doc.MemberEnd())
            complete_compute_nails(m->value, alloc);
    }
    {
        Value::MemberIterator m = doc.FindMember("compute_path");
        if (m != doc.MemberEnd())
            complete_compute_path(m->value, alloc);
    }

    // 3. Ids that name no item are pruned, each with a warning (ADR 0026, point 2; ADR 0028, point 3). This runs here,
    // when the caller validates, and not on save: loomora_editor_set_compute stores the bytes it is given and prunes
    // nothing. compute_path.start_nail is never pruned.
    if (doc.HasMember("layouts"))
        prune_table(doc["layouts"], items.layouts, "layouts", "layout", format::kItemLayout, warnings);
    if (doc.HasMember("images"))
        prune_table(doc["images"], items.images, "images", "image", format::kItemImage, warnings);
    {
        // compute_path loses only the dangling id; the other members of the object stay.
        const std::set<std::uint32_t> *known[3] = {&items.frames, &items.layouts, &items.images};
        Value::MemberIterator m = doc.FindMember("compute_path");
        for (int i = 0; m != doc.MemberEnd() && i < 3; ++i) {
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
    Value::MemberIterator nails = doc.FindMember("compute_nails");
    if (nails != doc.MemberEnd()) {
        const std::set<std::uint32_t> *known[3] = {&items.frames, &items.layouts, &items.images};
        bool dangling = false;
        for (int i = 0; i < 3; ++i) {
            Value::MemberIterator id = nails->value.FindMember(kItemIds[i].name);
            if (id == nails->value.MemberEnd())
                continue; // the picture of outline may be absent (ADR 0033, point 2)
            const std::uint32_t value = static_cast<std::uint32_t>(id->value.GetInt64());
            if (known[i]->count(value) == 0) {
                warn(warnings, join("compute_nails", kItemIds[i].name), kItemIds[i].name, kItemIds[i].kind, value);
                dangling = true;
            }
        }
        // A dangling frame, layout or image drops the object as a whole: the object cannot be used without the ids it
        // names (ADR 0026, point 2; ADR 0033, point 2).
        if (dangling)
            erase_member(doc, "compute_nails");
    }

    std::string out;
    format::json::JsonWriter writer(out);
    writer.value(doc);
    return out;
}

} // namespace jobs
} // namespace loomora
