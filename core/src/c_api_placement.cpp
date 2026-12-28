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
// loomora_placement_solid_shapes gives the solid shapes of a gray raster as rings, traced by
// path/image_shapes.hpp as the motif run traces them. It needs no editor.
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
#include <map>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "c_api_placement_handle.hpp"
#include "c_api_project_editor_handle.hpp"
#include "errors.hpp"
#include "format/json/json_in.hpp"
#include "format/json/json_out.hpp"
#include "format/report.hpp"
#include "internal/config.hpp"
#include "path/admissibility.hpp"
#include "path/geometry.hpp"
#include "path/image_shapes.hpp"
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

// The image rule (data-model.md section 1): edge, density and a mesh with contours need an image (lp::needs_image).
// Shared by run and check.
void image_rule(const lp::Params &params, bool has_image) {
    if (lp::needs_image(params) && !has_image)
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

// Moves the support into the frame of the nails of the layout: the nails are stored relative to the
// centre of the layout, so the outline, the exclusions and the centre of the support shift by minus
// the offset of the layout (spec 007, research D7). The offset is the one the run gives
// (layout_offset of params_json, for a set that is not stored yet or that changed); without it, the
// stored offset of the layout, and no shift when the editor does not hold the layout.
void shift_to_layout(const loomora_editor &e, const lp::Params &params, lp::Geometry &g) {
    double dx = params.layout_x_mm;
    double dy = params.layout_y_mm;
    if (!params.has_layout_offset) {
        const std::map<uint32_t, loomora::format::StagedLayout> &layouts = e.editor.layouts();
        const std::map<uint32_t, loomora::format::StagedLayout>::const_iterator found =
            layouts.find(params.layout);
        if (found == layouts.end())
            return;
        dx = found->second.layout.x_mm;
        dy = found->second.layout.y_mm;
    }
    for (size_t i = 0; i < g.outline.size(); ++i) {
        g.outline[i].x -= dx;
        g.outline[i].y -= dy;
    }
    for (size_t k = 0; k < g.exclusions.size(); ++k)
        for (size_t i = 0; i < g.exclusions[k].size(); ++i) {
            g.exclusions[k][i].x -= dx;
            g.exclusions[k][i].y -= dy;
        }
    g.centre_x_mm = -dx;
    g.centre_y_mm = -dy;
}

// ---- Compute nails, method motif (spec 010, T051, contracts/motif-layout.md sections 2 and 3) ----

// The number of nails above which refused_strings counts only the strings shorter than the minimum distance:
// the admissibility table holds 4 bits per ordered pair of nails, so it is not built for a larger layout.
const std::size_t kRefusedCountMaxNails = 5000;

// The unordered nail pairs of one build step of the admissibility table, between two calls of the progress callback.
const std::size_t kPairsPerStep = 200000;
// The nails loaded by one build step (build_step counts nails): the largest count whose unordered
// pairs fit in kPairsPerStep.
constexpr std::size_t nails_per_step(std::size_t pairs, std::size_t n = 1) {
    return (n + 1) * n / 2 <= pairs ? nails_per_step(pairs, n + 1) : n;
}
const std::size_t kNailsPerStep = nails_per_step(kPairsPerStep);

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
bool read_motif_request(const char *params_json, lp::MotifRequest &request) {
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

    // The layout maximum rule of jobs.cpp and params.cpp: an integer from 5 to 100000.
    const Value::ConstMemberIterator max_nails = doc.FindMember("max_nails");
    if (max_nails != doc.MemberEnd()) {
        if (!max_nails->value.IsInt64() || max_nails->value.GetInt64() < 5 ||
            max_nails->value.GetInt64() > 100000)
            refuse("max_nails", "must be an integer from 5 to 100000");
        request.max_nails = static_cast<std::uint32_t>(max_nails->value.GetInt64());
    }

    const Value::ConstMemberIterator image_type = doc.FindMember("image_type");
    if (image_type != doc.MemberEnd()) {
        const std::string token =
            image_type->value.IsString()
                ? std::string(image_type->value.GetString(), image_type->value.GetStringLength())
                : std::string();
        if (token != "solid_shapes" && token != "photograph")
            refuse("image_type", "must be one of solid_shapes, photograph");
        request.photograph = token == "photograph";
    }

    // The support edge rule: an optional boolean, true when absent
    // (MotifRequest::support_edge_rule).
    const Value::ConstMemberIterator support_edge = doc.FindMember("support_edge_rule");
    if (support_edge != doc.MemberEnd()) {
        if (!support_edge->value.IsBool())
            refuse("support_edge_rule", "must be true or false");
        request.support_edge_rule = support_edge->value.GetBool();
    }
    return true;
}

// The token of a pattern and of a cell shape, as the layout member `motif` writes them (section 1 of the contract).
const char *pattern_token(lp::MotifPattern pattern) {
    switch (pattern) {
    case lp::MotifPattern::kHatching:
        return "hatching";
    case lp::MotifPattern::kTriangulation:
        return "triangulation";
    case lp::MotifPattern::kEulerianPath:
        return "eulerian_path";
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
    case lp::MotifPattern::kEulerianPath:
        writer.field_number("spacing_mm", static_cast<double>(motif.eulerian.spacing_um) / 1000.0);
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

// The answer of an accepted motif: {"status":"ok","nail_count":...,"dropped_lines":...,
// "dropped_min_distance":...,"refused_strings":...,"motif":{...}} (section 3 of the contract).
std::string ok_answer(const lp::MotifRun &run, std::size_t refused) {
    std::string text;
    JsonWriter writer(text);
    writer.begin_object();
    writer.field_string("status", "ok");
    writer.field_uint("nail_count", run.placement.nails.size() + run.corners.size());
    writer.field_uint("dropped_lines", run.placement.dropped_lines);
    writer.field_uint("dropped_min_distance", run.dropped_min_distance);
    writer.field_uint("refused_strings", refused);
    write_motif(writer, run.motif);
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
// minimum distance. The placement is the one of the image as a whole. The region of a string rule is one outline
// with its holes, so the strings are counted on the placed nails and edges that each component of the image holds
// (the vector run reads the strings the same way), and the counts are added.
size_t count_refused_strings_in(const lpath::VectorShape &component, const lp::Motif &motif,
                                const lp::MotifPlacement &placed, const lp::MotifRequest &request,
                                std::int64_t min_distance_um, loomora_progress_fn progress,
                                void *user, bool &cancelled) {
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
    std::size_t loaded = 0;
    while (!table.build_step(kNailsPerStep)) {
        loaded = std::min(loaded + kNailsPerStep, count);
        // The callback counts unordered nail pairs: those of the nails loaded so far.
        const std::uint64_t done = static_cast<std::uint64_t>(loaded) * (loaded - 1) / 2;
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

// The count of strings that the engine would refuse on the placement of a whole image. The nails of the placement are
// shared among the components (solid shapes) of the image: a nail belongs to the first component that holds it (inside
// its outer ring or within 1 um of it, and outside its holes), and an edge belongs to the component of its first end.
// The count is the sum over the components of count_refused_strings_in. A candidate nail that no component holds is in
// none of them. Sets `cancelled` and returns 0 when the progress callback returns non-zero.
size_t count_refused_strings(const std::vector<lpath::VectorShape> &components,
                             const lp::Motif &motif, const lp::MotifPlacement &placed,
                             const lp::MotifRequest &request, std::int64_t min_distance_um,
                             loomora_progress_fn progress, void *user, bool &cancelled) {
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

// The member that a refusal of placement::check_motif_request is about, for the `field` of validate
// and check: image_type for a photograph, the member that the reason starts with ("hatching.step_mm
// (0.5 mm) is outside ..."), and motif when the reason starts with the word "the" (the motif is not
// a JSON object).
std::string motif_refusal_field(const lp::Refusal &refusal) {
    if (refusal.code == lp::RefusalCode::kNotSolidShapes)
        return "image_type";
    const std::string word = refusal.reason.substr(0, refusal.reason.find(' '));
    return word == "the" ? std::string("motif") : word;
}

// Answers a motif request (the method `motif` of loomora_placement_run). The run lp::run_motif
// gives the first refusal of FR-020 as the answer, with no nail. An accepted run counts the strings
// the engine would refuse, with the progress callback, and gives its nails and corners as the
// handle. Returns 0 with a handle in *out, or LOOMORA_ERR_CANCELLED. The placement is made on the
// image as a whole: the solid shapes of the gray raster, traced as the vector run does, when the
// input has one, and the one outline of the input (the holes as exclusions) otherwise. The corners
// of the traced outlines get one corner nail each (boundary on an outer ring, exclusion_boundary on
// a hole). The outline of the input is the support edge: a nail or a corner closer than
// min_distance_mm to it is dropped and counted in dropped_min_distance, unless support_edge_rule is
// false (then nothing is dropped for the outline). Throws the refusal of a member of the geometry
// (the rules of loomora_placement_run).
int32_t answer_motif(lp::MotifRequest request, const loomora_placement_input &in,
                     loomora_progress_fn progress, void *user, loomora_placement **out) {
    const lp::Geometry geometry = geometry_of(in);
    request.outline = geometry.outline;
    const lpath::TracedImage image = lpath::trace_geometry(geometry);
    lp::MotifRun run;
    lp::Refusal refusal;
    if (!lp::run_motif(request, lpath::solid_image_of(image.shapes), lpath::corner_points_of(image),
                       run, refusal)) {
        *out = motif_handle(std::vector<lp::Nail>(), std::vector<lp::CornerPoint>(), request.nail_diameter_mm,
                            refused_answer(refusal));
        return 0;
    }
    bool cancelled = false;
    const std::int64_t min_distance_um = lp::round_to_um(request.min_distance_mm);
    const size_t refused = count_refused_strings(image.shapes, run.motif, run.placement, request,
                                                 min_distance_um, progress, user, cancelled);
    if (cancelled)
        return LOOMORA_ERR_CANCELLED;
    *out = motif_handle(run.placement.nails, run.corners, request.nail_diameter_mm,
                        ok_answer(run, refused));
    return 0;
}

// The answer of loomora_placement_check and loomora_placement_validate for a motif request, without placing any nail:
// 0 when the checks of check_motif_request pass, else LOOMORA_ERR_INVALID_ITEM with the member in `field` and the
// reason that loomora_placement_run gives in its answer in `message`. V4 and V3 need the nails and stay in the run.
int32_t motif_verdict(const lp::MotifRequest &request, char *field, size_t field_cap, char *message,
                      size_t message_cap) {
    lp::Motif motif;
    lp::Refusal refusal;
    if (lp::check_motif_request(request, motif, refusal))
        return 0;
    copy_text(field, field_cap, motif_refusal_field(refusal));
    copy_text(message, message_cap, refusal.reason);
    return LOOMORA_ERR_INVALID_ITEM;
}

// The image type name of loomora_fill_check. Returns false for an unknown name.
bool image_kind_of(const char *name, lp::ImageKind &kind) {
    if (std::strcmp(name, "photograph") == 0)
        kind = lp::ImageKind::kPhotograph;
    else if (std::strcmp(name, "solid_shapes") == 0)
        kind = lp::ImageKind::kSolidShapes;
    else if (std::strcmp(name, "none") == 0)
        kind = lp::ImageKind::kNone;
    else
        return false;
    return true;
}

// The fill name of loomora_fill_check (the fixed names of spec 011). "interior" is the mesh without
// contours, "mesh" the mesh with contours, the grid following the contours. Returns false for an
// unknown name.
bool fill_kind_of(const char *name, lp::FillKind &kind) {
    if (std::strcmp(name, "outline") == 0)
        kind = lp::FillKind::kOutline;
    else if (std::strcmp(name, "interior") == 0)
        kind = lp::FillKind::kInterior;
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

namespace {

// A frame size of loomora_placement_solid_shapes: finite, above 0 and at most
// lp::kMaxFrameCoordinateMm.
bool frame_size_ok(double mm) {
    return std::isfinite(mm) && mm > 0.0 && mm <= lp::kMaxFrameCoordinateMm;
}

// The raster and the frame of loomora_placement_solid_shapes as a placement geometry. The sides of
// the raster, the byte count of gray and the frame sizes are checked here. Throws the refusal
// (LOOMORA_ERR_INVALID) of an argument.
lp::Geometry solid_geometry_of(const uint8_t *gray, uint32_t gray_width, uint32_t gray_height,
                               size_t gray_len, double width_mm, double height_mm) {
    if (gray_width < 1 || gray_width > lp::kMaxRasterSide || gray_height < 1 ||
        gray_height > lp::kMaxRasterSide)
        throw FormatError(LOOMORA_ERR_INVALID, "the raster must be from 1 to 4096 pixels a side");
    const size_t bytes = static_cast<size_t>(gray_width) * gray_height;
    if (gray_len != bytes)
        throw FormatError(LOOMORA_ERR_INVALID, "gray_len must be gray_width * gray_height");
    if (!frame_size_ok(width_mm) || !frame_size_ok(height_mm))
        throw FormatError(LOOMORA_ERR_INVALID,
                          "the frame sizes must be above 0 and at most 1000000 mm");
    lp::Geometry geometry;
    geometry.width_mm = width_mm;
    geometry.height_mm = height_mm;
    geometry.raster.width = gray_width;
    geometry.raster.height = gray_height;
    geometry.raster.luma.assign(gray, gray + bytes);
    return geometry;
}

// The points and rings of loomora_placement_solid_shapes, in millimetres.
struct SolidRings {
    std::vector<loomora_point> points;
    std::vector<loomora_solid_ring> rings;
};

// Appends a ring of the trace with its kind and its points in millimetres (micrometres divided by
// 1000). Throws the refusal (LOOMORA_ERR_INVALID) when the rings would hold more than
// lp::kMaxSolidVertices points in all.
void append_ring(const lpath::Polygon &ring, int32_t kind, SolidRings &solids) {
    if (ring.size() > lp::kMaxSolidVertices - solids.points.size())
        throw FormatError(LOOMORA_ERR_INVALID,
                          "the solid shapes of the raster have more than 1000000 vertices");
    loomora_solid_ring out;
    out.first = solids.points.size();
    out.count = ring.size();
    out.kind = kind;
    solids.rings.push_back(out);
    for (size_t k = 0; k < ring.size(); ++k) {
        loomora_point p;
        p.x = static_cast<double>(ring[k].x) / 1000.0;
        p.y = static_cast<double>(ring[k].y) / 1000.0;
        solids.points.push_back(p);
    }
}

// The rings of the solid shapes of a geometry: each outer ring, then its holes, shape by shape.
// They come from the tracer of the motif run (path::trace_geometry), so they are the shapes the run
// places nails on.
SolidRings solid_rings_of(const lp::Geometry &geometry) {
    const lpath::TracedImage image = lpath::trace_geometry(geometry);
    SolidRings solids;
    for (size_t s = 0; s < image.shapes.size(); ++s) {
        append_ring(image.shapes[s].outer, LOOMORA_RING_OUTER, solids);
        for (size_t h = 0; h < image.shapes[s].holes.size(); ++h)
            append_ring(image.shapes[s].holes[h], LOOMORA_RING_HOLE, solids);
    }
    return solids;
}

} // namespace

extern "C" {

int32_t loomora_placement_check(const loomora_editor *e, const char *params_json, int32_t has_image, char *field,
                                size_t field_cap, char *message, size_t message_cap) {
    if (LOOMORA_UNLIKELY(e == NULL || params_json == NULL))
        return LOOMORA_ERR_INVALID;
    try {
        // A motif request has no "frame" and no image rule: it is checked as the run reads it.
        lp::MotifRequest motif_request;
        if (read_motif_request(params_json, motif_request))
            return motif_verdict(motif_request, field, field_cap, message, message_cap);
        lp::Params params = lp::Params();
        if (!params_of(params_json, params))
            return LOOMORA_ERR_INVALID;
        image_rule(params, has_image != 0);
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
        lp::MotifRequest motif_request;
        if (read_motif_request(in->params_json, motif_request))
            return motif_verdict(motif_request, field, field_cap, message, message_cap);
        lp::Params params = lp::Params();
        if (!params_of(in->params_json, params))
            return LOOMORA_ERR_INVALID;
        image_rule(params, in->gray != NULL);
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
        lp::MotifRequest motif_request;
        if (read_motif_request(in->params_json, motif_request))
            return answer_motif(std::move(motif_request), *in, progress, user, out);
        lp::Params params = lp::Params();
        if (!params_of(in->params_json, params))
            return LOOMORA_ERR_INVALID;
        image_rule(params, in->gray != NULL);
        name_rule(e, params);
        lp::Geometry geometry = geometry_of(*in);
        shift_to_layout(*e, params, geometry);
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
// names of an image type and a fill. The reason is written only on a refusal, truncated to reason_size and
// NUL-terminated. Allocates nothing, so no exception can leave it.
int loomora_fill_check(const char *image_type, const char *fill, char *reason, size_t reason_size) {
    if (image_type == NULL || fill == NULL || reason == NULL)
        return -1;
    lp::ImageKind image = lp::ImageKind::kNone;
    lp::FillKind kind = lp::FillKind::kOutline;
    if (!image_kind_of(image_type, image) || !fill_kind_of(fill, kind))
        return -1;
    const char *refusal = lp::fill_refusal_reason(image, kind);
    if (refusal == NULL)
        return 1;
    if (reason_size > 0) {
        const size_t length = std::min(std::strlen(refusal), reason_size - 1);
        std::memcpy(reason, refusal, length);
        reason[length] = '\0';
    }
    return 0;
}

// The solid shapes of a gray raster (loomora_placement.h): the rings of the motif run's tracer, in
// millimetres. A try / catch wraps the call, so no exception crosses it.
int32_t loomora_placement_solid_shapes(const uint8_t *gray, uint32_t gray_width,
                                       uint32_t gray_height, size_t gray_len, double width_mm,
                                       double height_mm, loomora_point *points, size_t cap_points,
                                       loomora_solid_ring *rings, size_t cap_rings,
                                       size_t *point_count, size_t *ring_count) {
    if (LOOMORA_UNLIKELY(gray == NULL || (points == NULL && cap_points != 0) ||
                         (rings == NULL && cap_rings != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        const SolidRings solids = solid_rings_of(
            solid_geometry_of(gray, gray_width, gray_height, gray_len, width_mm, height_mm));
        if (point_count != NULL)
            *point_count = solids.points.size();
        if (ring_count != NULL)
            *ring_count = solids.rings.size();
        if (solids.points.size() > cap_points || solids.rings.size() > cap_rings)
            return LOOMORA_ERR_CAPACITY;
        std::copy(solids.points.begin(), solids.points.end(), points);
        std::copy(solids.rings.begin(), solids.rings.end(), rings);
        return 0;
    } catch (const FormatError &err) {
        return err.code();
    } catch (const std::bad_alloc &) {
        return LOOMORA_ERR_INTERNAL;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
