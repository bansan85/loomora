// Path computation, canvas (spec 006): see canvas.hpp.
#include "path/canvas.hpp"
#include "path/fixed_math.hpp"
#include "path/greedy_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace loomora {
namespace path {

namespace {

// The layer model (canvas.hpp): the transparency of a layer lies in [0.001, 0.999], also in Q32 (round(a 2^32)), and a
// solid shape's clean white starts at 250.
const double kMinLayerTransparency = 0.001;
const double kMaxLayerTransparency = 0.999;
const std::uint64_t kMinLayerQ32 = 4294967;     // round(0.001 2^32)
const std::uint64_t kMaxLayerQ32 = 4290672329u; // round(0.999 2^32)
const std::uint64_t kOneQ32 = static_cast<std::uint64_t>(1) << 32;
const std::uint32_t kSolidWhite = 250;

// Ceiling of a / b for b > 0; zero for a <= 0.
std::int64_t ceil_div(std::int64_t a, std::int64_t b) {
    return a <= 0 ? 0 : (a + b - 1) / b;
}

// Floor of a / b for b > 0 (rounded towards minus infinity).
std::int64_t floor_div(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if (a % b != 0 && a < 0)
        --q;
    return q;
}

// Clamps a count to the uint32 range (a canvas larger than that is refused by the memory check of the job).
std::uint32_t clamp_u32(std::int64_t v) {
    if (v <= 0)
        return 0;
    if (v > 0xFFFFFFFFLL)
        return 0xFFFFFFFFu;
    return static_cast<std::uint32_t>(v);
}

// Twice the signed area of a polygon (shoelace formula).
std::int64_t twice_area(const Polygon &p) {
    std::int64_t sum = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const Point &a = p[i];
        const Point &b = p[(i + 1) % p.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum;
}

// The polygon with the requested orientation: positive area when `positive`, negative otherwise.
Polygon oriented(const Polygon &p, bool positive) {
    const std::int64_t area = twice_area(p);
    Polygon out = p;
    if ((positive && area < 0) || (!positive && area > 0))
        std::reverse(out.begin(), out.end());
    return out;
}

// An edge of a polygon in doubled micrometres (so that pixel centres, at odd multiples of half a pixel, are
// integers), with ay < by. w is +1 when the polygon goes up the edge (y increasing) and -1 when it goes down.
struct Edge {
    std::int64_t ax;
    std::int64_t ay;
    std::int64_t bx;
    std::int64_t by;
    int w;
};

// The value of one hexadecimal digit, or -1 when the character is not one.
int hex_digit(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// For one axis: the source pixels that overlap each target pixel, with the overlap length. Scaled by dst, the
// target pixel t covers [t * src, (t + 1) * src) and the source pixel i covers [i * dst, (i + 1) * dst); the
// overlaps of one target pixel add up to src.
typedef std::vector<std::pair<std::uint32_t, std::uint64_t> > AxisWeights;

std::vector<AxisWeights> axis_weights(std::uint32_t src, std::uint32_t dst) {
    std::vector<AxisWeights> out(dst);
    for (std::uint32_t t = 0; t < dst; ++t) {
        const std::uint64_t t0 = static_cast<std::uint64_t>(t) * src;
        const std::uint64_t t1 = static_cast<std::uint64_t>(t + 1) * src;
        for (std::uint32_t i = static_cast<std::uint32_t>(t0 / dst); i < src; ++i) {
            const std::uint64_t s0 = static_cast<std::uint64_t>(i) * dst;
            if (s0 >= t1)
                break;
            const std::uint64_t lo = std::max(s0, t0);
            const std::uint64_t hi = std::min(s0 + dst, t1);
            if (hi > lo)
                out[t].push_back(std::make_pair(i, hi - lo));
        }
    }
    return out;
}

// The Q8 layer count of the adjusted luma L (clamped to [1, 255]) for the coefficient c in Q32 (ADR 0039):
// k = round(256 ln(255 / L) / c). With N = -ln(L / 255) in Q32, k = round(256 N / c), and both values are on the Q32
// scale, so k = (256 N + c / 2) / c in integers. L / 255 is rounded to Q32 first: the argument moves by at most half a
// unit, a log error of 127.5 / L Q32 units (test_canvas.cpp states the tolerance). Bounds: N <= ln 255 < 5.55, so
// 256 N < 2^43; c >= 2^22 (the floor of layer_coefficient_q32), so the division is defined. The largest count is at
// a = 0.001 (L = 1): 256 ln 255 / c, about 1.418e6 units, the bound of the greedy sums (greedy.cpp).
std::int64_t layers_of_luma(std::uint32_t luma, std::uint64_t c_q32) {
    const std::uint64_t l = std::max<std::uint32_t>(1, std::min<std::uint32_t>(255, luma));
    const std::uint64_t x = (2 * l * kOneQ32 + 255) / 510; // round(L 2^32 / 255), halves up
    const std::int64_t neg = -ln_q32(x);
    const std::uint64_t n = neg > 0 ? static_cast<std::uint64_t>(neg) : 0;
    return static_cast<std::int64_t>((256 * n + c_q32 / 2) / c_q32);
}

} // namespace

CanvasSize canvas_size(std::int64_t width_um, std::int64_t height_um, std::int64_t string_diameter_um,
                       Resolution level) {
    // pixel = e / k: k = 1 standard, k = 2 high quality (rounded to the nearest micrometre), k = 0.5 low memory.
    std::int64_t pixel = string_diameter_um;
    if (level == kHighQuality)
        pixel = (string_diameter_um + 1) / 2;
    else if (level == kLowMemory)
        pixel = 2 * string_diameter_um;

    CanvasSize size = {0, 0, 0};
    if (pixel < 1)
        return size;
    size.pixel_um = pixel;
    size.nx = clamp_u32(ceil_div(width_um, pixel));
    size.ny = clamp_u32(ceil_div(height_um, pixel));
    return size;
}

std::vector<std::uint8_t> box_resample(const std::vector<std::uint8_t> &src, std::uint32_t sw, std::uint32_t sh,
                                       std::uint32_t dw, std::uint32_t dh) {
    std::vector<std::uint8_t> dst;
    if (sw == 0 || sh == 0 || dw == 0 || dh == 0 || src.size() != static_cast<std::size_t>(sw) * sh)
        return dst;

    // Each target pixel is the area-weighted mean of the source pixels it covers. The weights of one target pixel
    // add up to sw * sh, so the mean is an exact integer division, rounded to the nearest.
    const std::vector<AxisWeights> wx = axis_weights(sw, dw);
    const std::vector<AxisWeights> wy = axis_weights(sh, dh);
    const std::uint64_t den = static_cast<std::uint64_t>(sw) * sh;

    dst.resize(static_cast<std::size_t>(dw) * dh);
    for (std::uint32_t ty = 0; ty < dh; ++ty) {
        for (std::uint32_t tx = 0; tx < dw; ++tx) {
            std::uint64_t num = 0;
            for (std::size_t j = 0; j < wy[ty].size(); ++j) {
                const std::uint32_t row = wy[ty][j].first;
                for (std::size_t i = 0; i < wx[tx].size(); ++i) {
                    const std::uint32_t col = wx[tx][i].first;
                    num += wy[ty][j].second * wx[tx][i].second * src[static_cast<std::size_t>(row) * sw + col];
                }
            }
            dst[static_cast<std::size_t>(ty) * dw + tx] = static_cast<std::uint8_t>((num + den / 2) / den);
        }
    }
    return dst;
}

ImageWindow frame_window(std::uint32_t tw, std::uint32_t th, std::int64_t width_um, std::int64_t height_um) {
    // A size of zero or less is not a frame: it is read as 1 micrometre, so that no division by zero happens.
    const std::uint64_t w = width_um > 0 ? static_cast<std::uint64_t>(width_um) : 1;
    const std::uint64_t h = height_um > 0 ? static_cast<std::uint64_t>(height_um) : 1;
    ImageWindow win;
    // The image is wider than the box when tw / th > w / h; compared without division.
    if (static_cast<std::uint64_t>(tw) * h > static_cast<std::uint64_t>(th) * w) {
        win.h = th;
        win.w = static_cast<std::uint32_t>(std::max<std::uint64_t>(1, static_cast<std::uint64_t>(th) * w / h));
    } else {
        win.w = tw;
        win.h = static_cast<std::uint32_t>(std::max<std::uint64_t>(1, static_cast<std::uint64_t>(tw) * h / w));
    }
    win.x = (tw - win.w) / 2;
    win.y = (th - win.h) / 2;
    return win;
}

std::uint8_t luma_of(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    const std::int64_t sum = 2126 * static_cast<std::int64_t>(r) + 7152 * static_cast<std::int64_t>(g) +
                             722 * static_cast<std::int64_t>(b) + 5000;
    return static_cast<std::uint8_t>(sum / 10000);
}

std::uint8_t composite_channel(std::uint8_t c, std::uint8_t alpha, std::uint8_t background) {
    // (c a + b (255 - a)) / 255 rounded: +127 gives the nearest integer, since 255 is odd and no value is a tie.
    const std::uint32_t a = alpha;
    return static_cast<std::uint8_t>((static_cast<std::uint32_t>(c) * a +
                                      static_cast<std::uint32_t>(background) * (255u - a) + 127u) /
                                     255u);
}

std::uint8_t luma_over(const std::uint8_t *rgba, const std::uint8_t background[3]) {
    std::uint8_t over[3];
    for (std::size_t k = 0; k < 3; ++k)
        over[k] = composite_channel(rgba[k], rgba[3], background[k]);
    return luma_of(over[0], over[1], over[2]);
}

void background_rgb_of(const std::string &background, std::uint8_t rgb[3]) {
    // "#rrggbb" only. A value that is not one is read as white.
    rgb[0] = rgb[1] = rgb[2] = 255;
    if (background.size() != 7 || background[0] != '#')
        return;
    int digits[6];
    for (int i = 0; i < 6; ++i) {
        digits[i] = hex_digit(background[1 + i]);
        if (digits[i] < 0)
            return;
    }
    for (int c = 0; c < 3; ++c)
        rgb[c] = static_cast<std::uint8_t>(digits[2 * c] * 16 + digits[2 * c + 1]);
}

double layer_transparency(double transparency) {
    // Read as 0.001 below it. The test is written so that a NaN is read as 0.001 too.
    if (!(transparency > kMinLayerTransparency))
        return kMinLayerTransparency;
    return transparency < kMaxLayerTransparency ? transparency : kMaxLayerTransparency;
}

std::uint64_t layer_transparency_q32(double transparency) {
    // The argument is in [0.001, 0.999]: the product is below 2^32, and the conversion rounds half up.
    const double a = layer_transparency(transparency);
    return static_cast<std::uint64_t>(a * 4294967296.0 + 0.5);
}

std::uint64_t layer_coefficient_q32(std::uint64_t transparency_q32) {
    // c = -ln(1 - a) = -ln_q32(2^32 - a). The argument is kept in [0.001, 0.999] in Q32, so c is positive and at least
    // 2^22 units, and the division of layers_of_luma is defined.
    std::uint64_t a = transparency_q32;
    if (a < kMinLayerQ32)
        a = kMinLayerQ32;
    if (a > kMaxLayerQ32)
        a = kMaxLayerQ32;
    return static_cast<std::uint64_t>(-ln_q32(kOneQ32 - a));
}

std::vector<std::int64_t> luma_layers_q8(double transparency, bool solid) {
    const std::uint64_t c = layer_coefficient_q32(layer_transparency_q32(transparency));
    std::vector<std::int64_t> layers(256, 0);
    for (std::uint32_t luma = 0; luma < 256; ++luma) {
        // A clean white of a solid shape is the paper itself: T = 1, no layer.
        const bool clean = solid && luma >= kSolidWhite;
        layers[luma] = clean ? 0 : layers_of_luma(luma, c);
    }
    return layers;
}

std::int64_t max_layers_q8(double transparency) {
    // The count of black: luma 1 (0 is read as 1), T = 1/255.
    return layers_of_luma(1, layer_coefficient_q32(layer_transparency_q32(transparency)));
}

void ink_absorbance_q32(const std::uint8_t rgb[3], double transparency,
                        std::uint64_t absorbance[3]) {
    const std::uint64_t a = layer_transparency_q32(transparency);
    // round(2^32 / 255): the floor of tau, the transmittance of black (1/255).
    const std::uint64_t floor_q32 = (kOneQ32 + 127) / 255;
    for (std::size_t c = 0; c < 3; ++c) {
        // 1 - rgb / 255 in Q32, rounded half up. The product a (1 - rgb / 255) is below 2^32: a
        // < 1.
        const std::uint64_t dark = (static_cast<std::uint64_t>(255 - rgb[c]) * kOneQ32 + 127) / 255;
        std::uint64_t tau = kOneQ32 - mul_q32(a, dark);
        if (tau < floor_q32)
            tau = floor_q32;
        absorbance[c] = static_cast<std::uint64_t>(-ln_q32(tau));
    }
}

std::uint64_t target_absorbance_q32(std::uint8_t channel, bool solid) {
    // A clean white of a solid shape is the paper itself: no absorbance, as luma_layers_q8 has no
    // layer for it.
    if (solid && channel >= kSolidWhite)
        return 0;
    const std::uint64_t v = channel < 1 ? 1u : channel;
    // T = v / 255 in Q32, rounded half up: round(v 2^32 / 255) = (2 v 2^32 + 255) / 510.
    const std::uint64_t t = (2 * v * kOneQ32 + 255) / 510;
    return static_cast<std::uint64_t>(-ln_q32(t));
}

double vector_residual_percent(const std::vector<std::int64_t> &target, const std::vector<std::int64_t> &residual,
                               const std::vector<bool> &mask, double transparency) {
    // The same error as the photographic run: the sum of gap_q32 over the pixels, then percent_q32 (greedy.cpp), so the
    // formula of ADR 0039 point 4 exists once. Only the pixels of the shape count (FR-011).
    if (target.size() != residual.size() || target.size() != mask.size())
        return 0.0;
    const std::uint64_t coefficient = layer_coefficient_q32(layer_transparency_q32(transparency));
    const std::int64_t max_layers = max_layers_q8(transparency);
    detail::ErrorSum total = {0, 0};
    for (std::size_t p = 0; p < target.size(); ++p) {
        if (!mask[p])
            continue;
        ++total.count;
        total.sum += detail::gap_q32(coefficient, max_layers, target[p], residual[p]);
    }
    if (total.count == 0)
        return 0.0;
    return static_cast<double>(detail::percent_q32(total.sum, total.count)) / 4294967296.0;
}

Region allowed_region(const Polygon &outline, const Region &exclusions) {
    // The outline and the exclusions get opposite orientations, so that the nonzero fill of region_mask removes
    // each exclusion from the outline. This is exact when every exclusion lies inside the outline. Exclusions that
    // may cross or leave the outline need the Clipper2 difference of the port (D17), done by the job code.
    Region region;
    if (outline.size() >= 3)
        region.push_back(oriented(outline, true));
    for (std::size_t i = 0; i < exclusions.size(); ++i) {
        if (exclusions[i].size() >= 3)
            region.push_back(oriented(exclusions[i], false));
    }
    return region;
}

std::vector<bool> region_mask(const Region &region, const Grid &grid) {
    std::vector<bool> mask(static_cast<std::size_t>(grid.nx) * grid.ny, false);
    if (grid.nx == 0 || grid.ny == 0 || grid.pixel_um <= 0)
        return mask;

    // The edges of the region, in doubled micrometres.
    std::vector<Edge> edges;
    for (std::size_t r = 0; r < region.size(); ++r) {
        const Polygon &poly = region[r];
        if (poly.size() < 3)
            continue;
        for (std::size_t i = 0; i < poly.size(); ++i) {
            const Point &p = poly[i];
            const Point &q = poly[(i + 1) % poly.size()];
            if (p.y == q.y)
                continue;
            const bool up = p.y < q.y;
            const Point &lo = up ? p : q;
            const Point &hi = up ? q : p;
            Edge e;
            e.ax = 2 * lo.x;
            e.ay = 2 * lo.y;
            e.bx = 2 * hi.x;
            e.by = 2 * hi.y;
            e.w = up ? 1 : -1;
            edges.push_back(e);
        }
    }

    // Scanline fill, one row of pixel centres at a time. Each edge crossing the row changes the winding number of
    // the centres to its right, from the column where it starts to the end of the row: a difference array gives
    // the winding of every centre, and a centre is inside when the winding is not zero (nonzero rule). The edge
    // rule is half-open, so a vertex shared by two edges is counted once.
    const std::int64_t p = grid.pixel_um;
    const std::int64_t left2 = 2 * grid.left_um;
    std::vector<std::int64_t> delta(static_cast<std::size_t>(grid.nx) + 1, 0);
    for (std::uint32_t y = 0; y < grid.ny; ++y) {
        const std::int64_t row2 = 2 * grid.top_um + (2 * static_cast<std::int64_t>(y) + 1) * p;
        std::fill(delta.begin(), delta.end(), 0);
        for (std::size_t i = 0; i < edges.size(); ++i) {
            const Edge &e = edges[i];
            if (row2 < e.ay || row2 >= e.by)
                continue;
            // The crossing abscissa is n / d, with d > 0. The centre of column x (doubled) is left2 + (2x + 1) p;
            // it lies right of the crossing when (2x + 1) m > q, with m = p d and q = n - left2 d.
            const std::int64_t d = e.by - e.ay;
            const std::int64_t n = e.ax * d + (row2 - e.ay) * (e.bx - e.ax);
            const std::int64_t q = n - left2 * d;
            const std::int64_t m = p * d;
            const std::int64_t f = floor_div(q, m);
            // The first column is the smallest x with 2x >= f, that is ceil(f / 2) = floor((f + 1) / 2).
            std::int64_t first = floor_div(f + 1, 2);
            if (first < 0)
                first = 0;
            if (first > static_cast<std::int64_t>(grid.nx))
                first = grid.nx;
            delta[static_cast<std::size_t>(first)] += e.w;
        }
        std::int64_t winding = 0;
        for (std::uint32_t x = 0; x < grid.nx; ++x) {
            winding += delta[x];
            mask[static_cast<std::size_t>(y) * grid.nx + x] = (winding != 0);
        }
    }
    return mask;
}

namespace {

// Cross product (a - o) x (b - o): positive when o, a, b turn counter-clockwise.
std::int64_t cross(const Point &o, const Point &a, const Point &b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

bool same_point(const Point &a, const Point &b) { return a.x == b.x && a.y == b.y; }

bool less_point(const Point &a, const Point &b) { return a.x < b.x || (a.x == b.x && a.y < b.y); }

} // namespace

Polygon convex_hull(const std::vector<Point> &points) {
    // Andrew's monotone chain: the lower hull, then the upper one, each keeping only the left turns.
    std::vector<Point> p = points;
    std::sort(p.begin(), p.end(), less_point);
    p.erase(std::unique(p.begin(), p.end(), same_point), p.end());
    if (p.size() < 3)
        return p;
    const std::size_t n = p.size();
    Polygon hull(2 * n);
    std::size_t k = 0;
    for (std::size_t i = 0; i < n; ++i) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], p[i]) <= 0)
            --k;
        hull[k++] = p[i];
    }
    const std::size_t lower = k + 1;
    for (std::size_t i = n - 1; i-- > 0;) {
        while (k >= lower && cross(hull[k - 2], hull[k - 1], p[i]) <= 0)
            --k;
        hull[k++] = p[i];
    }
    hull.resize(k - 1); // the last point is the first one again
    return hull;
}

