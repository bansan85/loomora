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
    return raster.picture_mask.empty() || raster.picture_mask.size() == pixels;
}

bool has_picture(const Raster &raster, std::size_t index) {
    return raster.picture_mask.empty() || raster.picture_mask[index] != 0;
}

std::vector<std::uint8_t> picture_luma(const Raster &raster) {
    std::vector<std::uint8_t> luma;
    luma.reserve(raster.luma.size());
    for (std::size_t i = 0; i < raster.luma.size(); ++i)
        if (has_picture(raster, i))
            luma.push_back(raster.luma[i]);
    return luma;
}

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
    grid.luma.resize(static_cast<std::size_t>(grid.width) * grid.height);
    grid.picture_mask.resize(grid.luma.size());
    for (std::uint32_t row = 0; row < grid.height; ++row) {
        const std::uint32_t top = row * box;
        const std::uint32_t bottom = top + box < raster.height ? top + box : raster.height;
        for (std::uint32_t column = 0; column < grid.width; ++column) {
            const std::uint32_t left = column * box;
            const std::uint32_t right = left + box < raster.width ? left + box : raster.width;
            // The mean is over the pixels of the picture only. A cell without any picture pixel is no picture.
            std::uint64_t sum = 0;
            std::uint64_t count = 0;
            for (std::uint32_t y = top; y < bottom; ++y) {
                for (std::uint32_t x = left; x < right; ++x) {
                    const std::size_t index = static_cast<std::size_t>(y) * raster.width + x;
                    if (!has_picture(raster, index))
                        continue;
                    sum += raster.luma[index];
                    ++count;
                }
            }
            const std::size_t cell = static_cast<std::size_t>(row) * grid.width + column;
            if (count == 0) {
                grid.luma[cell] = kNoPictureLuma;
                grid.picture_mask[cell] = 0;
                continue;
            }
            // round(sum / count) half up, in integers: floor((2 sum + count) / (2 count)).
            const std::uint64_t mean = (2 * sum + count) / (2 * count);
            grid.luma[cell] = static_cast<std::uint8_t>(mean);
            grid.picture_mask[cell] = 1;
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

Raster circular_crop(const Raster &raster, double width_mm, double height_mm) {
    Raster cropped = raster;
    if (raster.luma.empty())
        return cropped;
    cropped.picture_mask.assign(raster.luma.size(), 1);
    for (std::uint32_t row = 0; row < raster.height; ++row) {
        for (std::uint32_t column = 0; column < raster.width; ++column) {
            // The ellipse has the semi-axes width_mm / 2 and height_mm / 2. A centre with u^2 + v^2 above 1
            // lies outside it.
            const Point centre = cell_centre(column, row, raster.width, raster.height, width_mm, height_mm);
            const double u = centre.x / (width_mm / 2.0);
            const double v = centre.y / (height_mm / 2.0);
            if (u * u + v * v > 1.0) {
                const std::size_t index = static_cast<std::size_t>(row) * raster.width + column;
                cropped.luma[index] = kNoPictureLuma;
                cropped.picture_mask[index] = 0;
            }
        }
    }
    return cropped;
}

} // namespace placement
} // namespace loomora
