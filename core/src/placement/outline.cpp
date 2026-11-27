#include "placement/outline.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/edges.hpp"
#include "placement/geometry.hpp"
#include "placement/placement.hpp"
#include "placement/raster.hpp"

namespace loomora {
namespace placement {

namespace {

// Length in millimetres of the segment from a to b. The operations are those of closed_arc_length, in
// the same order, so the walk over the segments ends exactly at the length of the polygon.
double segment_length(const Point &a, const Point &b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    return std::sqrt(dx * dx + dy * dy);
}

// Edge mass (research R6): rho = (51 + 2 w) / 510, the integer form of alpha + w / 255 with alpha = 1/10. A
// sample's mass is its length in micrometres times (51 + 2 w), in units of 1/510 of the mass density.
const std::int64_t kRhoBase = 51;
const std::int64_t kRhoPerWeight = 2;

// The sampling step is min(d_min, diameter) / 10 (research R6), and a contour has at most 1,000,000 samples.
const std::int64_t kSampleDivisor = 10;
const std::int64_t kMaxSamples = 1000000;

// The outline weight reads the pixels within Euclidean distance 2 px: dx * dx + dy * dy <= 4.
const std::int64_t kWeightRadiusSq = 4;

// The shares of the edge placement are masses. When the largest one exceeds 2^46, all of them are shifted right
// by the same amount, so that n (at most 100,000) times a share stays below 2^63. Only the ratio matters.
const std::int64_t kMaxShare = static_cast<std::int64_t>(1) << 46;

// A contour in micrometres: the vertices (the millimetre coordinates times 1000) and the length of each segment,
// segment i joining vertex i to vertex (i + 1) % size. Built once per contour.
struct PathUm {
    std::vector<double> x;
    std::vector<double> y;
    std::vector<double> seg_len;
};

PathUm path_of(const std::vector<Point> &polygon) {
    PathUm path;
    const std::size_t m = polygon.size();
    path.x.resize(m);
    path.y.resize(m);
    path.seg_len.resize(m);
    for (std::size_t i = 0; i < m; ++i) {
        path.x[i] = polygon[i].x * 1000.0;
        path.y[i] = polygon[i].y * 1000.0;
    }
    for (std::size_t i = 0; i < m; ++i) {
        const std::size_t next = (i + 1) % m;
        const double dx = path.x[next] - path.x[i];
        const double dy = path.y[next] - path.y[i];
        path.seg_len[i] = std::sqrt(dx * dx + dy * dy);
    }
    return path;
}

// The position of a walk over a path by arc length. The queries come in non-decreasing order, so the
// segment only moves forward.
struct Cursor {
    std::size_t seg;
    double seg_start; // arc length of the start of segment seg, micrometres
    Cursor() : seg(0), seg_start(0.0) {}
};

// The point at arc length s (micrometres) of the path, in micrometres. A vertex belongs to the segment it
// starts; a zero-length segment has no interior point and its start is used.
void point_at(const PathUm &path, Cursor &cursor, double s, double &x, double &y) {
    const std::size_t m = path.x.size();
    while (cursor.seg + 1 < m && cursor.seg_start + path.seg_len[cursor.seg] < s) {
        cursor.seg_start += path.seg_len[cursor.seg];
        ++cursor.seg;
    }
    const std::size_t a = cursor.seg;
    const std::size_t b = (cursor.seg + 1) % m;
    const double seg_len = path.seg_len[a];
    double t = seg_len > 0.0 ? (s - cursor.seg_start) / seg_len : 0.0;
    if (t < 0.0)
        t = 0.0;
    if (t > 1.0)
        t = 1.0;
    x = path.x[a] + (path.x[b] - path.x[a]) * t;
    y = path.y[a] + (path.y[b] - path.y[a]) * t;
}

// Rounds micrometres to the nearest whole micrometre, ties away from zero (research R4, rule 4).
std::int64_t round_um(double um) {
    const bool negative = um < 0.0;
    const double magnitude = negative ? -um : um;
    std::int64_t whole = static_cast<std::int64_t>(magnitude);
    const double fraction = magnitude - static_cast<double>(whole);
    if (fraction >= 0.5)
        ++whole;
    return negative ? -whole : whole;
}

// The length of a contour, rounded to the micrometre, as the outline placement counts it.
std::int64_t length_um_of(const std::vector<Point> &polygon) {
    return round_to_um(closed_arc_length(polygon));
}

// The bounding box of a polygon in micrometres.
struct BoxUm {
    double x0;
    double y0;
    double x1;
    double y1;
};

BoxUm box_of(const std::vector<Point> &polygon) {
    BoxUm box;
    box.x0 = box.x1 = polygon[0].x * 1000.0;
    box.y0 = box.y1 = polygon[0].y * 1000.0;
    for (std::size_t i = 1; i < polygon.size(); ++i) {
        const double x = polygon[i].x * 1000.0;
        const double y = polygon[i].y * 1000.0;
        if (x < box.x0)
            box.x0 = x;
        if (x > box.x1)
            box.x1 = x;
        if (y < box.y0)
            box.y0 = y;
        if (y > box.y1)
            box.y1 = y;
    }
    return box;
}

// The pixel (column, row) of a point of the box on a picture of width by height pixels (research R3): column
// from the left edge, row from the top edge, clamped to the picture.
void pixel_of(double x, double y, const BoxUm &box, std::uint32_t width, std::uint32_t height,
              std::int64_t &column, std::int64_t &row) {
    const double fx = (x - box.x0) * static_cast<double>(width) / (box.x1 - box.x0);
    const double fy = (box.y1 - y) * static_cast<double>(height) / (box.y1 - box.y0);
    if (fx < 0.0)
        column = 0;
    else if (fx >= static_cast<double>(width))
        column = static_cast<std::int64_t>(width) - 1;
    else
        column = static_cast<std::int64_t>(fx);
    if (fy < 0.0)
        row = 0;
    else if (fy >= static_cast<double>(height))
        row = static_cast<std::int64_t>(height) - 1;
    else
        row = static_cast<std::int64_t>(fy);
}

// The largest edge value within Euclidean distance 2 px of the pixel (column, row). The pixels outside the
// picture are not counted.
std::uint32_t weight_at(const std::vector<std::uint8_t> &edges, std::uint32_t width, std::uint32_t height,
                        std::int64_t column, std::int64_t row) {
    std::uint32_t best = 0;
    for (std::int64_t dy = -2; dy <= 2; ++dy) {
        for (std::int64_t dx = -2; dx <= 2; ++dx) {
            if (dx * dx + dy * dy > kWeightRadiusSq)
                continue;
            const std::int64_t x = column + dx;
            const std::int64_t y = row + dy;
            if (x < 0 || y < 0 || x >= static_cast<std::int64_t>(width) || y >= static_cast<std::int64_t>(height))
                continue;
            const std::uint32_t value = edges[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)];
            if (value > best)
                best = value;
        }
    }
    return best;
}

// Length in micrometres of sample j of a contour of the given length, sampled with the given step: the last
// sample ends at the perimeter.
std::int64_t sample_length(std::int64_t length_um, std::int64_t step_um, std::size_t j) {
    const std::int64_t rest = length_um - static_cast<std::int64_t>(j) * step_um;
    return rest < step_um ? rest : step_um;
}

// The mass of a sample in units of micrometres times (51 + 2 w).
std::int64_t rho_units(std::uint32_t weight) {
    return kRhoBase + kRhoPerWeight * static_cast<std::int64_t>(weight);
}

// The total mass of a contour in the same units: the sum of its samples' lengths times their rho units.
std::int64_t mass_of(std::int64_t length_um, std::int64_t step_um, const std::vector<std::uint32_t> &weights) {
    std::int64_t mass = 0;
    for (std::size_t j = 0; j < weights.size(); ++j)
        mass += sample_length(length_um, step_um, j) * rho_units(weights[j]);
    return mass;
}

// A polygon moved by minus the composition offset (research D7). With a zero offset the coordinates are unchanged.
std::vector<Point> moved_polygon(const std::vector<Point> &polygon, const Params &params) {
    std::vector<Point> moved;
    moved.reserve(polygon.size());
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Point p = {polygon[i].x - params.offset_x_mm, polygon[i].y - params.offset_y_mm};
        moved.push_back(p);
    }
    return moved;
}

// The support of the outline and edge placements, moved by minus the composition offset (research D7): the nails
// are stored relative to the support centre, so the outline and the exclusions they are placed on are the support
// seen from the layout at its offset. Only the polygons are copied; the raster stays with the geometry of the context.
Geometry support_moved_by_offset(const Geometry &geometry, const Params &params) {
    Geometry moved = Geometry();
    moved.width_mm = geometry.width_mm;
    moved.height_mm = geometry.height_mm;
    moved.outline = moved_polygon(geometry.outline, params);
    for (std::size_t i = 0; i < geometry.exclusions.size(); ++i)
        moved.exclusions.push_back(moved_polygon(geometry.exclusions[i], params));
    return moved;
}

} // namespace

