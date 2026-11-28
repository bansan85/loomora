#include "placement/singular.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "loomora.h"
#include "loomora_placement.h"

namespace loomora {
namespace placement {

namespace {

// Unsigned integers of 32-bit limbs, least significant first: exact products for the Otsu criterion, which can
// exceed 64 bits for a large picture.
typedef std::vector<std::uint32_t> Limbs;

void trim(Limbs &value) {
    while (value.size() > 1 && value.back() == 0)
        value.pop_back();
}

Limbs limbs_of(std::uint64_t value) {
    Limbs out;
    out.push_back(static_cast<std::uint32_t>(value & 0xffffffffu));
    out.push_back(static_cast<std::uint32_t>(value >> 32));
    trim(out);
    return out;
}

Limbs multiply(const Limbs &a, const Limbs &b) {
    Limbs out(a.size() + b.size(), 0u);
    for (std::size_t i = 0; i < a.size(); ++i) {
        std::uint64_t carry = 0;
        for (std::size_t j = 0; j < b.size(); ++j) {
            const std::uint64_t cur =
                static_cast<std::uint64_t>(out[i + j]) + static_cast<std::uint64_t>(a[i]) * b[j] + carry;
            out[i + j] = static_cast<std::uint32_t>(cur & 0xffffffffu);
            carry = cur >> 32;
        }
        out[i + b.size()] = static_cast<std::uint32_t>(carry);
    }
    trim(out);
    return out;
}

// The sign of a - b: -1, 0 or 1.
int compare(Limbs a, Limbs b) {
    trim(a);
    trim(b);
    if (a.size() != b.size())
        return a.size() < b.size() ? -1 : 1;
    for (std::size_t i = a.size(); i-- > 0;) {
        if (a[i] != b[i])
            return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}

// Identifier of a corner of the pixel grid: y * (width + 1) + x.
typedef std::uint64_t VertexId;

// One unit step of the outline between two corners. The shape lies on the left of the step, with y pointing down.
struct Step {
    VertexId from;
    VertexId to;
};

PixelPoint point_of(VertexId id, std::uint64_t stride) {
    PixelPoint p;
    p.x = static_cast<std::int32_t>(id % stride);
    p.y = static_cast<std::int32_t>(id / stride);
    return p;
}

// Traces the outlines of a shape mask (1 for the shape, row-major, width by height pixels). A step is made for every
// side between a shape pixel and a background pixel of the picture; the sides on the picture border are not made, so
// a shape that meets the border gives open chains. Chains that start at a corner no step enters are walked first; the
// closed loops come after. At a corner where two shape pixels touch diagonally, the first unused step is taken.
std::vector<Outline> trace_shape(const std::vector<std::uint8_t> &shape, std::uint32_t width, std::uint32_t height) {
    const std::uint64_t stride = static_cast<std::uint64_t>(width) + 1u;
    std::vector<Step> steps;
    for (std::uint32_t r = 0; r < height; ++r) {
        for (std::uint32_t c = 0; c < width; ++c) {
            const std::size_t cell = static_cast<std::size_t>(r) * width + c;
            if (shape[cell] == 0)
                continue;
            const VertexId top_left = static_cast<VertexId>(r) * stride + c;
            const VertexId top_right = top_left + 1u;
            const VertexId bottom_left = top_left + stride;
            const VertexId bottom_right = bottom_left + 1u;
            if (r > 0 && shape[cell - width] == 0) {
                Step s = {top_left, top_right};
                steps.push_back(s);
            }
            if (r + 1 < height && shape[cell + width] == 0) {
                Step s = {bottom_right, bottom_left};
                steps.push_back(s);
            }
            if (c > 0 && shape[cell - 1] == 0) {
                Step s = {bottom_left, top_left};
                steps.push_back(s);
            }
            if (c + 1 < width && shape[cell + 1] == 0) {
                Step s = {top_right, bottom_right};
                steps.push_back(s);
            }
        }
    }

    const std::size_t none = std::numeric_limits<std::size_t>::max();
    std::vector<std::pair<VertexId, std::size_t> > out_by_from;
    std::vector<VertexId> into;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        out_by_from.push_back(std::make_pair(steps[i].from, i));
        into.push_back(steps[i].to);
    }
    std::sort(out_by_from.begin(), out_by_from.end());
    std::sort(into.begin(), into.end());
    std::vector<bool> used(steps.size(), false);

    // The first unused step that leaves a corner, or none.
    auto next_step = [&](VertexId v) -> std::size_t {
        auto it =
            std::lower_bound(out_by_from.begin(), out_by_from.end(), std::make_pair(v, std::size_t(0)));
        for (; it != out_by_from.end() && it->first == v; ++it) {
            if (!used[it->second])
                return it->second;
        }
        return none;
    };
    // The number of steps that enter a corner.
    auto in_degree = [&](VertexId v) -> std::ptrdiff_t {
        return std::upper_bound(into.begin(), into.end(), v) - std::lower_bound(into.begin(), into.end(), v);
    };
    auto walk = [&](std::size_t first, bool closed) -> Outline {
        Outline outline;
        outline.closed = closed;
        std::size_t current = first;
        VertexId last = steps[first].from;
        for (;;) {
            used[current] = true;
            outline.points.push_back(point_of(steps[current].from, stride));
            last = steps[current].to;
            current = next_step(last);
            if (current == none)
                break;
        }
        outline.points.push_back(point_of(last, stride));
        if (closed && last == steps[first].from)
            outline.points.pop_back(); // the loop closes on its first corner
        return outline;
    };

    std::vector<Outline> outlines;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        if (!used[i] && in_degree(steps[i].from) == 0)
            outlines.push_back(walk(i, false));
    }
    for (std::size_t i = 0; i < steps.size(); ++i) {
        if (!used[i])
            outlines.push_back(walk(i, true));
    }
    return outlines;
}

// A candidate on the pixel grid before its conversion to micrometres.
struct Candidate {
    PixelPoint at;
    std::int64_t strength;
    std::uint32_t source;
};

// Sharp corners of one outline (research R2): the turn test over kCornerArm pixels on each side of a corner. A run of
// corners within one arm keeps only its strongest point (the others are not strictly stronger, so a tie keeps both).
void collect_corners(const Outline &outline, std::vector<Candidate> &corners) {
    const std::size_t n = outline.points.size();
    const std::size_t k = kCornerArm;
    if (outline.closed ? n < 4 * k : n < 2 * k + 1)
        return;
    std::vector<std::int64_t> strength(n, 0);
    std::vector<bool> sharp(n, false);
    for (std::size_t i = 0; i < n; ++i) {
        if (!outline.closed && (i < k || i + k >= n))
            continue;
        const PixelPoint &p = outline.points[i];
        const PixelPoint &before = outline.points[(i + n - k) % n];
        const PixelPoint &after = outline.points[(i + k) % n];
        const std::int64_t ax = p.x - before.x;
        const std::int64_t ay = p.y - before.y;
        const std::int64_t bx = after.x - p.x;
        const std::int64_t by = after.y - p.y;
        const std::int64_t dot = ax * bx + ay * by;
        const std::int64_t na = ax * ax + ay * ay;
        const std::int64_t nb = bx * bx + by * by;
        const bool at_most_angle = dot >= 0 && kCornerCos2Den * dot * dot >= kCornerCos2Num * na * nb;
        if (at_most_angle)
            continue;
        sharp[i] = true;
        strength[i] = kCornerClassBase - dot; // larger turn, larger -dot
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (!sharp[i])
            continue;
        bool strongest = true;
        for (std::size_t d = 1; d <= k && strongest; ++d) {
            const std::size_t forward = (i + d) % n;
            const std::size_t backward = (i + n - d) % n;
            if (outline.closed || i + d < n) {
                if (sharp[forward] && strength[forward] > strength[i])
                    strongest = false;
            }
            if (outline.closed || i >= d) {
                if (sharp[backward] && strength[backward] > strength[i])
                    strongest = false;
            }
        }
        if (strongest) {
            Candidate c = {outline.points[i], strength[i], kOutlineCorner};
            corners.push_back(c);
        }
    }
}

// Curvature extrema of one outline (research R2): the outline is sampled every kCurveStep steps; the turn of a sample
// is -dot over the chords of kCurveArm samples on each side; a sample is an extremum when its turn is above the floor
// and is a local maximum of the turn (ties go to the first sample of a plateau).
void collect_extrema(const Outline &outline, std::vector<Candidate> &extrema) {
    const std::size_t n = outline.points.size();
    const std::size_t step = kCurveStep;
    const std::size_t arm = kCurveArm;
    const std::size_t m = outline.closed ? n / step : (n - 1) / step + 1;
    if (m < 2 * arm + 3)
        return;
    // Sample j sits at the outline step j * step (modulo the samples for a closed loop).
    std::vector<std::int64_t> turn(m, 0);
    std::vector<bool> valid(m, false);
    std::vector<bool> above(m, false);
    for (std::size_t j = 0; j < m; ++j) {
        if (!outline.closed && (j < arm || j + arm >= m))
            continue;
        const PixelPoint &p = outline.points[(j % m) * step];
        const PixelPoint &before = outline.points[((j + m - arm) % m) * step];
        const PixelPoint &after = outline.points[((j + arm) % m) * step];
        const std::int64_t ax = p.x - before.x;
        const std::int64_t ay = p.y - before.y;
        const std::int64_t bx = after.x - p.x;
        const std::int64_t by = after.y - p.y;
        const std::int64_t dot = ax * bx + ay * by;
        const std::int64_t na = ax * ax + ay * ay;
        const std::int64_t nb = bx * bx + by * by;
        valid[j] = true;
        turn[j] = -dot;
        // Above the floor: not (dot >= 0 and kCurvatureCos2Den * dot^2 >= kCurvatureCos2Num * |a|^2 |b|^2).
        above[j] = dot < 0 || kCurvatureCos2Den * dot * dot < kCurvatureCos2Num * na * nb;
    }
    const std::int64_t lowest = std::numeric_limits<std::int64_t>::min();
    for (std::size_t j = 0; j < m; ++j) {
        if (!valid[j] || !above[j])
            continue;
        const std::size_t prev = (j + m - 1) % m;
        const std::size_t next = (j + 1) % m;
        const std::int64_t turn_prev = valid[prev] ? turn[prev] : lowest;
        const std::int64_t turn_next = valid[next] ? turn[next] : lowest;
        if (turn[j] >= turn_prev && turn[j] > turn_next) {
            Candidate c = {outline.points[(j % m) * step], turn[j], kOutlineExtremum};
            extrema.push_back(c);
        }
    }
}

bool ranks_before(const SingularPoint &a, const SingularPoint &b) {
    if (a.strength != b.strength)
        return a.strength > b.strength;
    if (a.y_um != b.y_um)
        return a.y_um < b.y_um;
    return a.x_um < b.x_um;
}

// Distance in millimetres from (x, y) to the closed polygon's outline; a huge value for an empty polygon.
double distance_to_contour_mm(double x, double y, const std::vector<Point> &polygon) {
    double best = 1.0e30;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % polygon.size()];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len2 = dx * dx + dy * dy;
        double t = len2 > 0.0 ? ((x - a.x) * dx + (y - a.y) * dy) / len2 : 0.0;
        t = std::max(0.0, std::min(1.0, t));
        const double px = a.x + t * dx - x;
        const double py = a.y + t * dy - y;
        best = std::min(best, px * px + py * py);
    }
    return best < 1.0e30 ? std::sqrt(best) : best;
}

} // namespace

