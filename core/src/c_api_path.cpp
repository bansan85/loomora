// C binding of the path computation module (loomora_path.h, contracts/c-api-path.md, the US1 subset of T053). Every
// entry point wraps its body in try / catch (...) and maps the exception with format::code_of_current_exception
// (std::bad_alloc to LOOMORA_ERR_NO_MEMORY, a FormatError to its code, anything else to LOOMORA_ERR_INTERNAL), so no
// exception crosses a function declared here and no C++ type appears in a signature.
//
// The job (path/job.hpp) does not expose the request, the nail positions or the frame box, which the settings object
// (research D14) and the drawing need. The handle keeps them, copied at create from the project, so the project can be
// closed after create (contract, Conventions). The drawing itself is path/preview.hpp and path/png.hpp.
#include "../include/loomora.h"

#include <algorithm>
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

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "c_api_project_reader_handle.hpp"
#include "format/model/common.hpp"
#include "format/model/layout.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"
#include "placement/motif.hpp"
#include "path/canvas.hpp"
#include "path/check.hpp"
#include "path/geometry.hpp"
#include "path/gpu/engine_choice.hpp"
#include "path/gpu/gpu_capability.hpp"
#include "path/gpu/gpu_runtime.hpp"
#include "path/job.hpp"
#include "path/png.hpp"
#include "path/preview.hpp"
#include "path/request.hpp"

// windows.h follows the project headers, as in gpu_runtime.cpp. NOMINMAX keeps min and max out of the file.
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <mutex>
#endif

// The handle of a job: the job, and what the C layer keeps of the request and of the project (copied at create).
struct loomora_path_job {
    std::unique_ptr<loomora::path::Job> job;
    loomora::path::Request request;                              // the request as parsed at create (D14)
    bool vector_mode;                                            // the request names "mode":"vector" (spec 010)
    std::uint32_t start_nail = 0; // the request's start nail, else the first nail
    double frame_half_width_mm;                                  // the frame box, centre at the origin
    double frame_half_height_mm;
    double opacity;                                              // the spool's opacity (D15)
    std::uint8_t spool_rgb[3];                                   // the colour of the spool
    std::uint8_t background_rgb[3];                              // the support colour: the paper of the drawing
    std::map<std::uint32_t, loomora::path::PreviewPoint> nails;  // nail id to position in mm
    std::vector<loomora::path::PreviewPoint> layout_nails;       // the nails of the layout in table order, in mm
    double added_nail_radius_mm;                                 // the radius of the nails a vector run added
};

namespace {

namespace placement = loomora::placement;

// Values of the settings object that the tree does not define yet: no backend version macro exists, and the Clipper2
// submodule is not pinned (tasks T023). They are replaced when those values exist.
const char kBackendVersion[] = "unversioned";
const char kClipper2Commit[] = "3adb5de970b7e08e56ea761c7a48496ad33c9aae";
const char kAlgorithm[] = "greedy-line-search";
// The mode tokens of a result: a photographic result is "photo" and a vector result is "vector" (spec 010,
// contracts/vector-run.md section 3). They are the tokens of the member "mode" of the request.
const char kModePhoto[] = "photo";
const char kModeVector[] = "vector";

// True when the request text names the mode "vector". The text has already been parsed by parse_request, so a text
// that does not parse as an object reads as photographic. `text` is NUL-terminated.
bool is_vector_request(const char *text) {
    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseIterativeFlag>(text);
    if (doc.HasParseError() || !doc.IsObject())
        return false;
    rapidjson::Value::ConstMemberIterator it = doc.FindMember("mode");
    return it != doc.MemberEnd() && it->value.IsString() && std::strcmp(it->value.GetString(), kModeVector) == 0;
}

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
    static const char *const names[] = {"none", "line_limit", "length_limit", "error_threshold", "no_improvement", "user",
                                           "pattern_complete"};
    return names[reason < 7 ? reason : 0];
}

// The engine requested, as the request and the engine information name it (contract, Request and Engine of a job).
const char *requested_engine_name(loomora::path::Engine engine) {
    switch (engine) {
    case loomora::path::kEngineCpu:
        return "cpu";
    case loomora::path::kEngineGpu:
        return "gpu";
    default:
        return "auto";
    }
}

// The engine used by a job: "cpu" or "gpu", never "auto".
const char *used_engine_name(loomora::path::EngineUsed used) {
    return used == loomora::path::kEngineUsedGpu ? "gpu" : "cpu";
}

// The adapter kind of a GPU run: "hardware" or "software" (gpu_adapter in the request).
const char *gpu_adapter_name(loomora::path::GpuAdapter adapter) {
    return adapter == loomora::path::kGpuAdapterSoftware ? "software" : "hardware";
}

// The lock of the report cache: a critical section on Windows, because <mutex> does not compile on the MinGW-w64 win32
// model below Vista (the Windows 2000 floor). A std::mutex elsewhere.
#if defined(_WIN32)
class ReportLock {
public:
    ReportLock() { InitializeCriticalSection(&section_); }
    ~ReportLock() { DeleteCriticalSection(&section_); }
    ReportLock(const ReportLock &) = delete;
    ReportLock &operator=(const ReportLock &) = delete;

