#include "jobs/jobs.hpp"

#include <cmath>

#include "loomora.h"
#include "format/json/json_in.hpp"
#include "format/json/json_out.hpp"

namespace loomora {
namespace jobs {

const char *const kEntryName = "x-loomora/jobs.json";

namespace {

using format::FormatError;
using format::Issue;
using format::Report;
using format::json::Value;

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

const std::int64_t kMaxId = 4294967295LL;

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

// Checks compute_path (ADR 0025 as amended by ADR 0026). `mode` is the drawing mode (photo or vector) and
// `algorithm` the computation algorithm. `nail_count` is no longer stored: an old file that holds it keeps it
// as an unknown member, which is never read. `start_nail` is a nail id or null; it names a nail of the layout
// chosen on the page, so it is not checked here against the project and never pruned (the computation checks
// it when it starts).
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
}

// The three id members of compute_nails, in the order they are checked and pruned.
struct NailsId {
    const char *name;
    format::ItemKind kind;
};
const NailsId kNailsIds[3] = {{"frame", format::kItemFrame}, {"layout", format::kItemLayout}, {"image", format::kItemImage}};

// Checks compute_nails: the ids, the placement and the object the placement needs.
void check_compute_nails(const Value &n, const std::string &path) {
    object_at(n, path);
    for (int i = 0; i < 3; ++i)
        integer_in(required(n, kNailsIds[i].name, path), join(path, kNailsIds[i].name), 0, kMaxId);
    const std::string placement = token_in(required(n, "placement", path), join(path, "placement"), kPlacements);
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
    object_at(doc, "jobs.json");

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
            number_in(required(it->value, "min_distance_mm", path), join(path, "min_distance_mm"), 0, 1000);
            number_in(required(it->value, "nail_diameter_mm", path), join(path, "nail_diameter_mm"), 0, 100, true);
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

    // 2. Ids that name no item are pruned, each with a warning (ADR 0026, point 2). This runs here, when the
    // caller validates, and not on save: loomora_editor_set_extension stores the bytes it is given and prunes
    // nothing. Only the layouts and images entries and the compute_nails object are pruned; compute_path holds
    // no pruned id (start_nail is checked when a computation starts).
    if (doc.HasMember("layouts"))
        prune_table(doc["layouts"], items.layouts, "layouts", "layout", format::kItemLayout, warnings);
    if (doc.HasMember("images"))
        prune_table(doc["images"], items.images, "images", "image", format::kItemImage, warnings);
    Value::MemberIterator nails = doc.FindMember("compute_nails");
    if (nails != doc.MemberEnd()) {
        const std::set<std::uint32_t> *known[3] = {&items.frames, &items.layouts, &items.images};
        const char *const what[3] = {"frame", "layout", "image"};
        bool dangling = false;
        for (int i = 0; i < 3; ++i) {
            const std::uint32_t id = static_cast<std::uint32_t>(nails->value[kNailsIds[i].name].GetInt64());
            if (known[i]->count(id) == 0) {
                warn(warnings, join("compute_nails", kNailsIds[i].name), what[i], kNailsIds[i].kind, id);
                dangling = true;
            }
        }
        // The three ids are required: without one of them the object cannot be used, so it goes whole.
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