Point corner_mm(const RasterFrame &frame, const PixelPoint &corner) {
    Point p;
    p.x = frame.centre_x_mm - frame.width_mm / 2.0 +
          static_cast<double>(corner.x) * (frame.width_mm / static_cast<double>(frame.columns));
    p.y = frame.centre_y_mm + frame.height_mm / 2.0 -
          static_cast<double>(corner.y) * (frame.height_mm / static_cast<double>(frame.rows));
    return p;
}

std::uint32_t otsu_threshold(const std::vector<std::uint8_t> &luma) {
    std::uint64_t histogram[256] = {0};
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < luma.size(); ++i) {
        ++histogram[luma[i]];
        sum += luma[i];
    }
    const std::uint64_t total = static_cast<std::uint64_t>(luma.size());
    // For the threshold t, the classes are luma < t (N0 pixels, sum S0) and luma >= t (N1 = N - N0 pixels). The
    // between-class variance is proportional to (S0 N - S N0)^2 / (N0 N1); the largest value wins, the first one on
    // a tie (the smallest t).
    bool found = false;
    std::uint32_t best = 128;
    Limbs best_num = limbs_of(0);
    std::uint64_t best_den = 1;
    std::uint64_t n0 = 0;
    std::uint64_t s0 = 0;
    for (std::uint32_t t = 1; t < 256; ++t) {
        n0 += histogram[t - 1];
        s0 += static_cast<std::uint64_t>(t - 1) * histogram[t - 1];
        const std::uint64_t n1 = total - n0;
        if (n0 == 0 || n1 == 0)
            continue;
        const std::uint64_t left = s0 * total;
        const std::uint64_t right = sum * n0;
        const std::uint64_t magnitude = left >= right ? left - right : right - left;
        const Limbs num = multiply(limbs_of(magnitude), limbs_of(magnitude));
        const std::uint64_t den = n0 * n1;
        if (!found || compare(multiply(num, limbs_of(best_den)), multiply(best_num, limbs_of(den))) > 0) {
            found = true;
            best = t;
            best_num = num;
            best_den = den;
        }
    }
    return best;
}

