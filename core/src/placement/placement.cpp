#include "placement/placement.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "loomora.h"
#include "placement/outline.hpp"

namespace loomora {
namespace placement {

namespace {

// Appends one entry of placed_per_zone, when its zone is selected.
void append_zone(std::string &json, bool &first, bool selected, const char *name,
                 std::uint32_t count) {
    if (!selected)
        return;
    if (!first)
        json += ",";
    first = false;
    json += "\"";
    json += name;
    json += "\":";
    json += std::to_string(count);
}

// Millimetres of a value in micrometres, in decimal: 10000 gives "10.0" and 10125 gives "10.125".
// The spacing is an integer number of micrometres, so the text is exact.
std::string format_mm(std::int64_t um) {
    std::string text;
    if (um < 0) {
        text += "-";
        um = -um;
    }
    text += std::to_string(um / 1000);
    text += ".";
    const std::int64_t frac = um % 1000;
    std::string digits;
    digits += static_cast<char>('0' + frac / 100);
    digits += static_cast<char>('0' + (frac / 10) % 10);
    digits += static_cast<char>('0' + frac % 10);
    while (digits.size() > 1 && digits[digits.size() - 1] == '0')
        digits.erase(digits.size() - 1);
    return text + digits;
}

} // namespace

Progress::Progress(loomora_progress_fn fn, void *user, std::uint64_t total)
    : fn_(fn), user_(user), total_(total), attempts_(0), accepted_(0), last_attempts_(0),
      last_accepted_(0), called_(false), cancelled_(false) {}

bool Progress::attempt() {
    if (cancelled_)
        return false;
    ++attempts_;
    if (attempts_ - last_attempts_ >= kProgressInterval ||
        accepted_ - last_accepted_ >= kProgressInterval)
        return call();
    return true;
}

void Progress::accepted() { ++accepted_; }

bool Progress::finish() {
    if (cancelled_)
        return false;
    if (called_ && attempts_ == last_attempts_ && accepted_ == last_accepted_)
        return true;
    return call();
}

bool Progress::call() {
    last_attempts_ = attempts_;
    last_accepted_ = accepted_;
    called_ = true;
    if (fn_ != NULL && fn_(user_, accepted_, total_) != 0)
        cancelled_ = true;
    return !cancelled_;
}

Context::Context(const Params &params, const Geometry &geometry, Progress &progress)
    : params_(params), geometry_(geometry), progress_(progress),
      grid_(round_to_um(params.min_distance_mm)), nails_(),
      spacing_um_(round_to_um(params.grid_spacing_mm)) {}

void Context::add_nail(std::uint32_t kind, std::int64_t x_um, std::int64_t y_um) {
    const PlacedNail nail = {kind, x_um, y_um};
    grid_.insert(x_um, y_um, static_cast<std::uint32_t>(nails_.size()));
    nails_.push_back(nail);
    progress_.accepted();
}

MethodFn method_of(Placement placement) {
    // Each method is wired here by its task: its function replaces the NULL of its case.
    switch (placement) {
    case kOutline:
        return place_outline; // T036 (Phase 3): outline placement, outline.cpp
    case kEdge:
        return place_edge; // T056 (Phase 5): edge placement, outline.cpp
    case kDensity:
        return NULL; // T051 (Phase 4): density placement
    case kMesh:
        return NULL; // T064 (Phase 6): mesh placement
    }
    return NULL;
}

Result run_method(const Params &params, const Geometry &geometry, MethodFn method,
                  loomora_progress_fn progress, void *user) {
    Progress tracker(progress, user, params.count);
    Context ctx(params, geometry, tracker);
    const Reason reason = method != NULL ? method(ctx) : kNoZone;

    Result result = Result();
    result.cancelled = !tracker.finish();
    if (result.cancelled)
        return result; // no nails and no report: a cancelled run leaves no result

    result.nails = ctx.nails();
    Report &report = result.report;
    report.requested = params.count;
    report.placed = static_cast<std::uint32_t>(result.nails.size());
    report.reason = reason;
    report.has_spacing = params.placement == kMesh;
    report.spacing_um = ctx.spacing_um();
    report.zones = params.targets;
    report.placed_outer = 0;
    report.placed_exclusions = 0;
    report.placed_interior = 0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const std::uint32_t kind = result.nails[i].kind;
        if (kind == kKindBoundary)
            ++report.placed_outer;
        else if (kind == kKindExclusionBoundary)
            ++report.placed_exclusions;
        else
            ++report.placed_interior;
    }
    return result;
}

Result place(const Params &params, const Geometry &geometry, loomora_progress_fn progress,
             void *user) {
    return run_method(params, geometry, method_of(params.placement), progress, user);
}

std::vector<loomora_nail> to_records(const Result &result, double diameter_mm) {
    std::vector<loomora_nail> records;
    records.reserve(result.nails.size());
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const PlacedNail &nail = result.nails[i];
        loomora_nail record = loomora_nail();
        record.id = static_cast<std::uint32_t>(i + 1);
        record.kind = nail.kind;
        record.flags = 0;
        // The only place where micrometres become millimetres: k / 1000 is the nearest double.
        record.x = static_cast<double>(nail.x_um) / 1000.0;
        record.y = static_cast<double>(nail.y_um) / 1000.0;
        record.diameter = diameter_mm;
        // The axis of a 2D nail is the reader's default (Nail in format/model/layout.hpp: {0, 0, 1}), so the
        // nail reads back as it is written. The other 3D fields stay zero.
        record.axis[2] = 1.0f;
        records.push_back(record);
    }
    return records;
}

const char *reason_name(Reason reason) {
    switch (reason) {
    case kNone:
        return "none";
    case kNoRoom:
        return "no_room";
    case kMinDistance:
        return "min_distance";
    case kNoEdge:
        return "no_edge";
    case kNoDetail:
        return "no_detail";
    case kNoZone:
        return "no_zone";
    }
    return "none";
}

std::string report_json(const Report &report) {
    std::string json = "{\"requested\":" + std::to_string(report.requested) +
                       ",\"placed\":" + std::to_string(report.placed) + ",\"reason\":\"" +
                       reason_name(report.reason) + "\"";
    if (report.has_spacing)
        json += ",\"effective_spacing_mm\":" + format_mm(report.spacing_um);
    json += ",\"placed_per_zone\":{";
    bool first = true;
    append_zone(json, first, report.zones.outer, "outer", report.placed_outer);
    append_zone(json, first, report.zones.exclusions, "exclusions", report.placed_exclusions);
    append_zone(json, first, report.zones.interior, "interior", report.placed_interior);
    json += "}}";
    return json;
}

} // namespace placement
} // namespace loomora
