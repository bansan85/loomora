// C binding of the path computation module (loomora_path.h, contracts/c-api-path.md, the US1 subset of T053). Every
// entry point wraps its body in try / catch (...) and maps the exception with format::code_of_current_exception
// (std::bad_alloc to LOOMORA_ERR_NO_MEMORY, a FormatError to its code, anything else to LOOMORA_ERR_INTERNAL), so no
// exception crosses a function declared here and no C++ type appears in a signature.
//
// The job (path/job.hpp) does not expose the request, the nail positions or the frame box, which the settings object
// (research D14) and the drawing need. The handle keeps them, copied at create from the project, so the project can be
// closed after create (contract, Conventions). The drawing itself is path/preview.hpp and path/png.hpp.
#include "../include/loomora.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "c_api_project_reader_handle.hpp"
#include "format/model/common.hpp"
#include "format/model/layout.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"
#include "path/canvas.hpp"
#include "path/check.hpp"
#include "path/geometry.hpp"
#include "path/gpu/engine_choice.hpp"
#include "path/job.hpp"
#include "path/png.hpp"
#include "path/preview.hpp"
#include "path/request.hpp"

// The handle of a job: the job, and what the C layer keeps of the request and of the project (copied at create).
struct loomora_path_job {
    std::unique_ptr<loomora::path::Job> job;
    loomora::path::Request request;                              // the request as parsed at create (D14)
    std::uint32_t start_nail;                                    // the request's start nail, else the first nail
    double frame_half_width_mm;                                  // the frame box, centre at the origin
    double frame_half_height_mm;
    double opacity;                                              // the spool's opacity (D15)
    std::uint8_t spool_rgb[3];                                   // the colour of the spool
    std::uint8_t background_rgb[3];                              // the support colour: the paper of the drawing
    std::map<std::uint32_t, loomora::path::PreviewPoint> nails;  // nail id to position in mm
};

namespace {

// Values of the settings object that the tree does not define yet: no backend version macro exists, and the Clipper2
// submodule is not pinned (tasks T023). They are replaced when those values exist.
const char kBackendVersion[] = "unversioned";
const char kClipper2Commit[] = "3adb5de970b7e08e56ea761c7a48496ad33c9aae";
const char kAlgorithm[] = "greedy-line-search";
const char kMode[] = "photo";
const char kEngine[] = "cpu";

// The resolution level names (data-model, resolution) and the pixels per string diameter of each level: 1, 2 and 0.5.
const char *level_name(std::uint32_t level) {
    static const char *const names[] = {"standard", "high_quality", "low_memory"};
    return names[level < 3 ? level : 0];
}

double pixels_per_string(std::uint32_t level) {
    return level == 1 ? 2.0 : (level == 2 ? 0.5 : 1.0);
}

// The stop condition names (data-model, stop conditions), in the numbering of loomora_path_progress.stop_reason.
const char *stop_reason_name(std::uint32_t reason) {
    static const char *const names[] = {"none", "line_limit", "length_limit", "error_threshold", "no_improvement", "user"};
    return names[reason < 6 ? reason : 0];
}

// The spool colour "#rrggbb" as three bytes (black when the text is not that form).
void rgb_of(const std::string &hex, std::uint8_t rgb[3]) {
    rgb[0] = rgb[1] = rgb[2] = 0;
    if (hex.size() != 7)
        return;
    for (int i = 0; i < 3; ++i)
        rgb[i] = static_cast<std::uint8_t>(std::strtoul(hex.substr(1 + 2 * i, 2).c_str(), nullptr, 16));
}

// Every step of the job, in order.
std::vector<loomora::path::JobStep> all_steps(const loomora::path::Job &job) {
    std::vector<loomora::path::JobStep> steps(static_cast<std::size_t>(job.step_count()));
    if (!steps.empty())
        steps.resize(job.read_steps(0, steps.size(), &steps[0]));
    return steps;
}

// The input of the drawing: the nail and the rotation of each step, in order, the string diameter, the frame box, the canvas
// of the job, the spool colour, the support colour and the opacity.
loomora::path::PreviewInput preview_input(const loomora_path_job &h) {
    loomora::path::PreviewInput in;
    const std::vector<loomora::path::JobStep> steps = all_steps(*h.job);
    in.visits.reserve(steps.size());
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const std::map<std::uint32_t, loomora::path::PreviewPoint>::const_iterator it = h.nails.find(steps[i].nail);
        if (it == h.nails.end())
            throw std::runtime_error("a step names a nail outside the layout");
        loomora::path::PreviewVisit visit;
        visit.nail = it->second;
        visit.rotation = static_cast<loomora::path::Rotation>(steps[i].rotation);
        in.visits.push_back(visit);
    }
    in.string_diameter_mm = h.job->source().string_diameter_mm;
    in.half_width_mm = h.frame_half_width_mm;
    in.half_height_mm = h.frame_half_height_mm;
    const loomora::path::JobProgress progress = h.job->progress();
    in.canvas_width = progress.canvas_w;
    in.canvas_height = progress.canvas_h;
    std::memcpy(in.spool_rgb, h.spool_rgb, sizeof in.spool_rgb);
    std::memcpy(in.background_rgb, h.background_rgb, sizeof in.background_rgb);
    in.alpha = h.opacity;
    return in;
}