std::vector<std::uint8_t> binarize(const std::vector<std::uint8_t> &luma, std::uint32_t threshold) {
    std::vector<std::uint8_t> out;
    out.reserve(luma.size());
    for (std::size_t i = 0; i < luma.size(); ++i)
        out.push_back(static_cast<std::uint32_t>(luma[i]) >= threshold ? 255 : 0);
    return out;
}

std::vector<Outline> trace_solid_outlines(const Raster &raster) {
    if (!is_valid_raster(raster))
        return std::vector<Outline>();
    const std::uint32_t width = raster.width;
    const std::uint32_t height = raster.height;
    const std::vector<std::uint8_t> high = binarize(raster.luma, otsu_threshold(raster.luma));
    // The background is the class that covers the picture border (ties: the bright class).
    std::uint64_t border_high = 0;
    std::uint64_t border_low = 0;
    for (std::uint32_t r = 0; r < height; ++r) {
        for (std::uint32_t c = 0; c < width; ++c) {
            if (r != 0 && r + 1 != height && c != 0 && c + 1 != width)
                continue;
            if (high[static_cast<std::size_t>(r) * width + c] != 0)
                ++border_high;
            else
                ++border_low;
        }
    }
    const bool background_high = border_high >= border_low;
    std::vector<std::uint8_t> shape(high.size(), 0);
    for (std::size_t i = 0; i < high.size(); ++i)
        shape[i] = ((high[i] != 0) != background_high) ? 1 : 0;
    return trace_shape(shape, width, height);
}

