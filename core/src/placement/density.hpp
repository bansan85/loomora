// Density field and density placement methods (spec 005, T046 to T049; research R7): the field
// rho(p) = (1 - s) + s * d(p), with s = density / 100 and d the darkness of a cell of the working grid
// (raster.hpp), stored on the working grid as doubles, row 0 at the top; and the three methods that
// place nails from it: blue noise (best-candidate), Poisson disk (Bridson) and weighted Voronoi
// halftoning (Lloyd). Only + - * / and sqrt are used (ADR 0031, decision 1). Internal header, never
// installed.
#ifndef LOOMORA_PLACEMENT_DENSITY_HPP
#define LOOMORA_PLACEMENT_DENSITY_HPP

#include <cstdint>
#include <functional>
#include <vector>

#include "placement/prng.hpp"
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

// A position in integer micrometres, frame convention (as PlacedNail).
struct PointUm {
    std::int64_t x;
    std::int64_t y;
};

// The bounding box of the frame, in millimetres, centred on the origin. The working grid of the field
// covers it: cell (column, row) spans the box in equal parts, row 0 at the top (cell_centre, raster.hpp).
struct FrameBox {
    double width_mm;
    double height_mm;
};

// The callbacks of a method, with the roles of Context::accepts, Context::add_nail and Context::attempt.
// All three must be set.
struct DensityHooks {
    // True when the point may take a nail: at least d_min away from every accepted nail of the run.
    // The support and the exclusion zones are the caller's business (they belong in this predicate).
    std::function<bool(const PointUm &)> accepts;
    // Keeps an accepted point, in generation order. Called once per nail.
    std::function<void(const PointUm &)> add;
    // Counts one iteration (see each method). False stops the method (cancel).
    std::function<bool()> attempt;
};

// How a method ended: all requested nails placed (kCount); the 50 consecutive failed iterations of a
// rejection method (kNoRoom); a conflicting site dropped by the Voronoi halftoning (kMinDistance,
// research R7); the attempt callback asked to stop (kCancelled).
enum class DensityEnd { kCount, kNoRoom, kMinDistance, kCancelled };

struct DensityResult {
    std::uint32_t placed;
    DensityEnd end;
};

// Blue noise, best-candidate (research R7). One iteration draws 16 candidates from the cumulative
// distribution of rho (one draw for the cell, one for x and one for y inside it), rounds each to the
// micrometre, discards those that hooks.accepts refuses, and adds the survivor farthest from its nearest
// nail of this run (the first one on a tie). Stops at count nails, after 50 consecutive iterations
// without a nail (kNoRoom), or when attempt() returns false.
DensityResult blue_noise(const DensityField &field, const FrameBox &frame, std::int64_t d_min_um,
                         std::uint32_t count, Prng &prng, const DensityHooks &hooks);

// Radius rule of poisson_disk: kVariable is r(p) = d_min * clamp(sqrt(rho_max / rho(p)), 1, 4) (rho
// floored at kDensityFloor), kConstant is r = d_min everywhere. The variable radius needs the density;
// the constant one uses the field only for the sampling, so a 1 by 1 field of rho 1 gives a uniform
// sampling of the frame (the initial points of the Delaunay mesh, T062).
enum class PoissonRadius { kVariable, kConstant };

// Poisson disk, Bridson dart throwing (research R7). The active points are kept in a queue, processed
// in order: the front point gets up to 30 candidates in its annulus [r, 2r], and it stays active after
// a success, or leaves the queue after 30 failures. One iteration is one such turn, or one seed
// candidate drawn from the density when the queue is empty. A candidate is kept when it lies in the
// frame, in a cell of rho > 0, hooks.accepts accepts it, and it is at least the larger of the two radii
// from every nail of this run. Stops as blue_noise.
DensityResult poisson_disk(const DensityField &field, const FrameBox &frame, std::int64_t d_min_um,
                           std::uint32_t count, PoissonRadius radius, Prng &prng,
                           const DensityHooks &hooks);

// Weighted Voronoi halftoning (research R7). count sites are drawn from the cumulative distribution of
// rho, moved by 10 Lloyd iterations on the working grid (weights rho; a move onto a cell of rho 0 is
// refused), then checked in index order with hooks.accepts (the d_min test): a conflicting site is
// dropped (kMinDistance). The method takes no d_min of its own.
// attempt() is called once per Lloyd iteration and once for the check pass.
DensityResult voronoi_halftoning(const DensityField &field, const FrameBox &frame,
                                 std::uint32_t count, Prng &prng, const DensityHooks &hooks);

} // namespace placement
} // namespace loomora

#endif
