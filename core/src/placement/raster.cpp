#include "placement/raster.hpp"

#include <cstddef>
#include <cstdint>

#include "placement/limits.hpp"

namespace loomora {
namespace placement {

namespace {

// First pixel of cell i when n pixels are box-filtered into cells cells (the end of cell i is the
// start of cell i + 1). Every box holds at least one pixel because n is at least cells.
std::uint64_t cell_start(std::uint64_t i, std::uint64_t n, std::uint64_t cells) {
    return i * n / cells;
}

} // namespace

bool is_valid_raster(const Raster &raster) {
    if (raster.width == 0 || raster.height == 0)
        return false;
    if (raster.width > kMaxRasterSide || raster.height > kMaxRasterSide)
        return false;
    const std::uint64_t pixels = static_cast<std::uint64_t>(raster.width) * raster.height;
    return raster.luma.size() == pixels;
}

Raster working_grid(const Raster &raster) {
    const std::uint32_t columns = raster.width < kMaxWorkingSide ? raster.width : kMaxWorkingSide;
    const std::uint32_t rows = raster.height < kMaxWorkingSide ? raster.height : kMaxWorkingSide;
    if (columns == raster.width && rows == raster.height)
        return raster;

    Raster grid;
    grid.width = columns;
    grid.height = rows;
    grid.luma.resize(static_cast<std::size_t>(columns) * rows);
    for (std::uint32_t row = 0; row < rows; ++row) {
        const std::uint64_t top = cell_start(row, raster.height, rows);
        const std::uint64_t bottom = cell_start(row + 1u, raster.height, rows);
        for (std::uint32_t column = 0; column < columns; ++column) {
            const std::uint64_t left = cell_start(column, raster.width, columns);
            const std::uint64_t right = cell_start(column + 1u, raster.width, columns);
            std::uint64_t sum = 0;
            for (std::uint64_t y = top; y < bottom; ++y)
                for (std::uint64_t x = left; x < right; ++x)
                    sum += raster.luma[static_cast<std::size_t>(y * raster.width + x)];
            const std::uint64_t count = (bottom - top) * (right - left);
            // round(sum / count) half up, in integers: floor((2 sum + count) / (2 count)).
            const std::uint64_t mean = (2 * sum + count) / (2 * count);
            grid.luma[static_cast<std::size_t>(row) * columns + column] =
                static_cast<std::uint8_t>(mean);
        }
    }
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
