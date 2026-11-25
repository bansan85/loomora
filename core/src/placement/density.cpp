#include "placement/density.hpp"

#include <cstddef>

namespace loomora {
namespace placement {

DensityField density_field(const Raster &picture, double density_percent) {
    // The working grid of the picture (the box rule of R7). A picture of at most 1024 by 1024 is its
    // own grid, so the field of a grid is the field of the grid itself.
    const Raster grid = working_grid(picture);
    const double s = density_percent / 100.0;

    DensityField field;
    field.width = grid.width;
    field.height = grid.height;
    field.rho.resize(grid.luma.size());

    bool any_non_zero = false;
    for (std::size_t i = 0; i < grid.luma.size(); ++i) {
        // rho = (1 - s) + s * d: exactly 1 at 0 %, the darkness d at 100 %.
        const double rho = (1.0 - s) + s * darkness(grid.luma[i]);
        field.rho[i] = rho;
        if (rho != 0.0)
            any_non_zero = true;
    }

    // All-zero rule (R7): zero everywhere (a white picture at 100 %) gives rho 1 everywhere, no_detail.
    field.no_detail = !any_non_zero;
    if (field.no_detail)
        for (std::size_t i = 0; i < field.rho.size(); ++i)
            field.rho[i] = 1.0;
    return field;
}

double density_for_radius(double rho) { return rho < kDensityFloor ? kDensityFloor : rho; }

} // namespace placement
} // namespace loomora
