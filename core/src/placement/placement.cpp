#include "placement/placement.hpp"

#include <algorithm>
#include <cmath>
#include <math.h>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "clipper2/clipper.h"
#include "internal/decimal.hpp"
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

// Appends one entry of placed_per_nailing_area, when its nailing area is selected.
void append_nailing_area(std::string &json, bool &first, bool selected, const char *name,
                         std::uint32_t count) {
    if (!selected)
        return;
    if (!first)
        json += ",";
    first = false;
    json += "\"";
    json += name;
    json += "\":";
    json += loomora::internal::decimal(count);
}

// Millimetres of a value in micrometres, in decimal: 10000 gives "10.0" and 10125 gives "10.125".
// The spacing is an integer number of micrometres, so the text is exact.
std::string format_mm(std::int64_t um) {
    std::string text;
    if (um < 0) {
        text += "-";
        um = -um;
    }
    text += loomora::internal::decimal(um / 1000);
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

// The interior nailing area of the density placement: the support minus the exclusion zones.
bool in_interior(const Geometry &geometry, double x_mm, double y_mm) {
    if (!point_in_polygon(x_mm, y_mm, geometry.outline))
        return false;
    for (std::size_t i = 0; i < geometry.exclusions.size(); ++i) {
        if (point_in_polygon(x_mm, y_mm, geometry.exclusions[i]))
            return false;
    }
    return true;
}

// Area of the interior nailing area in mm2: the support minus the exclusion polygons, 0 when they
// cover it.
double interior_area_mm2(const Geometry &geometry) {
    double area = closed_polygon_area(geometry.outline);
    for (std::size_t i = 0; i < geometry.exclusions.size(); ++i)
        area -= closed_polygon_area(geometry.exclusions[i]);
    return area > 0.0 ? area : 0.0;
}

// Mean of rho over the cells of the working grid whose centre lies in the interior nailing area (0
// when none does). The cells are laid over the frame of the support, so their centres are shifted
// by the centre of that frame.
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

// The density placement (T051; research R7): the selected contours take their nails at the
// quantiles of rho, the count is shared between them and the interior by expected count, and the
// interior nails are placed by the chosen method on the support minus the exclusion zones. Reason:
// no_nailing_area when no nailing area can take nails, no_detail for an image with no variation (a
// flat image), no_room when the interior has no room or a nailing area is out of mass,
// min_distance otherwise (a contour cap or a refused site).
Reason place_density(Context &ctx) {
    const Params &params = ctx.params();
    const Geometry &geometry = ctx.geometry();
    // The outline, the exclusions and the frame of the nailing area; the image is the one of the
    // context.
    const Geometry support = geometry_in_nailing_area(geometry, params);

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
        return kNoNailingArea;

    const DensityField field = density_field(geometry.raster, params.density_percent);
    const FrameBox frame = {support.width_mm, support.height_mm, support.centre_x_mm, support.centre_y_mm};
    std::int64_t d_min_um = round_to_um(params.min_distance_mm);
    if (d_min_um < 1)
        d_min_um = 1;
    const double area = interior ? interior_area_mm2(support) : 0.0;
    const double mean = area > 0.0 ? interior_mean_rho(field, support) : 0.0;

    // Every nail is checked by ctx.accepts (the minimum distance and the support edge). The
    // interior nails also against the support and the exclusion zones. A contour nail takes the
    // kind of its nailing area, which begin_nailing_area announces.
    bool interior_phase = false;
    std::uint32_t nailing_area_kind = static_cast<std::uint32_t>(kKindBoundary);
    DensityHooks hooks;
    hooks.accepts = [&ctx, &support, &interior_phase](const PointUm &p) {
        if (!ctx.accepts(p.x, p.y))
            return false;
        return !interior_phase || in_interior(support, static_cast<double>(p.x) / 1000.0,
                                             static_cast<double>(p.y) / 1000.0);
    };
    hooks.add = [&ctx, &interior_phase, &nailing_area_kind](const PointUm &p) {
        const std::uint32_t kind =
            interior_phase ? static_cast<std::uint32_t>(kKindInterior) : nailing_area_kind;
        ctx.add_nail(kind, p.x, p.y);
    };
    hooks.attempt = [&ctx]() { return ctx.attempt(); };
    hooks.begin_nailing_area = [&nailing_area_kind, &kinds](std::size_t nailing_area) {
        nailing_area_kind = kinds[nailing_area];
    };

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
            result = poisson_dart_throwing(field, frame, d_min_um, contour.interior_share,
                                           PoissonRadius::kVariable, prng, hooks);
            break;
        }
        if (result.end == DensityEnd::kCancelled)
            return kNone; // cancelled: no reason is kept
        interior_end = result.end;
    }

    // An image with no variation (a flat image, or a white one at 100 %): rho is uniform and the nails are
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
// FR-012), and at least the minimum distance from the outer contour of the support. Each nail
// takes the kind of its node. Reason: no_room when no node is kept, min_distance when fewer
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
    ctx.set_dropped_constraint_sides(mesh.dropped_constraint_sides);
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

