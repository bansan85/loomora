// Luminance raster of the placement (spec 005, research R3 and R4): the adjusted image as 8-bit
// luma (Y), row 0 at the top, its working grid (box filter, at most 1024 by 1024 cells), the
// darkness of a luma value, and the mapping of a cell to its center in the frame bounding box. The
// raster is used as the caller gives it: nothing here rotates, moves or resizes the image. The
// working grid is integer arithmetic. The darkness is a real number, used by the density field
// only. Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_RASTER_HPP
#define LOOMORA_PLACEMENT_RASTER_HPP

#include <cstdint>
#include <vector>

#include "placement/geometry.hpp"

namespace loomora {
namespace placement {

// Side of the working grid of the density placement, in cells (research R3, R7).
constexpr std::uint32_t kMaxWorkingSide = 1024;

// An 8-bit luminance raster: width times height bytes, row-major, row 0 at the top. `placeable`
// holds the share of each pixel that may hold a nail, 255 for all of it and 0 for none: the
// uncovered part of a target gives no nail (spec 007, data-model geometry.crop). Empty: every pixel
// may hold a nail.
struct Raster {
    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::uint8_t> luma;
    std::vector<std::uint8_t> placeable;
};

// True when both sides are between 1 and kMaxRasterSide (limits.hpp), luma holds exactly width
// times height bytes, and placeable is empty or holds as many.
bool is_valid_raster(const Raster &raster);

// The working grid of a valid raster, with square cells: box = ceil(max(width, height) / 1024)
// pixels per cell side, and the grid is ceil(width / box) by ceil(height / box) cells, so its
// longer side is at most 1024. Cell (column, row) covers the pixels [column * box, min((column + 1)
// * box, width)) by [row * box, min((row + 1) * box, height)): the last row or column of cells may
// be partial. A cell holds the mean of its pixels, rounded half up, and the mean of their placeable
// shares. A raster whose sides are at most 1024 is its own grid.
Raster working_grid(const Raster &raster);

// Darkness d = 1 - Y / 255 of a luma value (research R3): 1 for black, 0 for white.
double darkness(std::uint8_t luma);

// Center of the cell (column, row) of a grid of columns by rows cells laid over the frame bounding
// box of width_mm by height_mm centered on the origin. X to the right, Y up, row 0 at the top, so the
// top row lies at +height_mm / 2 (research R3). Millimeters, frame convention of spec 002 FR-015.
Point cell_center(std::uint32_t column, std::uint32_t row, std::uint32_t columns,
                  std::uint32_t rows, double width_mm, double height_mm);

} // namespace placement
} // namespace loomora

#endif
