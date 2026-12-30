// Density field and density placement methods (spec 005, T046 to T050; research R7): the field
// rho(p) = (1 - s) + s * d(p), with s = density / 100 and d the darkness of a cell of the working
// grid (raster.hpp), stored on the working grid as doubles, row 0 at the top; the three methods
// that place nails from it: blue noise (best-candidate), Poisson disk (Bridson) and weighted
// Voronoi halftoning (Lloyd); and the contour part (T050): the nails of the selected contours at
// the quantiles of rho, and the sharing of the count between the nailing areas. Only + - * / and
// sqrt are used (ADR 0034, decision 1). Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_DENSITY_HPP
#define LOOMORA_PLACEMENT_DENSITY_HPP

#include <cstdint>
#include <functional>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/prng.hpp"
#include "placement/raster.hpp"

namespace loomora {
namespace placement {

// Floor of rho for the radii of the placement methods (research R7 and R8). The field itself is not
// floored: a white cell keeps rho = 0 and is never drawn by the sampling of the methods.
constexpr double kDensityFloor = 0.02;

// The density field on the working grid of an image.
struct DensityField {
    std::uint32_t width;     // columns of the working grid
    std::uint32_t height;    // rows of the working grid
    std::vector<double> rho; // width times height values, row-major, row 0 at the top
    // True when the field has no variation (its minimum equals its maximum: a flat image, at any
    // density). The report gives no_detail. rho keeps its values, except in the all-zero case (a
    // white image at 100 %): rho is then set to 1 on every placeable cell.
    bool no_detail;
};

// The density field of a valid image (is_valid_raster) at density_percent, from 0 to 100. The
// image is reduced to its working grid by working_grid (the box rule of R7). At 0 % rho is 1 for
// every cell. At 100 % rho is the darkness of the cell. Both are scaled by the placeable share of
// the cell (Raster::placeable), so a cell with no placeable pixel has rho 0 and holds no nail.
DensityField density_field(const Raster &image, double density_percent);

// The value of rho used for a radius: rho, floored at kDensityFloor.
double density_for_radius(double rho);

// The bounding box of the frame, in millimeters, centered on (centre_x_mm, centre_y_mm), which is
// the origin. The working grid of the field covers it: cell (column, row) spans the box in
// equal parts, row 0 at the top (cell_centre, raster.hpp, shifted by the center).
struct FrameBox {
    FrameBox(double width = 0.0, double height = 0.0, double center_x = 0.0, double center_y = 0.0)
        : width_mm(width), height_mm(height), centre_x_mm(center_x), centre_y_mm(center_y) {}
    double width_mm;
    double height_mm;
    double centre_x_mm;
    double centre_y_mm;
};

// The rho of the working-grid cell that holds a micrometer position (the cell of the density placement, so the
// mesh sizes of T064 read the field where the method samples it). 0 when the field does not match its size.
double density_at(const DensityField &field, const FrameBox &frame, const PointUm &p);

// The callbacks of a method, with the roles of Context::accepts, Context::add_nail and Context::attempt.
// All three must be set.
struct DensityHooks {
    // True when the point may take a nail: at least d_min away from every accepted nail of the run
    // and from the support edge. The support and the exclusion zones are the caller's business
    // (they belong in this predicate).
    std::function<bool(const PointUm &)> accepts;
    // Keeps an accepted point, in generation order. Called once per nail.
    std::function<void(const PointUm &)> add;
    // Counts one iteration (see each method). False stops the method (cancel).
    std::function<bool()> attempt;
    // Optional. Called before the nails of each contour nailing area of contour_density_placement,
    // with the index of the nailing area (the input order), so the caller knows which nailing area
    // the next nails of add belong to. Not called when the callback is empty.
    std::function<void(std::size_t nailing_area)> begin_nailing_area;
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
// micrometer, discards those that hooks.accepts refuses or that lie on a cell of rho 0, and adds the survivor
// with the largest squared distance to its nearest nail of this run, times rho (the first one on a tie). Stops
// at count nails, after 50 consecutive iterations without a nail (kNoRoom), or when attempt() returns false.
DensityResult blue_noise(const DensityField &field, const FrameBox &frame, std::int64_t d_min_um,
                         std::uint32_t count, Prng &prng, const DensityHooks &hooks);

// Radius rule of poisson_disk: kVariable is r(p) = d_min * clamp(sqrt(rho_max / rho(p)), 1, 4) (rho
// floored at kDensityFloor), kConstant is r = d_min everywhere. The variable radius needs the density;
// the constant one uses the field only for the sampling, so a 1 by 1 field of rho 1 gives a uniform
// sampling of the frame. The initial points of the Delaunay mesh use kVariable with the density
// field at 100 % (rule R7), and the unit field when no density is given (T062).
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

// Poisson disk for the density placement (research R7): dart throwing over the whole frame. Each iteration draws one
// candidate from the cumulative distribution of rho, and it is kept under the same rule as poisson_disk (in the
// frame, rho > 0, hooks.accepts, at least the larger of the two radii from every nail of the run). Stops as
// blue_noise: count nails, 50 consecutive failed iterations (kNoRoom), or attempt() returns false. Unlike
// poisson_disk, the nails are not grown from one seed, so a run that stops below the saturation still spreads over
// the frame in proportion to rho. poisson_disk keeps the saturating growth of the Delaunay mesh (T062).
DensityResult poisson_dart_throwing(const DensityField &field, const FrameBox &frame, std::int64_t d_min_um,
                                    std::uint32_t count, PoissonRadius radius, Prng &prng,
                                    const DensityHooks &hooks);

// Weighted Voronoi halftoning (research R7). count sites are drawn from the cumulative distribution of
// rho, moved by 10 Lloyd iterations on the working grid (weights rho; a move onto a cell of rho 0 is
// refused), then checked in index order with hooks.accepts (the d_min test): a conflicting site is
// dropped (kMinDistance). The method takes no d_min of its own.
// attempt() is called once per Lloyd iteration, once per cell visited inside each Lloyd iteration
// (so that a cancel is seen within 1,000 candidates, research R10) and once for the check pass.
DensityResult voronoi_halftoning(const DensityField &field, const FrameBox &frame,
                                 std::uint32_t count, Prng &prng, const DensityHooks &hooks);

// The nails of one contour nailing area (see contour_density_placement).
struct ContourNailingAreaResult {
    std::uint32_t
        share; // nails the allocation gives the nailing area, before the cap of its length
    std::uint32_t placed;       // nails kept, after the cap and the minimum distance (nails.size())
    std::vector<PointUm> nails; // the kept nails in generation order (each one also given to hooks.add)
    // kCount: every nail left after the cap was placed (the cap itself shows as placed below share);
    // kMinDistance: a nail left after the cap was refused by hooks.accepts; kNoRoom: the contour has no
    // mass (rho 0 along all of it) but nails were asked; kCancelled: hooks.attempt returned false.
    DensityEnd end;
};

// The result of contour_density_placement.
struct ContourPlacement {
    std::vector<ContourNailingAreaResult> contours; // one per contour, in the order of the input
    // Nails the allocation gives the interior nailing area. No cap and no nail is placed here: the
    // caller places them with one of the methods above (T051).
    std::uint32_t interior_share;
};

// Contour part of the density placement (T050; research R7). The contours (the outer one, then each
// exclusion polygon, by index) take their nails at the equal-mass quantiles of rho along them, as
// the edge placement does with its weight: nail k sits at the mass (2k + 1) / (2n) of the contour,
// the mass of a point being rho of the cell that holds it (the field itself, not floored). The
// count is shared between the contour nailing areas and the interior nailing area in proportion to
// their expected counts, E = mean_rho * L / d_min for a contour of length L and E = mean_rho * A /
// d_min^2 for the interior of area A, with the largest-remainder rule of R5 (ties to the lower
// nailing area index; the contours come first, the interior is the last nailing area). A contour
// gets at most floor(L / d_min) nails: the count above is dropped, not moved to another nailing
// area. Each nail is kept when hooks.accepts takes it, in generation order (one attempt per nail
// left after the cap). The ratios are computed from integer micrometers (a ratio of two lengths is
// a number of spacings); the masses, the means and the shares are doubles, with + - * / only.
//   field: rho on the working grid of the image.
//   frame: the frame box the grid covers, in millimeters.
//   d_min_um: the minimum distance between two nails of the run, in micrometers (at least 1).
//   count: the nails requested for the whole density placement, contours and interior together.
//   contours: the selected contours, closed polygons in millimeters (frame convention); fewer than
//   two
//     vertices gives a contour of no length.
//   interior_area_mm2: area of the interior nailing area (support minus exclusions) in mm2; 0 when
//   not selected. interior_mean_rho: mean of rho over the interior nailing area, computed by the
//   caller. hooks: accepts, add and attempt of the run (a nail placed here is in the same run as
//   the others).
ContourPlacement contour_density_placement(const DensityField &field, const FrameBox &frame,
                                           std::int64_t d_min_um, std::uint32_t count,
                                           const std::vector<std::vector<Point> > &contours,
                                           double interior_area_mm2, double interior_mean_rho,
                                           const DensityHooks &hooks);

} // namespace placement
} // namespace loomora

#endif
