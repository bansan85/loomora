// Path computation, project checks (spec 006): see check.hpp.
//
// The rules are checked in the order of the request table of data-model.md. The compute.json entry is read here
// (jobs::validate, ADR 0029) and its normalized document is kept for the job.
#include "path/check.hpp"

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "format/json/json_in.hpp"
#include "format/limits.hpp"
#include "format/model/frame.hpp"
#include "format/model/layout.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"
#include "format/validate/geometry.hpp"
#include "jobs/jobs.hpp"
#include "loomora.h"
#include "path/geometry.hpp"
#include "path/request.hpp"
#include "placement/fill_rules.hpp"

namespace loomora {
namespace path {

namespace {

namespace json = format::json;

// Copies text into msg (cap bytes, NUL-terminated); a longer text is cut.
void copy_message(char *msg, std::size_t cap, const std::string &text) {
    if (msg == nullptr || cap == 0)
        return;
    const std::size_t n = text.size() < cap - 1 ? text.size() : cap - 1;
    std::memcpy(msg, text.data(), n);
    msg[n] = '\0';
}

// A refusal: "<field>: <reason>" in msg, and LOOMORA_ERR_INVALID_ITEM.
std::int32_t refuse(char *msg, std::size_t cap, const char *field, const char *reason) {
    copy_message(msg, cap, std::string(field) + ": " + reason);
    return LOOMORA_ERR_INVALID_ITEM;
}

// The compute.json entry of the project, checked and normalized by the jobs module (ADR 0029),
// parsed into doc. Returns the normalized text. The reader does not validate this entry. A
// FormatError is thrown when the entry is wrong.
std::string read_compute(const format::ProjectReader &project, json::Document &doc) {
    auto entry = project.find_entry(jobs::kEntryName);
    if (entry == nullptr)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "layouts: the project has no compute.json");
    std::string raw(static_cast<std::size_t>(entry->size), '\0');
    if (!raw.empty())
        project.read_entry(jobs::kEntryName, 0, &raw[0], raw.size());
    jobs::ItemIds ids;
    const std::vector<std::uint32_t> &frames = project.ids(LOOMORA_KIND_FRAME);
    const std::vector<std::uint32_t> &layouts = project.ids(LOOMORA_KIND_LAYOUT);
    const std::vector<std::uint32_t> &images = project.ids(LOOMORA_KIND_IMAGE);
    const std::vector<std::uint32_t> &spools = project.ids(LOOMORA_KIND_SPOOL);
    ids.frames.insert(frames.begin(), frames.end());
    ids.layouts.insert(layouts.begin(), layouts.end());
    ids.images.insert(images.begin(), images.end());
    ids.spools.insert(spools.begin(), spools.end());
    // What the Strings are checked against (spec 014): the 3D frames, the frame of each layout, the
    // size of each image. Without them the checks of jobs::validate would be incomplete.
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const format::FrameRecord *f = project.frame(frames[i]);
        if (f != nullptr && f->frame.kind == format::model::kFrame3D)
            ids.frames_3d.insert(frames[i]);
    }
    for (std::size_t i = 0; i < layouts.size(); ++i) {
        const format::LayoutRecord *l = project.layout(layouts[i]);
        if (l != nullptr)
            ids.layout_frame[layouts[i]] = l->layout.frame;
    }
    for (std::size_t i = 0; i < images.size(); ++i) {
        const format::ImageRecord *im = project.image(images[i]);
        if (im != nullptr) {
            jobs::ImageSize size;
            size.width = im->image.width_px;
            size.height = im->image.height_px;
            ids.image_size[images[i]] = size;
        }
    }
    // The image of each anchored set, as editor_item_ids does for the editor (ADR 0048).
    for (std::map<std::uint32_t, format::AnchoredRecord>::const_iterator a =
             project.anchored().begin();
         a != project.anchored().end(); ++a)
        ids.anchored_image[a->first] = a->second.set.image;
    format::Report warnings;
    const std::string text = jobs::validate(raw.data(), raw.size(), ids, warnings);
    json::parse_document(text.data(), text.size(), doc, jobs::kEntryName);
    return text;
}

const json::Value *member(const json::Value &object, const char *name) {
    if (!object.IsObject())
        return nullptr;
    json::Value::ConstMemberIterator it = object.FindMember(name);
    return it == object.MemberEnd() ? nullptr : &it->value;
}

// layouts.<lid>.min_distance_mm of the normalized compute.json (the single home of the minimum step, ADR 0029).
double min_distance_of(const json::Document &doc, std::uint32_t layout) {
    const json::Value *layouts = member(doc, "layouts");
    const json::Value *entry = layouts != nullptr ? member(*layouts, json::dec(layout).c_str()) : nullptr;
    const json::Value *value = entry != nullptr ? member(*entry, "min_distance_mm") : nullptr;
    if (value == nullptr || !value->IsNumber())
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "layouts: no min_distance_mm for the layout");
    return value->GetDouble();
}

