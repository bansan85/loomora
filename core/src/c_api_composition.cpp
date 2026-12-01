// C API of the composition (spec 007, T028; contracts/c-api.md, section 1):
// loomora_composition_fit_check, the containment of a layout's nails on the outline of its support,
// shifted by the composition offset. A thin layer over composition/fit.cpp: the frame and the
// layout are looked up here on the editor, the rule is in fit.cpp. A try / catch wraps the call, so
// no exception crosses a function declared here; no C++ type appears in a signature.
#include "../include/loomora.h"
#include "../include/loomora_composition.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <new>
#include <string>

#include "c_api_project_editor_handle.hpp"
#include "composition/fit.hpp"
#include "format/limits.hpp"
#include "format/model/frame.hpp"
#include "format/model/layout.hpp"
#include "format/project_editor.hpp"
#include "format/report.hpp"
#include "internal/decimal.hpp"

namespace {

// Copies `text` into the caller's buffer `dst` of `cap` bytes: NUL-terminated, truncated to cap -
// 1; nothing when dst is NULL or cap is 0.
void copy_text(char *dst, size_t cap, const std::string &text) {
    if (dst == NULL || cap == 0)
        return;
    const size_t n = text.size() < cap - 1 ? text.size() : cap - 1;
    std::memcpy(dst, text.data(), n);
    dst[n] = '\0';
}

// Refuses the frame or the layout: LOOMORA_ERR_INVALID_ITEM, the field named, the message "<field>:
// <why>".
int32_t refuse_item(const char *field, const char *why, char *out_field, size_t field_cap,
                    char *message, size_t message_cap) {
    const std::string name(field);
    copy_text(out_field, field_cap, name);
    copy_text(message, message_cap, name + ": " + why);
    return LOOMORA_ERR_INVALID_ITEM;
}

} // namespace

extern "C" {

int32_t loomora_composition_fit_check(const loomora_editor *e, uint32_t frame, uint32_t layout,
                                      double offset_x_mm, double offset_y_mm, char *field,
                                      size_t field_cap, char *message, size_t message_cap) {
    if (e == NULL || !std::isfinite(offset_x_mm) || !std::isfinite(offset_y_mm))
        return LOOMORA_ERR_INVALID;
    try {
        const std::map<uint32_t, loomora::format::StagedFrame> &frames = e->editor.frames();
        const std::map<uint32_t, loomora::format::StagedFrame>::const_iterator fit =
            frames.find(frame);
        if (fit == frames.end())
            return refuse_item("frame", "the frame does not exist", field, field_cap, message,
                               message_cap);
        const loomora::format::model::Frame &support = fit->second.frame;
        if (support.kind != loomora::format::model::kFrame2D)
            return refuse_item("frame", "the support of a composition must be a 2D frame", field,
                               field_cap, message, message_cap);

        const std::map<uint32_t, loomora::format::StagedLayout> &layouts = e->editor.layouts();
        const std::map<uint32_t, loomora::format::StagedLayout>::const_iterator lit =
            layouts.find(layout);
        if (lit == layouts.end())
            return refuse_item("layout", "the layout does not exist", field, field_cap, message,
                               message_cap);
        if (lit->second.layout.frame != frame)
            return refuse_item("layout", "the layout does not belong to the frame", field,
                               field_cap, message, message_cap);

        const loomora::format::model::NailTable &nails = e->editor.layout_nails(layout);
        const double tolerance = loomora::format::limits().nail_in_frame_tolerance_mm;
        const size_t first = loomora::composition::first_nail_outside(
            support.outline.polyline, nails, offset_x_mm, offset_y_mm, tolerance);
        if (first == nails.size())
            return 0;
        copy_text(field, field_cap, "offset");
        copy_text(message, message_cap,
                  "offset: nail " + loomora::internal::decimal(nails.id[first]) + " would leave the support.");
        return LOOMORA_ERR_INVALID_ITEM;
    } catch (const std::bad_alloc &) {
        return LOOMORA_ERR_INTERNAL;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
