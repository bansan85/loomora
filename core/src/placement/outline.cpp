#include "placement/outline.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/placement.hpp"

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

} // namespace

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
    const Geometry &geometry = ctx.geometry();

    // The selected contours in generation order: the outer contour, then the exclusion polygons by index.
    std::vector<const std::vector<Point> *> contours;
    std::vector<std::uint32_t> kinds;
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

} // namespace placement
} // namespace loomora
