#include "placement/placement.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "clipper2/clipper.h"
#include "loomora.h"
#include "nails_io/nails_io.hpp"
#include "placement/density.hpp"
#include "placement/edges.hpp"
#include "placement/mesh.hpp"
#include "placement/outline.hpp"
#include "placement/singular.hpp"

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

// The interior zone of the density placement: the support minus the exclusion zones.
bool in_interior(const Geometry &geometry, double x_mm, double y_mm) {
    if (!point_in_polygon(x_mm, y_mm, geometry.outline))
        return false;
    for (std::size_t i = 0; i < geometry.exclusions.size(); ++i) {
        if (point_in_polygon(x_mm, y_mm, geometry.exclusions[i]))
            return false;
    }
    return true;
}

// Area of the interior zone in mm2: the support minus the exclusion polygons, 0 when they cover it.
double interior_area_mm2(const Geometry &geometry) {
    double area = closed_polygon_area(geometry.outline);
    for (std::size_t i = 0; i < geometry.exclusions.size(); ++i)
        area -= closed_polygon_area(geometry.exclusions[i]);
    return area > 0.0 ? area : 0.0;
}

// Mean of rho over the cells of the working grid whose centre lies in the interior zone (0 when none does). The
// support is the geometry at the composition offset: the cells are laid over its frame, so their centres are
// shifted by the centre of that frame.
double interior_mean_rho(const DensityField &field, const Geometry &support) {
    double sum = 0.0;
    std::uint64_t cells = 0;
    for (std::uint32_t row = 0; row < field.height; ++row) {
        for (std::uint32_t column = 0; column < field.width; ++column) {
            Point c = cell_centre(column, row, field.width, field.height, support.width_mm, support.height_mm);
            c.x += support.centre_x_mm;
            c.y += support.centre_y_mm;
            if (!in_interior(support, c.x, c.y))
                continue;
            sum += field.rho[static_cast<std::size_t>(row) * field.width + column];
            ++cells;
        }
    }
    return cells > 0 ? sum / static_cast<double>(cells) : 0.0;
}