void selected_contours(const Params &params, const Geometry &geometry,
                       std::vector<const std::vector<Point> *> &contours,
                       std::vector<std::uint32_t> &kinds) {
    if (params.targets.outer) {
        contours.push_back(&geometry.outline);
        kinds.push_back(kKindBoundary);
    }
    if (params.targets.exclusions) {
        for (std::size_t i = 0; i < geometry.exclusions.size(); ++i) {
            contours.push_back(&geometry.exclusions[i]);
            kinds.push_back(kKindExclusionBoundary);
        }
    }
}

std::vector<PointUm> place_on_contour(const std::vector<Point> &polygon, std::uint32_t n) {
    std::vector<PointUm> nails;
    const std::size_t m = polygon.size();
    const double length = closed_arc_length(polygon);
    if (n == 0 || m < 2 || !(length > 0.0))
        return nails;
    nails.reserve(n);

    // The targets grow with k, so the segment that holds the target only moves forward. Segment seg goes
    // from polygon[seg] to polygon[(seg + 1) % m] and starts at the arc length seg_start.
    std::size_t seg = 0;
    double seg_start = 0.0;
    double seg_len = segment_length(polygon[0], polygon[1]);
    for (std::uint32_t k = 0; k < n; ++k) {
        const double target = (static_cast<double>(k) + 0.5) * length / static_cast<double>(n);
        while (seg + 1 < m && seg_start + seg_len < target) {
            seg_start += seg_len;
            ++seg;
            seg_len = segment_length(polygon[seg], polygon[(seg + 1) % m]);
        }
        // A zero-length segment (two equal vertices) has no interior point: its start is used.
        double t = seg_len > 0.0 ? (target - seg_start) / seg_len : 0.0;
        if (t < 0.0)
            t = 0.0;
        if (t > 1.0)
            t = 1.0;
        const Point &a = polygon[seg];
        const Point &b = polygon[(seg + 1) % m];
        PointUm nail;
        nail.x = round_to_um(a.x + (b.x - a.x) * t);
        nail.y = round_to_um(a.y + (b.y - a.y) * t);
        nails.push_back(nail);
    }
    return nails;
}