// The most samples of a fill loop; a longer loop is sampled with a coarser step.
const std::int64_t kFillSamples = 200000;
// The passes of the outline fill: a pass places the nails that the previous one left, in the gaps they left.
const int kFillPasses = 3;

// Arc length table of a closed polygon, in millimetres: entry i is the length from the first vertex to vertex i, and the
// last entry is the whole length (the closing side included).
std::vector<double> arc_table(const std::vector<Point> &polygon) {
    const std::size_t m = polygon.size();
    std::vector<double> arc(m + 1, 0.0);
    for (std::size_t i = 0; i < m; ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % m];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        arc[i + 1] = arc[i] + std::sqrt(dx * dx + dy * dy);
    }
    return arc;
}

// The point of a closed polygon at an arc position in millimetres (taken modulo the whole length), in micrometres.
PointUm point_at_arc(const std::vector<Point> &polygon, const std::vector<double> &arc, double s_mm) {
    const std::size_t m = polygon.size();
    const double total = arc[m];
    double s = std::fmod(s_mm, total);
    if (s < 0.0)
        s += total;
    // The side i runs from arc[i] to arc[i + 1].
    std::size_t i = static_cast<std::size_t>(std::upper_bound(arc.begin(), arc.end(), s) - arc.begin());
    i = i > 0 ? i - 1 : 0;
    if (i >= m)
        i = m - 1;
    const Point &a = polygon[i];
    const Point &b = polygon[(i + 1) % m];
    const double length = arc[i + 1] - arc[i];
    const double t = length > 0.0 ? std::max(0.0, std::min(1.0, (s - arc[i]) / length)) : 0.0;
    Point p;
    p.x = a.x + (b.x - a.x) * t;
    p.y = a.y + (b.y - a.y) * t;
    PointUm out;
    out.x = round_to_um(p.x);
    out.y = round_to_um(p.y);
    return out;
}