// The density placement (T051; research R7): the selected contours take their nails at the quantiles of rho,
// the count is shared between them and the interior by expected count, and the interior nails are placed by the
// chosen method on the support minus the exclusion zones. Reason: no_zone when no zone can take nails, no_detail
// for a picture with no variation (a flat picture), no_room when the interior has no room or a zone is out of
// mass, min_distance otherwise (a contour cap or a refused site).
Reason place_density(Context &ctx) {
    const Params &params = ctx.params();
    const Geometry &geometry = ctx.geometry();
    // The outline, the exclusions and the frame of the picture at the composition offset (research D7); the picture
    // itself is the one of the context.
    const Geometry support = geometry_at_offset(geometry, params);

    std::vector<const std::vector<Point> *> selected;
    std::vector<std::uint32_t> kinds;
    selected_contours(params, support, selected, kinds);
    std::vector<std::vector<Point> > contours;
    bool any_length = false;
    for (std::size_t i = 0; i < selected.size(); ++i) {
        contours.push_back(*selected[i]);
        if (closed_arc_length(*selected[i]) > 0.0)
            any_length = true;
    }
    const bool interior = params.targets.interior;
    if (!any_length && !interior)
        return kNoZone;

    const DensityField field = density_field(geometry.raster, params.density_percent);
    const FrameBox frame = {support.width_mm, support.height_mm, support.centre_x_mm, support.centre_y_mm};
    std::int64_t d_min_um = round_to_um(params.min_distance_mm);
    if (d_min_um < 1)
        d_min_um = 1;
    const double area = interior ? interior_area_mm2(support) : 0.0;
    const double mean = area > 0.0 ? interior_mean_rho(field, support) : 0.0;

    // The contour nails are checked against the distance only; the interior nails also against the support and
    // the zones. A contour nail takes the kind of its zone, which begin_zone announces.
    bool interior_phase = false;
    std::uint32_t zone_kind = static_cast<std::uint32_t>(kKindBoundary);
    DensityHooks hooks;
    hooks.accepts = [&ctx, &support, &interior_phase](const PointUm &p) {
        if (!ctx.accepts(p.x, p.y))
            return false;
        return !interior_phase || in_interior(support, static_cast<double>(p.x) / 1000.0,
                                             static_cast<double>(p.y) / 1000.0);
    };
    hooks.add = [&ctx, &interior_phase, &zone_kind](const PointUm &p) {
        const std::uint32_t kind = interior_phase ? static_cast<std::uint32_t>(kKindInterior) : zone_kind;
        ctx.add_nail(kind, p.x, p.y);
    };
    hooks.attempt = [&ctx]() { return ctx.attempt(); };
    hooks.begin_zone = [&zone_kind, &kinds](std::size_t zone) { zone_kind = kinds[zone]; };

    const ContourPlacement contour = contour_density_placement(field, frame, d_min_um, params.count, contours,
                                                               area, mean, hooks);
    for (std::size_t i = 0; i < contour.contours.size(); ++i) {
        if (contour.contours[i].end == DensityEnd::kCancelled)
            return kNone; // cancelled: the run leaves no result, so no reason is kept
    }

    DensityEnd interior_end = DensityEnd::kCount;
    interior_phase = true;
    if (contour.interior_share > 0) {
        Prng prng(params.seed);
        DensityResult result = DensityResult();
        switch (params.density_method) {
        case kBlueNoise:
            result = blue_noise(field, frame, d_min_um, contour.interior_share, prng, hooks);
            break;
        case kVoronoiHalftoning:
            result = voronoi_halftoning(field, frame, contour.interior_share, prng, hooks);
            break;
        case kPoissonDiskSampling:
            result = poisson_disk(field, frame, d_min_um, contour.interior_share, PoissonRadius::kVariable,
                                  prng, hooks);
            break;
        }
        if (result.end == DensityEnd::kCancelled)
            return kNone; // cancelled: no reason is kept
        interior_end = result.end;
    }

    // A picture with no variation (a flat picture, or a white one at 100 %): rho is uniform and the nails are
    // spread evenly (research R7).
    if (field.no_detail)
        return kNoDetail;
    if (ctx.nails().size() >= static_cast<std::size_t>(params.count))
        return kNone;
    bool no_room = interior && area <= 0.0;
    if (interior_end == DensityEnd::kNoRoom)
        no_room = true;
    for (std::size_t i = 0; i < contour.contours.size(); ++i) {
        if (contour.contours[i].end == DensityEnd::kNoRoom)
            no_room = true;
    }
    return no_room ? kNoRoom : kMinDistance;
}

// The mesh placement (T064; research R8): the nodes of the adaptive grid or of the Delaunay triangulation after the
// count cap (mesh_placement). The nodes lie in the layout: inside it, or on its outer and exclusion contours (spec 008,
// FR-012), and each nail takes the kind of its node. Reason: no_room when no node is kept, min_distance when fewer
// nails than requested were placed, none otherwise.
Reason place_mesh(Context &ctx) {
    const Params &params = ctx.params();
    std::int64_t min_um = round_to_um(params.min_distance_mm);
    if (min_um < 1)
        min_um = 1;
    const std::function<bool()> attempt = [&ctx]() { return ctx.attempt(); };
    const std::int64_t requested_um = ctx.spacing_um();
    const MeshPlacement mesh = mesh_placement(params, ctx.geometry(), requested_um, min_um, attempt);
    if (mesh.cancelled)
        return kNone; // cancelled: no reason is kept
    ctx.set_spacing_um(mesh.spacing_um);
    for (std::size_t i = 0; i < mesh.nails.size(); ++i)
        ctx.add_nail(mesh.nails[i].kind, mesh.nails[i].x_um, mesh.nails[i].y_um);
    if (ctx.nails().size() >= static_cast<std::size_t>(params.count))
        return kNone;
    // The count is a cap (FR-008): a grid whose spacing grew to fit it is complete; the report gives the effective spacing.
    if (mesh.spacing_um > requested_um)
        return kNone;
    // Nodes lost to the minimum distance give min_distance; otherwise the grid has no further node (no_room).
    return mesh.dropped_min_distance > 0 ? kMinDistance : kNoRoom;
}

