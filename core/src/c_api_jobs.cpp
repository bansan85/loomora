// C binding of the compute parameters (loomora_project.h, "editor: create and save"):
// loomora_jobs_validate, loomora_jobs_nail_sources, loomora_jobs_string_defaults and
// loomora_jobs_set_image_type, thin forwarding layers over jobs/jobs.hpp, and
// loomora_editor_set_compute, a thin layer over ProjectEditor::set_compute. A try / catch (...)
// wraps each call, so no exception crosses a function declared here. No C++ type appears in a
// signature.
#include "../include/loomora.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "c_api_project_editor_handle.hpp"
#include "c_api_project_handles.hpp"
#include "format/model/frame.hpp"
#include "format/project_editor.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"
#include "format/zip/zip_reader.hpp"
#include "internal/config.hpp"
#include "jobs/jobs.hpp"

namespace {

// Hands `report` to the caller (nothing when `out` is null or the allocation fails).
void give(loomora_report **out, const loomora::format::Report &report) {
    if (out == nullptr)
        return;
    loomora_report *r = new (std::nothrow) loomora_report;
    if (r == nullptr)
        return;
    try {
        r->report = report;
    } catch (...) {
        delete r;
        return;
    }
    *out = r;
}

// Writes `out` to `buf` when `cap` holds it, and returns its length in bytes (no NUL is written). A
// NULL buf with a sufficient cap is LOOMORA_ERR_INVALID.
int64_t emit(const std::string &out, uint8_t *buf, size_t cap) {
    if (out.size() <= cap) {
        if (buf == nullptr)
            return LOOMORA_ERR_INVALID;
        std::memcpy(buf, out.data(), out.size());
    }
    return static_cast<int64_t>(out.size());
}

} // namespace

// The ids of the items the editor holds, in every kind a compute.json id may name, and what the
// Strings need of them: the 3D frames, the layout of each frame, the size of each image (spec
// 014) and the image of each anchored set (ADR 0048). Declared in c_api_project_editor_handle.hpp.
loomora::jobs::ItemIds editor_item_ids(const loomora_editor *e) {
    const loomora::format::model::IdLists &order = e->editor.manifest().order;
    loomora::jobs::ItemIds ids;
    ids.frames.insert(order.frames.begin(), order.frames.end());
    ids.layouts.insert(order.layouts.begin(), order.layouts.end());
    ids.images.insert(order.images.begin(), order.images.end());
    ids.spools.insert(order.spools.begin(), order.spools.end());
    for (std::map<std::uint32_t, loomora::format::StagedFrame>::const_iterator f = e->editor.frames().begin();
         f != e->editor.frames().end(); ++f)
        if (f->second.frame.kind == loomora::format::model::kFrame3D)
            ids.frames_3d.insert(f->first);
    for (std::map<std::uint32_t, loomora::format::StagedLayout>::const_iterator l = e->editor.layouts().begin();
         l != e->editor.layouts().end(); ++l)
        ids.layout_frame[l->first] = l->second.layout.frame;
    for (std::map<std::uint32_t, loomora::format::StagedImage>::const_iterator i = e->editor.images().begin();
         i != e->editor.images().end(); ++i) {
        loomora::jobs::ImageSize size;
        size.width = i->second.image.width_px;
        size.height = i->second.image.height_px;
        ids.image_size[i->first] = size;
    }
    for (std::map<std::uint32_t, loomora::format::model::AnchoredSet>::const_iterator a =
             e->editor.anchored().begin();
         a != e->editor.anchored().end(); ++a)
        ids.anchored_image[a->first] = a->second.image;
    return ids;
}

namespace {

// The smaller side of the bounding box of the coordinates `x` and `y` (0 when there are none).
double smaller_side(const std::vector<double> &x, const std::vector<double> &y) {
    if (x.empty() || x.size() != y.size())
        return 0;
    const std::pair<std::vector<double>::const_iterator, std::vector<double>::const_iterator> xs =
        std::minmax_element(x.begin(), x.end());
    const std::pair<std::vector<double>::const_iterator, std::vector<double>::const_iterator> ys =
        std::minmax_element(y.begin(), y.end());
    return std::min(*xs.second - *xs.first, *ys.second - *ys.first);
}

// The sizes that the default lines and length of a String need (contracts/c-api.md section 7.1):
// the available length of each spool that has one, the smaller side of the outline of each support,
// and the smaller side of the extent of the nails of each layout.
loomora::jobs::StringSizes sizes_of(const loomora_editor *e) {
    loomora::jobs::StringSizes sizes;
    for (std::map<std::uint32_t, loomora::format::model::Spool>::const_iterator s =
             e->editor.spools().begin();
         s != e->editor.spools().end(); ++s)
        if (s->second.has_available_length)
            sizes.spool_length_mm[s->first] = s->second.available_length_mm;
    for (std::map<std::uint32_t, loomora::format::StagedFrame>::const_iterator f =
             e->editor.frames().begin();
         f != e->editor.frames().end(); ++f) {
        const std::vector<loomora::format::model::Point> &outline =
            f->second.frame.outline.polyline;
        std::vector<double> x, y;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            x.push_back(outline[i].x);
            y.push_back(outline[i].y);
        }
        const double side = smaller_side(x, y);
        if (side > 0)
            sizes.frame_side_mm[f->first] = side;
    }
    for (std::map<std::uint32_t, loomora::format::StagedLayout>::const_iterator l =
             e->editor.layouts().begin();
         l != e->editor.layouts().end(); ++l) {
        const loomora::format::model::NailTable &nails = e->editor.layout_nails(l->first);
        const double side = smaller_side(nails.x, nails.y);
        if (side > 0)
            sizes.layout_side_mm[l->first] = side;
    }
    return sizes;
}

