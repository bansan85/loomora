// Path computation, preview (spec 006): see preview.hpp.
#include "path/preview.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <stdexcept>

#include "path/canvas.hpp"
#include "path/geometry.hpp"

namespace loomora {
namespace path {

namespace {

// The colour of a nail: an opaque grey disc. The strings are drawn over it (preview.hpp, the drawing rule).
const std::uint8_t kNailRgb[3] = {128, 128, 128};

// The pixel that holds a point `mm_from_edge` millimetres from the edge of the box, clamped to the drawing.
std::int64_t pixel_of(double mm_from_edge, double scale, std::int64_t size) {
    const double p = std::floor(mm_from_edge * scale);
    if (p < 0.0)
        return 0;
    if (p > static_cast<double>(size - 1))
        return size - 1;
    return static_cast<std::int64_t>(p);
}

// The side of the other dimension, rounded half up and at least 1.
std::uint32_t other_side(double value) {
    const double r = std::floor(value + 0.5);
    return r < 1.0 ? 1u : static_cast<std::uint32_t>(r);
}

// Calls `plot` for every pixel of the integer (Bresenham) line from (x0, y0) to (x1, y1), both ends included.
template <class Plot> void draw_line(std::int64_t x0, std::int64_t y0, std::int64_t x1, std::int64_t y1, Plot plot) {
    const std::int64_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
    const std::int64_t dy = -(y1 > y0 ? y1 - y0 : y0 - y1);
    const std::int64_t sx = x0 < x1 ? 1 : -1;
    const std::int64_t sy = y0 < y1 ? 1 : -1;
    std::int64_t err = dx + dy;
    for (;;) {
        plot(x0, y0);
        if (x0 == x1 && y0 == y1)
            break;
        const std::int64_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

// The transmittance of a canvas pixel crossed by `layers` layers of string: each layer keeps (1 - alpha) of what lies below.
double transmittance(std::uint32_t layers, double alpha) {
    return layers == 0 ? 1.0 : std::pow(1.0 - alpha, static_cast<double>(layers));
}

// The channel of a pixel: `under` is the mean, over the grid pixels it covers, of what lies under each one times its
// transmittance, and `transmit` is the mean transmittance. The channel is under + spool * (1 - transmit), rounded half up.
std::uint8_t channel_of(double under, double transmit, std::uint8_t spool) {
    const double v = under + static_cast<double>(spool) * (1.0 - transmit);
    return static_cast<std::uint8_t>(std::floor(v + 0.5));
}

// The string between two consecutive steps (research D5): the tangent of their effective circles, radius R + e / 2
// in micrometres as the job computes it, read on the side of each rotation. A pair without a tangent (not produced
// by a job) gives the segment between the two nail centres.
PreviewSegment string_between(const PreviewVisit &from, const PreviewVisit &to, double string_diameter_mm) {
    const std::int64_t half_e = mm_to_um(string_diameter_mm) / 2;
    const Circle c_from = {{mm_to_um(from.nail.x), mm_to_um(from.nail.y)}, mm_to_um(from.nail.radius) + half_e};
    const Circle c_to = {{mm_to_um(to.nail.x), mm_to_um(to.nail.y)}, mm_to_um(to.nail.radius) + half_e};
    Tangent t;
    PreviewSegment s;
    if (tangent(c_from, from.rotation, c_to, to.rotation, t)) {
        s.ax = static_cast<double>(t.leave.x) / 1000.0;
        s.ay = static_cast<double>(t.leave.y) / 1000.0;
        s.bx = static_cast<double>(t.arrive.x) / 1000.0;
        s.by = static_cast<double>(t.arrive.y) / 1000.0;
    } else {
        s.ax = from.nail.x;
        s.ay = from.nail.y;
        s.bx = to.nail.x;
        s.by = to.nail.y;
    }
    return s;
}

// The layers of each ink on each pixel of a width by height grid over the frame box: entry [s][i] counts the
// segments of ink s that cross pixel i. Fewer than two inks give one entry, which takes every segment.
std::vector<std::vector<std::uint32_t> > layers_of(const PreviewInput &input, std::uint32_t width,
                                                   std::uint32_t height) {
    const std::int64_t w = width;
    const std::int64_t h = height;
    const double scale_x = static_cast<double>(w) / (2.0 * input.half_width_mm);
    const double scale_y = static_cast<double>(h) / (2.0 * input.half_height_mm);
    const std::size_t inks = input.inks.size() < 2 ? 1 : input.inks.size();
    const std::vector<std::uint32_t> empty(static_cast<std::size_t>(w * h), 0u);
    std::vector<std::vector<std::uint32_t> > layers(inks, empty);
    for (const PreviewSegment &s : string_segments(input)) {
        const std::size_t ink = inks == 1 ? 0 : s.spool;
        if (ink >= inks)
            throw std::invalid_argument("preview: a step is drawn by a spool that has no ink");
        const std::int64_t x0 = pixel_of(s.ax + input.half_width_mm, scale_x, w);
        const std::int64_t y0 = pixel_of(input.half_height_mm - s.ay, scale_y, h);
        const std::int64_t x1 = pixel_of(s.bx + input.half_width_mm, scale_x, w);
        const std::int64_t y1 = pixel_of(input.half_height_mm - s.by, scale_y, h);
        draw_line(x0, y0, x1, y1,
                  [&](std::int64_t x, std::int64_t y) { ++layers[ink][static_cast<std::size_t>(y * w + x)]; });
    }
    return layers;
}

// The nail flag of each pixel of a width by height grid over the frame box: 1 when the pixel centre lies within the radius
// of a nail centre, else 0. Each nail is tested on the pixels of its box only.
std::vector<std::uint8_t> nails_of(const PreviewInput &input, std::uint32_t width, std::uint32_t height) {
    const std::int64_t w = width;
    const std::int64_t h = height;
    const double scale_x = static_cast<double>(w) / (2.0 * input.half_width_mm);
    const double scale_y = static_cast<double>(h) / (2.0 * input.half_height_mm);
    std::vector<std::uint8_t> on(static_cast<std::size_t>(w * h), 0u);
    for (const PreviewPoint &nail : input.nails) {
        // The nail centre in millimetres from the left and from the top edge of the box.
        const double left = nail.x + input.half_width_mm;
        const double top = input.half_height_mm - nail.y;
        const std::int64_t x_first = pixel_of(left - nail.radius, scale_x, w);
        const std::int64_t x_last = pixel_of(left + nail.radius, scale_x, w);
        const std::int64_t y_first = pixel_of(top - nail.radius, scale_y, h);
        const std::int64_t y_last = pixel_of(top + nail.radius, scale_y, h);
        for (std::int64_t y = y_first; y <= y_last; ++y) {
            for (std::int64_t x = x_first; x <= x_last; ++x) {
                // The pixel centre, in millimetres from the nail centre.
                const double dx = (static_cast<double>(x) + 0.5) / scale_x - left;
                const double dy = (static_cast<double>(y) + 0.5) / scale_y - top;
                if (dx * dx + dy * dy <= nail.radius * nail.radius)
                    on[static_cast<std::size_t>(y * w + x)] = 1u;
            }
        }
    }
    return on;
}

// The drawing of a grid of grid_w by grid_h pixels, at out_w by out_h pixels: each output pixel covers grid pixels, and
// is the grid pixel itself when the sizes are equal. The grid is at least as large as the output. The rule is the one of
// PreviewInput.
// The drawing of two or more inks, mixed per channel (preview.hpp). A grid pixel is under the nail colour on a nail
// pixel and under the support colour elsewhere, and keeps T_c = exp(-sum_s n_s d_s,c) of it. A channel of an output
// pixel is the mean over its grid pixels of under * T_c, rounded half up.
PreviewImage mixed_drawing(const PreviewInput &input, std::uint32_t grid_w, std::uint32_t grid_h, std::uint32_t out_w,
                           std::uint32_t out_h) {
    const std::vector<std::vector<std::uint32_t> > layers = layers_of(input, grid_w, grid_h);
    const std::vector<std::uint8_t> nail = nails_of(input, grid_w, grid_h);
    // The absorbance of one layer of each ink in each channel, in double. Entry 3 s + c is ink s, channel c.
    std::vector<double> absorbance(input.inks.size() * 3);
    for (std::size_t s = 0; s < input.inks.size(); ++s) {
        std::uint64_t d[3] = {0, 0, 0};
        ink_absorbance_q32(input.inks[s].rgb, input.alpha, d);
        for (std::size_t c = 0; c < 3; ++c)
            absorbance[3 * s + c] = static_cast<double>(d[c]) / 4294967296.0;
    }
    PreviewImage out;
    out.width = out_w;
    out.height = out_h;
    out.rgba.assign(static_cast<std::size_t>(out_w) * out_h * 4u, 255);
    for (std::uint64_t oy = 0; oy < out_h; ++oy) {
        const std::uint64_t y0 = oy * grid_h / out_h;
        const std::uint64_t y1 = (oy + 1) * grid_h / out_h;
        for (std::uint64_t ox = 0; ox < out_w; ++ox) {
            const std::uint64_t x0 = ox * grid_w / out_w;
            const std::uint64_t x1 = (ox + 1) * grid_w / out_w;
            double sum[3] = {0.0, 0.0, 0.0};
            for (std::uint64_t y = y0; y < y1; ++y) {
                for (std::uint64_t x = x0; x < x1; ++x) {
                    const std::size_t i = static_cast<std::size_t>(y * grid_w + x);
                    for (std::size_t c = 0; c < 3; ++c) {
                        double absorbed = 0.0;
                        for (std::size_t s = 0; s < input.inks.size(); ++s)
                            absorbed += static_cast<double>(layers[s][i]) * absorbance[3 * s + c];
                        const std::uint8_t under = nail[i] != 0 ? kNailRgb[c] : input.background_rgb[c];
                        sum[c] += static_cast<double>(under) * std::exp(-absorbed);
                    }
                }
            }
            const double count = static_cast<double>((x1 - x0) * (y1 - y0));
            const std::size_t at = (static_cast<std::size_t>(oy) * out_w + static_cast<std::size_t>(ox)) * 4u;
            for (std::size_t c = 0; c < 3; ++c)
                out.rgba[at + c] = static_cast<std::uint8_t>(std::floor(sum[c] / count + 0.5));
        }
    }
    return out;
}

PreviewImage mean_drawing(const PreviewInput &input, std::uint32_t grid_w, std::uint32_t grid_h, std::uint32_t out_w,
                          std::uint32_t out_h) {
    if (input.inks.size() >= 2)
        return mixed_drawing(input, grid_w, grid_h, out_w, out_h);
    const std::vector<std::uint32_t> layers = layers_of(input, grid_w, grid_h)[0];
    const std::vector<std::uint8_t> nail = nails_of(input, grid_w, grid_h);
    PreviewImage out;
    out.width = out_w;
    out.height = out_h;
    out.rgba.assign(static_cast<std::size_t>(out_w) * out_h * 4u, 255);
    for (std::uint64_t oy = 0; oy < out_h; ++oy) {
        const std::uint64_t y0 = oy * grid_h / out_h;
        const std::uint64_t y1 = (oy + 1) * grid_h / out_h;
        for (std::uint64_t ox = 0; ox < out_w; ++ox) {
            const std::uint64_t x0 = ox * grid_w / out_w;
            const std::uint64_t x1 = (ox + 1) * grid_w / out_w;
            // The sum of the transmittances, and for each channel the sum of (nail colour - support colour) times the
            // transmittance over the nail pixels. Without nails the second sum is zero, and the channels are those of the
            // support alone.
            double sum_t = 0.0;
            double sum_nail[3] = {0.0, 0.0, 0.0};
            for (std::uint64_t y = y0; y < y1; ++y) {
                for (std::uint64_t x = x0; x < x1; ++x) {
                    const std::size_t i = static_cast<std::size_t>(y * grid_w + x);
                    const double t = transmittance(layers[i], input.alpha);
                    sum_t += t;
                    if (nail[i] != 0) {
                        for (int c = 0; c < 3; ++c)
                            sum_nail[c] += (static_cast<double>(kNailRgb[c]) - input.background_rgb[c]) * t;
                    }
                }
            }
            const double count = static_cast<double>((x1 - x0) * (y1 - y0));
            const double mean = sum_t / count;
            const std::size_t at = (static_cast<std::size_t>(oy) * out_w + static_cast<std::size_t>(ox)) * 4u;
            for (int c = 0; c < 3; ++c) {
                const double under = static_cast<double>(input.background_rgb[c]) * mean + sum_nail[c] / count;
                out.rgba[at + static_cast<std::size_t>(c)] = channel_of(under, mean, input.spool_rgb[c]);
            }
        }
    }
    return out;
}

} // namespace

std::vector<PreviewSegment> string_segments(const PreviewInput &input) {
    std::vector<PreviewSegment> segments;
    // Each spool has its own string: a visit joins the previous visit of the same spool, if there is one.
    std::map<std::size_t, std::size_t> last;
    for (std::size_t i = 0; i < input.visits.size(); ++i) {
        const PreviewVisit &to = input.visits[i];
        const std::map<std::size_t, std::size_t>::const_iterator previous = last.find(to.spool);
        if (previous != last.end()) {
            PreviewSegment s = string_between(input.visits[previous->second], to, input.string_diameter_mm);
            s.spool = to.spool;
            segments.push_back(s);
        }
        last[to.spool] = i;
    }
    return segments;
}

PreviewImage make_preview(const PreviewInput &input, std::uint32_t max_side) {
    const std::uint32_t limit = max_side < 1 ? 1u : max_side;
    const double box_w = 2.0 * input.half_width_mm;
    const double box_h = 2.0 * input.half_height_mm;
    std::uint32_t out_w = 0;
    std::uint32_t out_h = 0;
    if (box_w >= box_h) {
        out_w = limit;
        out_h = other_side(static_cast<double>(limit) * box_h / box_w);
    } else {
        out_h = limit;
        out_w = other_side(static_cast<double>(limit) * box_w / box_h);
    }
    // The job's canvas is the grid the strings are drawn on: a smaller drawing is the mean of the canvas pixels it covers.
    const std::uint32_t grid_w = std::max(out_w, input.canvas_width);
    const std::uint32_t grid_h = std::max(out_h, input.canvas_height);
    return mean_drawing(input, grid_w, grid_h, out_w, out_h);
}

PreviewImage make_preview_at(const PreviewInput &input, std::uint32_t width, std::uint32_t height) {
    const std::uint32_t w = width < 1 ? 1u : width;
    const std::uint32_t h = height < 1 ? 1u : height;
    return mean_drawing(input, w, h, w, h);
}

} // namespace path
} // namespace loomora