std::vector<SingularPoint> solid_singular_candidates(const std::vector<Outline> &outlines,
                                                     const RasterFrame &frame) {
    std::vector<Candidate> corners;
    for (std::size_t i = 0; i < outlines.size(); ++i)
        collect_corners(outlines[i], corners);
    std::vector<Candidate> extrema;
    for (std::size_t i = 0; i < outlines.size(); ++i)
        collect_extrema(outlines[i], extrema);

    // An extremum within kCornerArm pixels of a sharp corner is dropped, so each corner keeps its one nail.
    const std::int64_t reach = static_cast<std::int64_t>(kCornerArm) * static_cast<std::int64_t>(kCornerArm);
    std::vector<SingularPoint> out;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const Point p = corner_mm(frame, corners[i].at);
        SingularPoint s = {round_to_um(p.x), round_to_um(p.y), corners[i].strength, corners[i].source};
        out.push_back(s);
    }
    for (std::size_t i = 0; i < extrema.size(); ++i) {
        bool near_corner = false;
        for (std::size_t j = 0; j < corners.size() && !near_corner; ++j) {
            const std::int64_t dx = extrema[i].at.x - corners[j].at.x;
            const std::int64_t dy = extrema[i].at.y - corners[j].at.y;
            near_corner = dx * dx + dy * dy <= reach;
        }
        if (near_corner)
            continue;
        const Point p = corner_mm(frame, extrema[i].at);
        SingularPoint s = {round_to_um(p.x), round_to_um(p.y), extrema[i].strength, extrema[i].source};
        out.push_back(s);
    }
    return out;
}

