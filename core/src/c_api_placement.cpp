// C binding of the nail placement (spec 005, T025-T026; contracts/c-api-placement.md):
// loomora_placement_check, loomora_placement_validate, loomora_placement_run and the read functions of its
// result. A thin layer over placement/: the parameters are checked by placement/params.cpp, the geometry and
// the mesh refusals by placement/mesh.cpp and delaunay_refine.cpp, the computation is placement::place, and
// the name rule reads the layouts of the editor here. A try / catch wraps every call, so no exception
// crosses a function declared here; no C++ type appears in a signature.
//
// loomora_fill_check (spec 011, tasks.md section G) gives the fill rules of placement/fill_rules.hpp by name. It
// needs no editor and allocates nothing.
//
// Method `motif` of Compute nails (spec 010, T051, contracts/motif-layout.md sections 2 and 3): a params_json
// whose "method" member is "motif" is a motif request, read here and answered by loomora_placement_run with
// the same handle as the other methods. The nails of the handle are the motif nails and the JSON report of the
// handle is the answer, {"status":"ok",...} or {"status":"refused","code":...,"reason":...}. A refused motif
// returns 0 with a handle that holds no nail, and it is stored nowhere: the caller keeps its layout as it was.
#include "../include/loomora.h"
#include "../include/loomora_placement.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

#include "c_api_placement_handle.hpp"
#include "errors.hpp"
#include "format/json/json_in.hpp"
#include "format/json/json_out.hpp"
#include "format/report.hpp"
#include "internal/config.hpp"
#include "path/admissibility.hpp"
#include "path/geometry.hpp"
#include "path/picture_shapes.hpp"
#include "path/vector_pattern.hpp"
#include "placement/fill_rules.hpp"
#include "placement/fp_mode.hpp"
#include "placement/limits.hpp"
#include "placement/mesh.hpp"
#include "placement/motif.hpp"
#include "placement/params.hpp"
#include "placement/placement.hpp"
#include "placement/raster.hpp"
#include "utf8.hpp"

namespace lp = loomora::placement;
namespace lpath = loomora::path;

// The counts of refused strings of FR-020, defined in path/vector_pattern.cpp. They are not declared in
// vector_pattern.hpp, so the declarations are repeated here (the same signatures, namespace loomora::path).
namespace loomora {
namespace path {
std::size_t refused_strings(const placement::Graph &candidates, const StringRules &rules);
std::size_t refused_strings(const placement::Graph &lattice, const std::vector<placement::Nail> &nails,
                            const StringRules &rules);
} // namespace path
} // namespace loomora

namespace {

using loomora::format::FormatError;
using loomora::format::Issue;
using loomora::format::json::Document;
using loomora::format::json::JsonWriter;
using loomora::format::json::Value;

// Copies `text` into the caller's buffer `dst` of `cap` bytes: NUL-terminated, truncated to cap - 1; nothing
// when dst is NULL or cap is 0.
void copy_text(char *dst, size_t cap, const std::string &text) {
    if (dst == NULL || cap == 0)
        return;
    const size_t n = text.size() < cap - 1 ? text.size() : cap - 1;
    std::memcpy(dst, text.data(), n);
    dst[n] = '\0';
}

// The field a refusal is about: the text before ": " of its message ("<field>: <why>", the convention of
// placement/params.cpp), or nothing when the message has no such separator.
std::string field_of(const std::string &message) {
    const size_t colon = message.find(": ");
    return colon == std::string::npos ? std::string() : message.substr(0, colon);
}

// The message of a refusal: the issue's text, or the text of the exception when it carries no issue.
std::string refusal_text(const FormatError &err) {
    return err.has_issue() ? err.issue().message : std::string(err.what());
}

// Throws the refusal of one input member: LOOMORA_ERR_INVALID_ITEM, message "<field>: <why>".
[[noreturn]] void refuse(const char *field, const char *why) {
    Issue issue;
    issue.severity = loomora::format::kError;
    issue.code = "placement.input";
    issue.message = std::string(field) + ": " + why;
    throw FormatError(LOOMORA_ERR_INVALID_ITEM, issue);
}

// The length of a NUL-terminated text, read at most one byte past kMaxParamsBytes: a longer text is refused by
// parse_params without reading it whole.
size_t bounded_length(const char *text) {
    size_t len = 0;
    while (len <= lp::kMaxParamsBytes && text[len] != '\0')
        ++len;
    return len;
}

// True when the bytes are UTF-8 (a text that is not is LOOMORA_ERR_INVALID, contracts/c-api-placement.md).
bool is_utf8(const char *text, size_t len) {
    try {
        loomora::decode_utf8(std::string(text, len));
        return true;
    } catch (const loomora::InvalidUtf8 &) {
        return false;
    }
}

// The parameters of params_json, shared by run and check: the text is at most kMaxParamsBytes bytes and must be
// UTF-8 (false otherwise: LOOMORA_ERR_INVALID); parse_params applies the rules of params.cpp and throws the
// refusal of the first member refused.
bool params_of(const char *params_json, lp::Params &params) {
    const size_t len = bounded_length(params_json);
    if (len <= lp::kMaxParamsBytes && !is_utf8(params_json, len))
        return false;
    params = lp::parse_params(params_json, len);
    return true;
}

// The picture rule (data-model.md section 1): edge, density and a mesh with contours need a picture (lp::needs_picture).
// Shared by run and check.
void picture_rule(const lp::Params &params, bool has_picture) {
    if (lp::needs_picture(params) && !has_picture)
        refuse("image", "is required for edge, density and mesh");
}

// The layouts of the editor as the text of a JSON array: the length first, then the bytes (no NUL).
std::vector<char> layouts_text(const loomora_editor *e) {
    const int64_t size = loomora_editor_items_json(e, LOOMORA_KIND_LAYOUT, NULL, 0);
    if (size < 0)
        throw FormatError(static_cast<int>(size), "the layouts of the project cannot be read");
    std::vector<char> text(static_cast<size_t>(size));
    const int64_t written =
        loomora_editor_items_json(e, LOOMORA_KIND_LAYOUT, reinterpret_cast<uint8_t *>(text.data()), text.size());
    if (written != size)
        throw FormatError(LOOMORA_ERR_INTERNAL, "the layouts of the project changed while they were read");
    return text;
}

// The name rule of run, check and validate (FR-028; contracts/nails-page.md, section 3, item 3):
// computed_name is not empty, and no layout of the project, other than the chosen layout (params.layout,
// whose nails the run replaces), has that name. The layouts are read through the editor, whose JSON has the
// "name" and "id" members of layout.schema.json (spec 002). Nothing is changed. Throws the refusal.
void name_rule(const loomora_editor *e, const lp::Params &params) {
    if (params.computed_name.empty())
        refuse("computed_name", "must be from 1 to 256 bytes of UTF-8");
    const std::vector<char> text = layouts_text(e);
    Document doc;
    loomora::format::json::parse_document(text.data(), text.size(), doc, std::string());
    for (const Value *layout = doc.Begin(); layout != doc.End(); ++layout) {
        if (!layout->IsObject())
            continue;
        const Value::ConstMemberIterator name = layout->FindMember("name");
        if (name == layout->MemberEnd() || !name->value.IsString())
            continue;
        const Value::ConstMemberIterator id = layout->FindMember("id");
        if (id != layout->MemberEnd() && id->value.IsUint() && id->value.GetUint() == params.layout)
            continue;
        const std::string layout_name(name->value.GetString(), name->value.GetStringLength());
        if (layout_name == params.computed_name)
            refuse("computed_name", "a layout of the project already has this name");
    }
}

// A finite point of an outline or an exclusion, in millimetres, each coordinate within kMaxFrameCoordinateMm
// (research R5).
lp::Point point_of(const loomora_point &p, const char *field) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y))
        refuse(field, "must be finite");
    if (std::fabs(p.x) > lp::kMaxFrameCoordinateMm || std::fabs(p.y) > lp::kMaxFrameCoordinateMm)
        refuse(field, "each coordinate must be at most 1,000,000 mm in absolute value");
    lp::Point q = {p.x, p.y};
    return q;
}