std::vector<std::uint32_t> allocate_by_length(std::uint32_t n,
                                              const std::vector<std::int64_t> &lengths_um) {
    const std::size_t m = lengths_um.size();
    std::vector<std::uint32_t> share(m, 0u);
    std::int64_t total = 0;
    for (std::size_t i = 0; i < m; ++i)
        total += lengths_um[i];
    if (n == 0 || total <= 0)
        return share;

    // n * L_i stays in 64 bits: n is at most 100,000 and one contour is at most about 1.4e12 micrometres
    // (100,000 segments of at most a 10 m frame diagonal).
    std::vector<std::int64_t> remainder(m, 0);
    std::uint64_t given = 0;
    for (std::size_t i = 0; i < m; ++i) {
        const std::int64_t exact = static_cast<std::int64_t>(n) * lengths_um[i];
        share[i] = static_cast<std::uint32_t>(exact / total);
        remainder[i] = exact % total;
        given += share[i];
    }

    // The remainders sum to a whole number of T, so fewer than m of them are the leftover count: the
    // leftover nails go to the largest remainders, ties to the smaller index. A zero remainder is never
    // one of them.
    std::vector<std::size_t> order(m);
    for (std::size_t i = 0; i < m; ++i)
        order[i] = i;
    std::sort(order.begin(), order.end(), [&remainder](std::size_t a, std::size_t b) {
        if (remainder[a] != remainder[b])
            return remainder[a] > remainder[b];
        return a < b;
    });
    const std::uint64_t left = static_cast<std::uint64_t>(n) - given;
    for (std::uint64_t k = 0; k < left && k < m; ++k)
        ++share[order[static_cast<std::size_t>(k)]];
    return share;
}