// The fill positions of one contour of the outline fill (FR-007a, research R9), a closed loop or an
// open chain (`open`): wanted nails spread along it, on the part inside the layout and at the
// minimum distance from the nails already placed (the singular points and the fill of the contours
// before). The contour is sampled along its length. A contour with no obstacle takes its nails by
// equal arc length (place_on_contour, or place_on_open_chain for an open chain). Otherwise each run
// of free samples, a free arc between two obstacles, takes its share of the nails by length
// (allocate_by_length), at most the nails it holds at the minimum distance, and its nails sit at
// equal arc length from its first free sample to its last. A run that reaches an end of an open
// chain keeps half a step between that end and its nearest nail (FR-002b). The caller checks each
// position before it keeps it. dropped_outside is set when a sample lies outside the layout,
// refused_distance when fewer positions than wanted are given and the minimum distance, to a nail
// or to the support edge, blocks a sample; cancelled when the run is cancelled.
std::vector<PointUm> fill_positions(Context &ctx, const Geometry &geometry, double half_pixel_mm,
                                    const std::vector<Point> &polygon, bool open,
                                    std::uint32_t wanted, std::int64_t min_um,
                                    bool &dropped_outside, bool &refused_distance,
                                    bool &cancelled) {
    std::vector<PointUm> positions;
    const std::size_t m = polygon.size();
    if (m < (open ? 2u : 3u) || wanted == 0)
        return positions;
    const std::vector<double> arc = arc_table(polygon);
    const std::int64_t total_um = round_to_um(arc[open ? m - 1 : m]);
    if (total_um < 1)
        return positions;

    // The sample step: an eighth of the minimum distance, coarser only when the loop would need too many samples.
    std::int64_t step_um = std::max<std::int64_t>(1, min_um / 8);
    while (total_um / step_um > kFillSamples)
        step_um *= 2;
    const std::size_t count = static_cast<std::size_t>((total_um + step_um - 1) / step_um);
    std::vector<bool> is_free(count, false);
    bool any_blocked = false;
    bool near_nail_or_edge = false;
    for (std::size_t k = 0; k < count; ++k) {
        if (!ctx.attempt()) {
            cancelled = true;
            return positions;
        }
        const PointUm p =
            point_at_arc(polygon, arc, static_cast<double>(static_cast<std::int64_t>(k) * step_um) / 1000.0);
        if (layout_kind(geometry, half_pixel_mm, p.x, p.y) == 0)
            dropped_outside = true;
        else {
            is_free[k] = ctx.accepts(p.x, p.y);
            near_nail_or_edge = near_nail_or_edge || !is_free[k];
        }
        if (!is_free[k])
            any_blocked = true;
    }
    if (!any_blocked)
        return open ? place_on_open_chain(polygon, wanted, min_um)
                    : place_on_contour(polygon, wanted);

    // The free arcs: the runs of free samples, as arc positions in micrometres. The walk of a loop
    // starts at a blocked sample, so a run never wraps around it; the positions of a run that
    // crosses the start of the loop go past the length. The walk of an open chain goes from its
    // first end to its last one. The walk of both closes the last run.
    struct FreeArc {
        std::int64_t start_um;
        std::int64_t end_um;
        std::int64_t start_margin; // 1 when the run starts at an end of an open chain, else 0
        std::int64_t end_margin;   // the same for its end
        std::int64_t capacity;
        std::int64_t share;
    };
    std::size_t origin = 0;
    while (!open && origin < count && is_free[origin])
        ++origin;
    std::vector<FreeArc> arcs;
    bool in_run = false;
    std::int64_t run_start = 0;
    for (std::size_t j = 0; j <= count; ++j) {
        const std::size_t k = origin + j;
        const std::int64_t position = static_cast<std::int64_t>(k) * step_um;
        if (open ? j < count && is_free[k] : is_free[k % count]) {
            if (!in_run) {
                in_run = true;
                run_start = position;
            }
        } else if (in_run) {
            in_run = false;
            FreeArc run = FreeArc();
            run.start_um = run_start;
            run.start_margin = open && run_start == 0 ? 1 : 0;
            run.end_margin = open && j == count ? 1 : 0;
            run.end_um = run.end_margin != 0 ? total_um : position - step_um;
            // The nails at min_um apart that the run holds: a margin takes half a step.
            run.capacity = (2 * (run.end_um - run.start_um) +
                            (2 - run.start_margin - run.end_margin) * min_um) /
                           (2 * min_um);
            run.share = 0;
            arcs.push_back(run);
        }
    }

    // The wanted nails are shared by length, up to the capacity of each free arc; what an arc cannot take goes to the others.
    std::int64_t remaining = static_cast<std::int64_t>(wanted);
    for (;;) {
        std::vector<std::size_t> open;
        std::vector<std::int64_t> lengths;
        for (std::size_t i = 0; i < arcs.size(); ++i) {
            if (arcs[i].share < arcs[i].capacity) {
                open.push_back(i);
                lengths.push_back(arcs[i].end_um - arcs[i].start_um + 1);
            }
        }
        if (remaining <= 0 || open.empty())
            break;
        const std::vector<std::uint32_t> part = allocate_by_length(static_cast<std::uint32_t>(remaining), lengths);
        std::int64_t given = 0;
        for (std::size_t k = 0; k < open.size(); ++k) {
            FreeArc &run = arcs[open[k]];
            const std::int64_t take = std::min<std::int64_t>(static_cast<std::int64_t>(part[k]), run.capacity - run.share);
            run.share += take;
            given += take;
        }
        remaining -= given;
        if (given == 0)
            break;
    }

    // Each free arc spreads its share at equal arc length from its first free sample to its last
    // one, the lengths counted in half steps so that a margin takes one.
    for (std::size_t i = 0; i < arcs.size(); ++i) {
        const FreeArc &run = arcs[i];
        const std::int64_t length = run.end_um - run.start_um;
        const std::int64_t half_steps = 2 * (run.share - 1) + run.start_margin + run.end_margin;
        for (std::int64_t t = 0; t < run.share; ++t) {
            const std::int64_t offset =
                half_steps == 0 ? length / 2 : length * (2 * t + run.start_margin) / half_steps;
            positions.push_back(point_at_arc(polygon, arc, static_cast<double>(run.start_um + offset) / 1000.0));
        }
    }
    if (positions.size() < wanted && near_nail_or_edge)
        refused_distance = true;
    return positions;
}