// The singular points of the picture (spec 008, US1 and US2; research R2 to R4, R9, R10), chosen by the picture type
// of params (picture_type, FR-002): a Solid shapes picture gives the sharp corners and the curvature extrema of its
// outline (research R2); a Photograph gives the corners of its edge map (research R3), and its fill outline is the
// picture at edge.black_white_threshold (Otsu when absent, research R10). The candidates kept inside the layout are
// selected by strength with the minimum distance. The nails still missing are spread along the outline of the shape by
// equal arc length (FR-007a), on the same minimum distance. Reason: no_singular when the picture has no singular point
// and no shape outline (a uniform picture), outside_zone when a candidate lies outside the layout, min_distance when a
// candidate or a fill nail is refused by the minimum distance, no_room otherwise.
Reason place_singular(Context &ctx) {
    const Params &params = ctx.params();
    const Geometry &geometry = ctx.geometry();
    if (!is_valid_raster(geometry.raster))
        return kNoSingular;
    const bool photograph = params.picture_type == kPhotograph;
    const std::uint32_t fill_threshold =
        params.has_black_white_threshold ? params.black_white_threshold : otsu_threshold(geometry.raster.luma);
    const std::vector<Outline> outlines = photograph ? trace_threshold_outlines(geometry.raster, fill_threshold)
                                                     : trace_solid_outlines(geometry.raster);

    RasterFrame frame = RasterFrame();
    frame.columns = geometry.raster.width;
    frame.rows = geometry.raster.height;
    frame.centre_x_mm = geometry.centre_x_mm;
    frame.centre_y_mm = geometry.centre_y_mm;
    frame.width_mm = geometry.width_mm;
    frame.height_mm = geometry.height_mm;
    const double pixel_mm = std::max(geometry.width_mm / geometry.raster.width,
                                     geometry.height_mm / geometry.raster.height);
    const double half_pixel_mm = pixel_mm / 2.0;
    std::int64_t min_um = round_to_um(params.min_distance_mm);
    if (min_um < 1)
        min_um = 1;

    // The candidates of the picture type (FR-002): the edge map of the chosen detector for a Photograph (the thresholds
    // are used by Canny only), the outlines of the flat shapes otherwise.
    const std::vector<SingularPoint> candidates =
        photograph ? photograph_singular_candidates(
                         geometry.raster, edge_map(geometry.raster, params.detector, params.low_threshold,
                                                   params.high_threshold),
                         frame)
                   : solid_singular_candidates(outlines, frame);
    if (outlines.empty() && candidates.empty())
        return kNoSingular;

    bool dropped_outside = false;
    std::vector<SingularPoint> inside;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (!ctx.attempt())
            return kNone; // cancelled: no reason is kept
        if (layout_kind(geometry, half_pixel_mm, candidates[i].x_um, candidates[i].y_um) == 0)
            dropped_outside = true;
        else
            inside.push_back(candidates[i]);
    }
    const std::vector<SingularPoint> chosen = select_singular(inside, min_um, params.count);
    bool refused_spacing = chosen.size() < params.count && inside.size() > chosen.size();
    for (std::size_t i = 0; i < chosen.size(); ++i) {
        if (!ctx.attempt())
            return kNone;
        const std::uint32_t kind = layout_kind(geometry, half_pixel_mm, chosen[i].x_um, chosen[i].y_um);
        ctx.add_nail(kind, chosen[i].x_um, chosen[i].y_um);
    }
    const std::uint32_t singular_count = static_cast<std::uint32_t>(chosen.size());

    // The outline fill (FR-007a): the missing nails are shared between the closed loops of the fill (an open chain on
    // the picture border is closed along the border), and each share is spread along its loop by equal arc length.
    std::uint32_t outline_count = 0;
    if (params.count > singular_count) {
        const std::vector<Outline> fills = closed_fill_outlines(outlines, frame.columns, frame.rows);
        std::vector<std::vector<Point> > contours;
        std::vector<std::int64_t> lengths;
        for (std::size_t i = 0; i < fills.size(); ++i) {
            std::vector<Point> polygon = outline_polygon(fills[i], frame);
            if (polygon.size() < 3)
                continue;
            lengths.push_back(round_to_um(closed_arc_length(polygon)));
            contours.push_back(polygon);
        }
        const std::vector<std::uint32_t> shares = allocate_by_length(params.count - singular_count, lengths);
        for (std::size_t i = 0; i < contours.size(); ++i) {
            if (shares[i] == 0)
                continue;
            const std::vector<PointUm> positions = place_on_contour(contours[i], shares[i]);
            for (std::size_t k = 0; k < positions.size(); ++k) {
                if (!ctx.attempt())
                    return kNone;
                const std::uint32_t kind = layout_kind(geometry, half_pixel_mm, positions[k].x, positions[k].y);
                if (kind == 0) {
                    dropped_outside = true;
                    continue;
                }
                if (!ctx.accepts(positions[k].x, positions[k].y)) {
                    refused_spacing = true;
                    continue;
                }
                ctx.add_nail(kind, positions[k].x, positions[k].y);
                ++outline_count;
            }
        }
    }
    ctx.set_singular_counts(singular_count, outline_count);

    if (ctx.nails().size() >= params.count)
        return kNone;
    if (dropped_outside)
        return kOutsideZone;
    if (refused_spacing)
        return kMinDistance;
    return kNoRoom;
}