    // Holds the lock until the guard is destroyed.
    class Guard {
    public:
        explicit Guard(const ReportLock &lock) : section_(&lock.section_) { EnterCriticalSection(section_); }
        ~Guard() { LeaveCriticalSection(section_); }
        Guard(const Guard &) = delete;
        Guard &operator=(const Guard &) = delete;

    private:
        CRITICAL_SECTION *section_;
    };

private:
    mutable CRITICAL_SECTION section_;
};
#else
class ReportLock {
public:
    // Holds the lock until the guard is destroyed.
    class Guard {
    public:
        explicit Guard(const ReportLock &lock) : guard_(lock.mutex_) {}

    private:
        std::lock_guard<std::mutex> guard_;
    };

private:
    mutable std::mutex mutex_;
};
#endif

// The capability reports read by loomora_path_gpu_info, one per adapter kind. validate and job create read them and
// never start the runtime (contract, Request). GpuRuntime does not offer a read of its cache, so the C layer keeps
// these copies. A kind stays unknown until gpu_info stores its report, and gpu_info reads the hardware adapter only.
class KnownReport {
public:
    KnownReport() = default;
    KnownReport(const KnownReport &) = delete;
    KnownReport &operator=(const KnownReport &) = delete;

    void store(loomora::path::gpu::AdapterKind kind, const loomora::path::gpu::CapabilityReport &report) {
        ReportLock::Guard lock(mutex_);
        reports_[slot_of(kind)] = report;
        known_[slot_of(kind)] = true;
    }

    // Copies the stored report of kind into *out. Returns false when no report of kind was stored yet.
    bool load(loomora::path::gpu::AdapterKind kind, loomora::path::gpu::CapabilityReport *out) const {
        ReportLock::Guard lock(mutex_);
        const std::size_t slot = slot_of(kind);
        if (known_[slot])
            *out = reports_[slot];
        return known_[slot];
    }

private:
    // 0 for the hardware adapter, 1 for WARP.
    static std::size_t slot_of(loomora::path::gpu::AdapterKind kind) {
        return kind == loomora::path::gpu::AdapterKind::kSoftware ? 1 : 0;
    }

    mutable ReportLock mutex_;
    bool known_[2] = {false, false};
    loomora::path::gpu::CapabilityReport reports_[2];
};

// The adapter kind named by the gpu_adapter member of a request.
loomora::path::gpu::AdapterKind adapter_kind_of(loomora::path::GpuAdapter adapter) {
    return adapter == loomora::path::kGpuAdapterSoftware ? loomora::path::gpu::AdapterKind::kSoftware
                                                         : loomora::path::gpu::AdapterKind::kHardware;
}

KnownReport &known_report() {
    static KnownReport known;
    return known;
}

// The GPU runtime of the process (research D8): one per process, with the system loader and the system clock. It is
// created at its first use. The jobs that hold its devices are freed before the process exits.
loomora::path::gpu::GpuRuntime &gpu_runtime() {
    static loomora::path::gpu::GpuRuntime runtime(loomora::path::gpu::system_loader_table(),
                                                  loomora::path::gpu::system_clock());
    return runtime;
}

// Copies text to msg (cap bytes, NUL-terminated), cut to fit. Writes nothing when msg is NULL or cap is 0.
void write_message(const std::string &text, char *msg, std::size_t cap) {
    if (msg == nullptr || cap == 0)
        return;
    const std::size_t n = text.size() < cap - 1 ? text.size() : cap - 1;
    std::memcpy(msg, text.data(), n);
    msg[n] = '\0';
}

// ---- the refusals of a vector run that need the project (spec 010, data-model.md section 3) ----

// Writes a refusal of a vector request to msg as {"status":"refused","code":"<token>","reason":"<text>"}, the shape of
// the Compute nails refusal (contracts/motif-layout.md section 3), and returns LOOMORA_ERR_INVALID_ITEM. Only the codes
// of the closed list of motif.hpp reach it. msg may be NULL.
int32_t refuse_vector(placement::RefusalCode code, const std::string &reason, char *msg, std::size_t cap) {
    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    w.StartObject();
    w.Key("status");
    w.String("refused");
    w.Key("code");
    w.String(placement::refusal_token(code));
    w.Key("reason");
    w.String(reason.c_str(), static_cast<rapidjson::SizeType>(reason.size()));
    w.EndObject();
    write_message(std::string(out.GetString(), out.GetSize()), msg, cap);
    return LOOMORA_ERR_INVALID_ITEM;
}

// The same, for a refusal that a shared check of motif.hpp filled in.
int32_t refuse_vector(const placement::Refusal &refusal, char *msg, std::size_t cap) {
    return refuse_vector(refusal.code, refusal.reason, msg, cap);
}

// The token of the pattern of a motif, as the layout and the request name it.
const char *motif_token(placement::MotifPattern pattern) {
    switch (pattern) {
    case placement::MotifPattern::kHatching:
        return "hatching";
    case placement::MotifPattern::kTriangulation:
        return "triangulation";
    case placement::MotifPattern::kPolygonalPatterns:
        return "polygonal_patterns";
    case placement::MotifPattern::kEulerianPath:
        return "eulerian_path";
    }
    return "";
}