Reason place_outline(Context &ctx) {
    const Params &params = ctx.params();
    const Geometry support = support_moved_by_offset(ctx.geometry(), params);

    std::vector<const std::vector<Point> *> contours;
    std::vector<std::uint32_t> kinds;
    selected_contours(params, support, contours, kinds);

    std::vector<std::int64_t> lengths(contours.size(), 0);
    bool any = false;
    for (std::size_t i = 0; i < contours.size(); ++i) {
        lengths[i] = round_to_um(closed_arc_length(*contours[i]));
        if (lengths[i] > 0)
            any = true;
    }
    if (!any)
        return kNoZone;

    const std::vector<std::uint32_t> shares = allocate_by_length(params.count, lengths);

    // The minimum distance in micrometres, at least 1 as in the distance grid.
    std::int64_t min_um = round_to_um(params.min_distance_mm);
    if (min_um < 1)
        min_um = 1;

    for (std::size_t i = 0; i < contours.size(); ++i) {
        // A contour holds at most floor(L / d_min) nails; the count above that is dropped, not moved to
        // another contour (research R5).
        std::uint32_t wanted = shares[i];
        const std::int64_t cap = lengths[i] / min_um;
        if (static_cast<std::int64_t>(wanted) > cap)
            wanted = static_cast<std::uint32_t>(cap);

        const std::vector<PointUm> positions = place_on_contour(*contours[i], wanted);
        for (std::size_t k = 0; k < positions.size(); ++k) {
            if (!ctx.attempt())
                return kNone; // cancelled: the run leaves no result, so no reason is kept
            if (ctx.accepts(positions[k].x, positions[k].y))
                ctx.add_nail(kinds[i], positions[k].x, positions[k].y);
        }
    }

    // A nail dropped by the cap or by the minimum distance leaves the run short of the request.
    return ctx.nails().size() < params.count ? kMinDistance : kNone;
}

std::int64_t sample_step_um(std::int64_t length_um, std::int64_t d_min_um, std::int64_t diameter_um) {
    std::int64_t step = (d_min_um < diameter_um ? d_min_um : diameter_um) / kSampleDivisor;
    if (step < 1)
        step = 1;
    // length / step above kMaxSamples: the step is raised to ceil(length / kMaxSamples).
    if (length_um > kMaxSamples * step)
        step = (length_um + kMaxSamples - 1) / kMaxSamples;
    return step;
}