std::vector<Point> outline_polygon(const Outline &outline, const RasterFrame &frame) {
    std::vector<Point> polygon;
    polygon.reserve(outline.points.size());
    for (std::size_t i = 0; i < outline.points.size(); ++i)
        polygon.push_back(corner_mm(frame, outline.points[i]));
    return polygon;
}

std::vector<SingularPoint> select_singular(std::vector<SingularPoint> candidates, std::int64_t min_distance_um,
                                           std::uint32_t count) {
    std::sort(candidates.begin(), candidates.end(), ranks_before);
    const std::int64_t min_squared = min_distance_um * min_distance_um;
    std::vector<SingularPoint> kept;
    for (std::size_t i = 0; i < candidates.size() && kept.size() < static_cast<std::size_t>(count); ++i) {
        bool accepted = true;
        for (std::size_t j = 0; j < kept.size() && accepted; ++j) {
            const std::int64_t dx = candidates[i].x_um - kept[j].x_um;
            const std::int64_t dy = candidates[i].y_um - kept[j].y_um;
            if (dx * dx + dy * dy < min_squared)
                accepted = false;
        }
        if (accepted)
            kept.push_back(candidates[i]);
    }
    return kept;
}

std::uint32_t layout_kind(const Geometry &geometry, double half_pixel_mm, std::int64_t x_um, std::int64_t y_um) {
    const double x = static_cast<double>(x_um) / 1000.0;
    const double y = static_cast<double>(y_um) / 1000.0;
    const double on_contour = 1.0e-9; // a point on a contour is within the tolerance of its own polygon
    const double to_outer = distance_to_contour_mm(x, y, geometry.outline);
    if (!point_in_polygon(x, y, geometry.outline) && to_outer > on_contour)
        return 0;
    double nearest_exclusion = 1.0e30;
    for (std::size_t i = 0; i < geometry.exclusions.size(); ++i) {
        const double to_hole = distance_to_contour_mm(x, y, geometry.exclusions[i]);
        if (to_hole > on_contour && point_in_polygon(x, y, geometry.exclusions[i]))
            return 0;
        nearest_exclusion = std::min(nearest_exclusion, to_hole);
    }
    if (to_outer <= half_pixel_mm)
        return static_cast<std::uint32_t>(kKindBoundary);
    if (nearest_exclusion <= half_pixel_mm)
        return static_cast<std::uint32_t>(kKindExclusionBoundary);
    return static_cast<std::uint32_t>(kKindInterior);
}

} // namespace placement
} // namespace loomora

// The default black-and-white threshold of a picture (spec 008, FR-010, research R10): the Otsu value of its 8-bit
// luminance histogram. The luminance is the one of the picture adjustment (image_ops.cpp, the grey picture of the UI),
// so the default matches the grey picture; a pixel with a luminance at or above the threshold is white. Returns 0 for
// a NULL picture or a size that is not positive, and when the luminance cannot be allocated (no exception crosses C).
extern "C" uint32_t loomora_placement_default_threshold(const uint8_t *rgba, int32_t width, int32_t height) {
    if (rgba == nullptr || width < 1 || height < 1)
        return 0;
    try {
        const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
        std::vector<std::uint8_t> luma(count);
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint8_t *p = rgba + 4 * i;
            // Rec. 709 weights in the integer form of image_ops.cpp: (2126 r + 7152 g + 722 b + 5000) / 10000.
            luma[i] = static_cast<std::uint8_t>((2126 * p[0] + 7152 * p[1] + 722 * p[2] + 5000) / 10000);
        }
        return loomora::placement::otsu_threshold(luma);
    } catch (...) {
        return 0;
    }
}