// The next_string_id that compute.json holds now, 0 when it has none: the staged text, or the entry
// of the opened archive (whose bytes are read here, the editor keeps only its name).
std::uint64_t stored_next_string_id(const loomora_editor *e) {
    if (!e->editor.has_compute())
        return 0;
    const loomora::format::Blob &blob = e->editor.compute();
    if (!blob.in_archive())
        return loomora::jobs::next_string_id(reinterpret_cast<const char *>(blob.bytes.data()),
                                             blob.bytes.size());
    const loomora::format::ProjectReader *base = e->editor.base();
    if (base == nullptr)
        return 0;
    const loomora::format::ZipEntry *entry = base->find_entry(blob.from_archive);
    if (entry == nullptr || entry->size == 0)
        return 0;
    std::string text(static_cast<std::size_t>(entry->size), '\0');
    base->read_entry(blob.from_archive, 0, &text[0], text.size());
    return loomora::jobs::next_string_id(text.data(), text.size());
}

} // namespace

extern "C" {

int64_t loomora_jobs_validate(const char *json, const loomora_editor *e, uint8_t *buf, size_t cap,
                              loomora_report **report) {
    if (report != nullptr)
        *report = nullptr;
    if (LOOMORA_UNLIKELY(json == nullptr || e == nullptr))
        return LOOMORA_ERR_INVALID;
    loomora::format::Report rep;
    try {
        const std::string out =
            loomora::jobs::validate(json, std::strlen(json), editor_item_ids(e), rep);
        if (out.size() <= cap) {
            if (buf == nullptr)
                return LOOMORA_ERR_INVALID;
            std::memcpy(buf, out.data(), out.size());
        }
        give(report, rep);
        return static_cast<int64_t>(out.size());
    } catch (const loomora::format::FormatError &err) {
        try {
            rep.add(err, "jobs.invalid", loomora::jobs::kEntryName);
        } catch (...) {
        }
        give(report, rep);
        return err.code();
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_jobs_nail_sources(const char *compute_json, const loomora_editor *e, uint8_t *buf,
                                  size_t cap) {
    if (LOOMORA_UNLIKELY(compute_json == nullptr || e == nullptr))
        return LOOMORA_ERR_INVALID;
    try {
        const std::string out = loomora::jobs::nail_sources_json(loomora::jobs::nail_sources(
            compute_json, std::strlen(compute_json), editor_item_ids(e)));
        return emit(out, buf, cap);
    } catch (const loomora::format::FormatError &err) {
        return err.code();
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_jobs_string_defaults(const char *string_json, const loomora_editor *e, uint8_t *buf,
                                     size_t cap) {
    if (LOOMORA_UNLIKELY(string_json == nullptr || e == nullptr))
        return LOOMORA_ERR_INVALID;
    try {
        const std::string out =
            loomora::jobs::string_defaults(string_json, std::strlen(string_json), sizes_of(e));
        return emit(out, buf, cap);
    } catch (const loomora::format::FormatError &err) {
        return err.code();
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_jobs_set_image_type(const char *compute_json, uint32_t image, const char *type,
                                    uint8_t *buf, size_t cap, loomora_report **report) {
    if (report != nullptr)
        *report = nullptr;
    if (LOOMORA_UNLIKELY(compute_json == nullptr || type == nullptr))
        return LOOMORA_ERR_INVALID;
    loomora::format::Report rep;
    try {
        const std::string out = loomora::jobs::set_image_type(
            compute_json, std::strlen(compute_json), image, type, rep);
        const int64_t n = emit(out, buf, cap);
        give(report, rep);
        return n;
    } catch (const loomora::format::FormatError &err) {
        try {
            rep.add(err, "jobs.invalid", loomora::jobs::kEntryName);
        } catch (...) {
        }
        give(report, rep);
        return err.code();
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_editor_set_compute(loomora_editor *e, const uint8_t *data, size_t len) {
    if (LOOMORA_UNLIKELY(e == nullptr || (data == nullptr && len != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        // A saved next_string_id is never lowered: a String id is never reused (spec 014,
        // data-model.md, rule 2). The layouts are refused as loomora_jobs_validate refuses them (ADR
        // 0025). The rest of the text is stored as it is given (the caller validates it with
        // loomora_jobs_validate).
        if (data != nullptr) {
            const std::uint64_t saved = stored_next_string_id(e);
            if (saved != 0 && loomora::jobs::lowers_next_string_id(
                                  reinterpret_cast<const char *>(data), len, saved))
                return LOOMORA_ERR_INVALID_ITEM;
            loomora::jobs::check_layouts_text(reinterpret_cast<const char *>(data), len);
        }
        e->editor.set_compute(loomora::format::ByteSpan(data, len));
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