// The member `name` of a JSON object, or null when the value is not an object or has no such member.
const rapidjson::Value *member_of(const rapidjson::Value &object, const char *name) {
    if (!object.IsObject())
        return nullptr;
    rapidjson::Value::ConstMemberIterator it = object.FindMember(name);
    return it == object.MemberEnd() ? nullptr : &it->value;
}

// The fill pattern of a vector request and its motif. *token is the fill_pattern. *has_motif is false for the Eulerian
// path, which has no motif, and *motif is then left unchanged. For the other patterns the motif is read by parse_motif
// from the object of the pattern, as the request parser reads it, so there is one set of rules. parse_request has
// already checked the values, so a refusal here is not expected. Returns false and sets *refusal when it happens.
bool run_motif_of(const char *text, std::string *token, bool *has_motif, placement::Motif *motif,
                  placement::Refusal *refusal) {
    token->clear();
    *has_motif = false;
    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseIterativeFlag>(text);
    if (doc.HasParseError() || !doc.IsObject())
        return true;
    const rapidjson::Value *fill = member_of(doc, "fill_pattern");
    if (fill == nullptr || !fill->IsString())
        return true;
    *token = std::string(fill->GetString(), fill->GetStringLength());
    if (*token == "eulerian_path")
        return true;
    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    w.StartObject();
    w.Key("pattern");
    w.String(token->c_str(), static_cast<rapidjson::SizeType>(token->size()));
    const rapidjson::Value *object = member_of(doc, token->c_str());
    if (object != nullptr) {
        w.Key(token->c_str(), static_cast<rapidjson::SizeType>(token->size()));
        object->Accept(w);
    }
    w.EndObject();
    if (!placement::parse_motif(std::string(out.GetString(), out.GetSize()), *motif, *refusal))
        return false;
    *has_motif = true;
    return true;
}

// True when the image of the job is of the type solid_shapes: images.<id>.adjustments.type of
// compute.json (ADR 0037). checked.image is the image of the request or of the String. An absent
// type is not solid shapes.
bool image_is_solid(const loomora::path::Checked &checked) {
    const rapidjson::Value *images = member_of(checked.compute, "images");
    const std::string id = loomora::format::json::dec(checked.image);
    const rapidjson::Value *entry = images != nullptr ? member_of(*images, id.c_str()) : nullptr;
    const rapidjson::Value *adjustments = entry != nullptr ? member_of(*entry, "adjustments") : nullptr;
    const rapidjson::Value *type = adjustments != nullptr ? member_of(*adjustments, "type") : nullptr;
    return type != nullptr && type->IsString() && std::strcmp(type->GetString(), "solid_shapes") == 0;
}

// The Maximum number of nails of the job: max_nails of the anchored set of an anchored String
// (ADR 0048, point 8), else layouts.<id>.max_nails. 0 when there is no cap.
std::size_t nail_cap_of(const loomora::path::Checked &checked) {
    const rapidjson::Value *holder = nullptr;
    if (checked.anchored) {
        holder = &checked.anchored_rules;
    } else {
        const rapidjson::Value *layouts = member_of(checked.compute, "layouts");
        const std::string id = loomora::format::json::dec(checked.layout);
        holder = layouts != nullptr ? member_of(*layouts, id.c_str()) : nullptr;
    }
    const rapidjson::Value *cap = holder != nullptr ? member_of(*holder, "max_nails") : nullptr;
    return cap != nullptr && cap->IsUint() ? static_cast<std::size_t>(cap->GetUint()) : 0;
}

// The motif of the anchored set of a checked String, read by parse_motif from the rules of the set.
// *has_motif is false when the set places its nails another way (edge or density): such a set gives
// no vector fill. Returns false with the refusal of parse_motif when the motif of the set does not
// parse.
bool set_motif_of(const loomora::path::Checked &checked, bool *has_motif, placement::Motif *motif,
                  placement::Refusal *refusal) {
    *has_motif = loomora::path::is_motif_placement(checked.anchored_rules);
    if (!*has_motif)
        return true;
    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    const rapidjson::Value *object = member_of(checked.anchored_rules, "motif");
    if (object != nullptr) {
        object->Accept(w);
    } else {
        w.StartObject();
        w.EndObject();
    }
    return placement::parse_motif(std::string(out.GetString(), out.GetSize()), *motif, *refusal);
}

