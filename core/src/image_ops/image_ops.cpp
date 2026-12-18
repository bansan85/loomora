#include "image_ops/image_ops.hpp"

#include <cmath>
#include <cstring>
#include <new>
#include <vector>

#include "../../include/loomora.h"

namespace loomora {
namespace image_ops {

namespace {

const std::int32_t kMaxSide = 32768;
const std::int64_t kMaxPixels = 268435456; // 2^28 pixels, a 1 GiB RGBA8 buffer
const std::int32_t kMaxThumbnailSide = 4096;
const double kMinBlur = 0.01; // below it the blur is off
const double kPi = 3.14159265358979323846;
const std::size_t kColourSlots = static_cast<std::size_t>(1) << 24; // one counter per 24-bit RGB colour
const std::size_t kSolidColours = 8; // solid shapes use at most this many colours (the most frequent)
const std::size_t kStripColumns = 64; // columns blurred together by box_columns (one stack buffer)

bool size_ok(std::int32_t w, std::int32_t h) {
    return w >= 1 && h >= 1 && w <= kMaxSide && h <= kMaxSide && static_cast<std::int64_t>(w) * h <= kMaxPixels;
}

// A NaN is out of every range.
bool within(double v, double lo, double hi) { return v >= lo && v <= hi; }

std::size_t bytes_of(std::int32_t w, std::int32_t h) {
    return static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
}

// The sum of the kSolidColours largest counts, in one pass that keeps the largest seen so far.
std::uint64_t largest_counts_total(const std::vector<std::uint32_t> &counts) {
    std::uint32_t best[kSolidColours] = {};
    for (std::size_t colour = 0; colour < counts.size(); ++colour) {
        const std::uint32_t n = counts[colour];
        if (n == 0)
            continue;
        std::size_t least = 0;
        for (std::size_t i = 1; i < kSolidColours; ++i) {
            if (best[i] < best[least])
                least = i;
        }
        if (n > best[least])
            best[least] = n;
    }
    std::uint64_t total = 0;
    for (std::size_t i = 0; i < kSolidColours; ++i)
        total += best[i];
    return total;
}

enum Delivery { kQuery, kWrite, kBad };

// What the caller asked for: the length only (a buffer that is too small), the result itself, or a null
// buffer with a capacity that would hold it (refused).
Delivery delivery(const std::uint8_t *out, std::size_t cap, std::int64_t need) {
    if (static_cast<std::uint64_t>(cap) >= static_cast<std::uint64_t>(need))
        return out == nullptr ? kBad : kWrite;
    return kQuery;
}

std::uint8_t to_level(double v) {
    const double r = std::floor(v + 0.5);
    return r <= 0.0 ? 0 : r >= 255.0 ? 255 : static_cast<std::uint8_t>(r);
}

int luma(int r, int g, int b) { return (2126 * r + 7152 * g + 722 * b + 5000) / 10000; }

// The radii of the three box blurs of a blur of `sigma` pixels, which approximate a Gaussian of that sigma. The box
// widths are wl (odd) or wl + 2, the first m of them wl, so that the variances of the boxes add up to about sigma^2.
void box_radii(double sigma, int radii[3]) {
    const int n = 3;
    int wl = static_cast<int>(std::floor(std::sqrt(12.0 * sigma * sigma / n + 1.0)));
    if (wl % 2 == 0)
        --wl;
    const int wu = wl + 2;
    const double ideal_m = (12.0 * sigma * sigma - n * wl * wl - 4.0 * n * wl - 3.0 * n) / (-4.0 * wl - 4.0);
    int m = static_cast<int>(std::floor(ideal_m + 0.5));
    m = m < 0 ? 0 : m > n ? n : m;
    for (int i = 0; i < n; ++i)
        radii[i] = ((i < m ? wl : wu) - 1) / 2;
}

std::int32_t clamp_index(std::int32_t i, std::int32_t length) { return i < 0 ? 0 : i > length - 1 ? length - 1 : i; }

// The quotient n / d for a window of d pixels, computed as n * ceil(2^32 / d) >> 32. It equals the
// integer division while n * d < 2^32: a window sum plus its radius is below 2^16, and d is at most
// 201 (the largest blur is 100).
class Divisor {
  public:
    explicit Divisor(std::int32_t d) {
        const std::uint64_t divisor = static_cast<std::uint64_t>(d);
        magic_ = ((static_cast<std::uint64_t>(1) << 32) + divisor - 1) / divisor;
    }

    std::uint32_t of(std::int32_t n) const {
        return static_cast<std::uint32_t>((static_cast<std::uint64_t>(n) * magic_) >> 32);
    }

