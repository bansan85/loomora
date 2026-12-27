#include "placement/params.hpp"

#include <cmath>
#include <cstdint>

#include "loomora.h"
#include "format/json/json_in.hpp"
#include "format/json/json_out.hpp"
#include "format/report.hpp"
#include "internal/decimal.hpp"
#include "placement/limits.hpp"
#include "shape/shape.hpp"

namespace loomora {
namespace placement {

namespace {

using format::FormatError;
using format::Issue;
using format::json::Value;

const std::int64_t kMaxId = 4294967295LL; // a frame, layout or image id (spec 002)
const std::size_t kMaxNameBytes = 256;    // computed_name (data-model.md section 1)

// Throws the refusal of a field: LOOMORA_ERR_INVALID_ITEM, code `code`, message "<field>: <why>". The
// same convention as the jobs module (core/src/jobs/jobs.cpp), kept here so that both refuse alike.
[[noreturn]] void refuse(const char *code, const std::string &field, const std::string &why) {
    Issue issue;
    issue.severity = format::kError;
    issue.code = code;
    issue.message = field + ": " + why;
    throw FormatError(LOOMORA_ERR_INVALID_ITEM, issue);
}

// The dotted path of the member `name` of the object at `parent` ("" for the root).
std::string join(const char *parent, const char *name) {
    return *parent == '\0' ? std::string(name) : std::string(parent) + "." + name;
}

// The member `name` of `obj`, or null when it is absent.
const Value *optional(const Value &obj, const char *name) {
    Value::ConstMemberIterator it = obj.FindMember(name);
    return it == obj.MemberEnd() ? nullptr : &it->value;
}

// The member `name` of `obj` (the object at path `parent`), which must be present.
const Value &required(const Value &obj, const char *parent, const char *name) {
    const Value *v = optional(obj, name);
    if (v == nullptr)
        refuse("params.missing", join(parent, name), "is required");
    return *v;
}

void object_at(const Value &v, const std::string &path) {
    if (!v.IsObject())
        refuse("params.type", path, "must be an object");
}

// A JSON number from lo to hi; greater than lo and at most hi when `open_low`.
double number_in(const Value &v, const std::string &path, double lo, double hi, bool open_low) {
    if (!v.IsNumber())
        refuse("params.type", path, "must be a number");
    const double d = v.GetDouble();
    if (!std::isfinite(d))
        refuse("params.value", path, "must be a finite number");
    if ((open_low ? d <= lo : d < lo) || d > hi)
        refuse("params.value", path,
               std::string("must be ") + (open_low ? "greater than " : "from ") + format::json::format_double(lo) +
                   (open_low ? " and at most " : " to ") + format::json::format_double(hi));
    return d;
}

// An integer from lo to hi (a JSON number written with a fraction or an exponent is not one).
std::int64_t integer_in(const Value &v, const std::string &path, std::int64_t lo, std::int64_t hi) {
    if (!v.IsInt64() && !v.IsUint64())
        refuse("params.type", path, "must be an integer");
    if (!v.IsInt64() || v.GetInt64() < lo || v.GetInt64() > hi)
        refuse("params.value", path,
               "must be an integer from " + format::json::dec(static_cast<std::uint64_t>(lo)) + " to " +
                   format::json::dec(static_cast<std::uint64_t>(hi)));
    return v.GetInt64();
}

// A frame, layout or image id: an integer from 0 to 4294967295.
std::uint32_t id_in(const Value &v, const std::string &path) {
    return static_cast<std::uint32_t>(integer_in(v, path, 0, kMaxId));
}

// A string that is one of the NULL-ended list `allowed`; returns its index in that list.
std::size_t token_in(const Value &v, const std::string &path, const char *const *allowed) {
    if (!v.IsString())
        refuse("params.type", path, "must be a string");
    const std::string s(v.GetString(), v.GetStringLength());
    std::string list;
    std::size_t index = 0;
    for (const char *const *a = allowed; *a != nullptr; ++a, ++index) {
        if (s == *a)
            return index;
        list += std::string(list.empty() ? "" : ", ") + *a;
    }
    refuse("params.token", path, "must be one of " + list);
}

// The computed name: a string of 1 to 256 bytes of UTF-8 (the parser has checked the encoding, so the
// length is in bytes). Its uniqueness among the layouts of the frame is checked by the C API layer.
std::string name_in(const Value &v, const std::string &path) {
    if (!v.IsString())
        refuse("params.type", path, "must be a string");
    if (v.GetStringLength() == 0 || v.GetStringLength() > kMaxNameBytes)
        refuse("params.value", path, "must be from 1 to 256 bytes of UTF-8");
    return std::string(v.GetString(), v.GetStringLength());
}

// compute_nails.seed: exactly 16 lowercase hexadecimal digits, read as one 64-bit value.
std::uint64_t seed_in(const Value &v, const std::string &path) {
    if (!v.IsString())
        refuse("params.type", path, "must be a string of 16 lowercase hexadecimal digits");
    if (v.GetStringLength() != 16)
        refuse("params.value", path, "must be 16 lowercase hexadecimal digits");
    const char *s = v.GetString();
    std::uint64_t seed = 0;
    for (std::size_t i = 0; i < 16; ++i) {
        const char c = s[i];
        std::uint64_t digit = 0;
        if (c >= '0' && c <= '9')
            digit = static_cast<std::uint64_t>(c - '0');
        else if (c >= 'a' && c <= 'f')
            digit = static_cast<std::uint64_t>(c - 'a' + 10);
        else
            refuse("params.value", path, "must be 16 lowercase hexadecimal digits");
        seed = seed * 16 + digit;
    }
    return seed;
}

} // namespace

bool contours_on(const Params &params) {
    if (!params.has_image_type || params.image_type != kSolidShapes)
        return false;
    return !params.has_contours || params.contours; // absent on a solid shape means yes (ADR 0036)
}

bool needs_image(const Params &params) {
    if (params.placement == kMesh)
        return contours_on(params); // without contours the mesh is the nailing-area-only grid
    return params.placement != kOutline;
}

Targets nailing_areas_of(Placement placement) {
    Targets nailing_areas;
    nailing_areas.outer = true;
    nailing_areas.exclusions = true;
    nailing_areas.interior =
        placement != kOutline; // the outline placement stays on the contours (FR-012)
    return nailing_areas;
}

Params parse_params(const char *json, std::size_t len) {
    if (json == nullptr)
        throw FormatError(LOOMORA_ERR_INVALID, "params_json is NULL");
    if (len > kMaxParamsBytes)
        refuse("params.size", "params_json", "must be at most " + format::json::dec(kMaxParamsBytes) + " bytes");

    format::json::Document doc;
    try {
        format::json::parse_document(json, len, doc, std::string());
    } catch (const FormatError &e) {
        refuse("params.json", "params_json", e.what());
    }
    object_at(doc, "params_json");

    // Value-initialised: every member that a placement does not use is zero, except
    // support_edge_rule (true).
    Params p = Params();

    p.frame = id_in(required(doc, "", "frame"), "frame");
    p.layout = id_in(required(doc, "", "layout"), "layout");
    // The offset of the layout on its support: a set that is not stored yet has none to read.
    if (const Value *offset = optional(doc, "layout_offset")) {
        object_at(*offset, "layout_offset");
        p.has_layout_offset = true;
        p.layout_x_mm = number_in(required(*offset, "layout_offset", "x_mm"), "layout_offset.x_mm",
                                  -kMaxFrameCoordinateMm, kMaxFrameCoordinateMm, false);
        p.layout_y_mm = number_in(required(*offset, "layout_offset", "y_mm"), "layout_offset.y_mm",
                                  -kMaxFrameCoordinateMm, kMaxFrameCoordinateMm, false);
    }
    if (const Value *image = optional(doc, "image")) {
        p.has_image = true;
        p.image = id_in(*image, "image");
    }

    static const char *const kPlacements[] = {"outline", "edge", "density", "mesh", nullptr};
    p.placement = static_cast<Placement>(token_in(required(doc, "", "placement"), "placement", kPlacements));

    // The nailing areas follow the placement (FR-012). A targets member of the file is neither read
    // nor refused (FR-013).
    p.targets = nailing_areas_of(p.placement);

    // The image type (spec 008, FR-002): solid_shapes or photograph. It is checked for every placement when present,
    // and required for edge, the placement of the singular points (the image of edge is required as well).
    static const char *const kImageTypes[] = {"solid_shapes", "photograph", nullptr};
    if (const Value *image_type = optional(doc, "image_type")) {
        p.has_image_type = true;
        p.image_type = static_cast<ImageType>(token_in(*image_type, "image_type", kImageTypes));
    } else if (p.placement == kEdge) {
        refuse("params.missing", "image_type", "is required for edge");
    }

    if (p.placement == kEdge) {
        const Value &edge_obj = required(doc, "", "edge");
        object_at(edge_obj, "edge");
        static const char *const kDetectors[] = {"canny", "sobel", nullptr};
        p.detector = static_cast<Detector>(token_in(required(edge_obj, "edge", "detector"), "edge.detector", kDetectors));
        p.low_threshold = static_cast<std::uint32_t>(
            integer_in(required(edge_obj, "edge", "low_threshold"), "edge.low_threshold", 0, 255));
        p.high_threshold = static_cast<std::uint32_t>(
            integer_in(required(edge_obj, "edge", "high_threshold"), "edge.high_threshold", 0, 255));
        // Both detectors: Sobel does not use the pair, but the pair stays valid (data-model.md section 1).
        if (p.high_threshold < p.low_threshold)
            refuse("params.value", "edge.high_threshold", "must be at least low_threshold");
        // The black-and-white threshold (spec 008, FR-010): absent in an older file, then the Otsu default is used.
        if (const Value *bw = optional(edge_obj, "black_white_threshold")) {
            p.has_black_white_threshold = true;
            p.black_white_threshold = static_cast<std::uint32_t>(
                integer_in(*bw, "edge.black_white_threshold", 0, 255));
        }
    } else if (p.placement == kDensity) {
        const Value &density_obj = required(doc, "", "density");
        object_at(density_obj, "density");
        static const char *const kDensityMethods[] = {"blue_noise", "voronoi_halftoning", "poisson_disk_sampling",
                                                      nullptr};
        p.density_method = static_cast<DensityMethod>(
            token_in(required(density_obj, "density", "method"), "density.method", kDensityMethods));
        p.density_percent = number_in(required(density_obj, "density", "percent"), "density.percent", 0.0, 100.0, false);
    } else if (p.placement == kMesh) {
        const Value &mesh_obj = required(doc, "", "mesh");
        object_at(mesh_obj, "mesh");
        static const char *const kMeshMethods[] = {"adaptive_grid", "delaunay_triangulation", nullptr};
        p.mesh_method =
            static_cast<MeshMethod>(token_in(required(mesh_obj, "mesh", "method"), "mesh.method", kMeshMethods));
        p.grid_spacing_mm =
            number_in(required(mesh_obj, "mesh", "grid_spacing_mm"), "mesh.grid_spacing_mm", 1.0, 100.0, false);
        // The contours of the solid shape (ADR 0036): an optional boolean. Absent is read by contours_on.
        if (const Value *contours = optional(mesh_obj, "contours")) {
            if (!contours->IsBool())
                refuse("params.type", "mesh.contours", "must be true or false");
            p.has_contours = true;
            p.contours = contours->GetBool();
        }
        // Yes needs the image type to tell a solid shape from a photograph: a photograph is refused (owner decision).
        if (p.has_contours && p.contours) {
            if (!p.has_image_type)
                refuse("params.missing", "image_type", "is required for mesh.contours");
            if (p.image_type != kSolidShapes)
                refuse("params.value", "mesh.contours", "solid shape image required");
        }
    }

    // An image is required by edge, density and a mesh with contours, and optional for the outline
    // and the nailing-area-only grid (data-model.md section 1, spec 011 FR-007).
    if (needs_image(p) && !p.has_image)
        refuse("params.missing", "image", "is required for edge, density and mesh");

    // The outline member (layout entry of compute.json, data-model.md section 2): the interior fill
    // combined with the outline of the nailing area. Absent is false. Only the interior fill (mesh
    // without contours) takes it, with either method.
    p.outline = false;
    if (const Value *outline = optional(doc, "outline")) {
        if (!outline->IsBool())
            refuse("params.type", "outline", "must be true or false");
        p.outline = outline->GetBool();
        if (p.outline && (p.placement != kMesh || contours_on(p)))
            refuse("params.value", "outline",
                   "is only for the interior fill (mesh without contours)");
    }

    // The support edge rule (params.hpp): an optional boolean, true when absent. False takes the
    // outline of the support out of the minimum distance rule, as the preview of an image does (it
    // has no support).
    if (const Value *rule = optional(doc, "support_edge_rule")) {
        if (!rule->IsBool())
            refuse("params.type", "support_edge_rule", "must be true or false");
        p.support_edge_rule = rule->GetBool();
    }

    p.count = static_cast<std::uint32_t>(
        integer_in(required(doc, "", "count"), "count", static_cast<std::int64_t>(kMinCount),
                   static_cast<std::int64_t>(kMaxCount)));
    p.seed = seed_in(required(doc, "", "seed"), "seed");
    p.computed_name = name_in(required(doc, "", "computed_name"), "computed_name");

    // The layout parameters of data-model.md section 2: a zero minimum distance is refused (FR-002).
    p.min_distance_mm = number_in(required(doc, "", "min_distance_mm"), "min_distance_mm", 0.0, 1000.0, true);
    p.nail_diameter_mm = number_in(required(doc, "", "nail_diameter_mm"), "nail_diameter_mm", 0.0, 100.0, true);

    // The limits the layout keeps in compute.json (optional): the number of nails it allows and the
    // nailing area they must lie in. The count cannot exceed the maximum.
    p.max_nails = 0;
    if (const Value *max_nails = optional(doc, "max_nails")) {
        p.max_nails = static_cast<std::uint32_t>(integer_in(*max_nails, "max_nails", 5, 100000));
        if (p.count > p.max_nails)
            refuse("params.value", "count",
                   "must be at most " + loomora::internal::decimal(p.max_nails) +
                       ", the number of nails the layout allows");
    }
    if (const Value *nailing_area = optional(doc, "shape")) {
        object_at(*nailing_area, "shape");
        const std::vector<shape::Point> outline =
            shape::resolve_nailing_area(*nailing_area, "shape");
        for (std::size_t i = 0; i < outline.size(); ++i)
            p.nailing_area.push_back(std::make_pair(outline[i].x, outline[i].y));
    }

    return p;
}

} // namespace placement
} // namespace loomora
