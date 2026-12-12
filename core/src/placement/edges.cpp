#include "placement/edges.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/params.hpp"
#include "placement/raster.hpp"

namespace loomora {
namespace placement {

namespace {

// Taps of the Gaussian (sum 16 per axis) and the shift that divides the two-dimensional sum (256).
const std::uint32_t kGauss[5] = {1, 4, 6, 4, 1};
const std::uint32_t kGaussShift = 8;

// Index of a coordinate clamped to 0 .. size - 1: outside the picture, the edge pixel is used.
std::size_t clamp_index(std::int64_t value, std::uint32_t size) {
    if (value < 0)
        return 0;
    if (value >= static_cast<std::int64_t>(size))
        return static_cast<std::size_t>(size) - 1;
    return static_cast<std::size_t>(value);
}

// Row-major index of the pixel (x, y) of a picture of the given width.
std::size_t index_of(std::int64_t x, std::int64_t y, std::uint32_t width) {
    return static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x);
}

// Edge strength of the pixel (x, y), 0 outside the picture (research R6: a neighbour outside counts as 0).
std::uint32_t strength_at(const std::vector<std::uint8_t> &strength, std::uint32_t width,
                          std::uint32_t height, std::int64_t x, std::int64_t y) {
    if (x < 0 || y < 0 || x >= static_cast<std::int64_t>(width) || y >= static_cast<std::int64_t>(height))
        return 0;
    return strength[index_of(x, y, width)];
}

// Absolute value of an int16 gradient, as an int.
int magnitude_of(std::int16_t value) {
    const int v = value;
    return v < 0 ? -v : v;
}

} // namespace

std::vector<std::uint32_t> gaussian_horizontal_sums(const std::vector<std::uint8_t> &luma,
                                                    std::uint32_t width, std::uint32_t height) {
    std::vector<std::uint32_t> sums(static_cast<std::size_t>(width) * height, 0u);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            std::uint32_t sum = 0;
            for (std::int64_t k = 0; k < 5; ++k) {
                const std::size_t column = clamp_index(static_cast<std::int64_t>(x) + k - 2, width);
                sum += kGauss[k] * luma[static_cast<std::size_t>(y) * width + column];
            }
            sums[static_cast<std::size_t>(y) * width + x] = sum;
        }
    }
    return sums;
}

std::vector<std::uint8_t> gaussian_blur(const std::vector<std::uint8_t> &luma, std::uint32_t width,
                                        std::uint32_t height) {
    const std::vector<std::uint32_t> sums = gaussian_horizontal_sums(luma, width, height);
    std::vector<std::uint8_t> blur(sums.size(), 0u);
    const std::uint32_t half = 1u << (kGaussShift - 1);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            std::uint32_t acc = 0;
            for (std::int64_t k = 0; k < 5; ++k) {
                const std::size_t row = clamp_index(static_cast<std::int64_t>(y) + k - 2, height);
                acc += kGauss[k] * sums[row * width + x];
            }
            // One shift of 8 after the vertical pass, rounding half up. The result is at most 255.
            blur[static_cast<std::size_t>(y) * width + x] = static_cast<std::uint8_t>((acc + half) >> kGaussShift);
        }
    }
    return blur;
}

Gradients sobel_gradients(const std::vector<std::uint8_t> &blur, std::uint32_t width, std::uint32_t height) {
    Gradients gradients;
    gradients.width = width;
    gradients.height = height;
    gradients.gx.assign(static_cast<std::size_t>(width) * height, 0);
    gradients.gy.assign(static_cast<std::size_t>(width) * height, 0);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            // The value of the picture at (x + dx, y + dy), the borders clamped to the edge pixel.
            const std::int64_t cx = x;
            const std::int64_t cy = y;
            const std::size_t left = clamp_index(cx - 1, width);
            const std::size_t right = clamp_index(cx + 1, width);
            const std::size_t top = clamp_index(cy - 1, height);
            const std::size_t bottom = clamp_index(cy + 1, height);
            const std::size_t centre_x = static_cast<std::size_t>(x);
            const std::size_t centre_y = static_cast<std::size_t>(y);
            const int tl = blur[top * width + left];
            const int tc = blur[top * width + centre_x];
            const int tr = blur[top * width + right];
            const int ml = blur[centre_y * width + left];
            const int mr = blur[centre_y * width + right];
            const int bl = blur[bottom * width + left];
            const int bc = blur[bottom * width + centre_x];
            const int br = blur[bottom * width + right];
            // gx = (1 2 1) right column - (1 2 1) left column; gy = (1 2 1) bottom row - (1 2 1) top row.
            const int gx = (tr + 2 * mr + br) - (tl + 2 * ml + bl);
            const int gy = (bl + 2 * bc + br) - (tl + 2 * tc + tr);
            const std::size_t i = centre_y * width + centre_x;
            gradients.gx[i] = static_cast<std::int16_t>(gx);
            gradients.gy[i] = static_cast<std::int16_t>(gy);
        }
    }
    return gradients;
}

