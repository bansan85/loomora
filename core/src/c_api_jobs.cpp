// C binding of the compute parameters (loomora_project.h, "editor: create and save"): loomora_jobs_validate, a thin
// forwarding layer over jobs/jobs.hpp, and loomora_editor_set_compute, a thin layer over ProjectEditor::set_compute.
// A try / catch (...) wraps the call, so no exception ever crosses a function declared here; no C++ type appears in
// a signature.
#include "../include/loomora.h"

#include <cstring>
#include <new>
#include <string>

#include "c_api_project_editor_handle.hpp"
#include "c_api_project_handles.hpp"
#include "format/report.hpp"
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

// The ids of the items the editor holds, in every kind a compute.json id may name.
loomora::jobs::ItemIds ids_of(const loomora_editor *e) {
    const loomora::format::model::IdLists &order = e->editor.manifest().order;
    loomora::jobs::ItemIds ids;
    ids.frames.insert(order.frames.begin(), order.frames.end());
    ids.layouts.insert(order.layouts.begin(), order.layouts.end());
    ids.images.insert(order.images.begin(), order.images.end());
    ids.spools.insert(order.spools.begin(), order.spools.end());
    return ids;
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
        e->editor.set_compute(loomora::format::ByteSpan(data, len));
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