std::vector<std::uint32_t> sample_weights(const std::vector<Point> &contour, const std::vector<Point> &outline,
                                          std::int64_t step_um, const std::vector<std::uint8_t> &edges,
                                          std::uint32_t width, std::uint32_t height) {
    std::vector<std::uint32_t> weights;
    const std::int64_t length_um = length_um_of(contour);
    if (contour.size() < 2 || outline.empty() || length_um <= 0 || step_um < 1 || width == 0 || height == 0 ||
        edges.size() != static_cast<std::size_t>(width) * height)
        return weights;
    const BoxUm box = box_of(outline);
    if (!(box.x1 > box.x0 && box.y1 > box.y0))
        return weights;

    const PathUm path = path_of(contour);
    const std::int64_t count = (length_um + step_um - 1) / step_um;
    weights.reserve(static_cast<std::size_t>(count));
    Cursor cursor;
    for (std::int64_t j = 0; j < count; ++j) {
        double x = 0.0;
        double y = 0.0;
        point_at(path, cursor, static_cast<double>(j * step_um), x, y);
        std::int64_t column = 0;
        std::int64_t row = 0;
        pixel_of(x, y, box, width, height, column, row);
        weights.push_back(weight_at(edges, width, height, column, row));
    }
    return weights;
}

std::vector<PointUm> place_on_quantiles(const std::vector<Point> &contour, std::uint32_t n, std::int64_t step_um,
                                        const std::vector<std::uint32_t> &weights) {
    std::vector<PointUm> nails;
    const std::int64_t length_um = length_um_of(contour);
    if (n == 0 || contour.size() < 2 || length_um <= 0 || step_um < 1 || weights.empty())
        return nails;

    // cumulative[j] is the mass before sample j, in the units of mass_of (micrometres times 51 + 2 w).
    std::vector<std::int64_t> cumulative(weights.size() + 1, 0);
    for (std::size_t j = 0; j < weights.size(); ++j)
        cumulative[j + 1] = cumulative[j] + sample_length(length_um, step_um, j) * rho_units(weights[j]);
    const std::int64_t total = cumulative.back();

    // Nail k sits at the mass total (2k + 1) / (2n). With twice_n = 2n and total = whole * twice_n + rest, that
    // mass is target + fraction / twice_n, where target and fraction are integers: no rounding before the end.
    // Every product stays below 2^63 for a contour of up to about 10^12 micrometres.
    const std::int64_t twice_n = 2 * static_cast<std::int64_t>(n);
    const std::int64_t whole = total / twice_n;
    const std::int64_t rest = total % twice_n;
    const PathUm path = path_of(contour);
    Cursor cursor;
    std::size_t j = 0;
    nails.reserve(n);
    for (std::uint32_t k = 0; k < n; ++k) {
        const std::int64_t odd = 2 * static_cast<std::int64_t>(k) + 1;
        const std::int64_t spread = odd * rest;
        const std::int64_t target = odd * whole + spread / twice_n;
        const std::int64_t fraction = spread % twice_n;
        while (j + 1 < weights.size() && cumulative[j + 1] <= target)
            ++j;

        // The target lies in sample j, after (target - cumulative[j] + fraction / twice_n) mass units. A
        // micrometre of sample j carries rho_units(w_j) mass units, so the offset along it is the quotient
        // below, an exact rational whose whole part is added to the start of the sample.
        const std::int64_t inside = target - cumulative[j];
        const std::int64_t denominator = twice_n * rho_units(weights[j]);
        const std::int64_t numerator = inside * twice_n + fraction;
        const std::int64_t offset = numerator / denominator;
        const std::int64_t remainder = numerator % denominator;
        const double arc = static_cast<double>(static_cast<std::int64_t>(j) * step_um + offset) +
                           static_cast<double>(remainder) / static_cast<double>(denominator);
        double x = 0.0;
        double y = 0.0;
        point_at(path, cursor, arc, x, y);
        PointUm nail;
        nail.x = round_um(x);
        nail.y = round_um(y);
        nails.push_back(nail);
    }
    return nails;
}