// A polygon moved by minus the composition offset (research D7). With a zero offset the coordinates are unchanged.
// The outline of the support clipped to the zone of the layout (Clipper2 intersection, in micrometres): the nails are placed
// inside the zone from the start, so the nails a method counts are the nails it keeps. A zone that cuts the outline into
// several parts keeps the largest one; an empty result when they do not meet.
std::vector<Point> clipped_to_zone(const std::vector<Point> &outline,
                                   const std::vector<std::pair<double, double> > &zone) {
    Clipper2Lib::Path64 subject;
    for (std::size_t i = 0; i < outline.size(); ++i)
        subject.push_back(Clipper2Lib::Point64(static_cast<std::int64_t>(std::llround(outline[i].x * 1000.0)),
                                               static_cast<std::int64_t>(std::llround(outline[i].y * 1000.0))));
    Clipper2Lib::Path64 clip;
    for (std::size_t i = 0; i < zone.size(); ++i)
        clip.push_back(Clipper2Lib::Point64(static_cast<std::int64_t>(std::llround(zone[i].first * 1000.0)),
                                            static_cast<std::int64_t>(std::llround(zone[i].second * 1000.0))));
    const Clipper2Lib::Paths64 parts =
        Clipper2Lib::Intersect(Clipper2Lib::Paths64{subject}, Clipper2Lib::Paths64{clip}, Clipper2Lib::FillRule::NonZero);
    std::vector<Point> best;
    double best_area = 0.0;
    for (std::size_t k = 0; k < parts.size(); ++k) {
        const Clipper2Lib::Path64 &part = parts[k];
        std::vector<Point> polygon;
        polygon.reserve(part.size());
        for (std::size_t i = 0; i < part.size(); ++i) {
            Point p;
            p.x = static_cast<double>(part[i].x) / 1000.0;
            p.y = static_cast<double>(part[i].y) / 1000.0;
            polygon.push_back(p);
        }
        double twice_area = 0.0;
        for (std::size_t i = 0; i < polygon.size(); ++i) {
            const Point &a = polygon[i];
            const Point &b = polygon[(i + 1) % polygon.size()];
            twice_area += a.x * b.y - b.x * a.y;
        }
        const double area = std::fabs(twice_area);
        if (area > best_area) {
            best_area = area;
            best.swap(polygon);
        }
    }
    return best;
}

