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
#include "placement/singular.hpp"

namespace loomora {
namespace placement {

namespace {

// Length in millimetres of the segment from a to b. The operations are those of closed_arc_length and
// open_arc_length, in the same order, so the walk over the segments ends exactly at the length of the chain.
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

// The pixel (column, row) of a point of the box on an image of width by height pixels (research R3): column
// from the left edge, row from the top edge, clamped to the image.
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
// image are not counted.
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

// The corner test of singular.cpp on doubles, with the integer constants of singular.hpp: the squared cosine of the
// corner angle is kCornerCos2Num / kCornerCos2Den. A relative margin keeps a turn of exactly the angle, such as the
// turn of a regular 12-gon, from being a corner after the rounding of its vertices.
constexpr double kCos2Num = static_cast<double>(kCornerCos2Num);
constexpr double kCos2Den = static_cast<double>(kCornerCos2Den);
constexpr double kTurnTieRelative = 1.0e-9;

// A sharp corner of a contour: the index of its vertex, and its strength, -dot of the two segments at the vertex (the
// turn measure of singular.cpp, larger for a sharper turn and for longer segments).
struct Corner {
    std::size_t vertex;
    double strength;
};

// One nail of a contour under the corner rule: a corner (its vertex), or a fill nail (vertex 0, not used).
struct Target {
    double arc_um;      // arc length from vertex 0, in micrometres, in [0, length)
    bool corner;
    std::size_t vertex;
};

bool same_point(const Point &a, const Point &b) { return a.x == b.x && a.y == b.y; }

// The sharp corners of a closed polygon, in contour order. A vertex is a corner when the polygon turns at it by more
// than the corner angle: dot >= 0 and kCos2Den dot^2 >= kCos2Num |a|^2 |b|^2, with a the segment into the vertex and b
// the segment out of it. The segments join the neighbouring vertices, because a vector polygon has no pixel arm, and a
// repeated vertex is skipped, since its segment has no direction.
std::vector<Corner> corners_of(const std::vector<Point> &polygon) {
    std::vector<std::size_t> vertex;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        if (vertex.empty() || !same_point(polygon[vertex.back()], polygon[i]))
            vertex.push_back(i);
    }
    while (vertex.size() > 1 && same_point(polygon[vertex.back()], polygon[vertex.front()]))
        vertex.pop_back();