// Twice the signed area of a polygon (shoelace formula): zero for a degenerate polygon.
double twice_area(const std::vector<lp::Point> &polygon) {
    double sum = 0.0;
    const size_t n = polygon.size();
    for (size_t i = 0; i < n; ++i) {
        const lp::Point &a = polygon[i];
        const lp::Point &b = polygon[(i + 1) % n];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum;
}

// The geometry of the input, checked as data-model.md section 3 and the raster rule: the frame size, the outline
// (3 to 100000 finite vertices, an area above 0), each exclusion (3 to 100000 finite vertices), and the raster
// (1 to 4096 pixels a side) when there is one. Nothing is clamped. Throws the refusal.
lp::Geometry geometry_of(const loomora_placement_input &in) {
    lp::Geometry g = lp::Geometry();
    if (!std::isfinite(in.width_mm) || in.width_mm <= 0.0)
        refuse("width_mm", "must be a finite number greater than 0");
    if (!std::isfinite(in.height_mm) || in.height_mm <= 0.0)
        refuse("height_mm", "must be a finite number greater than 0");
    g.width_mm = in.width_mm;
    g.height_mm = in.height_mm;

    if (in.outline_count < lp::kMinPolygonVertices || in.outline_count > lp::kMaxPolygonVertices)
        refuse("outline", "must have from 3 to 100000 vertices");
    g.outline.reserve(in.outline_count);
    for (size_t i = 0; i < in.outline_count; ++i)
        g.outline.push_back(point_of(in.outline[i], "outline"));
    if (!(std::fabs(twice_area(g.outline)) > 0.0))
        refuse("outline", "must enclose an area above 0");

    size_t first = 0;
    for (size_t k = 0; k < in.exclusion_total; ++k) {
        const size_t count = in.exclusion_counts[k];
        if (count < lp::kMinPolygonVertices || count > lp::kMaxPolygonVertices)
            refuse("exclusions", "must have from 3 to 100000 vertices each");
        std::vector<lp::Point> polygon;
        polygon.reserve(count);
        for (size_t i = 0; i < count; ++i)
            polygon.push_back(point_of(in.exclusions[first + i], "exclusions"));
        g.exclusions.push_back(polygon);
        first += count;
    }

    if (in.gray != NULL) {
        if (in.gray_width < 1 || in.gray_width > lp::kMaxRasterSide || in.gray_height < 1 ||
            in.gray_height > lp::kMaxRasterSide)
            refuse("image", "must be from 1 to 4096 pixels a side");
        g.raster.width = in.gray_width;
        g.raster.height = in.gray_height;
        const size_t bytes = static_cast<size_t>(in.gray_width) * in.gray_height;
        g.raster.luma.assign(in.gray, in.gray + bytes);
    }
    return g;
}

// ---- Compute nails, method motif (spec 010, T051, contracts/motif-layout.md sections 2 and 3) ----

// The request of the method `motif`, as read from params_json. The member names follow the layout parameters of
// the jobs module (min_distance_mm, nail_diameter_mm, max_nails) and the spool of a job (string_diameter_mm).
struct MotifRequest {
    MotifRequest()
        : min_distance_mm(0.0), has_string_diameter(false), string_diameter_mm(0.0), nail_diameter_mm(0.0),
          max_nails(0), photograph(false), fit(lp::kRectangular) {}
    std::string motif_json;        // the "motif" object, compact, as parse_motif reads it
    double min_distance_mm;        // required, greater than 0, at most 1000: the layout minimum distance (V2)
    bool has_string_diameter;      // string_diameter_mm is given (V1 is checked here, else at the run)
    double string_diameter_mm;     // optional, greater than 0, at most 100: the spool string diameter (V1)
    double nail_diameter_mm;       // required, greater than 0, at most 100: the nail diameter (as jobs.cpp requires it)
    std::uint32_t max_nails;       // optional, 1 to 100000: the layout's maximum number of nails (V3), 0 when absent
    bool photograph;               // picture_type is "photograph": refused with not_solid_shapes
    lp::Fit fit;                   // optional "fit" (FR-013): kCircular makes the pixels outside the ellipse no picture
};

// The number of nails above which refused_strings counts only the strings shorter than the minimum distance:
// the admissibility table holds 4 bits per ordered pair of nails, so it is not built for a larger layout.
const std::size_t kRefusedCountMaxNails = 5000;

// The unordered nail pairs of one build step of the admissibility table, between two calls of the progress callback.
const std::size_t kPairsPerStep = 200000;

// A positive finite number of a request member, at most `hi`. Throws the refusal `why` of the member `field`.
double positive_number(const Value &v, const char *field, double hi, const char *why) {
    if (!v.IsNumber())
        refuse(field, "must be a number");
    const double d = v.GetDouble();
    if (!std::isfinite(d) || !(d > 0.0) || d > hi)
        refuse(field, why);
    return d;
}

// Reads the request of the method `motif` of params_json. Returns false when params_json is not a motif request
// (the text is too long, not UTF-8, not a JSON object, or its "method" is not "motif"), so the caller reads it as
// the parameters of another placement and that reading refuses what is wrong. Throws the refusal of a member of a
// motif request that is missing or has the wrong type or range (LOOMORA_ERR_INVALID_ITEM, "<field>: <why>"). The
// values of the motif itself are not checked here: parse_motif does it and its refusals are answers.
bool read_motif_request(const char *params_json, MotifRequest &request) {
    const size_t len = bounded_length(params_json);
    if (len > lp::kMaxParamsBytes || !is_utf8(params_json, len))
        return false;
    Document doc;
    try {
        loomora::format::json::parse_document(params_json, len, doc, std::string());
    } catch (const FormatError &) {
        return false;
    }
    if (!doc.IsObject())
        return false;
    const Value::ConstMemberIterator method = doc.FindMember("method");
    if (method == doc.MemberEnd() || !method->value.IsString() ||
        std::string(method->value.GetString(), method->value.GetStringLength()) != "motif")
        return false;

    const Value::ConstMemberIterator motif = doc.FindMember("motif");
    if (motif == doc.MemberEnd())
        refuse("motif", "is required");
    if (!motif->value.IsObject())
        refuse("motif", "must be an object");
    JsonWriter writer(request.motif_json);
    writer.value(motif->value);

    const Value::ConstMemberIterator min_distance = doc.FindMember("min_distance_mm");
    if (min_distance == doc.MemberEnd())
        refuse("min_distance_mm", "is required");
    request.min_distance_mm = positive_number(min_distance->value, "min_distance_mm", 1000.0,
                                              "must be greater than 0 and at most 1000");

    const Value::ConstMemberIterator string_diameter = doc.FindMember("string_diameter_mm");
    if (string_diameter != doc.MemberEnd()) {
        request.has_string_diameter = true;
        request.string_diameter_mm = positive_number(string_diameter->value, "string_diameter_mm", 100.0,
                                                     "must be greater than 0 and at most 100");
    }
    const Value::ConstMemberIterator nail_diameter = doc.FindMember("nail_diameter_mm");
    if (nail_diameter == doc.MemberEnd())
        refuse("nail_diameter_mm", "is required");
    request.nail_diameter_mm = positive_number(nail_diameter->value, "nail_diameter_mm", 100.0,
                                               "must be greater than 0 and at most 100");

    // The same rule as the maximum of a layout in jobs.cpp and params.cpp: an integer from 1 to 100000.
    const Value::ConstMemberIterator max_nails = doc.FindMember("max_nails");
    if (max_nails != doc.MemberEnd()) {
        if (!max_nails->value.IsInt64() || max_nails->value.GetInt64() < 1 || max_nails->value.GetInt64() > 100000)
            refuse("max_nails", "must be an integer from 1 to 100000");
        request.max_nails = static_cast<std::uint32_t>(max_nails->value.GetInt64());
    }

    const Value::ConstMemberIterator picture_type = doc.FindMember("picture_type");
    if (picture_type != doc.MemberEnd()) {
        const std::string token =
            picture_type->value.IsString()
                ? std::string(picture_type->value.GetString(), picture_type->value.GetStringLength())
                : std::string();
        if (token != "solid_shapes" && token != "photograph")
            refuse("picture_type", "must be one of solid_shapes, photograph");
        request.photograph = token == "photograph";
    }
    request.fit = lp::read_fit(doc);
    return true;
}

// The token of a pattern and of a cell shape, as the layout member `motif` writes them (section 1 of the contract).
const char *pattern_token(lp::MotifPattern pattern) {
    switch (pattern) {
    case lp::MotifPattern::kHatching:
        return "hatching";
    case lp::MotifPattern::kTriangulation:
        return "triangulation";
    case lp::MotifPattern::kPolygonalPatterns:
        break;
    }
    return "polygonal_patterns";
}

const char *shape_token(lp::PolygonShape shape) {
    switch (shape) {
    case lp::PolygonShape::kSquares:
        return "squares";
    case lp::PolygonShape::kDiamonds:
        return "diamonds";
    case lp::PolygonShape::kHoneycomb:
        break;
    }
    return "honeycomb";
}

// Writes the member "motif" of an answer: the pattern and every parameter of the pattern, lengths in mm.
void write_motif(JsonWriter &writer, const lp::Motif &motif) {
    writer.key("motif");
    writer.begin_object();
    writer.field_string("pattern", pattern_token(motif.pattern));
    writer.key(pattern_token(motif.pattern));
    writer.begin_object();
    switch (motif.pattern) {
    case lp::MotifPattern::kHatching:
        writer.field_number("angle_deg", motif.hatching.angle_deg);
        writer.field_number("step_mm", static_cast<double>(motif.hatching.step_um) / 1000.0);
        break;
    case lp::MotifPattern::kTriangulation:
        writer.field_number("spacing_mm", static_cast<double>(motif.triangulation.spacing_um) / 1000.0);
        break;
    case lp::MotifPattern::kPolygonalPatterns:
        writer.field_string("shape", shape_token(motif.polygonal.shape));
        writer.field_number("cell_size_mm", static_cast<double>(motif.polygonal.cell_size_um) / 1000.0);
        break;
    }
    writer.end_object();
    writer.end_object();
}

// The answer of a refused motif: {"status":"refused","code":...,"reason":...} (section 3 of the contract).
std::string refused_answer(const lp::Refusal &refusal) {
    std::string text;
    JsonWriter writer(text);
    writer.begin_object();
    writer.field_string("status", "refused");
    writer.field_string("code", lp::refusal_token(refusal.code));
    writer.field_string("reason", refusal.reason);
    writer.end_object();
    return text;
}

// The answer of an accepted motif: {"status":"ok","nail_count":...,"dropped_lines":...,"refused_strings":...,
// "motif":{...}} (section 3 of the contract).
std::string ok_answer(std::size_t nail_count, std::size_t dropped_lines, std::size_t refused, const lp::Motif &motif) {
    std::string text;
    JsonWriter writer(text);
    writer.begin_object();
    writer.field_string("status", "ok");
    writer.field_uint("nail_count", nail_count);
    writer.field_uint("dropped_lines", dropped_lines);
    writer.field_uint("refused_strings", refused);
    write_motif(writer, motif);
    writer.end_object();
    return text;
}

// The handle of an answer: the nails of the motif as records (ids 1 to N, diameter `diameter_mm`, positions k / 1000 mm)
// and the answer as the JSON report. The hatching ends come first, kind interior and flags 0. The corner nails follow,
// boundary on an outer ring or exclusion_boundary on a hole, with the corner bit LOOMORA_NAIL_FLAG_CORNER. May throw
// std::bad_alloc.
loomora_placement *motif_handle(const std::vector<lp::Nail> &nails, const std::vector<lp::CornerPoint> &corners,
                                double diameter_mm, const std::string &answer) {
    std::unique_ptr<loomora_placement> handle(new loomora_placement);
    handle->records.reserve(nails.size() + corners.size());
    for (size_t i = 0; i < nails.size(); ++i) {
        loomora_nail record = loomora_nail();
        record.id = static_cast<std::uint32_t>(handle->records.size() + 1);
        record.kind = lp::kKindInterior;
        record.x = static_cast<double>(nails[i].x_um) / 1000.0;
        record.y = static_cast<double>(nails[i].y_um) / 1000.0;
        record.diameter = diameter_mm;
        handle->records.push_back(record);
    }
    for (size_t c = 0; c < corners.size(); ++c) {
        loomora_nail record = loomora_nail();
        record.id = static_cast<std::uint32_t>(handle->records.size() + 1);
        record.kind = corners[c].side == lp::ContourSide::kOuter ? lp::kKindBoundary : lp::kKindExclusionBoundary;
        record.flags = LOOMORA_NAIL_FLAG_CORNER;
        record.x = static_cast<double>(corners[c].x_um) / 1000.0;
        record.y = static_cast<double>(corners[c].y_um) / 1000.0;
        record.diameter = diameter_mm;
        handle->records.push_back(record);
    }
    handle->report = answer;
    return handle.release();
}

// The count of strings of the motif that the engine would refuse (FR-002, FR-020), before any run. The candidate
// strings are the edges of the placement for hatching and polygonal_patterns and the Delaunay mesh of the nails
// for triangulation. The table of admissible pairs is built on the nails with the nail diameter of the request
// (0 when absent) and the spool string diameter (0 when absent), in steps, and `progress` is called after each step
// (done and total are unordered nail pairs). Sets `cancelled` and returns 0 when the callback returns non-zero.
// A layout of more than kRefusedCountMaxNails nails is counted without the table: the strings shorter than the
// minimum distance. The placement is the one of the picture as a whole. The region of a string rule is one outline
// with its holes, so the strings are counted on the placed nails and edges that each component of the picture holds
// (the vector run reads the strings the same way), and the counts are added.
size_t count_refused_strings_in(const lpath::VectorShape &component, const lp::Motif &motif,
                                const lp::MotifPlacement &placed, const MotifRequest &request,
                                std::int64_t min_distance_um, loomora_progress_fn progress, void *user,
                                bool &cancelled) {
    cancelled = false;
    lpath::RegionGeometry region;
    region.outline = component.outer;
    region.exclusions = component.holes;

    lp::Graph candidates;
    candidates.nodes = placed.nails;
    candidates.edges = placed.edges;
    if (motif.pattern == lp::MotifPattern::kTriangulation)
        candidates = lpath::triangulation_graph(placed.nails, region);

    const size_t count = placed.nails.size();
    if (count > kRefusedCountMaxNails) {
        size_t short_strings = 0;
        for (size_t k = 0; k < candidates.edges.size(); ++k)
            if (candidates.edges[k].length_um < min_distance_um)
                ++short_strings;
        return short_strings;
    }

    lpath::AdmissibilityInput input;
    input.region = region;
    for (size_t i = 0; i < count; ++i) {
        lpath::NailGeometry nail;
        nail.centre.x = placed.nails[i].x_um;
        nail.centre.y = placed.nails[i].y_um;
        nail.corner = false;
        nail.radius = lpath::mm_to_um(request.nail_diameter_mm / 2.0);
        input.nails.push_back(nail);
    }
    input.string_diameter = request.has_string_diameter ? lpath::mm_to_um(request.string_diameter_mm) : 0;
    input.min_step = min_distance_um;
    lpath::AdmissibilityTable table(input);
    const std::uint64_t total = static_cast<std::uint64_t>(count) * (count > 0 ? count - 1 : 0) / 2;
    std::uint64_t done = 0;
    while (!table.build_step(kPairsPerStep)) {
        done = std::min<std::uint64_t>(done + kPairsPerStep, total);
        if (progress != NULL && progress(user, done, total) != 0) {
            cancelled = true;
            return 0;
        }
    }

    const lpath::StringRules rules = {region, table, min_distance_um};
    if (motif.pattern == lp::MotifPattern::kPolygonalPatterns)
        return lpath::refused_strings(candidates, placed.nails, rules);
    return lpath::refused_strings(candidates, rules);
}

// The count of strings that the engine would refuse on the placement of a whole picture. The nails of the placement are
// shared among the components (solid shapes) of the picture: a nail belongs to the first component that holds it (inside
// its outer ring or within 1 um of it, and outside its holes), and an edge belongs to the component of its first end.
// The count is the sum over the components of count_refused_strings_in. A candidate nail that no component holds is in
// none of them. Sets `cancelled` and returns 0 when the progress callback returns non-zero.
size_t count_refused_strings(const std::vector<lpath::VectorShape> &components, const lp::Motif &motif,
                             const lp::MotifPlacement &placed, const MotifRequest &request,
                             std::int64_t min_distance_um, loomora_progress_fn progress, void *user,
                             bool &cancelled) {
    cancelled = false;
    std::vector<size_t> owner(placed.nails.size(), components.size());
    std::vector<size_t> local(placed.nails.size(), 0);
    std::vector<lp::MotifPlacement> parts(components.size());
    for (size_t i = 0; i < placed.nails.size(); ++i) {
        const size_t c = lpath::shape_holding(components, static_cast<double>(placed.nails[i].x_um),
                                              static_cast<double>(placed.nails[i].y_um));
        if (c >= components.size())
            continue;
        owner[i] = c;
        local[i] = parts[c].nails.size();
        lp::Nail nail = placed.nails[i];
        nail.index = parts[c].nails.size();
        parts[c].nails.push_back(nail);
    }
    for (size_t e = 0; e < placed.edges.size(); ++e) {
        const size_t from = placed.edges[e].from, to = placed.edges[e].to;
        if (owner[from] >= components.size() || owner[from] != owner[to])
            continue;
        const lp::GraphEdge edge = {local[from], local[to], placed.edges[e].length_um};
        parts[owner[from]].edges.push_back(edge);
    }
    size_t refused = 0;
    for (size_t c = 0; c < components.size(); ++c) {
        refused += count_refused_strings_in(components[c], motif, parts[c], request, min_distance_um, progress, user,
                                            cancelled);
        if (cancelled)
            return 0;
    }
    return refused;
}

// The solid shapes of the picture of the input and the corners of their outlines, in micrometres (the frame convention of
// the outline: origin at the centre of the frame, X right, Y up): the tracer of the vector run (path/picture_shapes.hpp,
// luma below 128) applied to the gray raster, which covers the whole frame box of width_mm by height_mm with its row 0 at
// the top. The tracer reads row 0 at the bottom, so the rows are turned over, and the box is placed as the run places it:
// width and height in whole micrometres, the lower left corner at minus half of each. The circular crop of the request
// (fit, FR-013) is applied to the gray raster first, so the pixels outside the ellipse are not solid. The raster has been
// checked by geometry_of.
lpath::TracedPicture traced_picture_of(const loomora_placement_input &in, lp::Fit fit) {
    const size_t w = in.gray_width, h = in.gray_height;
    lp::Raster raster;
    raster.width = in.gray_width;
    raster.height = in.gray_height;
    raster.luma.assign(in.gray, in.gray + w * h);
    // The circular crop (spec 012, FR-013): the pixels outside the ellipse are no picture, so they are not solid.
    if (fit == lp::kCircular)
        raster = lp::circular_crop(raster, in.width_mm, in.height_mm);
    std::vector<std::uint8_t> luma(w * h);
    for (size_t y = 0; y < h; ++y)
        std::memcpy(&luma[(h - 1 - y) * w], raster.luma.data() + y * w, w);
    const std::int64_t width_um = lpath::mm_to_um(in.width_mm);
    const std::int64_t height_um = lpath::mm_to_um(in.height_mm);
    return lpath::trace_picture(luma, in.gray_width, in.gray_height, width_um, height_um, -(width_um / 2),
                                -(height_um / 2));
}

// The corners of a traced picture as corner points of the layout: those of the outer rings, then those of the holes.
std::vector<lp::CornerPoint> corner_points_of(const lpath::TracedPicture &picture) {
    std::vector<lp::CornerPoint> points;
    for (size_t k = 0; k < picture.outer_corners.size(); ++k) {
        const lp::CornerPoint p = {picture.outer_corners[k].x, picture.outer_corners[k].y, lp::ContourSide::kOuter};
        points.push_back(p);
    }
    for (size_t k = 0; k < picture.hole_corners.size(); ++k) {
        const lp::CornerPoint p = {picture.hole_corners[k].x, picture.hole_corners[k].y, lp::ContourSide::kHole};
        points.push_back(p);
    }
    return points;
}

// The one outline of the input (the holes as exclusions) as a component of a picture, in micrometres.
lpath::VectorShape outline_shape_of(const lp::Geometry &geometry) {
    lpath::VectorShape shape;
    for (size_t i = 0; i < geometry.outline.size(); ++i) {
        const lpath::Point p = {lpath::mm_to_um(geometry.outline[i].x), lpath::mm_to_um(geometry.outline[i].y)};
        shape.outer.push_back(p);
    }
    for (size_t h = 0; h < geometry.exclusions.size(); ++h) {
        lpath::Polygon hole;
        for (size_t i = 0; i < geometry.exclusions[h].size(); ++i) {
            const lpath::Point p = {lpath::mm_to_um(geometry.exclusions[h][i].x),
                                    lpath::mm_to_um(geometry.exclusions[h][i].y)};
            hole.push_back(p);
        }
        shape.holes.push_back(hole);
    }
    return shape;
}

// The checks of a motif request that need no nail, in the order of FR-020: the picture is not a photograph, the
// parameter checks of parse_motif, then V1 when the spool string diameter is given, then V2. Returns false with the
// refusal set at the first one that fails. Shared by loomora_placement_run and loomora_placement_validate, so both
// give the same reason.
bool check_motif_request(const MotifRequest &request, lp::Motif &motif, lp::Refusal &refusal) {
    if (request.photograph) {
        refusal.code = lp::RefusalCode::kNotSolidShapes;
        refusal.reason = "the picture is not solid shapes";
        return false;
    }
    if (!lp::parse_motif(request.motif_json, motif, refusal))
        return false;
    if (request.has_string_diameter &&
        !lp::check_string_diameter(motif, lp::round_to_um(request.string_diameter_mm), refusal))
        return false;
    return lp::check_min_distance(motif, lp::round_to_um(request.min_distance_mm), refusal);
}

// The member that a refusal of check_motif_request is about, for the `field` of validate and check: picture_type for a
// photograph, the member that the reason starts with ("hatching.step_mm (0.5 mm) is outside ..."), and motif when the
// reason starts with the word "the" (the motif is not a JSON object).
std::string motif_refusal_field(const lp::Refusal &refusal) {
    if (refusal.code == lp::RefusalCode::kNotSolidShapes)
        return "picture_type";
    const std::string word = refusal.reason.substr(0, refusal.reason.find(' '));
    return word == "the" ? std::string("motif") : word;
}

// Answers a motif request (the method `motif` of loomora_placement_run), after the checks of FR-020 in this
// order: the picture is not a photograph, the parameter checks of parse_motif, V1 when the spool string diameter
// is given, V2, V4 with its detail (both inside place_motif, which places the nails), then V3 with the cap of the
// layout's max_nails. The first refusal is the answer. Returns 0 with a handle in *out, or LOOMORA_ERR_CANCELLED.
// The placement is made on the picture as a whole: the solid shapes of the gray raster, traced as the vector run does,
// when the input has one, and the one outline of the input (the holes as exclusions) otherwise. One bounding box, one
// hatching family or lattice and one triangulation cover all the shapes, and the nails are one list. A picture that holds
// no solid shape is refused with no_solid_shape. The sharp corners of the outlines of the traced picture get one corner
// nail each (boundary on an outer ring, exclusion_boundary on a hole), kept by keep_corners. The corner nails count in
// nail_count and in the cap of V3. Without a gray raster the outline has no traced corner, so there is none.
// Throws the refusal of a member of the geometry (the rules of loomora_placement_run).
int32_t run_motif(const MotifRequest &request, const loomora_placement_input &in, loomora_progress_fn progress,
                  void *user, loomora_placement **out) {
    const lp::Geometry geometry = geometry_of(in);
    lp::Refusal refusal;
    lp::Motif motif;
    lpath::TracedPicture picture;
    lp::MotifPlacement placement;
    const std::int64_t min_distance_um = lp::round_to_um(request.min_distance_mm);

    bool accepted = check_motif_request(request, motif, refusal);
    if (accepted) {
        if (in.gray != NULL)
            picture = traced_picture_of(in, request.fit);
        else
            picture.shapes.push_back(outline_shape_of(geometry));
        if (picture.shapes.empty()) {
            refusal.code = lp::RefusalCode::kNoSolidShape;
            refusal.reason = "no solid shape lies in the picture";
            accepted = false;
        } else {
            accepted = lp::place_motif(lpath::solid_picture_of(picture.shapes), motif, min_distance_um, placement,
                                       refusal);
        }
    }

    std::vector<lp::CornerPoint> corners;
    if (accepted)
        corners = lp::keep_corners(corner_points_of(picture), placement.nails, min_distance_um);
    const size_t nail_count = placement.nails.size() + corners.size();
    const size_t dropped_lines = placement.dropped_lines;
    if (accepted) {
        if (request.max_nails != 0 && !lp::check_nail_cap(nail_count, request.max_nails, refusal))
            accepted = false;
    }
    if (!accepted) {
        *out = motif_handle(std::vector<lp::Nail>(), std::vector<lp::CornerPoint>(), request.nail_diameter_mm,
                            refused_answer(refusal));
        return 0;
    }

    bool cancelled = false;
    const size_t refused =
        count_refused_strings(picture.shapes, motif, placement, request, min_distance_um, progress, user, cancelled);
    if (cancelled)
        return LOOMORA_ERR_CANCELLED;
    *out = motif_handle(placement.nails, corners, request.nail_diameter_mm,
                        ok_answer(nail_count, dropped_lines, refused, motif));
    return 0;
}

// The answer of loomora_placement_check and loomora_placement_validate for a motif request, without placing any nail:
// 0 when the checks of check_motif_request pass, else LOOMORA_ERR_INVALID_ITEM with the member in `field` and the
// reason that loomora_placement_run gives in its answer in `message`. V4 and V3 need the nails and stay in the run.
int32_t motif_verdict(const MotifRequest &request, char *field, size_t field_cap, char *message, size_t message_cap) {
    lp::Motif motif;
    lp::Refusal refusal;
    if (check_motif_request(request, motif, refusal))
        return 0;
    copy_text(field, field_cap, motif_refusal_field(refusal));
    copy_text(message, message_cap, refusal.reason);
    return LOOMORA_ERR_INVALID_ITEM;
}

// The picture type name of loomora_fill_check. Returns false for an unknown name.
bool picture_kind_of(const char *name, lp::PictureKind &kind) {
    if (std::strcmp(name, "photograph") == 0)
        kind = lp::PictureKind::kPhotograph;
    else if (std::strcmp(name, "solid_shapes") == 0)
        kind = lp::PictureKind::kSolidShapes;
    else if (std::strcmp(name, "none") == 0)
        kind = lp::PictureKind::kNone;
    else
        return false;
    return true;
}

// The fill name of loomora_fill_check (the fixed names of spec 011). "mesh" is the mesh with contours, the grid
// following the contours. Returns false for an unknown name.
bool fill_kind_of(const char *name, lp::FillKind &kind) {
    if (std::strcmp(name, "outline") == 0)
        kind = lp::FillKind::kOutline;
    else if (std::strcmp(name, "grid") == 0)
        kind = lp::FillKind::kGrid;
    else if (std::strcmp(name, "edge") == 0)
        kind = lp::FillKind::kEdge;
    else if (std::strcmp(name, "density") == 0)
        kind = lp::FillKind::kDensity;
    else if (std::strcmp(name, "motif") == 0)
        kind = lp::FillKind::kMotif;
    else if (std::strcmp(name, "mesh") == 0)
        kind = lp::FillKind::kMeshContours;
    else
        return false;
    return true;
}

} // namespace

