// Path computation, job (spec 006): see job.hpp.
//
// Coordinates: the project is in millimetres, origin at the centre of the frame's bounding box, X right, Y up
// (requirements section 4, FR-015). The canvas rows of canvas.cpp and greedy.cpp grow with Y, so canvas row 0 is the
// bottom of the frame: the target is turned upside down when it is converted to luma, so that its top row lands on
// the last canvas row (research D2).
#include "path/job.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "format/json/json_in.hpp"
#include "format/model/common.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"
#include "image_ops/image_ops.hpp"
#include "jobs/jobs.hpp"
#include "loomora.h"
#include "loomora_image.h"
#include "path/admissibility.hpp"
#include "path/canvas.hpp"
#include "path/geometry.hpp"
#include "path/greedy.hpp"
#include "path/request.hpp"

namespace loomora {
namespace path {

namespace {

namespace json = format::json;

const std::size_t kChunkPairs = 4096; // unordered nail pairs per build_step call (research D6)
const double kAspectTolerance = 0.01; // research D11: the raster and the frame box differ by 1 % at most
const double kMinBlur = 0.01;         // below this blur is off (loomora_image.h)

// The levels from the highest pixel density to the lowest (research D2, D9).
const Resolution kByDensity[3] = {kHighQuality, kStandard, kLowMemory};

void set_message(char *msg, std::size_t cap, const std::string &text) {
    if (msg == nullptr || cap == 0)
        return;
    const std::size_t n = std::min(text.size(), cap - 1);
    std::memcpy(msg, text.data(), n);
    msg[n] = '\0';
}

std::int32_t refuse(char *msg, std::size_t cap, const char *field, const char *text) {
    set_message(msg, cap, std::string(field) + ": " + text);
    return LOOMORA_ERR_INVALID_ITEM;
}

// The image adjustments of compute.json for one image (research D2). An absent member is neutral (blur off below
// 0.01, gamma 1). The threshold step is on only when "threshold" is present: the UI writes it only while the step is
// on (ui/modern/windows-winui3/Prototype/ImageEditPipeline.cs).
struct Adjustments {
    double brightness;
    double contrast;
    double gamma;
    double blur;
    std::int32_t threshold;
    std::uint32_t flags;
    Adjustments() : brightness(0.0), contrast(0.0), gamma(1.0), blur(0.0), threshold(0), flags(0) {}
};

const json::Value *member(const json::Value &object, const char *name) {
    if (!object.IsObject())
        return nullptr;
    json::Value::ConstMemberIterator it = object.FindMember(name);
    return it == object.MemberEnd() ? nullptr : &it->value;
}

double number_of(const json::Value &object, const char *name, double fallback) {
    const json::Value *v = member(object, name);
    return v != nullptr && v->IsNumber() ? v->GetDouble() : fallback;
}

bool flag_of(const json::Value &object, const char *name) {
    const json::Value *v = member(object, name);
    return v != nullptr && v->IsBool() && v->GetBool();
}

// The compute.json entry of the project, checked and normalised by the jobs module (ADR 0029), parsed into doc. The
// reader does not validate this entry, so the job does it here. A FormatError is thrown when the entry is wrong.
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
    format::Report warnings;
    const std::string text = jobs::validate(raw.data(), raw.size(), ids, warnings);
    json::parse_document(text.data(), text.size(), doc, jobs::kEntryName);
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

Adjustments adjustments_of(const json::Document &doc, std::uint32_t image) {
    Adjustments a;
    const json::Value *images = member(doc, "images");
    const json::Value *entry = images != nullptr ? member(*images, json::dec(image).c_str()) : nullptr;
    const json::Value *adj = entry != nullptr ? member(*entry, "adjustments") : nullptr;
    if (adj == nullptr)
        return a;
    a.brightness = number_of(*adj, "brightness", 0.0);
    a.contrast = number_of(*adj, "contrast", 0.0);
    a.gamma = number_of(*adj, "gamma", 1.0);
    a.blur = number_of(*adj, "blur", 0.0);
    if (member(*adj, "threshold") != nullptr) {
        a.threshold = static_cast<std::int32_t>(number_of(*adj, "threshold", 0.0));
        a.flags |= LOOMORA_IMAGE_ADJ_THRESHOLD;
    }
    if (flag_of(*adj, "grayscale"))
        a.flags |= LOOMORA_IMAGE_ADJ_GRAYSCALE;
    if (flag_of(*adj, "invert"))
        a.flags |= LOOMORA_IMAGE_ADJ_INVERT;
    return a;
}

// The outline or an exclusion of the frame, in integer micrometres.
Polygon polygon_um(const format::model::Shape &shape) {
    Polygon out;
    out.reserve(shape.polyline.size());
    for (std::size_t i = 0; i < shape.polyline.size(); ++i) {
        Point p;
        p.x = mm_to_um(shape.polyline[i].x);
        p.y = mm_to_um(shape.polyline[i].y);
        out.push_back(p);
    }
    return out;
}

// The target after the adjustments of compute.json (image_ops, research D2), as luma with the rows turned upside
// down, box-resampled to nx by ny pixels, then converted to the Q16 darkness with the page contrast.
std::vector<std::int64_t> darkness_of_target(const std::uint8_t *rgba, std::uint32_t tw, std::uint32_t th,
                                             const Adjustments &adj, std::uint32_t nx, std::uint32_t ny,
                                             Support support, std::int32_t contrast) {
    const std::size_t bytes = static_cast<std::size_t>(tw) * th * 4;
    std::vector<std::uint8_t> adjusted(bytes);
    std::vector<std::uint8_t> scratch(adj.blur >= kMinBlur ? bytes : 0);
    const std::int64_t rc =
        image_ops::adjust(rgba, static_cast<std::int32_t>(tw), static_cast<std::int32_t>(th), adj.brightness,
                          adj.contrast, adj.gamma, adj.blur, adj.threshold, adj.flags, &adjusted[0], bytes,
                          scratch.empty() ? nullptr : &scratch[0], scratch.size());
    if (rc < 0 || static_cast<std::size_t>(rc) != bytes)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "images: the adjustments cannot be applied to the target");

