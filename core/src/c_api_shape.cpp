// C binding of the shape module (loomora_shape.h): a thin forwarding layer over shape/shape.hpp. A try /
// catch (...) wraps every call, so no exception ever crosses a function declared here; no C++ type appears in
// a signature.
#include "../include/loomora.h"

#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "c_api_project_handles.hpp"
#include "format/report.hpp"
#include "internal/config.hpp"
#include "shape/shape.hpp"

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

// The parameters of the text, the outline and the exclusions resolved: everything the three functions need.
struct Loaded {
    loomora::shape::FrameParams frame;
    loomora::shape::ResolvedFrame resolved;
};

// Parses `json`; with `whole` the whole frame (name, background, exclusions placed and checked), else the
// outline only.
void load(const char *json, bool whole, Loaded &out) {
    rapidjson::Document doc;
    loomora::shape::parse_text(json, std::strlen(json), doc);
    if (whole) {
        out.frame = loomora::shape::parse_frame(doc);
        out.resolved = loomora::shape::resolve_frame(out.frame);
    } else {
        out.frame.outline = loomora::shape::parse_spec(doc, std::string());
        out.resolved.outline = loomora::shape::resolve(out.frame.outline);
    }
}

} // namespace

extern "C" {

int32_t loomora_shape_resolve(const char *json_params, double *points, size_t cap_points, size_t *count) {
    if (LOOMORA_UNLIKELY(json_params == nullptr || (points == nullptr && cap_points != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        Loaded loaded;
        load(json_params, false, loaded);
        const std::vector<loomora::shape::Point> &p = loaded.resolved.outline;
        if (count != nullptr)
            *count = p.size();
        if (p.size() > cap_points)
            return LOOMORA_ERR_CAPACITY;
        for (std::size_t i = 0; i < p.size(); ++i) {
            points[2 * i] = p[i].x;
            points[2 * i + 1] = p[i].y;
        }
        return 0;
    } catch (const loomora::format::FormatError &err) {
        return err.code();
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_shape_validate(const char *json_params, loomora_report **report) {
    if (report != nullptr)
        *report = nullptr;
    if (LOOMORA_UNLIKELY(json_params == nullptr))
        return LOOMORA_ERR_INVALID;
    loomora::format::Report rep;
    try {
        Loaded loaded;
        load(json_params, true, loaded);
        give(report, rep);
        return 0;
    } catch (const loomora::format::FormatError &err) {
        try {
            rep.add(err, "shape.invalid", "shape");
        } catch (...) {
        }
        give(report, rep);
        return err.code();
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_shape_frame_json(const char *json_params, uint8_t *buf, size_t cap) {
    if (LOOMORA_UNLIKELY(json_params == nullptr))
        return LOOMORA_ERR_INVALID;
    try {
        Loaded loaded;
        load(json_params, true, loaded);
        const std::string out = loomora::shape::frame_json(loaded.frame, loaded.resolved);
        if (out.size() <= cap) {
            if (buf == nullptr)
                return LOOMORA_ERR_INVALID;
            std::memcpy(buf, out.data(), out.size());
        }
        return static_cast<int64_t>(out.size());
    } catch (const loomora::format::FormatError &err) {
        return err.code();
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