// The parts of a closed polygon inside the nailing area of the layout (Clipper2 intersection in
// micrometres), each part as a polygon in millimetres; none when they do not meet. The nails of the
// outline fill are spread on these parts, so the outline outside the nailing area takes no nail and
// the nailing area's own boundary takes the nails where the outline leaves it.
std::vector<std::vector<Point>>
nailing_area_parts(const std::vector<Point> &polygon,
                   const std::vector<std::pair<double, double>> &nailing_area) {
    Clipper2Lib::Path64 subject;
    for (std::size_t i = 0; i < polygon.size(); ++i)
        subject.push_back(Clipper2Lib::Point64(static_cast<std::int64_t>(::llround(polygon[i].x * 1000.0)),
                                               static_cast<std::int64_t>(::llround(polygon[i].y * 1000.0))));
    Clipper2Lib::Path64 clip;
    for (std::size_t i = 0; i < nailing_area.size(); ++i)
        clip.push_back(Clipper2Lib::Point64(
            static_cast<std::int64_t>(::llround(nailing_area[i].first * 1000.0)),
            static_cast<std::int64_t>(::llround(nailing_area[i].second * 1000.0))));
    const Clipper2Lib::Paths64 parts =
        Clipper2Lib::Intersect(Clipper2Lib::Paths64{subject}, Clipper2Lib::Paths64{clip}, Clipper2Lib::FillRule::NonZero);
    std::vector<std::vector<Point> > out;
    for (std::size_t k = 0; k < parts.size(); ++k) {
        std::vector<Point> part;
        part.reserve(parts[k].size());
        for (std::size_t i = 0; i < parts[k].size(); ++i) {
            Point p;
            p.x = static_cast<double>(parts[k][i].x) / 1000.0;
            p.y = static_cast<double>(parts[k][i].y) / 1000.0;
            part.push_back(p);
        }
        if (part.size() >= 3)
            out.push_back(part);
    }
    return out;
}