loomora_placement *new_placement_handle(const lp::Result &result, double diameter_mm) {
    std::unique_ptr<loomora_placement> handle(new loomora_placement);
    handle->records = lp::to_records(result, diameter_mm);
    handle->report = lp::report_json(result.report);
    return handle.release();
}

extern "C" {

int32_t loomora_placement_check(const loomora_editor *e, const char *params_json, int32_t has_picture, char *field,
                                size_t field_cap, char *message, size_t message_cap) {
    if (LOOMORA_UNLIKELY(e == NULL || params_json == NULL))
        return LOOMORA_ERR_INVALID;
    try {
        // A motif request has no "frame" and no picture rule: it is checked as the run reads it.
        MotifRequest motif_request;
        if (read_motif_request(params_json, motif_request))
            return motif_verdict(motif_request, field, field_cap, message, message_cap);
        lp::Params params = lp::Params();
        if (!params_of(params_json, params))
            return LOOMORA_ERR_INVALID;
        picture_rule(params, has_picture != 0);
        name_rule(e, params);
        return 0;
    } catch (const FormatError &err) {
        const std::string text = refusal_text(err);
        copy_text(field, field_cap, field_of(text));
        copy_text(message, message_cap, text);
        return err.code();
    } catch (const std::bad_alloc &) {
        return LOOMORA_ERR_INTERNAL;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_placement_validate(const loomora_editor *e, const loomora_placement_input *in,
                                   char *field, size_t field_cap, char *message, size_t message_cap) {
    lp::FpPrecisionGuard guard; // the checks of the geometry run in the precision of the run
    if (LOOMORA_UNLIKELY(e == NULL || in == NULL || in->params_json == NULL || in->outline == NULL ||
                         (in->exclusion_total != 0 &&
                          (in->exclusions == NULL || in->exclusion_counts == NULL))))
        return LOOMORA_ERR_INVALID;
    try {
        // The steps of loomora_placement_run before lp::place, in the same order: the same refusals.
        MotifRequest motif_request;
        if (read_motif_request(in->params_json, motif_request))
            return motif_verdict(motif_request, field, field_cap, message, message_cap);
        lp::Params params = lp::Params();
        if (!params_of(in->params_json, params))
            return LOOMORA_ERR_INVALID;
        picture_rule(params, in->gray != NULL);
        name_rule(e, params);
        const lp::Geometry geometry = geometry_of(*in);
        if (params.placement == lp::kMesh)
            lp::check_mesh_input(params, geometry, lp::round_to_um(params.grid_spacing_mm));
        return 0;
    } catch (const FormatError &err) {
        const std::string text = refusal_text(err);
        copy_text(field, field_cap, field_of(text));
        copy_text(message, message_cap, text);
        return err.code();
    } catch (const std::invalid_argument &err) {
        // The mesh refusals, as loomora_placement_run maps them: "<field>: <reason>".
        const std::string text = err.what();
        copy_text(field, field_cap, field_of(text));
        copy_text(message, message_cap, text);
        return LOOMORA_ERR_INVALID_ITEM;
    } catch (const std::bad_alloc &) {
        return LOOMORA_ERR_INTERNAL;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_placement_run(const loomora_editor *e, const loomora_placement_input *in,
                              loomora_progress_fn progress, void *user, loomora_placement **out, char *field,
                              size_t field_cap) {
    lp::FpPrecisionGuard guard; // 53-bit doubles for the whole run on 32-bit x86 without SSE2
    if (out != NULL)
        *out = NULL;
    if (LOOMORA_UNLIKELY(e == NULL || in == NULL || out == NULL || in->params_json == NULL || in->outline == NULL ||
                         (in->exclusion_total != 0 && (in->exclusions == NULL || in->exclusion_counts == NULL))))
        return LOOMORA_ERR_INVALID;
    try {
        // The method `motif` has its own request and its own answer (spec 010, T051).
        MotifRequest motif_request;
        if (read_motif_request(in->params_json, motif_request))
            return run_motif(motif_request, *in, progress, user, out);
        lp::Params params = lp::Params();
        if (!params_of(in->params_json, params))
            return LOOMORA_ERR_INVALID;
        picture_rule(params, in->gray != NULL);
        name_rule(e, params);
        lp::Geometry geometry = geometry_of(*in);
        // The circular crop (spec 012, FR-013): the pixels outside the ellipse are no picture before the
        // placement reads them.
        if (params.fit == lp::kCircular)
            geometry.raster = lp::circular_crop(geometry.raster, geometry.width_mm, geometry.height_mm);
        const lp::Result result = lp::place(params, geometry, progress, user);
        if (result.cancelled)
            return LOOMORA_ERR_CANCELLED;
        *out = new_placement_handle(result, params.nail_diameter_mm);
        return 0;
    } catch (const FormatError &err) {
        copy_text(field, field_cap, field_of(refusal_text(err)));
        return err.code();
    } catch (const std::invalid_argument &err) {
        // The mesh refusals (the grid of more than 4096 cells, the Delaunay checks): "<field>: <reason>".
        const std::string text = err.what();
        copy_text(field, field_cap, field_of(text));
        return LOOMORA_ERR_INVALID_ITEM;
    } catch (const std::bad_alloc &) {
        return LOOMORA_ERR_INTERNAL;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_placement_count(const loomora_placement *p) {
    if (LOOMORA_UNLIKELY(p == NULL))
        return LOOMORA_ERR_INVALID;
    return static_cast<int64_t>(p->records.size());
}

int64_t loomora_placement_read(const loomora_placement *p, loomora_nail *buf, size_t cap) {
    if (LOOMORA_UNLIKELY(p == NULL))
        return LOOMORA_ERR_INVALID;
    const size_t count = p->records.size();
    if (count == 0)
        return 0;
    if (cap < count)
        return LOOMORA_ERR_CAPACITY;
    if (buf == NULL)
        return LOOMORA_ERR_INVALID;
    std::memcpy(buf, p->records.data(), count * sizeof(loomora_nail));
    return static_cast<int64_t>(count);
}

int64_t loomora_placement_report(const loomora_placement *p, char *buf, size_t cap) {
    if (LOOMORA_UNLIKELY(p == NULL))
        return LOOMORA_ERR_INVALID;
    const size_t length = p->report.size();
    if (buf == NULL)
        return static_cast<int64_t>(length);
    if (cap < length)
        return LOOMORA_ERR_CAPACITY;
    std::memcpy(buf, p->report.data(), length);
    return static_cast<int64_t>(length);
}

void loomora_placement_free(loomora_placement *p) { delete p; }

// The fill check of the nails wizard (spec 011, Q10, tasks.md section G): the rule of placement/fill_rules.hpp for the
// names of a picture type and a fill. The reason is written only on a refusal, truncated to reason_size and
// NUL-terminated. Allocates nothing, so no exception can leave it.
int loomora_fill_check(const char *picture_type, const char *fill, char *reason, size_t reason_size) {
    if (picture_type == NULL || fill == NULL || reason == NULL)
        return -1;
    lp::PictureKind picture = lp::PictureKind::kNone;
    lp::FillKind kind = lp::FillKind::kOutline;
    if (!picture_kind_of(picture_type, picture) || !fill_kind_of(fill, kind))
        return -1;
    const char *refusal = lp::fill_refusal_reason(picture, kind);
    if (refusal == NULL)
        return 1;
    if (reason_size > 0) {
        const size_t length = std::min(std::strlen(refusal), reason_size - 1);
        std::memcpy(reason, refusal, length);
        reason[length] = '\0';
    }
    return 0;
}

} // extern "C"
