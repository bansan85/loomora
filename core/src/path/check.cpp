// Path computation, project checks (spec 006): see check.hpp.
//
// The rules are checked in the order of the request table of data-model.md. The compute.json entry is read here
// (jobs::validate, ADR 0029) and its normalised document is kept for the job.
#include "path/check.hpp"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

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

namespace loomora {
namespace path {

namespace {

namespace json = format::json;

const double kAspectTolerance = 0.01; // research D11: the raster and the frame box differ by 1 % at most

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

// The compute.json entry of the project, checked and normalised by the jobs module (ADR 0029), parsed into doc. The
// reader does not validate this entry. A FormatError is thrown when the entry is wrong.
void read_compute(const format::ProjectReader &project, json::Document &doc) {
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
    // What the compositions are checked against (spec 007): the 3D frames, the frame of each layout, the size of each
    // picture. Without them the composition checks of jobs::validate would be incomplete.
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
            jobs::PictureSize size;
            size.width = im->image.width_px;
            size.height = im->image.height_px;
            ids.image_size[images[i]] = size;
        }
    }
    format::Report warnings;
    const std::string text = jobs::validate(raw.data(), raw.size(), ids, warnings);
    json::parse_document(text.data(), text.size(), doc, jobs::kEntryName);
}

const json::Value *member(const json::Value &object, const char *name) {
    if (!object.IsObject())
        return nullptr;
    json::Value::ConstMemberIterator it = object.FindMember(name);
    return it == object.MemberEnd() ? nullptr : &it->value;
}

// layouts.<lid>.min_distance_mm of the normalised compute.json (the single home of the minimum step, ADR 0029).
double min_distance_of(const json::Document &doc, std::uint32_t layout) {
    const json::Value *layouts = member(doc, "layouts");
    const json::Value *entry = layouts != nullptr ? member(*layouts, json::dec(layout).c_str()) : nullptr;
    const json::Value *value = entry != nullptr ? member(*entry, "min_distance_mm") : nullptr;
    if (value == nullptr || !value->IsNumber())
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "layouts: no min_distance_mm for the layout");
    return value->GetDouble();
}

// A member of a composition of compute.json, which must be present (jobs::validate has checked it;
// this is a guard).
const json::Value &composition_member(const json::Value &composition, const char *name) {
    const json::Value *v = member(composition, name);
    if (v == nullptr)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                  std::string("composition: the member ") + name + " is missing");
    return *v;
}

// The composition the request names (spec 007, research D8): its frame, layout and image become the
// ids of the job, and its offset is read. A member of the request that is also given must agree
// with the composition, else the refusal has the field composition. The composition is read from
// the normalised compute.json (out->compute).
void resolve_composition(const Request &rq, Checked *out) {
    const json::Value *compositions = member(out->compute, "compositions");
    const json::Value *c = nullptr;
    if (compositions != nullptr)
        c = member(*compositions, json::dec(rq.composition).c_str());
    if (c == nullptr)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                  "composition: no such composition in the project");
    const json::Value &frame = composition_member(*c, "frame");
    const json::Value &layout = composition_member(*c, "layout");
    const json::Value &image = composition_member(*c, "image");
    if (!frame.IsUint() || !layout.IsUint() || !image.IsUint())
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                  "composition: the frame, layout and image must be ids");
    if (rq.has_frame && rq.frame != frame.GetUint())
        throw format::FormatError(
            LOOMORA_ERR_INVALID_ITEM,
            "composition: the frame of the request is not the frame of the composition");
    if (rq.has_layout && rq.layout != layout.GetUint())
        throw format::FormatError(
            LOOMORA_ERR_INVALID_ITEM,
            "composition: the layout of the request is not the layout of the composition");
    if (rq.has_image && rq.image != image.GetUint())
        throw format::FormatError(
            LOOMORA_ERR_INVALID_ITEM,
            "composition: the image of the request is not the image of the composition");
    const json::Value &offset = composition_member(*c, "offset");
    const json::Value &x = composition_member(offset, "x");
    const json::Value &y = composition_member(offset, "y");
    if (!x.IsNumber() || !y.IsNumber())
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                  "composition: the offset must be numbers");

    out->has_composition = true;
    out->composition = rq.composition;
    out->frame = frame.GetUint();
    out->layout = layout.GetUint();
    out->image = image.GetUint();
    out->offset_x_mm = x.GetDouble();
    out->offset_y_mm = y.GetDouble();
}