// The anchored set of a String (strings.<id>.anchored of the normalized compute.json): its id, or
// null when the String names none.
const json::Value *anchored_set_of(const json::Document &doc, std::uint32_t string_id) {
    const json::Value *strings = member(doc, "strings");
    const json::Value *entry =
        strings != nullptr ? member(*strings, json::dec(string_id).c_str()) : nullptr;
    return entry != nullptr ? member(*entry, "anchored") : nullptr;
}

// True when the image is solid shapes (images.<id>.adjustments.type of the normalized
// compute.json).
bool is_solid_image(const json::Document &doc, std::uint32_t image) {
    const json::Value *images = member(doc, "images");
    const json::Value *entry =
        images != nullptr ? member(*images, json::dec(image).c_str()) : nullptr;
    const json::Value *adjustments = entry != nullptr ? member(*entry, "adjustments") : nullptr;
    const json::Value *type = adjustments != nullptr ? member(*adjustments, "type") : nullptr;
    return type != nullptr && type->IsString() &&
           std::strcmp(type->GetString(), "solid_shapes") == 0;
}

// The number of the member `name` of `object`. jobs::validate has checked the normalized
// compute.json, so a missing member is a FormatError.
double number_member(const json::Value &object, const char *name) {
    const json::Value *value = member(object, name);
    if (value == nullptr || !value->IsNumber())
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                  std::string(name) + ": the member is missing");
    return value->GetDouble();
}

// True when two JSON values are equal: numbers compare as doubles, arrays and objects member by
// member.
bool same_value(const json::Value &a, const json::Value &b) {
    if (a.IsNumber() && b.IsNumber())
        return a.GetDouble() == b.GetDouble();
    if (a.GetType() != b.GetType())
        return false;
    if (a.IsString())
        return a.GetStringLength() == b.GetStringLength() &&
               std::memcmp(a.GetString(), b.GetString(), a.GetStringLength()) == 0;
    if (a.IsArray()) {
        if (a.Size() != b.Size())
            return false;
        for (rapidjson::SizeType i = 0; i < a.Size(); ++i)
            if (!same_value(a[i], b[i]))
                return false;
        return true;
    }
    if (a.IsObject()) {
        if (a.MemberCount() != b.MemberCount())
            return false;
        for (json::Value::ConstMemberIterator it = a.MemberBegin(); it != a.MemberEnd(); ++it) {
            json::Value::ConstMemberIterator other = b.FindMember(it->name);
            if (other == b.MemberEnd() || !same_value(it->value, other->value))
                return false;
        }
        return true;
    }
    return true; // null, true or false: the type is the value
}

// Adds a copy of `value` to the object `object` under `name`.
void add_copy(json::Document &object, const char *name, const json::Value &value) {
    json::Value key(name, object.GetAllocator());
    json::Value copy;
    copy.CopyFrom(value, object.GetAllocator());
    object.AddMember(key, copy, object.GetAllocator());
}

// True when the center (x, y) of a nail lies inside the support, or at most `tolerance` beyond its
// edge: the center test of the nails-within-frame rule of the format (composition/fit.hpp). The disc
// of the nail may cross the edge.
bool inside_support(const format::Polygon &outline, double x, double y, double tolerance) {
    return outline.contains(x, y) || outline.near_boundary(x, y, tolerance);
}

// The nails of the request as the nail table of the job.
void set_nails(const std::vector<format::model::Nail> &from, format::model::NailTable &to) {
    to = format::model::NailTable(false);
    for (std::size_t i = 0; i < from.size(); ++i)
        to.add(from[i]);
}

// True for an object of compute that belongs to one pattern (jobs.cpp keeps each one, whichever
// pattern is chosen).
bool is_pattern_object(const std::string &name) {
    return name == "hatching" || name == "triangulation" || name == "polygonal_patterns";
}

} // namespace

bool is_motif_placement(const json::Value &rules) {
    const json::Value *fill = member(rules, "placement");
    return fill != nullptr && fill->IsString() && std::strcmp(fill->GetString(), "motif") == 0;
}