    std::vector<Corner> corners;
    const std::size_t m = vertex.size();
    if (m < 3)
        return corners;
    for (std::size_t k = 0; k < m; ++k) {
        const Point &before = polygon[vertex[(k + m - 1) % m]];
        const Point &at = polygon[vertex[k]];
        const Point &after = polygon[vertex[(k + 1) % m]];
        const double ax = at.x - before.x;
        const double ay = at.y - before.y;
        const double bx = after.x - at.x;
        const double by = after.y - at.y;
        const double dot = ax * bx + ay * by;
        const double na = ax * ax + ay * ay;
        const double nb = bx * bx + by * by;
        const bool at_most_angle = dot >= 0.0 &&
                                   kCos2Den * dot * dot + kTurnTieRelative * na * nb >= kCos2Num * na * nb;
        if (!at_most_angle) {
            const Corner corner = {vertex[k], -dot};
            corners.push_back(corner);
        }
    }
    return corners;
}

// The `count` strongest corners, in contour order. The stronger corner comes first, and a tie goes to the corner
// that comes first along the contour (the stable sort keeps the contour order).
std::vector<Corner> strongest_corners(std::vector<Corner> corners, std::size_t count) {
    std::stable_sort(corners.begin(), corners.end(),
                     [](const Corner &a, const Corner &b) { return a.strength > b.strength; });
    corners.erase(corners.begin() + static_cast<std::ptrdiff_t>(count), corners.end());
    std::sort(corners.begin(), corners.end(), [](const Corner &a, const Corner &b) { return a.vertex < b.vertex; });
    return corners;
}

// The fill nails of the stretches between consecutive corners: the stretch from a corner runs to the next corner, and
// the last one to the first corner. The fill nails share the stretches by arc length (allocate_by_length), and each
// stretch takes its share at the half steps of place_on_contour, so no fill nail sits on a corner. `arc_of_vertex`
// holds the arc length of each vertex, and `length_um` the length of the contour.
void add_fill_targets(const std::vector<Corner> &corners, const std::vector<double> &arc_of_vertex, double length_um,
                      std::uint32_t fill, std::vector<Target> &targets) {
    const std::size_t k = corners.size();
    std::vector<double> start(k);
    std::vector<double> span(k);
    std::vector<std::int64_t> span_um(k);
    for (std::size_t j = 0; j < k; ++j)
        start[j] = arc_of_vertex[corners[j].vertex];
    for (std::size_t j = 0; j < k; ++j) {
        const double stop = j + 1 < k ? start[j + 1] : start[0] + length_um;
        span[j] = stop - start[j];
        span_um[j] = round_um(span[j]);
    }
    const std::vector<std::uint32_t> share = allocate_by_length(fill, span_um);
    for (std::size_t j = 0; j < k; ++j) {
        for (std::uint32_t i = 0; i < share[j]; ++i) {
            double arc = start[j] + (static_cast<double>(i) + 0.5) * span[j] / static_cast<double>(share[j]);
            if (arc >= length_um)
                arc -= length_um;
            const Target target = {arc, false, 0};
            targets.push_back(target);
        }
    }
}

// The nails of one closed contour under the corner rule of place_outline. A contour without a corner is spaced by
// place_on_contour. Otherwise each corner takes a nail, and the fill nails follow the corners. With more corners
// than nails, the strongest corners keep the nails and no fill nail is placed. The nails come in position order
// along the contour.
std::vector<PointUm> place_with_corners(const std::vector<Point> &polygon, std::uint32_t n) {
    std::vector<Corner> corners = corners_of(polygon);
    if (corners.empty())
        return place_on_contour(polygon, n);
    const bool with_fill = corners.size() <= n;
    if (!with_fill)
        corners = strongest_corners(corners, n);

    const PathUm path = path_of(polygon);
    // arc[i] is the arc length of vertex i from vertex 0, in micrometres. The last segment closes the contour.
    std::vector<double> arc(polygon.size(), 0.0);
    for (std::size_t i = 1; i < polygon.size(); ++i)
        arc[i] = arc[i - 1] + path.seg_len[i - 1];
    const double length_um = arc.back() + path.seg_len.back();

    std::vector<Target> targets;
    for (std::size_t j = 0; j < corners.size(); ++j) {
        const Target target = {arc[corners[j].vertex], true, corners[j].vertex};
        targets.push_back(target);
    }
    if (with_fill)
        add_fill_targets(corners, arc, length_um, n - static_cast<std::uint32_t>(corners.size()), targets);
    std::stable_sort(targets.begin(), targets.end(),
                     [](const Target &a, const Target &b) { return a.arc_um < b.arc_um; });

    std::vector<PointUm> nails;
    nails.reserve(targets.size());
    Cursor cursor; // the fill nails come in arc order, so the cursor only moves forward
    for (std::size_t t = 0; t < targets.size(); ++t) {
        PointUm nail;
        if (targets[t].corner) {
            const Point &p = polygon[targets[t].vertex];
            nail.x = round_to_um(p.x);
            nail.y = round_to_um(p.y);
        } else {
            double x = 0.0;
            double y = 0.0;
            point_at(path, cursor, targets[t].arc_um, x, y);
            nail.x = round_um(x);
            nail.y = round_um(y);
        }
        nails.push_back(nail);
    }
    return nails;
}

// The n nails of a chain of `segments` segments at equal arc length (research R5): nail k sits at arc length
// (k + 0.5) length / n from the first vertex, where length is the total length of those segments. Segment i runs
// from polygon[i] to polygon[(i + 1) % m], so a closed polygon has m segments and an open chain m - 1. The result
// is empty when n is 0 or the chain has no segment or no length.
std::vector<PointUm> place_on_segments(const std::vector<Point> &polygon, std::size_t segments,
                                       double length, std::uint32_t n) {
    std::vector<PointUm> nails;
    const std::size_t m = polygon.size();
    if (n == 0 || m < 2 || segments == 0 || !(length > 0.0))
        return nails;
    nails.reserve(n);

    // The targets grow with k, so the segment that holds the target only moves forward. Segment seg goes
    // from polygon[seg] to polygon[(seg + 1) % m] and starts at the arc length seg_start.
    std::size_t seg = 0;
    double seg_start = 0.0;
    double seg_len = segment_length(polygon[0], polygon[1]);
    for (std::uint32_t k = 0; k < n; ++k) {
        const double target = (static_cast<double>(k) + 0.5) * length / static_cast<double>(n);
        while (seg + 1 < segments && seg_start + seg_len < target) {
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
    return place_on_segments(polygon, polygon.size(), closed_arc_length(polygon), n);
}

std::vector<PointUm> place_on_open_arc(const std::vector<Point> &chain, std::uint32_t n) {
    if (chain.size() < 2)
        return std::vector<PointUm>();
    return place_on_segments(chain, chain.size() - 1, open_arc_length(chain), n);
}

std::vector<PointUm> place_on_open_chain(const std::vector<Point> &chain, std::uint32_t n,
                                         std::int64_t min_um) {
    const std::int64_t cap = round_to_um(open_arc_length(chain)) / min_um;
    if (static_cast<std::int64_t>(n) > cap)
        n = static_cast<std::uint32_t>(cap);
    return place_on_open_arc(chain, n);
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
    const Geometry support = geometry_in_nailing_area(ctx.geometry(), params);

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
        return kNoNailingArea;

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

        const std::vector<PointUm> positions = place_with_corners(*contours[i], wanted);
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

} // namespace placement
} // namespace loomora