std::vector<bool> outline_mask(const std::vector<Point> &nails, std::int64_t string_diameter_um, const Grid &grid) {
    const Polygon hull = convex_hull(nails);
    std::vector<bool> mask = region_mask(Region(1, hull), grid);
    if (hull.size() < 2 || grid.nx == 0 || grid.ny == 0 || grid.pixel_um <= 0)
        return mask;

    // Each edge marks the centres within half a string of it. The box of the edge, widened by one pixel, bounds the
    // candidates; within_segment decides, in doubled micrometres so that the centres are whole numbers (the reach is
    // the whole diameter in doubled units, as covers in greedy.cpp).
    const std::int64_t p = grid.pixel_um;
    const std::int64_t half = string_diameter_um / 2;
    for (std::size_t i = 0; i < hull.size(); ++i) {
        const Point &a = hull[i];
        const Point &b = hull[(i + 1) % hull.size()];
        const std::int64_t x0 = std::max<std::int64_t>(0, floor_div(std::min(a.x, b.x) - half - p - grid.left_um, p));
        const std::int64_t x1 =
            std::min<std::int64_t>(grid.nx - 1, floor_div(std::max(a.x, b.x) + half + p - grid.left_um, p));
        const std::int64_t y0 = std::max<std::int64_t>(0, floor_div(std::min(a.y, b.y) - half - p - grid.top_um, p));
        const std::int64_t y1 =
            std::min<std::int64_t>(grid.ny - 1, floor_div(std::max(a.y, b.y) + half + p - grid.top_um, p));
        const Point a2 = {2 * a.x, 2 * a.y};
        const Point b2 = {2 * b.x, 2 * b.y};
        for (std::int64_t y = y0; y <= y1; ++y) {
            for (std::int64_t x = x0; x <= x1; ++x) {
                const std::size_t idx = static_cast<std::size_t>(y) * grid.nx + static_cast<std::size_t>(x);
                if (mask[idx])
                    continue;
                const Point centre = {2 * grid.left_um + (2 * x + 1) * p, 2 * grid.top_um + (2 * y + 1) * p};
                if (within_segment(centre, a2, b2, string_diameter_um))
                    mask[idx] = true;
            }
        }
    }
    return mask;
}

} // namespace path
} // namespace loomora