// The singular points of the image (spec 008, US1 and US2; research R2 to R4, R9, R10), chosen by
// the image type of params (image_type, FR-002): a Solid shapes image gives the sharp corners
// and the curvature extrema of its outline (research R2); a Photograph gives the corners of its
// edge map (research R3), and its fill outline is the image at edge.black_white_threshold (Otsu
// when absent, research R10). The candidates kept inside the layout are selected by strength with
// the minimum distance. The nails still missing are spread along the outline of the shape by equal
// arc length (FR-007a), on the same minimum distance. Reason: no_singular when the image has no
// singular point and no shape outline (a uniform image), outside_nailing_area when a candidate
// lies outside the layout, min_distance when a candidate or a fill nail is refused by the minimum
// distance to another nail or to the support edge, no_room otherwise.
Reason place_singular(Context &ctx) {
    const Params &params = ctx.params();
    const Geometry &geometry = ctx.geometry();
    if (!is_valid_raster(geometry.raster))
        return kNoSingular;
    // The outline (clipped to the nailing area of the layout), the exclusions and the frame, as the
    // other placements take them; the image is the one of the geometry given.
    const Geometry support = geometry_in_nailing_area(geometry, params);
    const bool photograph = params.image_type == kPhotograph;
    const std::uint32_t fill_threshold = params.has_black_white_threshold
                                             ? params.black_white_threshold
                                             : otsu_threshold(geometry.raster.luma);
    const std::vector<Outline> outlines = photograph ? trace_threshold_outlines(geometry.raster, fill_threshold)
                                                     : trace_solid_outlines(geometry.raster);

    RasterFrame frame = RasterFrame();
    frame.columns = geometry.raster.width;
    frame.rows = geometry.raster.height;
    frame.centre_x_mm = support.centre_x_mm;
    frame.centre_y_mm = support.centre_y_mm;
    frame.width_mm = support.width_mm;
    frame.height_mm = support.height_mm;
    const double pixel_mm = std::max(geometry.width_mm / geometry.raster.width,
                                     geometry.height_mm / geometry.raster.height);
    const double half_pixel_mm = pixel_mm / 2.0;
    std::int64_t min_um = round_to_um(params.min_distance_mm);
    if (min_um < 1)
        min_um = 1;

    // The candidates of the image type (FR-002): the edge map of the chosen detector for a Photograph (the thresholds
    // are used by Canny only), the outlines of the flat shapes otherwise.
    const std::vector<SingularPoint> candidates =
        photograph ? photograph_singular_candidates(
                         geometry.raster, edge_map(geometry.raster, params.detector, params.low_threshold,
                                                   params.high_threshold),
                         frame)
                   : solid_singular_candidates(outlines, frame);
    if (outlines.empty() && candidates.empty())
        return kNoSingular;

    // The singular points are not checked by Context::accepts: they are added before any fill nail,
    // so only the support edge is checked here (clear_of_edge). Their spacing is select_singular's.
    bool dropped_outside = false;
    bool refused_edge = false;
    std::vector<SingularPoint> inside;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (!ctx.attempt())
            return kNone; // cancelled: no reason is kept
        if (layout_kind(support, half_pixel_mm, candidates[i].x_um, candidates[i].y_um) == 0)
            dropped_outside = true;
        else if (!ctx.clear_of_edge(candidates[i].x_um, candidates[i].y_um))
            refused_edge = true;
        else
            inside.push_back(candidates[i]);
    }
    const std::vector<SingularPoint> chosen = select_singular(inside, min_um, params.count);
    bool refused_spacing = chosen.size() < params.count && inside.size() > chosen.size();
    for (std::size_t i = 0; i < chosen.size(); ++i) {
        if (!ctx.attempt())
            return kNone;
        const std::uint32_t kind = layout_kind(support, half_pixel_mm, chosen[i].x_um, chosen[i].y_um);
        ctx.add_nail(kind, chosen[i].x_um, chosen[i].y_um);
    }
    const std::uint32_t singular_count = static_cast<std::uint32_t>(chosen.size());

    // The outline fill (FR-007a, research R9): the missing nails are shared between the loops of
    // the fill by length. A closed loop spreads its share between the nails already placed
    // (fill_positions), and so does an open chain, on its arc only. A pass
    // that leaves nails missing is followed by another, which fills the gaps.
    std::uint32_t outline_count = 0;
    const std::vector<Outline> fills = closed_fill_outlines(outlines, frame.columns, frame.rows);
    std::vector<std::vector<Point> > contours;
    std::vector<std::int64_t> lengths;
    std::vector<bool> is_open; // is_open[i]: contours[i] is an open chain
    for (std::size_t i = 0; i < fills.size(); ++i) {
        const std::vector<Point> polygon = outline_polygon(fills[i], frame);
        // An open chain is not clipped: layout_kind drops its nails outside the layout.
        if (!fills[i].closed) {
            if (polygon.size() < 2)
                continue;
            lengths.push_back(round_to_um(open_arc_length(polygon)));
            contours.push_back(polygon);
            is_open.push_back(true);
            continue;
        }
        if (polygon.size() < 3)
            continue;
        // The fill follows the outline inside the nailing area of the layout: the outline outside
        // it takes no nail (FR-007a).
        std::vector<std::vector<Point> > parts;
        if (params.nailing_area.size() >= 3)
            parts = nailing_area_parts(polygon, params.nailing_area);
        else
            parts.push_back(polygon);
        for (std::size_t k = 0; k < parts.size(); ++k) {
            lengths.push_back(round_to_um(closed_arc_length(parts[k])));
            contours.push_back(parts[k]);
            is_open.push_back(false);
        }
    }
    for (int pass = 0; pass < kFillPasses && ctx.nails().size() < params.count; ++pass) {
        const std::uint32_t missing = params.count - static_cast<std::uint32_t>(ctx.nails().size());
        const std::vector<std::uint32_t> shares = allocate_by_length(missing, lengths);
        std::uint32_t placed_now = 0;
        for (std::size_t i = 0; i < contours.size(); ++i) {
            if (shares[i] == 0)
                continue;
            bool cancelled = false;
            const std::vector<PointUm> positions =
                fill_positions(ctx, support, half_pixel_mm, contours[i], is_open[i], shares[i],
                               min_um, dropped_outside, refused_spacing, cancelled);
            if (cancelled)
                return kNone;
            for (std::size_t k = 0; k < positions.size(); ++k) {
                if (!ctx.attempt())
                    return kNone;
                const std::uint32_t kind = layout_kind(support, half_pixel_mm, positions[k].x, positions[k].y);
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
                ++placed_now;
            }
        }
        if (placed_now == 0)
            break;
    }
    ctx.set_singular_counts(singular_count, outline_count);

    if (ctx.nails().size() >= params.count)
        return kNone;
    if (dropped_outside)
        return kOutsideNailingArea;
    if (refused_spacing || refused_edge)
        return kMinDistance;
    return kNoRoom;
}

