// Density field of the density placement (spec 005, T046; research R7): rho(p) = (1 - s) + s * d(p),
// with s = density / 100 and d the darkness of a cell of the working grid (raster.hpp). The field is
// stored on the working grid as doubles, row 0 at the top. Only + - * / and sqrt are used (ADR 0031,
// decision 1). The placement methods (blue noise, Poisson disk, Voronoi halftoning) are not here.
// Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_DENSITY_HPP
#define LOOMORA_PLACEMENT_DENSITY_HPP

#include <cstdint>
#include <vector>

#include "placement/raster.hpp"

namespace loomora {
namespace placement {

// Floor of rho for the radii of the placement methods (research R7 and R8). The field itself is not
// floored: a white cell keeps rho = 0 and is never drawn by the sampling of the methods.
constexpr double kDensityFloor = 0.02;

// The density field on the working grid of a picture.
struct DensityField {
    std::uint32_t width;     // columns of the working grid
    std::uint32_t height;    // rows of the working grid
    std::vector<double> rho; // width times height values, row-major, row 0 at the top
    // True when rho was zero everywhere before the all-zero rule (a white picture at 100 %). Then rho
    // is set to 1 everywhere, and the report gives no_detail.
    bool no_detail;
};

// The density field of a valid picture (is_valid_raster) at density_percent, from 0 to 100. The
// picture is reduced to its working grid by working_grid (the box rule of R7). At 0 % rho is 1 for
// every cell; at 100 % rho is the darkness of the cell.
DensityField density_field(const Raster &picture, double density_percent);

// The value of rho used for a radius: rho, floored at kDensityFloor.
double density_for_radius(double rho);

} // namespace placement
} // namespace loomora

#endif