// True when the nail of centre (x, y) and radius `radius` lies inside the support (research D6,
// contract section 1): the centre is inside the outline, and no edge of the outline comes within
// `radius` of the centre. The tolerance is the one of the format's nails-within-frame rule.
bool inside_support(const format::Polygon &outline, double x, double y, double radius,
                    double tolerance) {
    if (!outline.contains(x, y) && !outline.near_boundary(x, y, tolerance))
        return false;
    const double reach = radius - tolerance;
    return !(reach > 0.0 && outline.near_boundary(x, y, reach));
}

} // namespace

std::int32_t check_project(const format::ProjectReader &project, const Request &rq, std::uint32_t target_w,
                           std::uint32_t target_h, Checked *out, char *msg, std::size_t cap) {
    try {
        // The composition, when the request names one (research D8): compute.json is read first,
        // since the composition gives the frame, the layout and the image. Otherwise the ids are
        // the request's, and compute.json is read below.
        if (rq.has_composition) {
            read_compute(project, out->compute);
            resolve_composition(rq, out);
        } else {
            out->has_composition = false;
            out->composition = 0;
            out->frame = rq.frame;
            out->layout = rq.layout;
            out->image = rq.image;
        }

        // The frame: 2D only (a 3D frame is planned, not supported yet).
        const format::FrameRecord *frame = project.frame(out->frame);
        if (frame == nullptr)
            return refuse(msg, cap, "frame", "no such frame in the project");
        if (frame->frame.kind != format::model::kFrame2D)
            return refuse(msg, cap, "frame", "3D, planned: only a 2D frame is supported");

        // The layout of the frame.
        const format::LayoutRecord *layout = project.layout(out->layout);
        if (layout == nullptr || layout->layout.frame != out->frame)
            return refuse(msg, cap, "layout", "no such layout of the frame");

        // The image: it has a target, and the picture's aspect ratio is within 1 % of the frame box (research D11).
        const format::ImageRecord *image = project.image(out->image);
        if (image == nullptr)
            return refuse(msg, cap, "image", "no such image in the project");
        if (!image->image.has_target)
            return refuse(msg, cap, "image", "the image has no target");
        const bool stored = target_w == 0 && target_h == 0;
        const double picture_w =
            stored ? static_cast<double>(image->image.width_px) : static_cast<double>(target_w);
        const double picture_h =
            stored ? static_cast<double>(image->image.height_px) : static_cast<double>(target_h);
        const double frame_ratio = frame->frame.width_mm / frame->frame.height_mm;
        if (std::fabs(picture_w / picture_h - frame_ratio) > kAspectTolerance * frame_ratio)
            return refuse(msg, cap, "image", "the aspect ratio differs from the frame box by more than 1 %");

        // The spool.
        const format::SpoolRecord *spool = project.spool(rq.spool);
        if (spool == nullptr)
            return refuse(msg, cap, "spools", "no such spool in the project");

        // The nails of the layout: at least 2, and the start nail among them.
        project.load_nails(out->layout, out->nails);
        if (out->nails.size() < 2)
            return refuse(msg, cap, "layout", "at least 2 nails are needed");
        // The composition (research D1, D6): the nails are stored relative to the support centre,
        // and the offset moves them to their place on the support. Each one, with its disc, must
        // lie inside the support (FR-011).
        if (rq.has_composition) {
            const format::Polygon outline(frame->frame.outline.polyline);
            const double tolerance = format::limits().nail_in_frame_tolerance_mm;
            for (std::size_t i = 0; i < out->nails.size(); ++i) {
                out->nails.x[i] += out->offset_x_mm;
                out->nails.y[i] += out->offset_y_mm;
                const bool inside = inside_support(outline, out->nails.x[i], out->nails.y[i],
                                                   out->nails.diameter[i] / 2.0, tolerance);
                if (!inside) {
                    const std::string reason =
                        "nail " + json::dec(out->nails.id[i]) + " would leave the support";
                    return refuse(msg, cap, "offset", reason.c_str());
                }
            }
        }
        out->start = 0;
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

        // compute.json: the minimum step of the layout (read above with a composition).
        if (!rq.has_composition)
            read_compute(project, out->compute);
        out->min_distance_mm = min_distance_of(out->compute, out->layout);

        // The string: the request's diameter, else the spool's; at least 1 micrometre.
        out->string_diameter_mm = rq.has_string_diameter ? rq.string_diameter_mm : spool->spool.diameter_mm;
        if (mm_to_um(out->string_diameter_mm) < 1)
            return refuse(msg, cap, "string_diameter_mm", "the string diameter is too small");
        return 0;
    } catch (const format::FormatError &e) {
        copy_message(msg, cap, e.what());
        return e.code();
    }
}

} // namespace path
} // namespace loomora