// The outline of the support clipped to the nailing area of the layout (Clipper2 intersection, in
// micrometres): the nails are placed inside the nailing area from the start, so
// the nails a method counts are the nails it keeps. A nailing area that cuts the outline into
// several parts keeps the largest one; an empty result when they do not meet.
std::vector<Point>
clipped_to_nailing_area(const std::vector<Point> &outline,
                        const std::vector<std::pair<double, double>> &nailing_area) {
    Clipper2Lib::Path64 subject;
    for (std::size_t i = 0; i < outline.size(); ++i)
        subject.push_back(Clipper2Lib::Point64(static_cast<std::int64_t>(::llround(outline[i].x * 1000.0)),
                                               static_cast<std::int64_t>(::llround(outline[i].y * 1000.0))));
    Clipper2Lib::Path64 clip;
    for (std::size_t i = 0; i < nailing_area.size(); ++i)
        clip.push_back(Clipper2Lib::Point64(
            static_cast<std::int64_t>(::llround(nailing_area[i].first * 1000.0)),
            static_cast<std::int64_t>(::llround(nailing_area[i].second * 1000.0))));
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

} // namespace

Geometry geometry_in_nailing_area(const Geometry &geometry, const Params &params) {
    Geometry clipped = Geometry();
    clipped.width_mm = geometry.width_mm;
    clipped.height_mm = geometry.height_mm;
    clipped.centre_x_mm = geometry.centre_x_mm;
    clipped.centre_y_mm = geometry.centre_y_mm;
    clipped.outline = geometry.outline;
    // The nails stay in the nailing area of the layout, as the layout's nailing area is kept in the
    // nails' own coordinates.
    if (params.nailing_area.size() >= 3)
        clipped.outline = clipped_to_nailing_area(clipped.outline, params.nailing_area);
    clipped.exclusions = geometry.exclusions;
    return clipped;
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
      min_distance_um_(std::max<std::int64_t>(1, round_to_um(params.min_distance_mm))),
      grid_(round_to_um(params.min_distance_mm)), nails_(),
      spacing_um_(round_to_um(params.grid_spacing_mm)), placed_singular_(0), placed_outline_(0),
      dropped_constraint_sides_(0) {}

bool Context::accepts(std::int64_t x_um, std::int64_t y_um) const {
    return grid_.accepts(x_um, y_um) && clear_of_edge(x_um, y_um);
}

bool Context::clear_of_edge(std::int64_t x_um, std::int64_t y_um) const {
    if (!params_.support_edge_rule)
        return true;
    return clear_of_outer_contour(geometry_.outline, min_distance_um_, PointUm{x_um, y_um});
}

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
        return place_singular; // spec 008: singular points of the image, place_singular above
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
    const Reason reason = method != NULL ? method(ctx) : kNoNailingArea;

    Result result = Result();
    result.cancelled = !tracker.finish();
    if (result.cancelled)
        return result; // no nails and no report: a cancelled run leaves no result

    result.nails = ctx.nails();
    // The nailing area of the layout: a nail outside it is dropped, and says so when nothing else
    // explains the shortfall.
    bool dropped_outside_nailing_area = false;
    if (!params.nailing_area.empty()) {
        const nails_io::Frame nailing_area = nails_io::Frame::from_polygon(params.nailing_area);
        std::vector<PlacedNail> kept;
        kept.reserve(result.nails.size());
        for (std::size_t i = 0; i < result.nails.size(); ++i) {
            const PlacedNail &nail = result.nails[i];
            if (nailing_area.contains(static_cast<double>(nail.x_um) / 1000.0,
                                      static_cast<double>(nail.y_um) / 1000.0))
                kept.push_back(nail);
            else
                dropped_outside_nailing_area = true;
        }
        result.nails.swap(kept);
    }
    Report &report = result.report;
    report.requested = params.count;
    report.placed = static_cast<std::uint32_t>(result.nails.size());
    report.reason = dropped_outside_nailing_area && reason == kNone ? kOutsideNailingArea : reason;
    report.has_spacing = params.placement == kMesh;
    report.spacing_um = ctx.spacing_um();
    report.nailing_areas = params.targets;
    report.placed_outer = 0;
    report.placed_exclusions = 0;
    report.placed_interior = 0;
    report.placed_singular = ctx.placed_singular();
    report.placed_outline = ctx.placed_outline();
    // The contour mode of a mesh writes the count of the shape sides it could not keep (ADR 0036).
    report.has_constraint_sides = params.placement == kMesh && contours_on(params);
    report.dropped_constraint_sides = ctx.dropped_constraint_sides();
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
    case kNoNailingArea:
        return "no_nailing_area";
    case kOutsideNailingArea:
        return "outside_nailing_area";
    case kNoSingular:
        return "no_singular";
    }
    return "none";
}

std::string report_json(const Report &report) {
    std::string json = "{\"requested\":" + loomora::internal::decimal(report.requested) +
                       ",\"placed\":" + loomora::internal::decimal(report.placed) +
                       ",\"placed_singular\":" + loomora::internal::decimal(report.placed_singular) +
                       ",\"placed_outline\":" + loomora::internal::decimal(report.placed_outline) + ",\"reason\":\"" +
                       reason_name(report.reason) + "\"";
    if (report.has_spacing)
        json += ",\"effective_spacing_mm\":" + format_mm(report.spacing_um);
    if (report.has_constraint_sides)
        json += ",\"dropped_constraint_sides\":" + loomora::internal::decimal(report.dropped_constraint_sides);
    json += ",\"placed_per_nailing_area\":{";
    bool first = true;
    append_nailing_area(json, first, report.nailing_areas.outer, "outer", report.placed_outer);
    append_nailing_area(json, first, report.nailing_areas.exclusions, "exclusions",
                        report.placed_exclusions);
    append_nailing_area(json, first, report.nailing_areas.interior, "interior",
                        report.placed_interior);
    json += "}}";
    return json;
}

} // namespace placement
} // namespace loomora