// The settings object of research D14, as UTF-8 JSON.
std::string settings_text(const loomora_path_job &h) {
    const loomora::path::Job &job = *h.job;
    const loomora::path::JobProgress p = job.progress();
    const loomora::path::JobSource &src = job.source();
    loomora::path::JobStep first;
    const bool has_first = job.read_steps(0, 1, &first) == 1;

    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    w.StartObject();
    w.Key("algorithm");
    w.String(kAlgorithm);
    w.Key("algorithm_version");
    w.Uint(1);
    w.Key("mode");
    w.String(kMode);
    w.Key("engine");
    w.String(kEngine);
    w.Key("resolution");
    w.String(level_name(h.request.resolution));
    w.Key("resolution_used");
    w.String(level_name(p.level));
    w.Key("pixels_per_string");
    w.Double(pixels_per_string(p.level));
    w.Key("opacity");
    w.Double(h.opacity);
    w.Key("contrast");
    w.Double(h.request.contrast);
    w.Key("string_diameter_mm");
    w.Double(src.string_diameter_mm);
    w.Key("line_limit");
    w.Uint(h.request.line_count);
    w.Key("max_length_m");
    w.Double(h.request.max_length_m);
    w.Key("error_threshold_pct");
    w.Double(h.request.error_threshold_pct);
    w.Key("min_step_mm");
    w.Double(src.min_distance_mm);
    w.Key("start_nail");
    w.Uint(h.start_nail);
    w.Key("start_rotation");
    if (has_first)
        w.String(first.rotation == 0 ? "cw" : "ccw");
    else
        w.Null();
    w.Key("seed");
    w.Null();
    w.Key("stop_reason");
    w.String(stop_reason_name(p.stop_reason));
    w.Key("lines");
    w.Uint64(p.lines);
    w.Key("length_mm");
    w.Double(p.length_mm);
    w.Key("initial_error");
    w.Double(100.0); // error_percent is 100 * sqrt(E / E0): the error before the first line
    w.Key("final_error");
    w.Double(p.error_percent);
    w.Key("clipper2_commit");
    w.String(kClipper2Commit);
    w.Key("backend_version");
    w.String(kBackendVersion);
    w.EndObject();
    return std::string(out.GetString(), out.GetSize());
}

// A size query or a copy of a text followed by its NUL. Returns the length without the NUL, or LOOMORA_ERR_CAPACITY
// when buf cannot hold the text and its NUL.
int64_t give_text(const std::string &text, char *buf, std::size_t cap) {
    const int64_t n = static_cast<int64_t>(text.size());
    if (buf == nullptr)
        return n;
    if (cap <= text.size())
        return LOOMORA_ERR_CAPACITY;
    if (!text.empty())
        std::memcpy(buf, text.data(), text.size());
    buf[text.size()] = '\0';
    return n;
}