// The checks of a vector request that need the project, in the order of data-model.md section 3:
// V1, the image, V5 and V5b, V6 and the nail cap. The checks of the request alone (the parameters,
// the engine, the pattern token) have run in parse_request, and the checks that read the traced
// shapes of the image run in Job::create. The checks of check_project run first, with the start
// nail left out, so that a missing start nail is the refusal start_nail_missing and not the
// photographic one. On success *checked is what check_project gives, with the start nail found.
// Returns 0, the code of check_project, or LOOMORA_ERR_INVALID_ITEM with the refusal in msg. An
// anchored String runs the motif of its set in place of the motif of a layout.
int32_t check_vector_run(const loomora::format::ProjectReader &reader, const loomora::path::Request &rq,
                         const char *text, loomora::path::Checked *checked, char *msg, std::size_t cap) {
    loomora::path::Request probe = rq;
    probe.has_start_nail = false;
    const int32_t checked_rc = loomora::path::check_project(reader, probe, checked, msg, cap);
    if (checked_rc != 0)
        return checked_rc;
    const loomora::format::SpoolRecord *spool = reader.spool(rq.spool);
    const loomora::format::LayoutRecord *layout =
        checked->anchored ? nullptr : reader.layout(checked->layout);
    if (spool == nullptr || (!checked->anchored && layout == nullptr))
        return LOOMORA_ERR_NOT_FOUND;

    std::string token;
    bool has_run_motif = false;
    placement::Motif run;
    placement::Refusal refusal;
    if (!run_motif_of(text, &token, &has_run_motif, &run, &refusal))
        return refuse_vector(refusal, msg, cap);

    // The motif the run is checked against: the set's for an anchored String (its vector fill is
    // the pattern of that motif), the layout's for a fixed one. A set with no motif gives no vector
    // fill, so the run is refused here.
    placement::Motif set_motif;
    const placement::Motif *stored = nullptr;
    if (checked->anchored) {
        bool set_has_motif = false;
        if (!set_motif_of(*checked, &set_has_motif, &set_motif, &refusal))
            return refuse_vector(refusal, msg, cap);
        if (!set_has_motif)
            return refuse_vector(placement::RefusalCode::kPatternNotVector,
                                 "the String " + loomora::format::json::dec(checked->string_id) +
                                     " has an anchored nail set with no motif (edge or density "
                                     "fill): it gives no vector "
                                     "fill",
                                 msg, cap);
        // The fill of the String is the pattern of its set: another pattern is refused, the
        // parameters are the set's.
        if (token != motif_token(set_motif.pattern))
            return refuse_vector(
                placement::RefusalCode::kMotifOfOtherPattern,
                "fill_pattern: the String " + loomora::format::json::dec(checked->string_id) +
                    " fills with " + token + ", but its anchored nail set has the motif " +
                    motif_token(set_motif.pattern),
                msg, cap);
        stored = &set_motif;
    } else if (layout->layout.has_motif) {
        stored = &layout->layout.motif;
    }

    // V1 at the run: the spool is known here only. The motif drawn is the set's, or the request's
    // for a fixed String.
    const placement::Motif *drawn = checked->anchored ? stored : (has_run_motif ? &run : nullptr);
    if (drawn != nullptr && !placement::check_string_diameter(
                                *drawn, loomora::path::mm_to_um(spool->spool.diameter_mm), refusal))
        return refuse_vector(refusal, msg, cap);

    // The image is solid shapes (FR-013).
    if (!image_is_solid(*checked))
        return refuse_vector(placement::RefusalCode::kNotSolidShapes, "the image is not solid shapes", msg, cap);

    // V5b and V5: a layout that holds a motif accepts its own pattern and parameters only. The
    // Eulerian path has no parameters in the request, so the parameters are compared only for a
    // motif run. An anchored String runs the parameters of its set, so they are not compared with
    // the request.
    if (!checked->anchored && stored != nullptr) {
        if (token != motif_token(stored->pattern)) {
            const std::string asked = checked->has_string
                                          ? "the String " +
                                                loomora::format::json::dec(checked->string_id) +
                                                " fills with "
                                          : "the request fills with ";
            return refuse_vector(placement::RefusalCode::kMotifOfOtherPattern,
                                 "fill_pattern: " + asked + token + ", but the layout " +
                                     loomora::format::json::dec(checked->layout) +
                                     " has the motif " + motif_token(stored->pattern),
                                 msg, cap);
        }
        if (has_run_motif && !placement::check_run_matches(*stored, run, refusal))
            return refuse_vector(refusal, msg, cap);
    }

    // V6: the start nail is the id of a nail of the layout. An id that is not one is refused with the text of the
    // shared check, which refuses a start at or above the nail count of 0.
    if (rq.has_start_nail) {
        bool found = false;
        for (std::size_t i = 0; i < checked->nails.size() && !found; ++i) {
            if (checked->nails.id[i] == rq.start_nail) {
                checked->start = i;
                found = true;
            }
        }
        if (!found && !placement::check_start_nail(rq.start_nail, 0, refusal))
            return refuse_vector(refusal, msg, cap);
    }

    // V3 at the run, the part that is known here: the job's nails alone are above the cap. The nails that the run
    // adds to a contour layout are counted where the run places them.
    const std::size_t nail_cap = nail_cap_of(*checked);
    if (nail_cap != 0 && !placement::check_run_nail_cap(checked->nails.size(), nail_cap, refusal))
        return refuse_vector(refusal, msg, cap);
    return 0;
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

// The nails of a vector run in index order: the nails of the layout, then the nails the run added to a contour layout.
// A vector step names its nail by index, since an added nail has no identifier.
std::vector<loomora::path::PreviewPoint> run_nails_of(const loomora_path_job &h) {
    std::vector<loomora::path::PreviewPoint> nails = h.layout_nails;
    const std::vector<loomora::path::JobAddedNail> added = h.job->added_nails();
    for (std::size_t k = 0; k < added.size(); ++k) {
        if (added[k].index != nails.size())
            throw std::runtime_error("an added nail does not follow the nails of the run");
        loomora::path::PreviewPoint at;
        at.x = added[k].x_mm;
        at.y = added[k].y_mm;
        at.radius = h.added_nail_radius_mm;
        nails.push_back(at);
    }
    return nails;
}

// The position of the nail of step `i`: by index for a vector run, by nail identifier for a photographic one.
loomora::path::PreviewPoint step_nail_of(const loomora_path_job &h,
                                         const std::vector<loomora::path::PreviewPoint> &run_nails,
                                         const loomora::path::JobStep &step, std::uint64_t i) {
    if (h.vector_mode) {
        const std::size_t index = h.job->step_nail_index(i);
        if (index >= run_nails.size())
            throw std::runtime_error("a step names a nail outside the run");
        return run_nails[index];
    }
    const std::map<std::uint32_t, loomora::path::PreviewPoint>::const_iterator it = h.nails.find(step.nail);
    if (it == h.nails.end())
        throw std::runtime_error("a step names a nail outside the layout");
    return it->second;
}

// The input of the drawing: the nail and the rotation of each step, in order, the nails of the run, the string
// diameter, the frame box, the canvas of the job, the spool colour, the support colour and the opacity.
loomora::path::PreviewInput preview_input(const loomora_path_job &h) {
    loomora::path::PreviewInput in;
    const std::vector<loomora::path::JobStep> steps = all_steps(*h.job);
    // The nails of the run: the layout's, and for a vector run the nails it added.
    const std::vector<loomora::path::PreviewPoint> run_nails = h.vector_mode ? run_nails_of(h) : h.layout_nails;
    in.visits.reserve(steps.size());
    for (std::size_t i = 0; i < steps.size(); ++i) {
        loomora::path::PreviewVisit visit;
        visit.nail = step_nail_of(h, run_nails, steps[i], i);
        visit.rotation = static_cast<loomora::path::Rotation>(steps[i].rotation);
        visit.spool = steps[i].spool_index;
        in.visits.push_back(visit);
    }
    in.nails = run_nails;
    in.string_diameter_mm = h.job->source().string_diameter_mm;
    in.half_width_mm = h.frame_half_width_mm;
    in.half_height_mm = h.frame_half_height_mm;
    const loomora::path::JobProgress progress = h.job->progress();
    in.canvas_width = progress.canvas_w;
    in.canvas_height = progress.canvas_h;
    std::memcpy(in.spool_rgb, h.spool_rgb, sizeof in.spool_rgb);
    std::memcpy(in.background_rgb, h.background_rgb, sizeof in.background_rgb);
    in.alpha = h.opacity;
    // Two or more spools: the colour of each, in request order, for the mixed drawing.
    if (h.job->source().spool_colors.size() > 1) {
        for (const std::string &hex : h.job->source().spool_colors) {
            loomora::path::PreviewInk ink = loomora::path::PreviewInk();
            rgb_of(hex, ink.rgb);
            in.inks.push_back(ink);
        }
    }
    return in;
}

// The engine members of the settings object (contract, Result settings): engine used, engine requested, and the adapter
// kind only when the GPU ran. The light copy keeps no settings object, so these members exist in the full profile only.
template <typename Writer>
void write_engine_members(Writer &w, const loomora::path::JobEngine &engine) {
    w.Key("engine");
    w.String(used_engine_name(engine.used));
    w.Key("engine_requested");
    w.String(requested_engine_name(engine.requested));
    if (engine.used == loomora::path::kEngineUsedGpu) {
        w.Key("gpu_adapter");
        w.String(gpu_adapter_name(engine.adapter_kind));
    }
}

// The engine information of a job (contract, Engine of a job), as UTF-8 JSON.
std::string engine_text(const loomora::path::JobEngine &engine) {
    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    w.StartObject();
    w.Key("requested");
    w.String(requested_engine_name(engine.requested));
    w.Key("used");
    w.String(used_engine_name(engine.used));
    w.Key("adapter");
    w.String(engine.adapter.c_str());
    w.Key("reason");
    w.String(engine.reason.c_str());
    w.Key("elapsed_ms");
    w.Uint64(engine.elapsed_ms);
    w.Key("batches");
    w.Uint64(engine.batches);
    w.EndObject();
    return std::string(out.GetString(), out.GetSize());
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
    w.String(h.vector_mode ? kModeVector : kModePhoto);
    write_engine_members(w, job.engine());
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

// What the size of the computation of a request depends on, apart from the resolution level: the frame in micrometres,
// the string diameter in micrometres, the nail count of the job, and the string layers K = max_layers_q8(opacity) + 1
// (data-model, Memory estimate).
struct JobGeometry {
    std::int64_t width_um;
    std::int64_t height_um;
    std::int64_t e_um;
    std::uint64_t nails;
    std::uint64_t layers;
};

// The geometry of the job of `rq` on `checked` (check_project has run). Unknown items are
// LOOMORA_ERR_NOT_FOUND, a frame that is not 2D or a string diameter too small is
// LOOMORA_ERR_INVALID_ITEM. The nails are those of the checks, or the most an anchored String
// places: its cap, bounded by the frame at the minimum distance (Job::placeable_nails), which
// sizes the GPU check.
int32_t job_geometry_of(const loomora::format::ProjectReader &reader,
                        const loomora::path::Request &rq, const loomora::path::Checked &checked,
                        JobGeometry *geometry) {
    const loomora::format::FrameRecord *frame = reader.frame(checked.frame);
    const loomora::format::SpoolRecord *spool = reader.spool(rq.spool);
    if (frame == nullptr || spool == nullptr)
        return LOOMORA_ERR_NOT_FOUND;
    if (frame->frame.kind != loomora::format::model::kFrame2D)
        return LOOMORA_ERR_INVALID_ITEM;
    geometry->e_um = loomora::path::mm_to_um(spool->spool.diameter_mm);
    if (geometry->e_um < 1)
        return LOOMORA_ERR_INVALID_ITEM;
    geometry->width_um = loomora::path::mm_to_um(frame->frame.width_mm);
    geometry->height_um = loomora::path::mm_to_um(frame->frame.height_mm);
    geometry->nails =
        checked.anchored
            ? loomora::path::Job::placeable_nails(nail_cap_of(checked), geometry->width_um,
                                                  geometry->height_um, checked.min_distance_mm)
            : checked.nails.size();
    geometry->layers = static_cast<std::uint64_t>(loomora::path::max_layers_q8(spool->spool.opacity)) + 1u;
    return 0;
}

// The size of the computation of the request on `canvas` (canvas_size, research D9): the canvas pixels, the nail count,
// the line limit and the string layers.
loomora::path::gpu::JobSize job_size_on(const JobGeometry &geometry, const loomora::path::Request &rq,
                                        const loomora::path::CanvasSize &canvas) {
    loomora::path::gpu::JobSize size;
    size.width = canvas.nx;
    size.height = canvas.ny;
    size.nails = geometry.nails;
    size.lines = rq.line_count;
    size.layers = geometry.layers;
    return size;
}

// The size of the computation of the request at one resolution level. Errors are those of job_geometry_of.
int32_t job_size_of(const loomora::format::ProjectReader &reader, const loomora::path::Request &rq,
                    const loomora::path::Checked &checked, int32_t level,
                    loomora::path::gpu::JobSize *size) {
    JobGeometry geometry;
    const int32_t rc = job_geometry_of(reader, rq, checked, &geometry);
    if (rc != 0)
        return rc;
    const loomora::path::CanvasSize canvas =
        loomora::path::canvas_size(geometry.width_um, geometry.height_um, geometry.e_um,
                                   static_cast<loomora::path::Resolution>(level));
    *size = job_size_on(geometry, rq, canvas);
    return 0;
}

// The GPU refusal of a request (contract, Request), with the cached report. A request that does not name the GPU, and a
// request whose report is not cached yet, is accepted. A refusal writes "engine: <reason>" to msg and returns
// LOOMORA_ERR_INVALID_ITEM (report unusable) or LOOMORA_ERR_NO_MEMORY (memory or size). The size is taken at the level
// the job runs at for available_bytes (Job::choose_level). When no level fits the memory, the request is accepted here:
// the memory check refuses it.
int32_t check_gpu_request(const loomora::format::ProjectReader &reader,
                          const loomora::path::Request &rq, const loomora::path::Checked &checked,
                          uint64_t available_bytes, char *msg, std::size_t cap) {
    if (rq.engine != loomora::path::kEngineGpu)
        return 0;
    loomora::path::gpu::CapabilityReport report;
    if (!known_report().load(adapter_kind_of(rq.gpu_adapter), &report))
        return 0;
    JobGeometry geometry;
    const int32_t geometry_rc = job_geometry_of(reader, rq, checked, &geometry);
    if (geometry_rc != 0)
        return geometry_rc;
    std::uint32_t level = 0;
    loomora::path::CanvasSize canvas = loomora::path::CanvasSize();
    if (!loomora::path::Job::choose_level(rq.resolution, geometry.width_um, geometry.height_um, geometry.e_um,
                                          available_bytes, &level, &canvas))
        return 0;
    loomora::path::gpu::EngineQuery query;
    query.requested = rq.engine;
    query.report = report;
    query.size = job_size_on(geometry, rq, canvas);
    query.auto_min_nails = 0;
    const loomora::path::gpu::EngineChoice choice = loomora::path::gpu::choose_engine(query);
    if (choice.refusal == loomora::path::gpu::Refusal::kNone)
        return 0;
    write_message("engine: " + choice.reason, msg, cap);
    return choice.refusal == loomora::path::gpu::Refusal::kNoMemory ? LOOMORA_ERR_NO_MEMORY : LOOMORA_ERR_INVALID_ITEM;
}

// The canvas bytes of the request at one resolution level (contracts/c-api-path.md, Estimate): the size of the
// computation (job_size_of) gives the bytes through Job::estimate_bytes. Errors are those of job_size_of.
int64_t canvas_bytes_of(const loomora::format::ProjectReader &reader,
                        const loomora::path::Request &rq, const loomora::path::Checked &checked,
                        int32_t level) {
    loomora::path::gpu::JobSize size;
    const int32_t rc = job_size_of(reader, rq, checked, level, &size);
    if (rc != 0)
        return rc;
    return static_cast<int64_t>(loomora::path::Job::estimate_bytes(size.width, size.height, size.nails));
}

// The bytes of the request at one resolution level that the job knows before its run (Job::fixed_bytes): the memory
// that validate and create check against the budget. Errors are those of job_size_of.
int64_t fixed_bytes_of(const loomora::format::ProjectReader &reader,
                       const loomora::path::Request &rq, const loomora::path::Checked &checked,
                       int32_t level) {
    loomora::path::gpu::JobSize size;
    const int32_t rc = job_size_of(reader, rq, checked, level, &size);
    if (rc != 0)
        return rc;
    return static_cast<int64_t>(loomora::path::Job::fixed_bytes(size.width, size.height));
}

// The request of a job: its text with the String it names resolved (check.hpp), which the job reads
// as well, and the request parsed from that text. Returns 0, or the refusal code with its message
// in msg.
int32_t request_of(const loomora::format::ProjectReader &reader, const char *request_json,
                   std::string *text, loomora::path::Request *rq, char *msg, std::size_t cap) {
    const int32_t resolved = loomora::path::resolve_string(
        reader, request_json, std::strlen(request_json), text, msg, cap);
    if (resolved != 0)
        return resolved;
    return loomora::path::parse_request(text->data(), text->size(), rq, msg, cap);
}

// Copies the nails that the anchored fill placed into the handle, once the placement step has ended
// (spec 014, research R1): the nails of the run, and the start nail, which is the first placed
// nail. Does nothing while the handle holds nails or the job has placed none.
void sync_placed_nails(loomora_path_job &h) {
    const std::vector<loomora::path::JobNail> &placed = h.job->placed_nails();
    if (placed.empty() || !h.layout_nails.empty())
        return;
    double largest_diameter_mm = 0.0;
    for (std::size_t i = 0; i < placed.size(); ++i) {
        loomora::path::PreviewPoint at;
        at.x = placed[i].x_mm;
        at.y = placed[i].y_mm;
        at.radius = placed[i].diameter_mm / 2.0;
        h.nails[placed[i].id] = at;
        h.layout_nails.push_back(at);
        largest_diameter_mm = std::max(largest_diameter_mm, placed[i].diameter_mm);
    }
    h.start_nail = placed[0].id;
    h.added_nail_radius_mm = largest_diameter_mm / 2.0;
}

} // namespace

extern "C" {

uint32_t loomora_path_api_version(void) { return 2; }

int64_t loomora_path_canvas_bytes(const loomora_project *p, const char *request_json, int32_t level) {
    if (p == nullptr || p->reader == nullptr || request_json == nullptr || level < 0 || level > 2)
        return LOOMORA_ERR_INVALID;
    try {
        char msg[512];
        msg[0] = '\0';
        std::string text;
        loomora::path::Request rq = loomora::path::Request();
        const int32_t parsed = request_of(*p->reader, request_json, &text, &rq, msg, sizeof msg);
        if (parsed != 0)
            return parsed;
        loomora::path::Checked checked;
        const int32_t checked_rc =
            loomora::path::check_project(*p->reader, rq, &checked, msg, sizeof msg);
        if (checked_rc != 0)
            return checked_rc;
        return canvas_bytes_of(*p->reader, rq, checked, level);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_path_validate(const loomora_project *p, const char *request_json, uint64_t available_bytes, char *msg,
                              size_t cap) {
    if (p == nullptr || p->reader == nullptr || request_json == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        // The same checks as Job::create (check.hpp). Then the memory known before the run: the canvas of the lowest
        // level (2, low_memory) must fit available_bytes. The run checks its tables as it goes (Job::advance).
        std::string text;
        loomora::path::Request rq = loomora::path::Request();
        const int32_t parsed = request_of(*p->reader, request_json, &text, &rq, msg, cap);
        if (parsed != 0)
            return parsed;
        // A vector request takes the checks of the vector run, which include those of check_project (spec 010).
        loomora::path::Checked checked;
        const int32_t checked_rc =
            is_vector_request(text.c_str())
                ? check_vector_run(*p->reader, rq, text.c_str(), &checked, msg, cap)
                : loomora::path::check_project(*p->reader, rq, &checked, msg, cap);
        if (checked_rc != 0)
            return checked_rc;
        const int32_t gpu_rc =
            check_gpu_request(*p->reader, rq, checked, available_bytes, msg, cap);
        if (gpu_rc != 0)
            return gpu_rc;
        const int64_t need = fixed_bytes_of(*p->reader, rq, checked, 2);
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
        char msg[512];
        msg[0] = '\0';

        std::string text;
        loomora::path::Request rq = loomora::path::Request();
        const int32_t parsed = request_of(reader, request_json, &text, &rq, msg, sizeof msg);
        if (parsed != 0)
            return parsed;

        // The job's ids and nails as the checks give them (check.hpp). The preview uses the same
        // nails as the job.
        loomora::path::Checked checked;
        const int32_t checked_rc =
            is_vector_request(text.c_str())
                ? check_vector_run(reader, rq, text.c_str(), &checked, msg, sizeof msg)
                : loomora::path::check_project(reader, rq, &checked, msg, sizeof msg);
        if (checked_rc != 0)
            return checked_rc;
        // A forced GPU probes its adapter here and caches the report, so that validate gives the
        // reason of a refused creation. No other call caches the report of the software adapter.
        if (rq.engine == loomora::path::kEngineGpu) {
            const loomora::path::gpu::AdapterKind kind = adapter_kind_of(rq.gpu_adapter);
            known_report().store(kind, gpu_runtime().capability(kind));
        }
        const int32_t gpu_rc =
            check_gpu_request(reader, rq, checked, available_bytes, msg, sizeof msg);
        if (gpu_rc != 0)
            return gpu_rc;

        std::unique_ptr<loomora::path::Job> created;
        const int32_t rc = loomora::path::Job::create(reader, text.data(), text.size(), target_rgba,
                                                      target_w, target_h, available_bytes, &created,
                                                      msg, sizeof msg, &gpu_runtime());
        if (rc != 0)
            return rc;

        const loomora::format::FrameRecord *frame = reader.frame(checked.frame);
        const loomora::format::SpoolRecord *spool = reader.spool(rq.spool);
        if (frame == nullptr || spool == nullptr)
            return LOOMORA_ERR_NOT_FOUND;
        // The nails of an anchored String are placed by the job's first advance call (spec 014,
        // research R1), so the handle takes them from there.
        const loomora::format::model::NailTable &table = checked.nails;
        if (!checked.anchored && table.size() == 0)
            return LOOMORA_ERR_NOT_FOUND;

        std::unique_ptr<loomora_path_job> h(new loomora_path_job);
        h->job = std::move(created);
        h->request = rq;
        h->vector_mode = is_vector_request(text.c_str());
        h->frame_half_width_mm = frame->frame.width_mm / 2.0;
        h->frame_half_height_mm = frame->frame.height_mm / 2.0;
        h->opacity = spool->spool.opacity;
        rgb_of(h->job->source().spool_color, h->spool_rgb);
        loomora::path::background_rgb_of(frame->frame.background, h->background_rgb);
        if (!checked.anchored) {
            h->start_nail = table.id[checked.start];
            double largest_diameter_mm = 0.0;
            for (std::size_t i = 0; i < table.size(); ++i) {
                loomora::path::PreviewPoint at;
                at.x = table.x[i];
                at.y = table.y[i];
                at.radius = table.diameter[i] / 2.0;
                h->nails[table.id[i]] = at;
                h->layout_nails.push_back(at);
                largest_diameter_mm = std::max(largest_diameter_mm, table.diameter[i]);
            }
            // The run sizes the nails it adds as the largest nail of the layout.
            h->added_nail_radius_mm = largest_diameter_mm / 2.0;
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
        const int32_t rc = job->job->advance(max_lines, cb != nullptr ? cb : no_progress, user);
        sync_placed_nails(*job);
        return rc;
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

int64_t loomora_path_job_nail_count(const loomora_path_job *job) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        return static_cast<int64_t>(job->job->nail_count());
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
            out[i].reserved = steps[i].kind; // the kind of a vector step, 0 for a photographic one
        }
        return static_cast<int64_t>(got);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_path_job_segments(const loomora_path_job *job, loomora_path_segment *out, size_t cap) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        const std::vector<loomora::path::PreviewSegment> segments = loomora::path::string_segments(preview_input(*job));
        const std::size_t n = segments.size();
        if (out == nullptr)
            return static_cast<int64_t>(n);
        if (cap < n)
            return LOOMORA_ERR_CAPACITY;
        for (std::size_t i = 0; i < n; ++i) {
            out[i].ax = segments[i].ax;
            out[i].ay = segments[i].ay;
            out[i].bx = segments[i].bx;
            out[i].by = segments[i].by;
        }
        return static_cast<int64_t>(n);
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

int64_t loomora_path_gpu_info(int32_t refresh, char *buf, size_t cap) {
    try {
        loomora::path::gpu::GpuRuntime &runtime = gpu_runtime();
        const loomora::path::gpu::AdapterKind kind = loomora::path::gpu::AdapterKind::kHardware;
        const loomora::path::gpu::CapabilityReport report =
            refresh != 0 ? runtime.refresh_capability(kind) : runtime.capability(kind);
        known_report().store(kind, report);
        return give_text(loomora::path::gpu::capability_report_json(report), buf, cap);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int64_t loomora_path_job_engine(const loomora_path_job *job, char *buf, size_t cap) {
    if (job == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        return give_text(engine_text(job->job->engine()), buf, cap);
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
