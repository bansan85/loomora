// Path computation, preview (spec 006): see preview.hpp.
#include "path/preview.hpp"

#include <cmath>

#include "path/geometry.hpp"

namespace loomora {
namespace path {

namespace {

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

// The channel of a pixel crossed by `layers` layers of string over the support channel `background`: each layer keeps
// (1 - alpha) of what lies below.
std::uint8_t layered_channel(std::uint32_t layers, double alpha, std::uint8_t background, std::uint8_t spool) {
    const double transmit = std::pow(1.0 - alpha, static_cast<double>(layers));
    const double v = static_cast<double>(background) * transmit + static_cast<double>(spool) * (1.0 - transmit);
    return static_cast<std::uint8_t>(std::floor(v + 0.5));
}

// One piece of string in millimetres, from (ax, ay) to (bx, by).
struct Segment {
    double ax;
    double ay;
    double bx;
    double by;
};

// The string between two consecutive steps (research D5): the tangent of their effective circles, radius R + e / 2
// in micrometres as the job computes it, read on the side of each rotation. A pair without a tangent (not produced
// by a job) gives the segment between the two nail centres.
Segment string_between(const PreviewVisit &from, const PreviewVisit &to, double string_diameter_mm) {
    const std::int64_t half_e = mm_to_um(string_diameter_mm) / 2;
    const Circle c_from = {{mm_to_um(from.nail.x), mm_to_um(from.nail.y)}, mm_to_um(from.nail.radius) + half_e};
    const Circle c_to = {{mm_to_um(to.nail.x), mm_to_um(to.nail.y)}, mm_to_um(to.nail.radius) + half_e};
    Tangent t;
    Segment s;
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

} // namespace

PreviewImage make_preview(const PreviewInput &input, std::uint32_t max_side) {
    const std::uint32_t limit = max_side < 1 ? 1u : max_side;
    const double box_w = 2.0 * input.half_width_mm;
    const double box_h = 2.0 * input.half_height_mm;
    if (box_w >= box_h)
        return make_preview_at(input, limit, other_side(static_cast<double>(limit) * box_h / box_w));
    return make_preview_at(input, other_side(static_cast<double>(limit) * box_w / box_h), limit);
}

PreviewImage make_preview_at(const PreviewInput &input, std::uint32_t width, std::uint32_t height) {
    PreviewImage out;
    out.width = width < 1 ? 1u : width;
    out.height = height < 1 ? 1u : height;
    const std::int64_t w = out.width;
    const std::int64_t h = out.height;
    const double box_w = 2.0 * input.half_width_mm;
    const double box_h = 2.0 * input.half_height_mm;
    const double scale_x = static_cast<double>(w) / box_w;
    const double scale_y = static_cast<double>(h) / box_h;

    // Layers per pixel: one for each string segment that crosses it.
    std::vector<std::uint32_t> layers(static_cast<std::size_t>(w * h), 0u);
    for (std::size_t i = 1; i < input.visits.size(); ++i) {
        const Segment s = string_between(input.visits[i - 1], input.visits[i], input.string_diameter_mm);
        const std::int64_t x0 = pixel_of(s.ax + input.half_width_mm, scale_x, w);
        const std::int64_t y0 = pixel_of(input.half_height_mm - s.ay, scale_y, h);
        const std::int64_t x1 = pixel_of(s.bx + input.half_width_mm, scale_x, w);
        const std::int64_t y1 = pixel_of(input.half_height_mm - s.by, scale_y, h);
        draw_line(x0, y0, x1, y1, [&](std::int64_t x, std::int64_t y) { ++layers[static_cast<std::size_t>(y * w + x)]; });
    }

    // Every pixel starts from the support colour, opaque; a crossed one is layered over it.
    out.rgba.assign(static_cast<std::size_t>(w * h) * 4u, 255);
    for (std::size_t p = 0; p < layers.size(); ++p) {
        for (int c = 0; c < 3; ++c) {
            const std::size_t at = p * 4 + static_cast<std::size_t>(c);
            out.rgba[at] = layers[p] == 0 ? input.background_rgb[c]
                                          : layered_channel(layers[p], input.alpha, input.background_rgb[c],
                                                            input.spool_rgb[c]);
        }
    }
    return out;
}

} // namespace path
} // namespace loomora
