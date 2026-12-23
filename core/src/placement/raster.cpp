#include "placement/raster.hpp"

#include <cstddef>
#include <cstdint>

#include "placement/limits.hpp"

namespace loomora {
namespace placement {

bool is_valid_raster(const Raster &raster) {
    if (raster.width == 0 || raster.height == 0)
        return false;
    if (raster.width > kMaxRasterSide || raster.height > kMaxRasterSide)
        return false;
    const std::uint64_t pixels = static_cast<std::uint64_t>(raster.width) * raster.height;
    if (raster.luma.size() != pixels)
        return false;
    return raster.placeable.empty() || raster.placeable.size() == pixels;
}

namespace {

// The mean of each cell of a grid of grid_width by grid_height cells over `values`, width by height
// bytes, row 0 at the top. The cell (column, row) covers box by box pixels, cut short at the right
// and bottom edges.
std::vector<std::uint8_t> cell_means(const std::vector<std::uint8_t> &values, std::uint32_t width,
                                     std::uint32_t height, std::uint32_t box,
                                     std::uint32_t grid_width, std::uint32_t grid_height) {
    std::vector<std::uint8_t> means(static_cast<std::size_t>(grid_width) * grid_height);
    for (std::uint32_t row = 0; row < grid_height; ++row) {
        const std::uint32_t top = row * box;
        const std::uint32_t bottom = top + box < height ? top + box : height;
        for (std::uint32_t column = 0; column < grid_width; ++column) {
            const std::uint32_t left = column * box;
            const std::uint32_t right = left + box < width ? left + box : width;
            std::uint64_t sum = 0;
            for (std::uint32_t y = top; y < bottom; ++y)
                for (std::uint32_t x = left; x < right; ++x)
                    sum += values[static_cast<std::size_t>(y) * width + x];
            // The cell holds at least one pixel, since top < height and left < width.
            const std::uint64_t count = static_cast<std::uint64_t>(bottom - top) * (right - left);
            // round(sum / count) half up, in integers: floor((2 sum + count) / (2 count)).
            const std::uint64_t mean = (2 * sum + count) / (2 * count);
            means[static_cast<std::size_t>(row) * grid_width + column] =
                static_cast<std::uint8_t>(mean);
        }
    }
    return means;
}

} // namespace

Raster working_grid(const Raster &raster) {
    // Square cells: one box side for both axes, the smallest that brings the longer side down to at
    // most kMaxWorkingSide cells. A side of at most 1024 pixels gives a box of 1 (the raster itself).
    const std::uint32_t longest = raster.width > raster.height ? raster.width : raster.height;
    const std::uint32_t box = (longest + kMaxWorkingSide - 1) / kMaxWorkingSide;
    if (box == 1)
        return raster;

    // Cell (column, row) covers the pixels [column * box, min((column + 1) * box, width)) by
    // [row * box, min((row + 1) * box, height)): the last row or column of cells may be partial.
    Raster grid;
    grid.width = (raster.width + box - 1) / box;
    grid.height = (raster.height + box - 1) / box;
    grid.luma = cell_means(raster.luma, raster.width, raster.height, box, grid.width, grid.height);
    if (!raster.placeable.empty())
        grid.placeable =
            cell_means(raster.placeable, raster.width, raster.height, box, grid.width, grid.height);
    return grid;
}

double darkness(std::uint8_t luma) { return 1.0 - static_cast<double>(luma) / 255.0; }

Point cell_centre(std::uint32_t column, std::uint32_t row, std::uint32_t columns,
                  std::uint32_t rows, double width_mm, double height_mm) {
    // The middle of cell i of n cells is (2 i + 1) / (2 n) of the side: one product and one
    // division, so no cell size is rounded before it is used.
    Point centre;
    centre.x = (2.0 * column + 1.0) * width_mm / (2.0 * columns) - width_mm / 2.0;
    centre.y = height_mm / 2.0 - (2.0 * row + 1.0) * height_mm / (2.0 * rows);
    return centre;
}

} // namespace placement
} // namespace loomora
