// Luminance raster of the placement (spec 005, research R3 and R4): the adjusted picture as 8-bit luma
// (Y), row 0 at the top, its working grid (box filter, at most 1024 by 1024 cells), the darkness of a
// luma value, and the mapping of a cell to its centre in the frame bounding box. The raster is used as
// the caller gives it: nothing here rotates, moves or resizes the picture, and the circular crop only
// replaces the pixels outside an ellipse. The working grid is integer arithmetic. The darkness is a real
// number, used by the density field only. Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_RASTER_HPP
#define LOOMORA_PLACEMENT_RASTER_HPP

#include <cstdint>
#include <vector>

#include "placement/geometry.hpp"

namespace loomora {
namespace placement {

// Side of the working grid of the density placement, in cells (research R3, R7).
constexpr std::uint32_t kMaxWorkingSide = 1024;

// An 8-bit luminance raster: width times height bytes, row-major, row 0 at the top.
struct Raster {
    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::uint8_t> luma;
};

// True when both sides are between 1 and kMaxRasterSide (limits.hpp) and luma holds exactly
// width times height bytes.
bool is_valid_raster(const Raster &raster);

// The working grid of a valid raster, with square cells: box = ceil(max(width, height) / 1024) pixels
// per cell side, and the grid is ceil(width / box) by ceil(height / box) cells, so its longer side is at
// most 1024. Cell (column, row) covers the pixels [column * box, min((column + 1) * box, width)) by
// [row * box, min((row + 1) * box, height)): the last row or column of cells may be partial. A cell
// holds the mean of its pixels, rounded half up. A raster whose sides are at most 1024 is its own grid.
Raster working_grid(const Raster &raster);

// Darkness d = 1 - Y / 255 of a luma value (research R3): 1 for black, 0 for white.
double darkness(std::uint8_t luma);

// Luma of a pixel that counts as no picture: white, so it has no darkness, is not solid and makes no edge.
// It is the value of the picture-less mesh (blank_if_empty, mesh.cpp).
constexpr std::uint8_t kNoPictureLuma = 255;

// The raster of a circular crop (spec 012, FR-013): a copy of raster in which each pixel whose centre lies
// outside the ellipse inscribed in the box of width_mm by height_mm (centred on the origin) is kNoPictureLuma.
// Precondition: raster is valid, or 0 by 0 (no picture, returned unchanged). width_mm and height_mm are
// greater than 0. Pure: raster is not modified.
Raster circular_crop(const Raster &raster, double width_mm, double height_mm);

// Centre of the cell (column, row) of a grid of columns by rows cells laid over the frame bounding
// box of width_mm by height_mm centred on the origin. X to the right, Y up, row 0 at the top, so the
// top row lies at +height_mm / 2 (research R3). Millimetres, frame convention of spec 002 FR-015.
Point cell_centre(std::uint32_t column, std::uint32_t row, std::uint32_t columns,
                  std::uint32_t rows, double width_mm, double height_mm);

} // namespace placement
} // namespace loomora

#endif