std::int32_t resolve_string(const format::ProjectReader &project, const char *json_text,
                            std::size_t len, std::string *out, char *msg, std::size_t cap) {
    out->assign(json_text, len);
    try {
        json::Document request;
        request.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseIterativeFlag>(
            out->c_str());
        if (request.HasParseError() || !request.IsObject())
            return 0;
        const json::Value *name = member(request, "string");
        if (name == nullptr || name->IsNull() || !name->IsUint())
            return 0;

        json::Document compute;
        read_compute(project, compute);
        const json::Value *strings = member(compute, "strings");
        const json::Value *string_object =
            strings != nullptr ? member(*strings, json::dec(name->GetUint()).c_str()) : nullptr;
        if (string_object == nullptr)
            return refuse(msg, cap, "string", "no such String in the project");

        // The ids: a given one must equal the String's, a missing one takes it.
        static const char *const kIds[] = {"frame", "layout", "image", "spools"};
        for (std::size_t i = 0; i < sizeof kIds / sizeof kIds[0]; ++i) {
            const char *field = kIds[i];
            const json::Value *from = member(*string_object, field);
            const json::Value *given = member(request, field);
            if (given == nullptr) {
                if (from != nullptr)
                    add_copy(request, field, *from);
            } else if (from == nullptr || !same_value(*given, *from)) {
                const std::string reason =
                    std::string(field) + " of the request differs from the String";
                return refuse(msg, cap, std::strcmp(field, "spools") == 0 ? "spools" : "string",
                              reason.c_str());
            }
        }

        // The compute parameters: a given member must equal the String's, a missing one takes it.
        // The objects of the patterns that the String does not use are left out: they are neither
        // copied nor compared.
        const json::Value *parameters = member(*string_object, "compute");
        if (parameters == nullptr || !parameters->IsObject())
            return refuse(msg, cap, "string", "the String has no compute parameters");
        const json::Value *fill = member(*parameters, "fill_pattern");
        const std::string chosen = fill != nullptr && fill->IsString()
                                       ? std::string(fill->GetString(), fill->GetStringLength())
                                       : std::string();
        for (json::Value::ConstMemberIterator it = parameters->MemberBegin();
             it != parameters->MemberEnd(); ++it) {
            const std::string key(it->name.GetString(), it->name.GetStringLength());
            if (key != chosen && is_pattern_object(key))
                continue;
            const json::Value *given = member(request, key.c_str());
            if (given == nullptr)
                add_copy(request, key.c_str(), it->value);
            else if (!same_value(*given, it->value))
                return refuse(msg, cap, key.c_str(), "differs from the String");
        }

        // The nails of a String come from its layout or its anchored rules, never from the request.
        if (member(request, "nails") != nullptr)
            return refuse(msg, cap, "nails",
                          "a request that names a String takes its nails from the String");

        rapidjson::StringBuffer text;
        rapidjson::Writer<rapidjson::StringBuffer> writer(text);
        request.Accept(writer);
        out->assign(text.GetString(), text.GetSize());
        return 0;
    } catch (const format::FormatError &e) {
        copy_message(msg, cap, e.what());
        return e.code();
    }
}

