// C binding of the compute parameters (loomora_project.h, "editor: create and save"): loomora_jobs_validate, a thin
// forwarding layer over jobs/jobs.hpp, and loomora_editor_set_compute, a thin layer over ProjectEditor::set_compute.
// A try / catch (...) wraps the call, so no exception ever crosses a function declared here; no C++ type appears in
// a signature.
#include "../include/loomora.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <new>
#include <string>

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

// The ids of the items the editor holds, in every kind a compute.json id may name, and what the compositions need of
// them: the 3D frames, the layout of each frame and the size of each picture (spec 007).
loomora::jobs::ItemIds ids_of(const loomora_editor *e) {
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
        loomora::jobs::PictureSize size;
        size.width = i->second.image.width_px;
        size.height = i->second.image.height_px;
        ids.image_size[i->first] = size;
    }
    return ids;
}

// The next_composition_id that compute.json holds now, 0 when it has none: the staged text, or the entry of the opened
// archive (whose bytes are read here, the editor keeps only its name).
std::uint64_t stored_next_composition_id(const loomora_editor *e) {
    if (!e->editor.has_compute())
        return 0;
    const loomora::format::Blob &blob = e->editor.compute();
    if (!blob.in_archive())
        return loomora::jobs::next_composition_id(reinterpret_cast<const char *>(blob.bytes.data()), blob.bytes.size());
    const loomora::format::ProjectReader *base = e->editor.base();
    if (base == nullptr)
        return 0;
    const loomora::format::ZipEntry *entry = base->find_entry(blob.from_archive);
    if (entry == nullptr || entry->size == 0)
        return 0;
    std::string text(static_cast<std::size_t>(entry->size), '\0');
    base->read_entry(blob.from_archive, 0, &text[0], text.size());
    return loomora::jobs::next_composition_id(text.data(), text.size());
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
        const std::string out = loomora::jobs::validate(json, std::strlen(json), ids_of(e), rep);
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

int32_t loomora_editor_set_compute(loomora_editor *e, const uint8_t *data, size_t len) {
    if (LOOMORA_UNLIKELY(e == nullptr || (data == nullptr && len != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        // A saved next_composition_id is never lowered: a composition id is never reused (spec 007, data-model.md, rule 2).
        // The text is stored as it is given otherwise (the caller validates it with loomora_jobs_validate).
        if (data != nullptr) {
            const std::uint64_t saved = stored_next_composition_id(e);
            if (saved != 0 && loomora::jobs::lowers_next_composition_id(reinterpret_cast<const char *>(data), len, saved))
                return LOOMORA_ERR_INVALID_ITEM;
        }
        e->editor.set_compute(loomora::format::ByteSpan(data, len));
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