    std::vector<std::uint8_t> luma(static_cast<std::size_t>(tw) * th);
    for (std::uint32_t y = 0; y < th; ++y) {
        const std::size_t row = static_cast<std::size_t>(th - 1 - y) * tw;
        for (std::uint32_t x = 0; x < tw; ++x) {
            const std::uint8_t *p = &adjusted[(static_cast<std::size_t>(y) * tw + x) * 4];
            luma[row + x] = luma_of(p[0], p[1], p[2]);
        }
    }
    const std::vector<std::uint8_t> small = box_resample(luma, tw, th, nx, ny);
    std::vector<std::int64_t> residual(small.size());
    for (std::size_t i = 0; i < small.size(); ++i)
        residual[i] = contrast_q16(darkness_q16(small[i], support), contrast);
    return residual;
}

// The highest resolution level, not above the requested one, whose canvas fits the available bytes (research D9).
bool choose_level(Resolution requested, std::int64_t width_um, std::int64_t height_um, std::int64_t e_um,
                  std::uint64_t nails, std::uint64_t available, std::uint32_t *level, CanvasSize *size) {
    std::size_t start = 0;
    while (kByDensity[start] != requested)
        ++start;
    for (std::size_t i = start; i < 3; ++i) {
        const CanvasSize c = canvas_size(width_um, height_um, e_um, kByDensity[i]);
        if (Job::estimate_bytes(c.nx, c.ny, nails) <= available) {
            *level = static_cast<std::uint32_t>(kByDensity[i]);
            *size = c;
            return true;
        }
    }
    return false;
}

// The greedy callback of one advance. The search counts the lines of the whole run, so only the lines past those
// already reported are passed on; a non-zero return of cb cancels the run.
struct Forward {
    JobCallback cb;
    void *user;
    std::uint64_t reported;
    std::uint64_t total;
    bool cancelled;
};

int forward_line(void *p, std::size_t lines, std::size_t) {
    Forward *f = static_cast<Forward *>(p);
    if (f->cancelled)
        return 1;
    if (static_cast<std::uint64_t>(lines) > f->reported) {
        f->reported = lines;
        if (f->cb != nullptr && f->cb(f->user, lines, f->total) != 0)
            f->cancelled = true;
    }
    return f->cancelled ? 1 : 0;
}

} // namespace

struct Job::Impl {
    std::uint32_t frame_id;
    std::uint32_t layout_id;
    std::uint32_t image_id;
    std::uint32_t spool_id;
    std::uint64_t line_count;
    std::uint32_t level;
    std::uint32_t canvas_w;
    std::uint32_t canvas_h;
    std::vector<std::uint32_t> nail_ids; // identifier of each nail index
    std::unique_ptr<AdmissibilityTable> table;
    GreedyInput input;                     // canvas, table, nails and string of the run, moved into search at the first run
    std::unique_ptr<GreedySearch> search;  // the run, kept between the advance calls (research D8)
    JobSource source;
    std::uint32_t phase;
    std::uint32_t stop_reason;
    std::uint64_t lines;
    double length_um;
    double error_percent;
    std::vector<JobStep> steps;