std::vector<Point> moved_polygon(const std::vector<Point> &polygon, const Params &params) {
    std::vector<Point> moved;
    moved.reserve(polygon.size());
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Point p = {polygon[i].x - params.offset_x_mm, polygon[i].y - params.offset_y_mm};
        moved.push_back(p);
    }
    return moved;
}

} // namespace

Geometry geometry_at_offset(const Geometry &geometry, const Params &params) {
    // The centre moves by minus the offset: 0.0 - x gives +0.0 for a zero offset, so the frame is unchanged.
    Geometry moved = Geometry();
    moved.width_mm = geometry.width_mm;
    moved.height_mm = geometry.height_mm;
    moved.centre_x_mm = 0.0 - params.offset_x_mm;
    moved.centre_y_mm = 0.0 - params.offset_y_mm;
    moved.outline = moved_polygon(geometry.outline, params);
    // The nails stay in the zone of the layout, as the layout's zone is kept in the nails' own coordinates.
    if (params.zone.size() >= 3)
        moved.outline = clipped_to_zone(moved.outline, params.zone);
    for (std::size_t i = 0; i < geometry.exclusions.size(); ++i)
        moved.exclusions.push_back(moved_polygon(geometry.exclusions[i], params));
    return moved;
}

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
      spacing_um_(round_to_um(params.grid_spacing_mm)), placed_singular_(0), placed_outline_(0) {}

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
        return place_singular; // spec 008: singular points of the picture, place_singular above
    case kDensity:
        return place_density; // T051 (Phase 4): density placement, place_density above
    case kMesh:
        return place_mesh; // T064 (Phase 6): mesh placement, place_mesh above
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
    // The zone of the layout: a nail outside it is dropped, and says so when nothing else explains the shortfall.
    bool dropped_outside_zone = false;
    if (!params.zone.empty()) {
        const nails_io::Frame zone = nails_io::Frame::from_polygon(params.zone);
        std::vector<PlacedNail> kept;
        kept.reserve(result.nails.size());
        for (std::size_t i = 0; i < result.nails.size(); ++i) {
            const PlacedNail &nail = result.nails[i];
            if (zone.contains(static_cast<double>(nail.x_um) / 1000.0, static_cast<double>(nail.y_um) / 1000.0))
                kept.push_back(nail);
            else
                dropped_outside_zone = true;
        }
        result.nails.swap(kept);
    }
    Report &report = result.report;
    report.requested = params.count;
    report.placed = static_cast<std::uint32_t>(result.nails.size());
    report.reason = dropped_outside_zone && reason == kNone ? kOutsideZone : reason;
    report.has_spacing = params.placement == kMesh;
    report.spacing_um = ctx.spacing_um();
    report.zones = params.targets;
    report.placed_outer = 0;
    report.placed_exclusions = 0;
    report.placed_interior = 0;
    report.placed_singular = ctx.placed_singular();
    report.placed_outline = ctx.placed_outline();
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
    case kOutsideZone:
        return "outside_zone";
    case kNoSingular:
        return "no_singular";
    }
    return "none";
}

std::string report_json(const Report &report) {
    std::string json = "{\"requested\":" + std::to_string(report.requested) +
                       ",\"placed\":" + std::to_string(report.placed) +
                       ",\"placed_singular\":" + std::to_string(report.placed_singular) +
                       ",\"placed_outline\":" + std::to_string(report.placed_outline) + ",\"reason\":\"" +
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