std::vector<std::uint8_t> sobel_strength(const Gradients &gradients) {
    std::vector<std::uint8_t> strength(gradients.gx.size(), 0u);
    for (std::size_t i = 0; i < strength.size(); ++i) {
        const int m = (magnitude_of(gradients.gx[i]) + magnitude_of(gradients.gy[i])) >> 2;
        strength[i] = static_cast<std::uint8_t>(m < 255 ? m : 255);
    }
    return strength;
}

std::vector<std::uint8_t> sobel_detector_edges(const std::vector<std::uint8_t> &strength) {
    std::vector<std::uint8_t> edges(strength.size(), 0u);
    for (std::size_t i = 0; i < strength.size(); ++i) {
        if (strength[i] >= kSobelEdgeFloor)
            edges[i] = strength[i];
    }
    return edges;
}

std::vector<std::uint8_t> non_maximum_suppression(const Gradients &gradients,
                                                  const std::vector<std::uint8_t> &strength) {
    const std::uint32_t width = gradients.width;
    const std::uint32_t height = gradients.height;
    std::vector<std::uint8_t> kept(strength.size(), 0u);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * width + x;
            const std::uint32_t mv = strength[i];
            if (mv == 0)
                continue;
            const int gx = gradients.gx[i];
            const int gy = gradients.gy[i];
            const int ax = magnitude_of(gradients.gx[i]);
            const int ay = magnitude_of(gradients.gy[i]);
            // The direction d of the neighbours: the plus side is at +d, the minus side at -d.
            std::int64_t dx = 1;
            std::int64_t dy = -1;
            if (2 * ay < ax) {
                dx = 1;
                dy = 0; // horizontal sector: the neighbours are left and right
            } else if (2 * ax < ay) {
                dx = 0;
                dy = 1; // vertical sector: the neighbours are above and below
            } else if (gx * gy > 0) {
                dx = 1;
                dy = 1; // diagonal, down-right and up-left
            } // otherwise the diagonal up-right and down-left (dx = 1, dy = -1)
            const std::int64_t cx = x;
            const std::int64_t cy = y;
            const std::uint32_t minus = strength_at(strength, width, height, cx - dx, cy - dy);
            const std::uint32_t plus = strength_at(strength, width, height, cx + dx, cy + dy);
            if (mv >= minus && mv > plus)
                kept[i] = 255;
        }
    }
    return kept;
}

std::vector<std::uint8_t> canny_edges(const Gradients &gradients, const std::vector<std::uint8_t> &strength,
                                      std::uint32_t low, std::uint32_t high) {
    const std::uint32_t width = gradients.width;
    const std::uint32_t height = gradients.height;
    const std::vector<std::uint8_t> kept = non_maximum_suppression(gradients, strength);
    std::vector<std::uint8_t> edges(strength.size(), 0u);

    // The strong pixels start the growth; the queue is walked in order, so the result does not depend on
    // the order of the pixels, only on the 8-connected chains from them.
    std::vector<std::uint32_t> queue;
    for (std::size_t i = 0; i < strength.size(); ++i) {
        if (kept[i] != 0 && static_cast<std::uint32_t>(strength[i]) >= high) {
            edges[i] = 255;
            queue.push_back(static_cast<std::uint32_t>(i));
        }
    }
    for (std::size_t head = 0; head < queue.size(); ++head) {
        const std::size_t i = queue[head];
        const std::int64_t x = static_cast<std::int64_t>(i % width);
        const std::int64_t y = static_cast<std::int64_t>(i / width);
        for (std::int64_t dy = -1; dy <= 1; ++dy) {
            for (std::int64_t dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0)
                    continue;
                const std::int64_t nx = x + dx;
                const std::int64_t ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= static_cast<std::int64_t>(width) ||
                    ny >= static_cast<std::int64_t>(height))
                    continue;
                const std::size_t j = index_of(nx, ny, width);
                if (kept[j] != 0 && static_cast<std::uint32_t>(strength[j]) >= low && edges[j] == 0) {
                    edges[j] = 255;
                    queue.push_back(static_cast<std::uint32_t>(j));
                }
            }
        }
    }
    return edges;
}

std::vector<std::uint8_t> edge_map(const Raster &raster, Detector detector, std::uint32_t low,
                                   std::uint32_t high) {
    const std::vector<std::uint8_t> blur = gaussian_blur(raster.luma, raster.width, raster.height);
    const Gradients gradients = sobel_gradients(blur, raster.width, raster.height);
    const std::vector<std::uint8_t> strength = sobel_strength(gradients);
    std::vector<std::uint8_t> edges =
        detector == kSobel ? sobel_detector_edges(strength) : canny_edges(gradients, strength, low, high);
    // A pixel of no picture makes no edge (spec 012, FR-013).
    for (std::size_t i = 0; i < edges.size(); ++i)
        if (!has_picture(raster, i))
            edges[i] = 0;
    return edges;
}

} // namespace placement
} // namespace loomora
