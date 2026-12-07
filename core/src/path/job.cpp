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
#include <ctime>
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
#include "internal/config.hpp"
#include "loomora.h"
#include "loomora_image.h"
#include "path/admissibility.hpp"
#include "path/canvas.hpp"
#include "path/check.hpp"
#include "path/geometry.hpp"
#include "path/gpu/engine_choice.hpp"
#include "path/gpu/gpu_runtime.hpp"
#include "path/gpu/gpu_search.hpp"
#include "path/greedy.hpp"
#include "path/line_search.hpp"
#include "path/request.hpp"

namespace loomora {
namespace path {

namespace {

namespace json = format::json;

const std::size_t kChunkPairs = 4096; // unordered nail pairs per build_step call (research D6)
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

// The pairing of the request (spec 010, FR-021): the token of the member "pairing", greedy_local when it is absent.
// The text has already been parsed by parse_request, so it is a JSON object. A value that is not "greedy_local" or
// "exact" is refused with the field "pairing". Returns 0 and *out, or LOOMORA_ERR_INVALID_ITEM with msg.
std::int32_t pairing_of_request(const char *text, std::size_t len, Pairing *out, char *msg, std::size_t cap) {
    *out = kPairingGreedyLocal;
    json::Document doc;
    json::parse_document(text, len, doc, "request");
    if (!doc.IsObject())
        return 0;
    json::Value::ConstMemberIterator it = doc.FindMember("pairing");
    if (it == doc.MemberEnd())
        return 0;
    if (it->value.IsString()) {
        const char *token = it->value.GetString();
        if (std::strcmp(token, "greedy_local") == 0)
            return 0;
        if (std::strcmp(token, "exact") == 0) {
            *out = kPairingExact;
            return 0;
        }
    }
    return refuse(msg, cap, "pairing", "must be greedy_local or exact");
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
    bool solid; // the picture type is solid_shapes (the layer model, canvas.hpp); a photograph otherwise
    Adjustments() : brightness(0.0), contrast(0.0), gamma(1.0), blur(0.0), threshold(0), flags(0), solid(false) {}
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

// The entry `id` of the section `section` ("images" or "compositions") of compute.json, or null.
const json::Value *entry_of(const json::Document &doc, const char *section, std::uint32_t id) {
    const json::Value *list = member(doc, section);
    return list != nullptr ? member(*list, json::dec(id).c_str()) : nullptr;
}

// The adjustments object `adj` of compute.json (null: none), as the job applies them (research D2,
// D5).
Adjustments adjustments_of(const json::Value *adj) {
    Adjustments a;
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
    // The picture type of the adjustments (the Compute path takes it from the composition's picture). Only a solid
    // shape takes the solid rule; an absent type or a photograph takes the photograph rule.
    const json::Value *type = member(*adj, "type");
    a.solid = type != nullptr && type->IsString() && std::strcmp(type->GetString(), "solid_shapes") == 0;
    return a;
}

// The snapshot of the composition of the job, as JSON text (FR-030, data-model.md "Result"):
// {id, offset, geometry, adjustments}. The geometry and the adjustments are copied as they are in
// compute.json when the job is created, so a later edit of the composition does not change the
// result.
std::string composition_snapshot_of(const Checked &c) {
    const json::Value *entry = entry_of(c.compute, "compositions", c.composition);
    const json::Value *geometry = entry != nullptr ? member(*entry, "geometry") : nullptr;
    const json::Value *adjustments = entry != nullptr ? member(*entry, "adjustments") : nullptr;
    if (geometry == nullptr || adjustments == nullptr)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                  "composition: the geometry or the adjustments are missing");
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    w.StartObject();
    w.Key("id");
    w.Uint(c.composition);
    w.Key("offset");
    w.StartObject();
    w.Key("x");
    w.Double(c.offset_x_mm);
    w.Key("y");
    w.Double(c.offset_y_mm);
    w.EndObject();
    w.Key("geometry");
    geometry->Accept(w);
    w.Key("adjustments");
    adjustments->Accept(w);
    w.EndObject();
    return std::string(buffer.GetString(), buffer.GetSize());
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

// The target after the adjustments of compute.json (image_ops, research D2), cut to the window of the frame's
// proportions (frame_window, so that the picture is not stretched), as luma with the rows turned upside down,
// box-resampled to nx by ny pixels, then converted to the Q8 number of string layers each pixel needs at the
// transparency of one layer (canvas.hpp: luma_layers_q8). The page contrast is not part of it.
std::vector<std::int64_t> layers_of_target(const std::uint8_t *rgba, std::uint32_t tw, std::uint32_t th,
                                           const PictureWindow &win, const Adjustments &adj, std::uint32_t nx,
                                           std::uint32_t ny, double transparency) {
    const std::size_t bytes = static_cast<std::size_t>(tw) * th * 4;
    std::vector<std::uint8_t> adjusted(bytes);
    std::vector<std::uint8_t> scratch(adj.blur >= kMinBlur ? bytes : 0);
    const std::int64_t rc =
        image_ops::adjust(rgba, static_cast<std::int32_t>(tw), static_cast<std::int32_t>(th), adj.brightness,
                          adj.contrast, adj.gamma, adj.blur, adj.threshold, adj.flags, &adjusted[0], bytes,
                          scratch.empty() ? nullptr : &scratch[0], scratch.size());
    if (rc < 0 || static_cast<std::size_t>(rc) != bytes)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "images: the adjustments cannot be applied to the target");

    std::vector<std::uint8_t> luma(static_cast<std::size_t>(win.w) * win.h);
    for (std::uint32_t y = 0; y < win.h; ++y) {
        const std::size_t row = static_cast<std::size_t>(win.h - 1 - y) * win.w;
        for (std::uint32_t x = 0; x < win.w; ++x) {
            const std::uint8_t *p = &adjusted[(static_cast<std::size_t>(win.y + y) * tw + win.x + x) * 4];
            luma[row + x] = luma_of(p[0], p[1], p[2]);
        }
    }
    const std::vector<std::uint8_t> small = box_resample(luma, win.w, win.h, nx, ny);
    // One count per adjusted luma (256 integer logarithms), then a lookup for each pixel.
    const std::vector<std::int64_t> table = luma_layers_q8(transparency, adj.solid);
    std::vector<std::int64_t> layers(small.size());
    for (std::size_t i = 0; i < small.size(); ++i)
        layers[i] = table[small[i]];
    return layers;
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

// The capability report of a job without a GPU runtime: the GPU is not available to it.
gpu::CapabilityReport no_runtime_report() {
#if LOOMORA_HAS_GPU_ENGINE
    gpu::CapabilityReport report;
    report.reason = "The job has no GPU runtime.";
    return report;
#else
    return gpu::unusable_report(gpu::UnusableCause::kNoEngineInBuild);
#endif
}

// The report that the engine choice of a request reads: the one of the adapter kind the request asks for. A cpu
// request reads none, so it never starts the runtime.
gpu::CapabilityReport report_of(Engine requested, gpu::AdapterKind kind, gpu::GpuRuntime *runtime) {
    if (requested == kEngineCpu)
        return gpu::CapabilityReport();
    if (runtime == nullptr)
        return no_runtime_report();
    return runtime->capability(kind);
}

// The refusal of a gpu request: "engine: " and the reason (contracts/c-api-path-gpu.md, Request).
std::int32_t refuse_engine(char *msg, std::size_t cap, const gpu::EngineChoice &choice) {
    set_message(msg, cap, "engine: " + choice.reason);
    return choice.refusal == gpu::Refusal::kNoMemory ? LOOMORA_ERR_NO_MEMORY : LOOMORA_ERR_INVALID_ITEM;
}

// The one clock read used when the job has no GPU runtime (clock_for): std::clock in milliseconds, the wall time on
// Windows (the one platform with a GPU engine) and the processor time elsewhere.
std::uint64_t processor_now_ms(void *) {
    const std::uint64_t ticks = static_cast<std::uint64_t>(std::clock());
    return ticks * 1000u / static_cast<std::uint64_t>(CLOCKS_PER_SEC);
}

// The clock that times the advance calls: the runtime's clock, or processor_now_ms when the job has no runtime.
gpu::ClockSeam clock_for(gpu::GpuRuntime *runtime) {
    if (runtime != nullptr)
        return runtime->clock();
    gpu::ClockSeam seam;
    seam.now_ms = &processor_now_ms;
    seam.context = nullptr;
    return seam;
}

// Adds the clock time between its construction and its destruction to a total (the work of one advance call).
class ElapsedTimer {
  public:
    ElapsedTimer(const gpu::ClockSeam &clock, std::uint64_t *total_ms)
        : clock_(clock), total_ms_(total_ms), start_ms_(clock.now_ms(clock.context)) {}
    ~ElapsedTimer() { *total_ms_ += clock_.now_ms(clock_.context) - start_ms_; }
    ElapsedTimer(const ElapsedTimer &) = delete;
    ElapsedTimer &operator=(const ElapsedTimer &) = delete;

  private:
    gpu::ClockSeam clock_;
    std::uint64_t *total_ms_;
    std::uint64_t start_ms_;
};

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
    std::unique_ptr<LineSearch> search;    // the run, kept between the advance calls (research D8)
    JobSource source;
    JobVector vector_input;               // the layout motif and the pairing (spec 010), set at creation
    std::uint32_t phase;
    std::uint32_t stop_reason;
    std::uint64_t lines;
    double length_um;
    double error_percent;
    std::vector<JobStep> steps;
    std::string composition_snapshot; // the composition snapshot, empty without a composition
    gpu::GpuRuntime *runtime;         // the GPU runtime of the job, null when it has none. The GPU search keeps it
    gpu::AdapterKind adapter_kind;    // the adapter of the GPU search (the request's gpu_adapter)
    gpu::ClockSeam clock;             // times the advance calls
    JobEngine engine;                 // the engine information. Its elapsed_ms and batches grow through advance
    const gpu::GpuSearch *gpu_search; // the search when the engine used is the GPU (owned by search), else null

    Impl()
        : frame_id(0), layout_id(0), image_id(0), spool_id(0), line_count(0), level(0), canvas_w(0), canvas_h(0),
          phase(kJobPrepare), stop_reason(0), lines(0), length_um(0.0), error_percent(100.0),
          runtime(nullptr), adapter_kind(gpu::AdapterKind::kHardware), clock(clock_for(nullptr)),
          gpu_search(nullptr) {
        input.admissibility = nullptr;
        input.string_diameter = 0;
        input.transparency = 0.0;
        input.start_nail = 0;
        input.max_length = 0;
        input.error_threshold_percent = 0.0;
        source.spool_diameter_mm = 0.0;
        source.min_distance_mm = 0.0;
        source.string_diameter_mm = 0.0;
        engine.requested = kEngineAuto;
        engine.used = kEngineUsedCpu;
        engine.adapter_kind = kGpuAdapterHardware;
        engine.elapsed_ms = 0;
        engine.batches = 0;
    }
};

Job::Job() : impl_(new Impl()) {}

Job::~Job() {}

std::int32_t Job::create(const format::ProjectReader &project, const char *json, std::size_t len,
                         const std::uint8_t *target, std::uint32_t tw, std::uint32_t th,
                         std::uint64_t available_bytes, std::unique_ptr<Job> *out, char *msg, std::size_t cap,
                         gpu::GpuRuntime *runtime) {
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
        s.spool_id = rq.spool;
        s.line_count = rq.line_count;
        const std::int32_t paired = pairing_of_request(json, len, &s.vector_input.pairing, msg, cap);
        if (paired != 0)
            return paired;

        // The target raster (research D11), then the rules of the request that need the project (check.hpp), shared
        // with loomora_path_validate.
        if (target == nullptr || tw == 0 || th == 0)
            return refuse(msg, cap, "target", "no picture");
        Checked checked;
        const std::int32_t checked_rc = check_project(project, rq, &checked, msg, cap);
        if (checked_rc != 0)
            return checked_rc;
        // The ids of the job: the request's, or the composition's (research D8).
        s.frame_id = checked.frame;
        s.layout_id = checked.layout;
        s.image_id = checked.image;
        const format::FrameRecord *frame = project.frame(checked.frame);
        const format::SpoolRecord *spool = project.spool(rq.spool);
        const format::model::NailTable &nails_table = checked.nails;
        const std::size_t start = checked.start;

        // compute.json: the minimum step of the layout and the image adjustments.
        const double min_distance_mm = checked.min_distance_mm;
        // The adjustments of the composition when the request names one, else those of the picture
        // (research D5).
        const json::Value *source =
            checked.has_composition ? entry_of(checked.compute, "compositions", checked.composition)
                                    : entry_of(checked.compute, "images", checked.image);
        const json::Value *adj = source != nullptr ? member(*source, "adjustments") : nullptr;
        const Adjustments adjustments = adjustments_of(adj);

        // The string diameter is the spool's (research D15), checked by check_project (at least 1 micrometre). Every
        // step of the job lies on this spool, so the nail spacing, the admissibility and the canvas use it.
        const double diameter_mm = spool->spool.diameter_mm;
        const std::int64_t e_um = mm_to_um(diameter_mm);
        // The opacity of one layer, the spool's: the same value for the layer counts of the target and for the greedy's
        // transmittance error (clamped to [0.001, 0.999] by the layer model, canvas.hpp).
        const double opacity = spool->spool.opacity;
        double max_length_mm = rq.max_length_m * 1000.0;
        if (spool->spool.has_available_length && spool->spool.available_length_mm < max_length_mm)
            max_length_mm = spool->spool.available_length_mm;
        const std::int64_t max_length_um = mm_to_um(max_length_mm);

        // The canvas at the level used (research D2, D9) and its mask: the frame, within the nail outline.
        const std::int64_t width_um = mm_to_um(frame->frame.width_mm);
        const std::int64_t height_um = mm_to_um(frame->frame.height_mm);
        std::uint32_t level = 0;
        CanvasSize size;
        if (!choose_level(rq.resolution, width_um, height_um, e_um, nails_table.size(), available_bytes, &level,
                          &size))
            return LOOMORA_ERR_NO_MEMORY;

        // The engine used (research D8, D10). The canvas size is known, so a refused gpu request returns before the
        // mask, the canvas and the admissibility table are built. The level above is the same for both engines.
        const std::uint64_t layers = static_cast<std::uint64_t>(max_layers_q8(opacity)) + 1;
        gpu::JobSize engine_size;
        engine_size.width = size.nx;
        engine_size.height = size.ny;
        engine_size.nails = nails_table.size();
        engine_size.lines = rq.line_count;
        engine_size.layers = layers;
        const gpu::AdapterKind kind =
            rq.gpu_adapter == kGpuAdapterSoftware ? gpu::AdapterKind::kSoftware : gpu::AdapterKind::kHardware;
        const gpu::CapabilityReport report = report_of(rq.engine, kind, runtime);
        gpu::EngineQuery query;
        query.requested = rq.engine;
        query.report = report;
        query.size = engine_size;
        query.auto_min_nails = 0; // Auto takes the GPU whenever the report is usable and the job fits (research D8)
        const gpu::EngineChoice choice = gpu::choose_engine(query);
        if (choice.refusal != gpu::Refusal::kNone)
            return refuse_engine(msg, cap, choice);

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
        std::vector<Point> centres;
        centres.reserve(nails_table.size());
        for (std::size_t i = 0; i < nails_table.size(); ++i) {
            const Point centre = {mm_to_um(nails_table.x[i]), mm_to_um(nails_table.y[i])};
            centres.push_back(centre);
        }
        const std::vector<bool> outline = outline_mask(centres, e_um, grid);
        canvas.mask.resize(inside.size());
        for (std::size_t p = 0; p < inside.size(); ++p)
            canvas.mask[p] = (inside[p] && outline[p]) ? 1 : 0;
        const PictureWindow window = frame_window(tw, th, width_um, height_um);
        canvas.residual = layers_of_target(target, tw, th, window, adjustments, size.nx, size.ny, opacity);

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
        s.input.transparency = opacity;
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
        s.engine.requested = rq.engine;
        s.engine.used = choice.used;
        s.engine.adapter = choice.used == kEngineUsedGpu ? report.adapter : std::string();
        s.engine.adapter_kind = rq.gpu_adapter;
        s.engine.reason = choice.reason;
        s.runtime = runtime;
        s.adapter_kind = kind;
        s.clock = clock_for(runtime);

        if (checked.has_composition)
            s.composition_snapshot = composition_snapshot_of(checked);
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
        const ElapsedTimer timer(s.clock, &s.engine.elapsed_ms);
        // Prepare (research D6): one bounded chunk of the admissibility table per call. The lines wait until the table
        // is complete. After each chunk cb is called with 0 lines drawn, so that a stop is seen within one chunk
        // (FR-007); a non-zero return stops the job with the same transition as the run.
        if (!s.table->complete()) {
            s.table->build_step(kChunkPairs);
            if (cb != nullptr && cb(user, 0, s.line_count) != 0) {
                s.phase = kJobStopped;
                s.stop_reason = 5;
                return LOOMORA_ERR_CANCELLED;
            }
            if (!s.table->complete()) {
                s.phase = kJobPrepare;
                return 0;
            }
        }
        if (!s.search)
            start_search();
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
#if LOOMORA_HAS_GPU_ENGINE
        if (s.gpu_search != nullptr)
            s.engine.batches = s.gpu_search->batches();
#endif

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

const JobVector &Job::vector_input() const { return impl_->vector_input; }

JobEngine Job::engine() const { return impl_->engine; }

void Job::start_search() {
    Impl &s = *impl_;
#if LOOMORA_HAS_GPU_ENGINE
    if (s.engine.used == kEngineUsedGpu) {
        std::unique_ptr<gpu::GpuSearch> search(new gpu::GpuSearch(std::move(s.input), s.adapter_kind, *s.runtime));
        s.gpu_search = search.get();
        s.search = std::move(search);
        return;
    }
#endif
    s.search.reset(new GreedySearch(std::move(s.input)));
}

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
    if (!s.composition_snapshot.empty()) {
        w.Key("composition");
        w.RawValue(s.composition_snapshot.data(), s.composition_snapshot.size(),
                   rapidjson::kObjectType);
    }
    w.EndObject();
    out->assign(buffer.GetString(), buffer.GetSize());
    return 0;
}

std::uint64_t Job::estimate_bytes(std::uint64_t nx, std::uint64_t ny, std::uint64_t nails) {
    const std::uint64_t pixels = nx * ny;
    const std::uint64_t pairs = nails * nails;
    // The residual and the target layers are an int64 per pixel each (GreedyCanvas::residual, Q8 layer counts, and the
    // copy of the target kept by the search for the transmittance error): 16 bytes per pixel. The mask is one byte per
    // pixel (data-model.md, "Memory estimate"). A candidate heap entry (greedy_internal.hpp, struct Candidate) is 80
    // bytes, and there are at most 4 heap entries per ordered nail pair.
    return pixels * 16 + pixels + nx * 4 + pairs * 4 / 8 + pairs * 4 * 80;
}

bool Job::choose_level(Resolution requested, std::int64_t width_um, std::int64_t height_um, std::int64_t e_um,
                       std::uint64_t nails, std::uint64_t available, std::uint32_t *level, CanvasSize *size) {
    std::size_t start = 0;
    while (kByDensity[start] != requested)
        ++start;
    for (std::size_t i = start; i < 3; ++i) {
        const CanvasSize c = canvas_size(width_um, height_um, e_um, kByDensity[i]);
        if (estimate_bytes(c.nx, c.ny, nails) <= available) {
            *level = static_cast<std::uint32_t>(kByDensity[i]);
            *size = c;
            return true;
        }
    }
    return false;
}

} // namespace path
} // namespace loomora