    Impl()
        : frame_id(0), layout_id(0), image_id(0), spool_id(0), line_count(0), level(0), canvas_w(0), canvas_h(0),
          phase(kJobPrepare), stop_reason(0), lines(0), length_um(0.0), error_percent(100.0) {
        input.admissibility = nullptr;
        input.string_diameter = 0;
        input.transparency = 0;
        input.start_nail = 0;
        input.max_length = 0;
        input.error_threshold_percent = 0.0;
        source.spool_diameter_mm = 0.0;
        source.min_distance_mm = 0.0;
        source.string_diameter_mm = 0.0;
    }
};

Job::Job() : impl_(new Impl()) {}

Job::~Job() {}

std::int32_t Job::create(const format::ProjectReader &project, const char *json, std::size_t len,
                         const std::uint8_t *target, std::uint32_t tw, std::uint32_t th,
                         std::uint64_t available_bytes, std::unique_ptr<Job> *out, char *msg, std::size_t cap) {
    if (out == nullptr)
        return LOOMORA_ERR_INVALID;
    out->reset();
    try {
        std::unique_ptr<Job> job(new Job());
        Impl &s = *job->impl_;
        Request rq;
        const std::int32_t parsed = parse_request(json, len, &rq, msg, cap);
        if (parsed != 0)
            return parsed;
        s.frame_id = rq.frame;
        s.layout_id = rq.layout;
        s.image_id = rq.image;
        s.spool_id = rq.spool;
        s.line_count = rq.line_count;

        // The project items the request names (data-model, validation rules).
        const format::FrameRecord *frame = project.frame(rq.frame);
        if (frame == nullptr)
            return refuse(msg, cap, "frame", "no such frame in the project");
        if (frame->frame.kind != format::model::kFrame2D)
            return refuse(msg, cap, "frame", "a 2D frame is required");
        const format::LayoutRecord *layout = project.layout(rq.layout);
        if (layout == nullptr || layout->layout.frame != rq.frame)
            return refuse(msg, cap, "layout", "no such layout of the frame");
        const format::ImageRecord *image = project.image(rq.image);
        if (image == nullptr)
            return refuse(msg, cap, "image", "no such image in the project");
        if (!image->image.has_target)
            return refuse(msg, cap, "image", "the image has no target");
        const format::SpoolRecord *spool = project.spool(rq.spool);
        if (spool == nullptr)
            return refuse(msg, cap, "spools", "no such spool in the project");

        // The target raster: present, and its aspect ratio within 1 % of the frame box (research D11).
        if (target == nullptr || tw == 0 || th == 0)
            return refuse(msg, cap, "target", "no picture");
        const double frame_ratio = frame->frame.width_mm / frame->frame.height_mm;
        const double target_ratio = static_cast<double>(tw) / static_cast<double>(th);
        if (std::fabs(target_ratio - frame_ratio) > kAspectTolerance * frame_ratio)
            return refuse(msg, cap, "target", "the aspect ratio differs from the frame box by more than 1 %");

        // The nails of the layout and the start nail (an index in the table, an identifier in the steps).
        format::model::NailTable nails_table;
        project.load_nails(rq.layout, nails_table);
        if (nails_table.size() < 2)
            return refuse(msg, cap, "layout", "at least 2 nails are needed");
        std::size_t start = 0;
        if (rq.has_start_nail) {
            bool found = false;
            for (std::size_t i = 0; i < nails_table.size() && !found; ++i) {
                if (nails_table.id[i] == rq.start_nail) {
                    start = i;
                    found = true;
                }
            }
            if (!found)
                return refuse(msg, cap, "start_nail", "no such nail in the layout");
        }

        // compute.json: the minimum step of the layout and the image adjustments.
        json::Document compute;
        read_compute(project, compute);
        const double min_distance_mm = min_distance_of(compute, rq.layout);
        const Adjustments adjustments = adjustments_of(compute, rq.image);

        // The string and the spool values: the request's members win, the spool's are the defaults.
        const double diameter_mm = rq.has_string_diameter ? rq.string_diameter_mm : spool->spool.diameter_mm;
        const std::int64_t e_um = mm_to_um(diameter_mm);
        if (e_um < 1)
            return refuse(msg, cap, "string_diameter_mm", "the string diameter is too small");
        const double transparency = rq.has_transparency ? rq.transparency : spool->spool.opacity;
        const std::int64_t alpha = static_cast<std::int64_t>(std::floor(transparency * 65536.0 + 0.5));
        double max_length_mm = rq.max_length_m * 1000.0;
        if (spool->spool.has_available_length && spool->spool.available_length_mm < max_length_mm)
            max_length_mm = spool->spool.available_length_mm;
        const std::int64_t max_length_um = mm_to_um(max_length_mm);

        // The canvas at the level used (research D2, D9) and the mask of the region.
        const std::int64_t width_um = mm_to_um(frame->frame.width_mm);
        const std::int64_t height_um = mm_to_um(frame->frame.height_mm);
        std::uint32_t level = 0;
        CanvasSize size;
        if (!choose_level(rq.resolution, width_um, height_um, e_um, nails_table.size(), available_bytes, &level,
                          &size))
            return refuse(msg, cap, "resolution", "the canvas does not fit the available memory");
        const std::int64_t origin_x = -(width_um / 2);
        const std::int64_t origin_y = -(height_um / 2);

        RegionGeometry region;
        region.outline = polygon_um(frame->frame.outline);
        for (std::size_t i = 0; i < frame->frame.exclusions.size(); ++i)
            region.exclusions.push_back(polygon_um(frame->frame.exclusions[i]));
        const Region allowed = allowed_region(region.outline, region.exclusions);
        Grid grid;
        grid.left_um = origin_x;
        grid.top_um = origin_y;
        grid.pixel_um = size.pixel_um;
        grid.nx = size.nx;
        grid.ny = size.ny;
        const std::vector<bool> inside = region_mask(allowed, grid);

        GreedyCanvas &canvas = s.input.canvas;
        canvas.width = size.nx;
        canvas.height = size.ny;
        canvas.pixel_um = size.pixel_um;
        canvas.origin_x = origin_x;
        canvas.origin_y = origin_y;
        canvas.mask.resize(inside.size());
        for (std::size_t p = 0; p < inside.size(); ++p)
            canvas.mask[p] = inside[p] ? 1 : 0;
        canvas.residual = darkness_of_target(target, tw, th, adjustments, size.nx, size.ny,
                                             support_of(frame->frame.background),
                                             static_cast<std::int32_t>(std::floor(rq.contrast + 0.5)));

        // The nails in micrometres: the admissibility input (research D6) and the run input (research D7).
        std::vector<NailGeometry> nails;
        nails.reserve(nails_table.size());
        s.nail_ids.reserve(nails_table.size());
        for (std::size_t i = 0; i < nails_table.size(); ++i) {
            NailGeometry n;
            n.centre.x = mm_to_um(nails_table.x[i]);
            n.centre.y = mm_to_um(nails_table.y[i]);
            n.radius = mm_to_um(nails_table.diameter[i] / 2.0);
            nails.push_back(n);
            s.nail_ids.push_back(nails_table.id[i]);
        }
        AdmissibilityInput admissibility;
        admissibility.region = region;
        admissibility.nails = nails;
        admissibility.string_diameter = e_um;
        admissibility.min_step = mm_to_um(min_distance_mm);
        s.table.reset(new AdmissibilityTable(admissibility));

        s.input.nails = nails;
        s.input.string_diameter = e_um;
        s.input.transparency = alpha;
        s.input.admissibility = s.table.get();
        s.input.start_nail = start;
        s.input.max_length = max_length_um;
        s.input.error_threshold_percent = rq.error_threshold_pct;

        s.level = level;
        s.canvas_w = static_cast<std::uint32_t>(size.nx);
        s.canvas_h = static_cast<std::uint32_t>(size.ny);
        s.source.spool_color = spool->spool.color;
        s.source.spool_diameter_mm = spool->spool.diameter_mm;
        s.source.min_distance_mm = min_distance_mm;
        s.source.string_diameter_mm = diameter_mm;

        *out = std::move(job);
        return 0;
    } catch (const format::FormatError &e) {
        set_message(msg, cap, e.what());
        return e.code();
    } catch (const std::bad_alloc &) {
        return LOOMORA_ERR_NO_MEMORY;
    } catch (...) {
        return LOOMORA_ERR_INTERNAL;
    }
}

std::int32_t Job::advance(std::uint32_t max_lines, JobCallback cb, void *user) {
    Impl &s = *impl_;
    if (max_lines == 0 || s.phase == kJobFinished || s.phase == kJobStopped)
        return 0;
    try {
        // Prepare (research D6): one bounded chunk of the admissibility table per call. The lines wait until the table
        // is complete, and no callback is called before.
        if (!s.table->complete()) {
            s.table->build_step(kChunkPairs);
            if (!s.table->complete()) {
                s.phase = kJobPrepare;
                return 0;
            }
        }
        if (!s.search)
            s.search.reset(new GreedySearch(std::move(s.input)));
        s.phase = kJobRun;

        // Run: only the lines this call needs are drawn, the search keeps the state of the previous calls.
        const std::uint64_t target = std::min(s.line_count, s.lines + static_cast<std::uint64_t>(max_lines));
        Forward forward;
        forward.cb = cb;
        forward.user = user;
        forward.reported = s.lines;
        forward.total = s.line_count;
        forward.cancelled = false;
        const StopReason stop = s.search->run(static_cast<std::size_t>(target), &forward_line, &forward);

        s.lines = s.search->lines();
        s.length_um = s.search->length_um();
        s.error_percent = s.search->error_percent();
        // The records of the lines drawn by this call (the start record is written with the first line, so the
        // records of a job with no line are none).
        if (s.lines > 0) {
            const std::vector<GreedyStep> &records = s.search->steps();
            for (std::size_t i = s.steps.size(); i < records.size(); ++i) {
                JobStep st;
                st.nail = s.nail_ids[records[i].nail];
                st.spool_index = 0;
                st.rotation = static_cast<std::uint8_t>(records[i].winding);
                st.type = records[i].kind == kStepStart ? 1 : 0;
                st.level = 0;
                s.steps.push_back(st);
            }
        }

        if (forward.cancelled || stop == kStopUser) {
            s.phase = kJobStopped;
            s.stop_reason = 5;
            return LOOMORA_ERR_CANCELLED;
        }
        if (stop == kStopLineLimit && target < s.line_count) {
            s.phase = kJobRun; // the budget of this call is used up, the computation goes on
            s.stop_reason = 0;
        } else {
            s.phase = kJobFinished;
            s.stop_reason = static_cast<std::uint32_t>(stop);
        }
        return 0;
    } catch (const std::bad_alloc &) {
        // The search or the table may be partly updated: the job stops at the progress and the steps of the last
        // complete call, and computes no further line.
        s.phase = kJobStopped;
        return LOOMORA_ERR_NO_MEMORY;
    } catch (...) {
        s.phase = kJobStopped;
        return LOOMORA_ERR_INTERNAL;
    }
}

JobProgress Job::progress() const {
    const Impl &s = *impl_;
    JobProgress p;
    p.phase = s.phase;
    p.stop_reason = s.stop_reason;
    p.lines = s.lines;
    p.length_mm = s.length_um / 1000.0;
    p.error_percent = s.error_percent;
    p.level = s.level;
    p.canvas_w = s.canvas_w;
    p.canvas_h = s.canvas_h;
    return p;
}

const JobSource &Job::source() const { return impl_->source; }

std::uint64_t Job::step_count() const { return static_cast<std::uint64_t>(impl_->steps.size()); }

std::size_t Job::read_steps(std::uint64_t first, std::size_t count, JobStep *out) const {
    const std::vector<JobStep> &steps = impl_->steps;
    if (first >= steps.size() || out == nullptr)
        return 0;
    const std::size_t n = std::min(count, steps.size() - static_cast<std::size_t>(first));
    for (std::size_t i = 0; i < n; ++i)
        out[i] = steps[static_cast<std::size_t>(first) + i];
    return n;
}

std::int32_t Job::result_json(const std::string &name, const std::string &created_at, std::string *out, char *msg,
                              std::size_t cap) const {
    const Impl &s = *impl_;
    if (out == nullptr)
        return LOOMORA_ERR_INVALID;
    if (name.empty() || name.size() > 256)
        return refuse(msg, cap, "name", "the name must have 1 to 256 bytes");
    if (s.phase != kJobFinished && s.phase != kJobStopped)
        return refuse(msg, cap, "phase", "the computation is not finished");
    if (s.lines == 0)
        return refuse(msg, cap, "lines", "a computation with no line cannot be saved");

    // research D10: the length used, rounded up to the millimetre (the length is a whole number of micrometres).
    const std::uint64_t length_mm = (static_cast<std::uint64_t>(s.length_um) + 999) / 1000;
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    w.StartObject();
    w.Key("name");
    w.String(name.c_str(), static_cast<rapidjson::SizeType>(name.size()));
    w.Key("created_at");
    w.String(created_at.c_str(), static_cast<rapidjson::SizeType>(created_at.size()));
    w.Key("frame");
    w.Uint(s.frame_id);
    w.Key("layout");
    w.Uint(s.layout_id);
    w.Key("images");
    w.StartArray();
    w.StartObject();
    w.Key("image");
    w.Uint(s.image_id);
    w.EndObject();
    w.EndArray();
    w.Key("spools");
    w.StartArray();
    w.StartObject();
    w.Key("spool");
    w.Uint(s.spool_id);
    w.Key("length_mm");
    w.Uint64(length_mm);
    w.EndObject();
    w.EndArray();
    w.Key("levels");
    w.Bool(false);
    w.EndObject();
    out->assign(buffer.GetString(), buffer.GetSize());
    return 0;
}

std::uint64_t Job::estimate_bytes(std::uint64_t nx, std::uint64_t ny, std::uint64_t nails) {
    const std::uint64_t pixels = nx * ny;
    const std::uint64_t pairs = nails * nails;
    // The residual is an int64 per pixel (GreedyCanvas::residual, Q16 darkness): 8 bytes per pixel. The data model
    // (data-model.md, "Memory estimate") still gives 4.
    return pixels * 8 + pixels / 8 + nx * 4 + pairs * 4 / 8 + pairs * 4 * 12;
}

} // namespace path
} // namespace loomora