  private:
    std::uint64_t magic_;
};

// One box blur along each row, from `src` to `dst` (the same size, not overlapping). Each of red,
// green and blue is the mean of its window of 2 * radius + 1 pixels, rounded half up, edge pixels
// repeated. Alpha is copied. The sums are integers, so the result does not depend on the platform.
void box_rows(const std::uint8_t *src, std::uint8_t *dst, std::int32_t w, std::int32_t h,
              std::int32_t radius) {
    const Divisor divide(2 * radius + 1);
    for (std::int32_t row = 0; row < h; ++row) {
        const std::size_t base = static_cast<std::size_t>(row) * static_cast<std::size_t>(w);
        std::int32_t sum[3] = {0, 0, 0};
        for (std::int32_t j = -radius; j <= radius; ++j) {
            const std::uint8_t *p = src + (base + static_cast<std::size_t>(clamp_index(j, w))) * 4u;
            for (int c = 0; c < 3; ++c)
                sum[c] += p[c];
        }
        for (std::int32_t k = 0; k < w; ++k) {
            const std::size_t at = base + static_cast<std::size_t>(k);
            for (int c = 0; c < 3; ++c)
                dst[at * 4u + static_cast<std::size_t>(c)] =
                    static_cast<std::uint8_t>(divide.of(sum[c] + radius));
            dst[at * 4u + 3u] = src[at * 4u + 3u];
            const std::uint8_t *entering =
                src + (base + static_cast<std::size_t>(clamp_index(k + radius + 1, w))) * 4u;
            const std::uint8_t *leaving =
                src + (base + static_cast<std::size_t>(clamp_index(k - radius, w))) * 4u;
            for (int c = 0; c < 3; ++c)
                sum[c] += entering[c] - leaving[c];
        }
    }
}

// One box blur along each column, with the same window and rounding as box_rows. A strip of
// kStripColumns columns is blurred at a time. Its column sums advance together, row by row, so the
// memory is read in order and the sums fit on the stack (a column walk would jump a whole row
// between two pixels).
void box_columns(const std::uint8_t *src, std::uint8_t *dst, std::int32_t w, std::int32_t h,
                 std::int32_t radius) {
    const Divisor divide(2 * radius + 1);
    const std::size_t n = static_cast<std::size_t>(w);
    const std::size_t row_bytes = n * 4u;
    for (std::size_t x0 = 0; x0 < n; x0 += kStripColumns) {
        const std::size_t columns = (n - x0 < kStripColumns ? n - x0 : kStripColumns);
        const std::size_t lanes =
            columns * 4u; // bytes of one row of the strip, alpha included (summed, not read)
        const std::size_t strip = x0 * 4u;
        std::int32_t sums[kStripColumns * 4u] = {};
        for (std::int32_t j = -radius; j <= radius; ++j) {
            const std::uint8_t *row =
                src + static_cast<std::size_t>(clamp_index(j, h)) * row_bytes + strip;
            for (std::size_t q = 0; q < lanes; ++q)
                sums[q] += row[q];
        }
        for (std::int32_t k = 0; k < h; ++k) {
            const std::size_t at = static_cast<std::size_t>(k) * row_bytes + strip;
            for (std::size_t i = 0; i < columns; ++i) {
                for (std::size_t c = 0; c < 3; ++c)
                    dst[at + 4 * i + c] =
                        static_cast<std::uint8_t>(divide.of(sums[4 * i + c] + radius));
                dst[at + 4 * i + 3] = src[at + 4 * i + 3];
            }
            const std::size_t entering =
                static_cast<std::size_t>(clamp_index(k + radius + 1, h)) * row_bytes + strip;
            const std::size_t leaving =
                static_cast<std::size_t>(clamp_index(k - radius, h)) * row_bytes + strip;
            for (std::size_t q = 0; q < lanes; ++q)
                sums[q] += src[entering + q] - src[leaving + q];
        }
    }
}

// The blur of `sigma` pixels: three passes, each a horizontal then a vertical box blur. rgba goes
// to scratch, scratch to out, and so on, so out holds the result. Allocates nothing.
void box_blur(const std::uint8_t *rgba, std::int32_t width, std::int32_t height, double sigma,
              std::uint8_t *scratch, std::uint8_t *out) {
    int radii[3];
    box_radii(sigma, radii);
    const std::uint8_t *src = rgba;
    for (int pass = 0; pass < 3; ++pass) {
        box_rows(src, scratch, width, height, radii[pass]);
        box_columns(scratch, out, width, height, radii[pass]);
        src = out;
    }
}

} // namespace

std::int64_t adjust(const std::uint8_t *rgba, std::int32_t width, std::int32_t height, double brightness,
                    double contrast, double gamma, double blur, std::int32_t threshold, std::uint32_t flags,
                    std::uint8_t *out, std::size_t cap, std::uint8_t *scratch, std::size_t scratch_cap) {
    const std::uint32_t known = LOOMORA_IMAGE_ADJ_GRAYSCALE | LOOMORA_IMAGE_ADJ_THRESHOLD | LOOMORA_IMAGE_ADJ_INVERT;
    if (rgba == nullptr || !size_ok(width, height) || (flags & ~known) != 0 || !within(brightness, -100.0, 100.0) ||
        !within(contrast, -100.0, 100.0) || !within(gamma, 0.1, 3.0) || !within(blur, 0.0, 100.0) || threshold < 0 ||
        threshold > 255)
        return LOOMORA_ERR_INVALID;
    const std::int64_t need = static_cast<std::int64_t>(bytes_of(width, height));
    const Delivery d = delivery(out, cap, need);
    if (d == kBad)
        return LOOMORA_ERR_INVALID;
    if (d == kQuery)
        return need;
    const bool blurred = blur >= kMinBlur;
    if (blurred && (scratch == nullptr || static_cast<std::uint64_t>(scratch_cap) < static_cast<std::uint64_t>(need)))
        return LOOMORA_ERR_CAPACITY;

    const std::uint8_t *src = rgba;
    if (blurred) {
        box_blur(rgba, width, height, blur, scratch, out);
        src = out;
    }

    const bool levels = brightness != 0.0 || contrast != 0.0 || gamma != 1.0;
    std::uint8_t table[256];
    if (levels) {
        const double c255 = contrast * 2.55;
        const double factor = 259.0 * (c255 + 255.0) / (255.0 * (259.0 - c255));
        for (int i = 0; i < 256; ++i) {
            double v = static_cast<double>(i) + brightness * 2.55;
            v = v < 0.0 ? 0.0 : v > 255.0 ? 255.0 : v;
            v = factor * (v - 128.0) + 128.0;
            v = v < 0.0 ? 0.0 : v > 255.0 ? 255.0 : v;
            v = 255.0 * std::pow(v / 255.0, 1.0 / gamma);
            table[i] = to_level(v);
        }
    }
    const bool gray = (flags & LOOMORA_IMAGE_ADJ_GRAYSCALE) != 0;
    const bool black_white = (flags & LOOMORA_IMAGE_ADJ_THRESHOLD) != 0;
    const bool invert = (flags & LOOMORA_IMAGE_ADJ_INVERT) != 0;
    const std::size_t total_bytes = static_cast<std::size_t>(need);
    if (!blurred && !levels && !gray && !black_white && !invert) {
        std::memcpy(out, rgba, total_bytes);
        return need;
    }
    for (std::size_t at = 0; at < total_bytes; at += 4) {
        int r = src[at];
        int g = src[at + 1];
        int b = src[at + 2];
        if (gray)
            r = g = b = luma(r, g, b);
        if (levels) {
            r = table[r];
            g = table[g];
            b = table[b];
        }
        if (black_white)
            r = g = b = luma(r, g, b) >= threshold ? 255 : 0;
        if (invert) {
            r = 255 - r;
            g = 255 - g;
            b = 255 - b;
        }
        out[at] = static_cast<std::uint8_t>(r);
        out[at + 1] = static_cast<std::uint8_t>(g);
        out[at + 2] = static_cast<std::uint8_t>(b);
        out[at + 3] = src[at + 3];
    }
    return need;
}

std::int64_t crop_rotate(const std::uint8_t *rgba, std::int32_t width, std::int32_t height, std::uint32_t flags,
                         double rotation, std::int32_t crop_x, std::int32_t crop_y, std::int32_t crop_width,
                         std::int32_t crop_height, std::int32_t *out_width, std::int32_t *out_height,
                         std::uint8_t *out, std::size_t cap) {
    const std::uint32_t known = LOOMORA_IMAGE_FLIP_H | LOOMORA_IMAGE_FLIP_V;
    if (rgba == nullptr || !size_ok(width, height) || (flags & ~known) != 0 || !std::isfinite(rotation))
        return LOOMORA_ERR_INVALID;
    const bool whole = crop_width == 0 && crop_height == 0;
    if (!whole && !size_ok(crop_width, crop_height))
        return LOOMORA_ERR_INVALID;

    // The angle in [0, 360), with the exact sine and cosine of the quarter turns.
    double deg = std::fmod(rotation, 360.0);
    if (deg < 0.0)
        deg += 360.0;
    if (deg >= 360.0)
        deg -= 360.0;
    double cos_t = std::cos(deg * kPi / 180.0);
    double sin_t = std::sin(deg * kPi / 180.0);
    bool quarter = true;
    if (deg == 0.0) {
        cos_t = 1.0;
        sin_t = 0.0;
    } else if (deg == 90.0) {
        cos_t = 0.0;
        sin_t = 1.0;
    } else if (deg == 180.0) {
        cos_t = -1.0;
        sin_t = 0.0;
    } else if (deg == 270.0) {
        cos_t = 0.0;
        sin_t = -1.0;
    } else {
        quarter = false;
    }

    // The canvas that holds the rotated picture (at most about 1.42 times the limit on a side).
    std::int32_t canvas_w;
    std::int32_t canvas_h;
    if (quarter) {
        const bool turned = deg == 90.0 || deg == 270.0;
        canvas_w = turned ? height : width;
        canvas_h = turned ? width : height;
    } else {
        const double cw = std::ceil(static_cast<double>(width) * std::fabs(cos_t) +
                                    static_cast<double>(height) * std::fabs(sin_t) - 1e-9);
        const double ch = std::ceil(static_cast<double>(width) * std::fabs(sin_t) +
                                    static_cast<double>(height) * std::fabs(cos_t) - 1e-9);
        canvas_w = static_cast<std::int32_t>(cw);
        canvas_h = static_cast<std::int32_t>(ch);
    }
    std::int32_t x0 = crop_x;
    std::int32_t y0 = crop_y;
    std::int32_t ow = crop_width;
    std::int32_t oh = crop_height;
    if (whole) {
        if (!size_ok(canvas_w, canvas_h))
            return LOOMORA_ERR_INVALID;
        x0 = 0;
        y0 = 0;
        ow = canvas_w;
        oh = canvas_h;
    }
    if (out_width != nullptr)
        *out_width = ow;
    if (out_height != nullptr)
        *out_height = oh;
    const std::int64_t need = static_cast<std::int64_t>(bytes_of(ow, oh));
    const Delivery d = delivery(out, cap, need);
    if (d == kBad)
        return LOOMORA_ERR_INVALID;
    if (d == kQuery)
        return need;

    const bool mirror_h = (flags & LOOMORA_IMAGE_FLIP_H) != 0;
    const bool mirror_v = (flags & LOOMORA_IMAGE_FLIP_V) != 0;
    const double half_cw = static_cast<double>(canvas_w) / 2.0;
    const double half_ch = static_cast<double>(canvas_h) / 2.0;
    const double half_w = static_cast<double>(width) / 2.0;
    const double half_h = static_cast<double>(height) / 2.0;
    std::uint8_t *dst = out;
    for (std::int32_t j = 0; j < oh; ++j) {
        for (std::int32_t i = 0; i < ow; ++i, dst += 4) {
            const double dx = (static_cast<double>(x0) + static_cast<double>(i) + 0.5) - half_cw;
            const double dy = (static_cast<double>(y0) + static_cast<double>(j) + 0.5) - half_ch;
            double sx = (dx * cos_t + dy * sin_t) + half_w;
            double sy = (-dx * sin_t + dy * cos_t) + half_h;
            if (mirror_h)
                sx = static_cast<double>(width) - sx;
            if (mirror_v)
                sy = static_cast<double>(height) - sy;
            const double fx = std::floor(sx);
            const double fy = std::floor(sy);
            if (fx >= 0.0 && fx < static_cast<double>(width) && fy >= 0.0 && fy < static_cast<double>(height)) {
                const std::uint8_t *p =
                    rgba + (static_cast<std::size_t>(fy) * static_cast<std::size_t>(width) + static_cast<std::size_t>(fx)) *
                               4u;
                dst[0] = p[0];
                dst[1] = p[1];
                dst[2] = p[2];
                dst[3] = p[3];
            } else {
                dst[0] = dst[1] = dst[2] = dst[3] = 0;
            }
        }
    }
    return need;
}

std::int64_t thumbnail(const std::uint8_t *rgba, std::int32_t width, std::int32_t height, std::int32_t max_side,
                       std::int32_t *out_width, std::int32_t *out_height, std::uint8_t *out, std::size_t cap) {
    if (rgba == nullptr || !size_ok(width, height) || max_side < 1 || max_side > kMaxThumbnailSide)
        return LOOMORA_ERR_INVALID;
    const std::int64_t longest = width > height ? width : height;
    std::int32_t ow = width;
    std::int32_t oh = height;
    if (longest > max_side) {
        const std::int64_t a = (static_cast<std::int64_t>(width) * max_side + longest / 2) / longest;
        const std::int64_t b = (static_cast<std::int64_t>(height) * max_side + longest / 2) / longest;
        ow = static_cast<std::int32_t>(a < 1 ? 1 : a);
        oh = static_cast<std::int32_t>(b < 1 ? 1 : b);
    }
    if (out_width != nullptr)
        *out_width = ow;
    if (out_height != nullptr)
        *out_height = oh;
    const std::int64_t need = static_cast<std::int64_t>(bytes_of(ow, oh));
    const Delivery d = delivery(out, cap, need);
    if (d == kBad)
        return LOOMORA_ERR_INVALID;
    if (d == kQuery)
        return need;
    if (ow == width && oh == height) {
        std::memcpy(out, rgba, static_cast<std::size_t>(need));
        return need;
    }
    std::uint8_t *dst = out;
    for (std::int32_t y = 0; y < oh; ++y) {
        const std::int64_t ya = (static_cast<std::int64_t>(y) * height) / oh;
        std::int64_t yb = ((static_cast<std::int64_t>(y) + 1) * height + oh - 1) / oh;
        yb = yb > height ? height : yb;
        for (std::int32_t x = 0; x < ow; ++x, dst += 4) {
            const std::int64_t xa = (static_cast<std::int64_t>(x) * width) / ow;
            std::int64_t xb = ((static_cast<std::int64_t>(x) + 1) * width + ow - 1) / ow;
            xb = xb > width ? width : xb;
            const std::uint64_t n = static_cast<std::uint64_t>(xb - xa) * static_cast<std::uint64_t>(yb - ya);
            std::uint64_t sa = 0;
            std::uint64_t sr = 0;
            std::uint64_t sg = 0;
            std::uint64_t sb = 0;
            for (std::int64_t yy = ya; yy < yb; ++yy) {
                const std::uint8_t *p =
                    rgba + (static_cast<std::size_t>(yy) * static_cast<std::size_t>(width) + static_cast<std::size_t>(xa)) *
                               4u;
                for (std::int64_t xx = xa; xx < xb; ++xx, p += 4) {
                    const std::uint64_t a = p[3];
                    sa += a;
                    sr += p[0] * a;
                    sg += p[1] * a;
                    sb += p[2] * a;
                }
            }
            if (sa == 0) {
                dst[0] = dst[1] = dst[2] = dst[3] = 0;
            } else {
                dst[0] = static_cast<std::uint8_t>((sr + sa / 2) / sa);
                dst[1] = static_cast<std::uint8_t>((sg + sa / 2) / sa);
                dst[2] = static_cast<std::uint8_t>((sb + sa / 2) / sa);
                dst[3] = static_cast<std::uint8_t>((sa + n / 2) / n);
            }
        }
    }
    return need;
}

std::int32_t detect(const std::uint8_t *rgba, std::int32_t width, std::int32_t height, std::int32_t *type,
                    std::int32_t *mode) {
    if (rgba == nullptr || !size_ok(width, height))
        return LOOMORA_ERR_INVALID;
    std::vector<std::uint32_t> counts;
    try {
        counts.assign(kColourSlots, 0u);
    } catch (const std::bad_alloc &) {
        return LOOMORA_ERR_NO_MEMORY;
    }
    std::uint64_t opaque = 0;
    std::uint64_t colourful = 0;
    const std::size_t total = bytes_of(width, height);
    for (std::size_t at = 0; at < total; at += 4) {
        if (rgba[at + 3] < 128)
            continue;
        const std::size_t r = rgba[at];
        const std::size_t g = rgba[at + 1];
        const std::size_t b = rgba[at + 2];
        const std::size_t hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
        const std::size_t lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
        ++opaque;
        ++counts[(r << 16) | (g << 8) | b];
        if (hi - lo > 32)
            ++colourful;
    }
    std::int32_t kind = LOOMORA_IMAGE_TYPE_SOLID_SHAPES;
    std::int32_t colour_mode = LOOMORA_IMAGE_MODE_GRAY;
    if (opaque != 0) {
        kind = largest_counts_total(counts) * 100u >= 95u * opaque ? LOOMORA_IMAGE_TYPE_SOLID_SHAPES
                                                                   : LOOMORA_IMAGE_TYPE_PHOTOGRAPH;
        colour_mode = colourful * 100u > 5u * opaque ? LOOMORA_IMAGE_MODE_COLOR : LOOMORA_IMAGE_MODE_GRAY;
    }
    if (type != nullptr)
        *type = kind;
    if (mode != nullptr)
        *mode = colour_mode;
    return 0;
}

} // namespace image_ops
} // namespace loomora
