// The nail list functions of the C API (loomora_nails.h): import of a nail table from a buffer, validation of
// a list of nails, the read-back of an imported list, and the export of a list of nails to a text. No
// exception crosses the boundary.
#include "../include/loomora.h"

#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "c_api_project_handles.hpp"
#include "format/report.hpp"
#include "internal/config.hpp"
#include "nails_io/nails_export.hpp"
#include "nails_io/nails_io.hpp"
#include "shape/shape.hpp"

using loomora::nails_io::Frame;
using loomora::nails_io::Nail;

struct loomora_nail_list {
    std::vector<Nail> nails;
};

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

// The frame of a frame_json text: none for NULL or "", FormatError(LOOMORA_ERR_INVALID) when it is not a frame.
void frame_of(const char *json, Frame &frame, bool &present) {
    present = json != nullptr && json[0] != '\0';
    if (present)
        frame = Frame::parse(json, std::strlen(json));
}

} // namespace

extern "C" {

int32_t loomora_nails_import(int32_t format, const uint8_t *data, size_t len, const char *frame_json,
                             loomora_nail_list **nails_out, loomora_report **report) {
    if (report != nullptr)
        *report = nullptr;
    if (nails_out != nullptr)
        *nails_out = nullptr;
    if (LOOMORA_UNLIKELY(nails_out == nullptr || format < LOOMORA_NAILS_CSV || format > LOOMORA_NAILS_DXF ||
                         (data == nullptr && len != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        Frame frame;
        bool has_frame = false;
        frame_of(frame_json, frame, has_frame);
        loomora::format::Report rep;
        std::vector<Nail> nails;
        loomora::nails_io::import_nails(static_cast<loomora::nails_io::Format>(format),
                                        reinterpret_cast<const char *>(data), len, has_frame ? &frame : nullptr, nails,
                                        rep);
        if (rep.has_errors()) {
            give(report, rep);
            return LOOMORA_ERR_INVALID_ITEM;
        }
        loomora_nail_list *list = new (std::nothrow) loomora_nail_list;
        if (list == nullptr)
            return LOOMORA_ERR_NO_MEMORY;
        list->nails.swap(nails);
        give(report, rep);
        *nails_out = list;
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_nails_validate(const loomora_nail *nails, size_t count, const char *frame_json, double min_distance,
                               loomora_report **report) {
    if (report != nullptr)
        *report = nullptr;
    if (LOOMORA_UNLIKELY(nails == nullptr && count != 0))
        return LOOMORA_ERR_INVALID;
    try {
        Frame frame;
        bool has_frame = false;
        frame_of(frame_json, frame, has_frame);
        std::vector<Nail> list;
        list.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            Nail n;
            n.id = nails[i].id;
            n.kind = nails[i].kind;
            n.x = nails[i].x;
            n.y = nails[i].y;
            n.diameter = nails[i].diameter;
            list.push_back(n);
        }
        loomora::format::Report rep;
        loomora::nails_io::validate_nails(list, has_frame ? &frame : nullptr, min_distance, rep);
        give(report, rep);
        return rep.has_errors() ? LOOMORA_ERR_INVALID_ITEM : 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_nails_check_limits(const loomora_nail *nails, size_t count,
                                   const char *nailing_area_json, uint32_t max_nails,
                                   loomora_report **report) {
    if (report != nullptr)
        *report = nullptr;
    if (LOOMORA_UNLIKELY(nails == nullptr && count != 0))
        return LOOMORA_ERR_INVALID;
    loomora::format::Report rep;
    try {
        Frame nailing_area;
        bool has_nailing_area = nailing_area_json != nullptr && nailing_area_json[0] != '\0';
        if (has_nailing_area) {
            rapidjson::Document doc;
            loomora::shape::parse_text(nailing_area_json, std::strlen(nailing_area_json), doc);
            const std::vector<loomora::shape::Point> outline =
                loomora::shape::resolve_nailing_area_frame(doc, std::string());
            std::vector<std::pair<double, double> > points;
            points.reserve(outline.size());
            for (size_t i = 0; i < outline.size(); ++i)
                points.push_back(std::make_pair(outline[i].x, outline[i].y));
            nailing_area = Frame::from_polygon(points);
        }
        std::vector<Nail> list;
        list.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            Nail n;
            n.id = nails[i].id;
            n.kind = nails[i].kind;
            n.x = nails[i].x;
            n.y = nails[i].y;
            n.diameter = nails[i].diameter;
            list.push_back(n);
        }
        loomora::nails_io::check_layout_limits(list, has_nailing_area ? &nailing_area : nullptr,
                                               max_nails, rep);
        give(report, rep);
        return rep.has_errors() ? LOOMORA_ERR_INVALID_ITEM : 0;
    } catch (const loomora::format::FormatError &err) {
        try {
            rep.add(err, "nails.nailing_area", "shape");
        } catch (...) {
        }
        give(report, rep);
        return err.code();
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_nail_list_count(const loomora_nail_list *list) {
    return list == nullptr ? LOOMORA_ERR_INVALID : static_cast<int64_t>(list->nails.size());
}

int64_t loomora_nail_list_read(const loomora_nail_list *list, uint64_t first, size_t count, loomora_nail *out) {
    if (list == nullptr || (out == nullptr && count != 0))
        return LOOMORA_ERR_INVALID;
    const uint64_t total = list->nails.size();
    if (first >= total || count == 0)
        return 0;
    const uint64_t n = total - first < count ? total - first : count;
    for (uint64_t i = 0; i < n; ++i) {
        const Nail &src = list->nails[static_cast<size_t>(first + i)];
        loomora_nail &dst = out[i];
        std::memset(&dst, 0, sizeof dst);
        dst.id = src.id;
        dst.kind = src.kind;
        dst.flags = src.label.empty() ? 0u : 2u;
        dst.x = src.x;
        dst.y = src.y;
        dst.diameter = src.diameter;
    }
    return static_cast<int64_t>(n);
}

int64_t loomora_nail_list_label(const loomora_nail_list *list, uint64_t index, uint8_t *buf, size_t cap) {
    if (list == nullptr)
        return LOOMORA_ERR_INVALID;
    if (index >= list->nails.size())
        return LOOMORA_ERR_NOT_FOUND;
    const std::string &label = list->nails[static_cast<size_t>(index)].label;
    if (label.size() <= cap && !label.empty()) {
        if (buf == nullptr)
            return LOOMORA_ERR_INVALID;
        std::memcpy(buf, label.data(), label.size());
    }
    return static_cast<int64_t>(label.size());
}

void loomora_nail_list_free(loomora_nail_list *list) {
    delete list;
}

int64_t loomora_nails_export(int32_t format, const loomora_nail *nails, const char *const *labels, size_t count,
                             double feed_mm_min, uint8_t *buf, size_t cap) {
    if (LOOMORA_UNLIKELY(format < LOOMORA_NAILS_EXPORT_CSV || format > LOOMORA_NAILS_EXPORT_GCODE ||
                         (nails == nullptr && count != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        std::vector<Nail> list;
        list.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            Nail n;
            n.id = nails[i].id;
            n.kind = nails[i].kind;
            n.x = nails[i].x;
            n.y = nails[i].y;
            n.diameter = nails[i].diameter;
            if (labels != nullptr && labels[i] != nullptr)
                n.label = labels[i];
            list.push_back(n);
        }
        std::string text;
        loomora::nails_io::export_nails(static_cast<loomora::nails_io::ExportFormat>(format), list, feed_mm_min,
                                        text);
        const size_t len = text.size();
        if (len > cap)
            return static_cast<int64_t>(len);
        if (buf == nullptr)
            return LOOMORA_ERR_INVALID;
        std::memcpy(buf, text.data(), len);
        return static_cast<int64_t>(len);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