std::int32_t check_project(const format::ProjectReader &project, const Request &rq, Checked *out, char *msg,
                           std::size_t cap) {
    try {
        const std::string compute_text = read_compute(project, out->compute);
        out->has_string = rq.has_string;
        out->string_id = rq.string_id;

        // The frame: 2D only (a 3D frame is planned, not supported yet).
        if (!rq.has_frame)
            return refuse(msg, cap, "frame", "a required member is missing");
        out->frame = rq.frame;
        const format::FrameRecord *frame = project.frame(out->frame);
        if (frame == nullptr)
            return refuse(msg, cap, "frame", "no such frame in the project");
        if (frame->frame.kind != format::model::kFrame2D)
            return refuse(msg, cap, "frame", "3D, planned: only a 2D frame is supported");

        // The image: it has a target. Its proportions are not checked: the job takes the part that fits the frame box
        // (frame_window), so an image of any shape is accepted, and what lies outside the box is ignored.
        if (!rq.has_image)
            return refuse(msg, cap, "image", "a required member is missing");
        out->image = rq.image;
        const format::ImageRecord *image = project.image(out->image);
        if (image == nullptr)
            return refuse(msg, cap, "image", "no such image in the project");
        if (!image->image.has_target)
            return refuse(msg, cap, "image", "the image has no target");

        // A String that names an anchored set gets its nails from the job, and has no layout (spec
        // 014, research R1). Its rules are those of the set (ADR 0048, points 6 and 8).
        const json::Value *set =
            out->has_string ? anchored_set_of(out->compute, out->string_id) : nullptr;
        out->anchored = set != nullptr;
        if (out->anchored) {
            const std::string text = jobs::anchored_rules_of_string(
                compute_text.data(), compute_text.size(), out->string_id);
            if (text.empty()) {
                const std::string reason =
                    "no anchored set " + json::dec(set->GetUint()) + " in the project";
                return refuse(msg, cap, "anchored", reason.c_str());
            }
            json::parse_document(text.data(), text.size(), out->anchored_rules, jobs::kEntryName);
        }
        const json::Value *rules = out->anchored ? &out->anchored_rules : nullptr;
        // The motif fill needs solid shapes (ADR 0044, point 4), as the placement checks it.
        if (rules != nullptr && is_motif_placement(*rules)) {
            const placement::ImageKind kind = is_solid_image(out->compute, out->image)
                                                  ? placement::ImageKind::kSolidShapes
                                                  : placement::ImageKind::kPhotograph;
            if (const char *reason =
                    placement::fill_refusal_reason(kind, placement::FillKind::kMotif))
                return refuse(msg, cap, "image_type", reason);
        }

        // The layout of the frame, for the fixed nails.
        const format::LayoutRecord *layout = nullptr;
        if (!out->anchored) {
            if (!rq.has_layout)
                return refuse(msg, cap, "layout",
                              out->has_string
                                  ? "the String has no fixed nail set and no anchored rules"
                                  : "a required member is missing");
            layout = project.layout(rq.layout);
            if (layout == nullptr || layout->layout.frame != out->frame)
                return refuse(msg, cap, "layout", "no such layout of the frame");
            out->layout = rq.layout;
        } else {
            out->layout = 0;
        }

        // The spools: each one exists. The first one gives the string of the run.
        if (!rq.has_spool)
            return refuse(msg, cap, "spools", "a required member is missing");
        for (std::size_t k = 0; k < rq.spools.size(); ++k) {
            if (project.spool(rq.spools[k]) == nullptr)
                return refuse(msg, cap, "spools", "no such spool in the project");
        }
        const format::SpoolRecord *spool = project.spool(rq.spool);

        // The nails of the job: the nails of the request when it gives them (research Q5), else
        // those of the layout, moved to the layout offset of a String. An anchored String has none
        // here: the job places them.
        out->start = 0;
        out->nails = format::model::NailTable(false);
        if (out->anchored) {
            if (rq.has_start_nail)
                return refuse(msg, cap, "start_nail", "must be null with anchored nails");
        } else {
            const bool given = rq.has_nails;
            if (given)
                set_nails(rq.nails, out->nails);
            else
                project.load_nails(out->layout, out->nails);
            // At least 2 of them, and the start nail among them.
            if (out->nails.size() < 2)
                return refuse(msg, cap, given ? "nails" : "layout", "at least 2 nails are needed");
            // The layout nails are stored relative to the support center (research D1, D6): the
            // offset of the layout moves them to their place on the support. The nails of the
            // request are already on the support.
            if (out->has_string && !given) {
                for (std::size_t i = 0; i < out->nails.size(); ++i) {
                    out->nails.x[i] += layout->layout.x_mm;
                    out->nails.y[i] += layout->layout.y_mm;
                }
            }
            // The center of each nail must lie inside the support (FR-011), as the format requires
            // of a layout on its frame. The nails of the request and of a String get the same
            // check: no layout check covers them.
            if (out->has_string || given) {
                const format::Polygon outline(frame->frame.outline.polyline);
                const double tolerance = format::limits().nail_in_frame_tolerance_mm;
                for (std::size_t i = 0; i < out->nails.size(); ++i) {
                    if (!inside_support(outline, out->nails.x[i], out->nails.y[i], tolerance)) {
                        const std::string reason =
                            "nail " + json::dec(out->nails.id[i]) + " would leave the support.";
                        return refuse(msg, cap, given ? "nails" : "offset", reason.c_str());
                    }
                }
            }
            if (rq.has_start_nail) {
                bool found = false;
                for (std::size_t i = 0; i < out->nails.size() && !found; ++i) {
                    if (out->nails.id[i] == rq.start_nail) {
                        out->start = i;
                        found = true;
                    }
                }
                if (!found)
                    return refuse(msg, cap, "start_nail", "no such nail in the layout");
            }
        }

        // The minimum step: the anchored rule of the set, or the layout's.
        out->min_distance_mm = out->anchored ? number_member(*rules, "min_distance_mm")
                                             : min_distance_of(out->compute, out->layout);

        // The string is the diameter of the spool of the job (research D15), at least 1 micrometer. The request's
        // string_diameter_mm is range-checked by the request and not used.
        if (mm_to_um(spool->spool.diameter_mm) < 1)
            return refuse(msg, cap, "string_diameter_mm", "the string diameter is too small");
        return 0;
    } catch (const format::FormatError &e) {
        copy_message(msg, cap, e.what());
        return e.code();
    }
}

} // namespace path
} // namespace loomora