// A size query or a copy of bytes. Returns the count, or LOOMORA_ERR_CAPACITY when buf is too small.
int64_t give_bytes(const std::uint8_t *data, std::size_t n, std::uint8_t *buf, std::size_t cap) {
    if (buf == nullptr)
        return static_cast<int64_t>(n);
    if (cap < n)
        return LOOMORA_ERR_CAPACITY;
    if (n > 0)
        std::memcpy(buf, data, n);
    return static_cast<int64_t>(n);
}

// The callback of advance when the caller gives none: the run goes on without progress reports.
int32_t no_progress(void *user, uint64_t done, uint64_t total) {
    (void)user;
    (void)done;
    (void)total;
    return 0;
}

// The frame and the layout of the job of `rq`: the request's, or the composition's (research D8). A
// composition is read by check_project. Returns 0 or the refusal code.
int32_t picture_ids_of(const loomora::format::ProjectReader &reader,
                       const loomora::path::Request &rq, std::uint32_t *frame_id,
                       std::uint32_t *layout_id) {
    *frame_id = rq.frame;
    *layout_id = rq.layout;
    if (!rq.has_composition)
        return 0;
    loomora::path::Checked checked;
    char msg[512];
    msg[0] = '\0';
    const int32_t rc = loomora::path::check_project(reader, rq, &checked, msg, sizeof msg);
    if (rc != 0)
        return rc;
    *frame_id = checked.frame;
    *layout_id = checked.layout;
    return 0;
}

// The size of the computation of the request at one resolution level: the canvas pixels (canvas_size, research D9),
// the nail count of the layout, the line limit and the string layers K = max_layers_q8(opacity) + 1 (data-model,
// Memory estimate). The frame and the layout are the ids of the job (picture_ids_of). Unknown items are
// LOOMORA_ERR_NOT_FOUND, a frame that is not 2D or a string diameter too small is LOOMORA_ERR_INVALID_ITEM.
int32_t job_size_of(const loomora::format::ProjectReader &reader, const loomora::path::Request &rq,
                    std::uint32_t frame_id, std::uint32_t layout_id, int32_t level,
                    loomora::path::gpu::JobSize *size) {
    const loomora::format::FrameRecord *frame = reader.frame(frame_id);
    const loomora::format::LayoutRecord *layout = reader.layout(layout_id);
    const loomora::format::SpoolRecord *spool = reader.spool(rq.spool);
    if (frame == nullptr || layout == nullptr || spool == nullptr)
        return LOOMORA_ERR_NOT_FOUND;
    if (layout->layout.frame != frame_id)
        return LOOMORA_ERR_NOT_FOUND;
    if (frame->frame.kind != loomora::format::model::kFrame2D)
        return LOOMORA_ERR_INVALID_ITEM;
    const double diameter_mm = spool->spool.diameter_mm;
    const std::int64_t e_um = loomora::path::mm_to_um(diameter_mm);
    if (e_um < 1)
        return LOOMORA_ERR_INVALID_ITEM;
    loomora::format::model::NailTable nails;
    reader.load_nails(layout_id, nails);
    const loomora::path::CanvasSize canvas =
        loomora::path::canvas_size(loomora::path::mm_to_um(frame->frame.width_mm),
                                   loomora::path::mm_to_um(frame->frame.height_mm), e_um,
                                   static_cast<loomora::path::Resolution>(level));
    size->width = canvas.nx;
    size->height = canvas.ny;
    size->nails = nails.size();
    size->lines = rq.line_count;
    size->layers = static_cast<std::uint64_t>(loomora::path::max_layers_q8(spool->spool.opacity)) + 1u;
    return 0;
}

// The canvas bytes of the request at one resolution level (contracts/c-api-path.md, Estimate): the size of the
// computation (job_size_of) gives the bytes through Job::estimate_bytes. Errors are those of job_size_of.
int64_t canvas_bytes_of(const loomora::format::ProjectReader &reader,
                        const loomora::path::Request &rq, std::uint32_t frame_id,
                        std::uint32_t layout_id, int32_t level) {
    loomora::path::gpu::JobSize size;
    const int32_t rc = job_size_of(reader, rq, frame_id, layout_id, level, &size);
    if (rc != 0)
        return rc;
    return static_cast<int64_t>(loomora::path::Job::estimate_bytes(size.width, size.height, size.nails));
}

} // namespace

