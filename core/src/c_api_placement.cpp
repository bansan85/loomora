// C binding of the nail placement (spec 005, T025-T026; contracts/c-api-placement.md):
// loomora_placement_check, loomora_placement_validate, loomora_placement_run and the read functions of its
// result. A thin layer over placement/: the parameters are checked by placement/params.cpp, the geometry and
// the mesh refusals by placement/mesh.cpp and delaunay_refine.cpp, the computation is placement::place, and
// the name rule reads the layouts of the editor here. A try / catch wraps every call, so no exception
// crosses a function declared here; no C++ type appears in a signature.
#include "../include/loomora.h"
#include "../include/loomora_placement.h"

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
#include "format/report.hpp"
#include "internal/config.hpp"
#include "placement/fp_mode.hpp"
#include "placement/limits.hpp"
#include "placement/mesh.hpp"
#include "placement/params.hpp"
#include "placement/placement.hpp"
#include "placement/raster.hpp"
#include "utf8.hpp"

namespace lp = loomora::placement;

namespace {

using loomora::format::FormatError;
using loomora::format::Issue;
using loomora::format::json::Document;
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

// The picture rule (data-model.md section 1): edge, density and mesh need a picture. Shared by run and check.
void picture_rule(const lp::Params &params, bool has_picture) {
    if (params.placement != lp::kOutline && !has_picture)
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

// The name rule of run and check (FR-002; contracts/c-api-placement.md, Check): computed_name is not empty, and no
// layout of the frame named by params, other than the chosen layout (params.layout, whose nails the run replaces), has
// that name. The layouts are read through the editor, whose JSON has the
// "name" and "frame" members of layout.schema.json (spec 002). Nothing is changed. Throws the refusal.
void name_rule(const loomora_editor *e, const lp::Params &params) {
    if (params.computed_name.empty())
        refuse("computed_name", "must be from 1 to 256 bytes of UTF-8");
    const std::vector<char> text = layouts_text(e);
    Document doc;
    loomora::format::json::parse_document(text.data(), text.size(), doc, std::string());
    for (const Value *layout = doc.Begin(); layout != doc.End(); ++layout) {
        if (!layout->IsObject())
            continue;
        const Value::ConstMemberIterator frame = layout->FindMember("frame");
        const Value::ConstMemberIterator name = layout->FindMember("name");
        if (frame == layout->MemberEnd() || name == layout->MemberEnd())
            continue;
        if (!frame->value.IsUint() || !name->value.IsString())
            continue;
        const Value::ConstMemberIterator id = layout->FindMember("id");
        if (id != layout->MemberEnd() && id->value.IsUint() && id->value.GetUint() == params.layout)
            continue;
        const std::string layout_name(name->value.GetString(), name->value.GetStringLength());
        if (frame->value.GetUint() == params.frame && layout_name == params.computed_name)
            refuse("computed_name", "a layout of the frame already has this name");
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
        lp::Params params = lp::Params();
        if (!params_of(in->params_json, params))
            return LOOMORA_ERR_INVALID;
        picture_rule(params, in->gray != NULL);
        name_rule(e, params);
        const lp::Geometry geometry = geometry_of(*in);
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

} // extern "C"