Reason place_edge(Context &ctx) {
    const Params &params = ctx.params();
    const Geometry &geometry = ctx.geometry();
    // The contours, and the frame the picture is mapped on (the bounding box of the outline), move with the offset.
    const Geometry support = support_moved_by_offset(geometry, params);

    std::vector<const std::vector<Point> *> contours;
    std::vector<std::uint32_t> kinds;
    selected_contours(params, support, contours, kinds);
    std::vector<std::int64_t> lengths(contours.size(), 0);
    bool any = false;
    for (std::size_t i = 0; i < contours.size(); ++i) {
        lengths[i] = length_um_of(*contours[i]);
        if (lengths[i] > 0)
            any = true;
    }
    if (!any)
        return kNoZone;
    if (!is_valid_raster(geometry.raster))
        return kNoEdge; // no picture, so no edge

    // The minimum distance and the diameter in micrometres; the minimum is at least 1, as in the distance grid.
    std::int64_t d_min_um = round_to_um(params.min_distance_mm);
    if (d_min_um < 1)
        d_min_um = 1;
    const std::int64_t diameter_um = round_to_um(params.nail_diameter_mm);

    // The edge map of the detector: the sample weights of every contour read it.
    const std::uint32_t width = geometry.raster.width;
    const std::uint32_t height = geometry.raster.height;
    const std::vector<std::uint8_t> edges =
        edge_map(geometry.raster, params.detector, params.low_threshold, params.high_threshold);

    std::vector<std::int64_t> steps(contours.size(), 1);
    std::vector<std::vector<std::uint32_t> > weights(contours.size());
    std::vector<std::int64_t> masses(contours.size(), 0);
    bool edge_found = false;
    for (std::size_t i = 0; i < contours.size(); ++i) {
        if (lengths[i] <= 0)
            continue;
        steps[i] = sample_step_um(lengths[i], d_min_um, diameter_um);
        weights[i] = sample_weights(*contours[i], support.outline, steps[i], edges, width, height);
        masses[i] = mass_of(lengths[i], steps[i], weights[i]);
        for (std::size_t j = 0; j < weights[i].size(); ++j) {
            if (weights[i][j] > 0)
                edge_found = true;
        }
    }
    // No strong edge in the chosen zones: the edge placement places no nail (research R6, data-model.md section 4).
    if (!edge_found)
        return kNoEdge;

    // The shares are the masses, shifted together when the largest is above kMaxShare (see there).
    std::int64_t largest = 0;
    for (std::size_t i = 0; i < masses.size(); ++i) {
        if (masses[i] > largest)
            largest = masses[i];
    }
    int shift = 0;
    while ((largest >> shift) > kMaxShare)
        ++shift;
    std::vector<std::int64_t> shares(contours.size(), 0);
    for (std::size_t i = 0; i < shares.size(); ++i)
        shares[i] = masses[i] >> shift;
    const std::vector<std::uint32_t> allocation = allocate_by_length(params.count, shares);

    for (std::size_t i = 0; i < contours.size(); ++i) {
        // Each contour holds at most floor(L / d_min) nails; the count above that is dropped (research R5).
        std::uint32_t wanted = allocation[i];
        const std::int64_t cap = lengths[i] / d_min_um;
        if (static_cast<std::int64_t>(wanted) > cap)
            wanted = static_cast<std::uint32_t>(cap);
        if (wanted == 0)
            continue;

        const std::vector<PointUm> positions = place_on_quantiles(*contours[i], wanted, steps[i], weights[i]);
        for (std::size_t k = 0; k < positions.size(); ++k) {
            if (!ctx.attempt())
                return kNone; // cancelled: the run leaves no result, so no reason is kept
            if (ctx.accepts(positions[k].x, positions[k].y))
                ctx.add_nail(kinds[i], positions[k].x, positions[k].y);
        }
    }

    return ctx.nails().size() < params.count ? kMinDistance : kNone;
}

} // namespace placement
} // namespace loomora