extern "C" {

uint32_t loomora_path_api_version(void) { return 1; }

int64_t loomora_path_canvas_bytes(const loomora_project *p, const char *request_json, int32_t level) {
    if (p == nullptr || p->reader == nullptr || request_json == nullptr || level < 0 || level > 2)
        return LOOMORA_ERR_INVALID;
    try {
        char msg[512];
        msg[0] = '\0';
        loomora::path::Request rq = loomora::path::Request();
        const int32_t parsed =
            loomora::path::parse_request(request_json, std::strlen(request_json), &rq, msg, sizeof msg);
        if (parsed != 0)
            return parsed;
        std::uint32_t frame_id = 0;
        std::uint32_t layout_id = 0;
        const int32_t ids_rc = picture_ids_of(*p->reader, rq, &frame_id, &layout_id);
        if (ids_rc != 0)
            return ids_rc;
        return canvas_bytes_of(*p->reader, rq, frame_id, layout_id, level);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_path_validate(const loomora_project *p, const char *request_json, uint64_t available_bytes, char *msg,
                              size_t cap) {
    if (p == nullptr || p->reader == nullptr || request_json == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        // The same checks as Job::create (check.hpp). Then the memory: the estimate of the lowest level (2, low_memory)
        // must fit available_bytes (contract, Estimate and validation).
        loomora::path::Request rq = loomora::path::Request();
        const int32_t parsed = loomora::path::parse_request(request_json, std::strlen(request_json), &rq, msg, cap);
        if (parsed != 0)
            return parsed;
        loomora::path::Checked checked;
        const int32_t checked_rc = loomora::path::check_project(*p->reader, rq, &checked, msg, cap);
        if (checked_rc != 0)
            return checked_rc;
        const int64_t need = canvas_bytes_of(*p->reader, rq, checked.frame, checked.layout, 2);
        if (need < 0)
            return static_cast<int32_t>(need);
        return static_cast<uint64_t>(need) > available_bytes ? LOOMORA_ERR_NO_MEMORY : 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_path_job_create(const loomora_project *p, const char *request_json, const uint8_t *target_rgba,
                                uint32_t target_w, uint32_t target_h, uint64_t available_bytes,
                                loomora_path_job **job) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    *job = nullptr;
    if (p == nullptr || p->reader == nullptr || request_json == nullptr || target_rgba == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        const loomora::format::ProjectReader &reader = *p->reader;
        const std::size_t len = std::strlen(request_json);
        char msg[512];
        msg[0] = '\0';

        std::unique_ptr<loomora::path::Job> created;
        const int32_t rc = loomora::path::Job::create(reader, request_json, len, target_rgba, target_w, target_h,
                                                      available_bytes, &created, msg, sizeof msg);
        if (rc != 0)
            return rc;

        loomora::path::Request rq = loomora::path::Request();
        const int32_t parsed = loomora::path::parse_request(request_json, len, &rq, msg, sizeof msg);
        if (parsed != 0)
            return parsed;

        // The picture of the job as the checks give it (check.hpp): the request's ids, or the
        // composition's (research D8). The preview uses the same nails as the job.
        loomora::path::Checked checked;
        const int32_t checked_rc = loomora::path::check_project(reader, rq, &checked, msg, sizeof msg);
        if (checked_rc != 0)
            return checked_rc;
        const loomora::format::FrameRecord *frame = reader.frame(checked.frame);
        const loomora::format::SpoolRecord *spool = reader.spool(rq.spool);
        if (frame == nullptr || spool == nullptr)
            return LOOMORA_ERR_NOT_FOUND;
        const loomora::format::model::NailTable &table = checked.nails;
        if (table.size() == 0)
            return LOOMORA_ERR_NOT_FOUND;

        std::unique_ptr<loomora_path_job> h(new loomora_path_job);
        h->job = std::move(created);
        h->request = rq;
        h->start_nail = table.id[checked.start];
        h->frame_half_width_mm = frame->frame.width_mm / 2.0;
        h->frame_half_height_mm = frame->frame.height_mm / 2.0;
        h->opacity = spool->spool.opacity;
        rgb_of(h->job->source().spool_color, h->spool_rgb);
        loomora::path::background_rgb_of(frame->frame.background, h->background_rgb);
        for (std::size_t i = 0; i < table.size(); ++i) {
            loomora::path::PreviewPoint at;
            at.x = table.x[i];
            at.y = table.y[i];
            at.radius = table.diameter[i] / 2.0;
            h->nails[table.id[i]] = at;
        }
        *job = h.release();
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

void loomora_path_job_free(loomora_path_job *job) { delete job; }

int32_t loomora_path_job_advance(loomora_path_job *job, uint32_t max_lines, loomora_progress_fn cb, void *user) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        return job->job->advance(max_lines, cb != nullptr ? cb : no_progress, user);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_path_job_progress(const loomora_path_job *job, loomora_path_progress *out) {
    if (job == nullptr || out == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        const loomora::path::JobProgress p = job->job->progress();
        out->phase = p.phase;
        out->stop_reason = p.stop_reason;
        out->lines = p.lines;
        out->length_mm = p.length_mm;
        out->error_percent = p.error_percent;
        out->level = p.level;
        out->canvas_w = p.canvas_w;
        out->canvas_h = p.canvas_h;
        out->reserved = 0;
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_path_job_step_count(const loomora_path_job *job) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        return static_cast<int64_t>(job->job->step_count());
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_path_job_read_steps(const loomora_path_job *job, uint64_t first, size_t count, loomora_step *out) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        const uint64_t total = job->job->step_count();
        if (first >= total || count == 0)
            return 0;
        const uint64_t available = total - first;
        const std::size_t n = static_cast<std::size_t>(available < count ? available : count);
        if (out == nullptr)
            return static_cast<int64_t>(n);
        std::vector<loomora::path::JobStep> steps(n);
        const std::size_t got = job->job->read_steps(first, n, &steps[0]);
        for (std::size_t i = 0; i < got; ++i) {
            out[i].nail = steps[i].nail;
            out[i].spool_index = steps[i].spool_index;
            out[i].rotation = steps[i].rotation;
            out[i].type = steps[i].type;
            out[i].level = steps[i].level;
            out[i].reserved = 0;
        }
        return static_cast<int64_t>(got);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_path_job_preview(const loomora_path_job *job, uint32_t max_side, uint8_t *rgba, size_t cap,
                                 uint32_t *w, uint32_t *h) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        const loomora::path::PreviewImage image = loomora::path::make_preview(preview_input(*job), max_side);
        if (w != nullptr)
            *w = image.width;
        if (h != nullptr)
            *h = image.height;
        return give_bytes(image.rgba.data(), image.rgba.size(), rgba, cap);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_path_job_thumbnail_png(const loomora_path_job *job, uint8_t *buf, size_t cap) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        const std::vector<std::uint8_t> png = loomora::path::thumbnail_png(preview_input(*job));
        return give_bytes(png.data(), png.size(), buf, cap);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_path_job_canvas_png(const loomora_path_job *job, uint8_t *buf, size_t cap) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        const loomora::path::JobProgress p = job->job->progress();
        const loomora::path::PreviewImage image =
            loomora::path::make_preview_at(preview_input(*job), p.canvas_w, p.canvas_h);
        const std::vector<std::uint8_t> png = loomora::path::encode_png_rgba(image);
        return give_bytes(png.data(), png.size(), buf, cap);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_path_job_settings(const loomora_path_job *job, char *buf, size_t cap) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        return give_text(settings_text(*job), buf, cap);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_path_job_result_json(const loomora_path_job *job, const char *name, const char *created_at, char *buf,
                                     size_t cap, char *msg, size_t msg_cap) {
    if (job == nullptr || name == nullptr || created_at == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        std::string text;
        // A refusal (an invalid name) writes "name: <reason>" to msg; msg may be NULL (the job writes nothing then).
        const int32_t rc = job->job->result_json(name, created_at, &text, msg, msg_cap);
        if (rc != 0)
            return rc;
        return give_text(text, buf, cap);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
