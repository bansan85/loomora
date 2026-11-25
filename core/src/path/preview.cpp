// Path computation, preview (spec 006): see preview.hpp.
#include "path/preview.hpp"

#include <cmath>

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

// The channel of a pixel crossed by `layers` layers of string: each layer keeps (1 - alpha) of what lies below.
std::uint8_t layered_channel(std::uint32_t layers, double alpha, std::uint8_t spool) {
    const double transmit = std::pow(1.0 - alpha, static_cast<double>(layers));
    const double v = 255.0 * transmit + static_cast<double>(spool) * (1.0 - transmit);
    return static_cast<std::uint8_t>(std::floor(v + 0.5));
}

} // namespace

PreviewImage make_preview(const PreviewInput &input, std::uint32_t max_side) {
    const std::uint32_t limit = max_side < 1 ? 1u : max_side;
    const double box_w = 2.0 * input.half_width_mm;
    const double box_h = 2.0 * input.half_height_mm;

    PreviewImage out;
    if (box_w >= box_h) {
        out.width = limit;
        out.height = other_side(static_cast<double>(limit) * box_h / box_w);
    } else {
        out.height = limit;
        out.width = other_side(static_cast<double>(limit) * box_w / box_h);
    }
    const std::int64_t w = out.width;
    const std::int64_t h = out.height;
    const double scale_x = static_cast<double>(w) / box_w;
    const double scale_y = static_cast<double>(h) / box_h;

    // Layers per pixel: one for each chord that crosses it.
    std::vector<std::uint32_t> layers(static_cast<std::size_t>(w * h), 0u);
    for (std::size_t i = 1; i < input.visits.size(); ++i) {
        const PreviewPoint &a = input.visits[i - 1];
        const PreviewPoint &b = input.visits[i];
        const std::int64_t x0 = pixel_of(a.x + input.half_width_mm, scale_x, w);
        const std::int64_t y0 = pixel_of(input.half_height_mm - a.y, scale_y, h);
        const std::int64_t x1 = pixel_of(b.x + input.half_width_mm, scale_x, w);
        const std::int64_t y1 = pixel_of(input.half_height_mm - b.y, scale_y, h);
        draw_line(x0, y0, x1, y1, [&](std::int64_t x, std::int64_t y) { ++layers[static_cast<std::size_t>(y * w + x)]; });
    }

    out.rgba.assign(static_cast<std::size_t>(w * h) * 4u, 255);
    for (std::size_t p = 0; p < layers.size(); ++p) {
        if (layers[p] == 0)
            continue;
        for (int c = 0; c < 3; ++c)
            out.rgba[p * 4 + static_cast<std::size_t>(c)] = layered_channel(layers[p], input.alpha, input.spool_rgb[c]);
    }
    return out;
}

} // namespace path
} // namespace loomora
