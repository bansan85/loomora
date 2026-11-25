#include "placement/density.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>
#include <functional>
#include <limits>
#include <unordered_map>
#include <vector>

#include "placement/geometry.hpp"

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

namespace {

// Stop rule of the rejection methods (research R7): this many consecutive failed iterations end them.
const std::uint32_t kMaxFailures = 50;
// Best-candidate: candidates drawn for each nail (research R7).
const int kBlueCandidates = 16;
// Poisson disk: candidates drawn around an active point in one turn (research R7).
const int kPoissonCandidates = 30;
// Largest ratio of the variable Poisson radius to d_min (research R7).
const double kMaxRadiusRatio = 4.0;
// Sentinel for "no accepted nail yet" in the best-candidate ranking.
const std::int64_t kNoDistance = std::numeric_limits<std::int64_t>::max();
std::int64_t square(std::int64_t v) { return v * v; }

std::int64_t abs64(std::int64_t v) { return v < 0 ? -v : v; }

// Floor division for a positive divisor: -1 / 10 is -1.
std::int64_t floor_div(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if (a % b != 0 && a < 0)
        --q;
    return q;
}

// Index of the cell holding a coordinate given in cell units, clamped to [0, n - 1]. A value that is
// not positive (or NaN) gives 0; the value is non-negative in every use below otherwise.
std::uint32_t clamp_cell(double c, std::uint32_t n) {
    if (!(c > 0.0))
        return 0;
    if (c >= static_cast<double>(n))
        return n - 1;
    return static_cast<std::uint32_t>(c);
}

// The working grid laid over the frame, as cell_centre (raster.hpp): cell (column, row) spans the box
// in equal parts, x grows with the column from -width / 2, and y falls with the row from +height / 2.
class Lattice {
  public:
    Lattice(const DensityField &field, const FrameBox &frame)
        : columns_(field.width), rows_(field.height), width_mm_(frame.width_mm),
          height_mm_(frame.height_mm), half_width_um_(round_to_um(frame.width_mm / 2.0)),
          half_height_um_(round_to_um(frame.height_mm / 2.0)) {}

    // Micrometre position of a point given in cell units (column and row may be fractional).
    PointUm point_at(double column, double row) const {
        PointUm p;
        p.x = round_to_um(-width_mm_ / 2.0 + column * (width_mm_ / static_cast<double>(columns_)));
        p.y = round_to_um(height_mm_ / 2.0 - row * (height_mm_ / static_cast<double>(rows_)));
        return p;
    }

    // Row-major index of the cell holding a micrometre position, clamped to the grid.
    std::size_t cell_index(const PointUm &p) const {
        const double column = (static_cast<double>(p.x) / 1000.0 + width_mm_ / 2.0) *
                              static_cast<double>(columns_) / width_mm_;
        const double row = (height_mm_ / 2.0 - static_cast<double>(p.y) / 1000.0) *
                           static_cast<double>(rows_) / height_mm_;
        return static_cast<std::size_t>(clamp_cell(row, rows_)) * columns_ +
               clamp_cell(column, columns_);
    }

    // True when the point lies in the frame (integer test on the rounded box).
    bool inside_frame(const PointUm &p) const {
        return p.x >= -half_width_um_ && p.x <= half_width_um_ && p.y >= -half_height_um_ &&
               p.y <= half_height_um_;
    }

  private:
    std::uint32_t columns_;
    std::uint32_t rows_;
    double width_mm_;
    double height_mm_;
    std::int64_t half_width_um_;
    std::int64_t half_height_um_;
};

// The inputs of a method are usable: a non-empty field with a positive total of rho, and a frame of
// positive size.
bool usable_input(const DensityField &field, const FrameBox &frame,
                  const std::vector<double> &cum) {
    return field.width > 0 && field.height > 0 &&
           field.rho.size() == static_cast<std::size_t>(field.width) * field.height &&
           !cum.empty() && cum.back() > 0.0 && frame.width_mm > 0.0 && frame.height_mm > 0.0;
}

// Cumulative sums of rho in row-major order: entry i is rho[0] + ... + rho[i].
std::vector<double> cumulative_of(const DensityField &field) {
    std::vector<double> cum(field.rho.size());
    double sum = 0.0;
    for (std::size_t i = 0; i < field.rho.size(); ++i) {
        sum += field.rho[i];
        cum[i] = sum;
    }
    return cum;
}

// Inverse transform of the cumulative distribution (research R7): one PRNG draw u, and the first cell
// whose cumulative value exceeds u * total. A cell of rho 0 has an empty interval and is never chosen.
std::size_t draw_cell(const std::vector<double> &cum, Prng &prng) {
    const double u = prng.next_uniform() * cum.back();
    const std::vector<double>::const_iterator found = std::upper_bound(cum.begin(), cum.end(), u);
    return found == cum.end() ? cum.size() - 1 : static_cast<std::size_t>(found - cum.begin());
}

// A position in cell units (column and row may be fractional).
struct CellPoint {
    double column;
    double row;
};

// A point drawn from the density: a cell by draw_cell, then one uniform draw for x and one for y inside
// the cell.
CellPoint draw_cell_point(std::uint32_t columns, const std::vector<double> &cum, Prng &prng) {
    const std::size_t cell = draw_cell(cum, prng);
    const double base_column = static_cast<double>(cell % columns);
    const double base_row = static_cast<double>(cell / columns);
    const double ux = prng.next_uniform();
    const double uy = prng.next_uniform();
    CellPoint p;
    p.column = base_column + ux;
    p.row = base_row + uy;
    return p;
}

// Accepted nails of one method run on a uniform grid of square cells of side cell_um, in integer
// micrometres (the grid of research R9, with a cell size chosen by the query). The d_min test is the
// caller's accepts(); this index answers the nearest-nail query of best-candidate and the radius
// conflict of the Poisson disk.
class NailIndex {
  public:
    explicit NailIndex(std::int64_t cell_um)
        : cell_(cell_um < 1 ? 1 : cell_um), count_(0), min_cx_(0), max_cx_(0), min_cy_(0),
          max_cy_(0) {}

    // Records p with its radius (0 when no radius is needed).
    void insert(const PointUm &p, std::int64_t radius_um) {
        const CellKey key = key_of(p);
        if (count_ == 0) {
            min_cx_ = max_cx_ = key.cx;
            min_cy_ = max_cy_ = key.cy;
        } else {
            min_cx_ = std::min(min_cx_, key.cx);
            max_cx_ = std::max(max_cx_, key.cx);
            min_cy_ = std::min(min_cy_, key.cy);
            max_cy_ = std::max(max_cy_, key.cy);
        }
        cells_[key].push_back(Entry{p.x, p.y, radius_um});
        ++count_;
    }

    // Squared distance from p to the nearest recorded point. False when none is recorded. Rings of cells
    // around p are read outwards; a ring at distance r holds only points farther than r * cell_, so the
    // search stops once the best distance is within that bound.
    bool nearest_d2(const PointUm &p, std::int64_t &out) const {
        if (count_ == 0)
            return false;
        const CellKey c = key_of(p);
        const std::int64_t last = std::max(std::max(abs64(c.cx - min_cx_), abs64(c.cx - max_cx_)),
                                           std::max(abs64(c.cy - min_cy_), abs64(c.cy - max_cy_)));
        bool found = false;
        std::int64_t best = 0;
        for (std::int64_t r = 0; r <= last; ++r) {
            scan_ring(c, r, p, best, found);
            if (found && best <= square(r * cell_))
                break;
        }
        out = best;
        return found;
    }

    // True when a recorded point s lies closer to p than the larger of radius_um and s.radius. Only the
    // cells within reach_um of p are read; reach_um must be at least every radius involved.
    bool conflicts(const PointUm &p, std::int64_t radius_um, std::int64_t reach_um) const {
        const CellKey c = key_of(p);
        const std::int64_t reach = reach_um / cell_ + 1;
        for (std::int64_t i = c.cx - reach; i <= c.cx + reach; ++i) {
            for (std::int64_t j = c.cy - reach; j <= c.cy + reach; ++j) {
                const auto found = cells_.find(CellKey{i, j});
                if (found == cells_.end())
                    continue;
                for (const Entry &e : found->second) {
                    const std::int64_t limit = std::max(radius_um, e.radius);
                    if (square(p.x - e.x) + square(p.y - e.y) < square(limit))
                        return true;
                }
            }
        }
        return false;
    }

  private:
    struct Entry {
        std::int64_t x;
        std::int64_t y;
        std::int64_t radius;
    };

    struct CellKey {
        std::int64_t cx;
        std::int64_t cy;
        bool operator==(const CellKey &other) const { return cx == other.cx && cy == other.cy; }
    };

    struct CellKeyHash {
        std::size_t operator()(const CellKey &key) const {
            const std::size_t hx = std::hash<std::int64_t>()(key.cx);
            const std::size_t hy = std::hash<std::int64_t>()(key.cy);
            return hx * 1000003u ^ hy;
        }
    };

    CellKey key_of(const PointUm &p) const {
        return CellKey{floor_div(p.x, cell_), floor_div(p.y, cell_)};
    }

    void scan_cell(const CellKey &key, const PointUm &p, std::int64_t &best, bool &found) const {
        const auto it = cells_.find(key);
        if (it == cells_.end())
            return;
        for (const Entry &e : it->second) {
            const std::int64_t d2 = square(p.x - e.x) + square(p.y - e.y);
            if (!found || d2 < best) {
                best = d2;
                found = true;
            }
        }
    }

    void scan_ring(const CellKey &c, std::int64_t r, const PointUm &p, std::int64_t &best,
                   bool &found) const {
        if (r == 0) {
            scan_cell(c, p, best, found);
            return;
        }
        for (std::int64_t i = c.cx - r; i <= c.cx + r; ++i) {
            scan_cell(CellKey{i, c.cy - r}, p, best, found);
            scan_cell(CellKey{i, c.cy + r}, p, best, found);
        }
        for (std::int64_t j = c.cy - r + 1; j <= c.cy + r - 1; ++j) {
            scan_cell(CellKey{c.cx - r, j}, p, best, found);
            scan_cell(CellKey{c.cx + r, j}, p, best, found);
        }
    }

    std::int64_t cell_;
    std::size_t count_;
    std::int64_t min_cx_;
    std::int64_t max_cx_;
    std::int64_t min_cy_;
    std::int64_t max_cy_;
    std::unordered_map<CellKey, std::vector<Entry>, CellKeyHash> cells_;
};

// Radius of a Poisson candidate at p, in micrometres (research R7): d_min * clamp(sqrt(rho_max / rho),
// 1, 4) with rho floored at kDensityFloor for the variable rule, d_min for the constant one. False when
// the cell of p has rho 0: nothing is sampled there.
bool poisson_radius(const DensityField &field, const Lattice &lattice, const PointUm &p,
                    double rho_max, std::int64_t d_um, bool variable, std::int64_t &radius_um) {
    const double rho = field.rho[lattice.cell_index(p)];
    if (!(rho > 0.0))
        return false;
    double ratio = 1.0;
    if (variable) {
        ratio = std::sqrt(rho_max / density_for_radius(rho));
        if (ratio < 1.0)
            ratio = 1.0;
        if (ratio > kMaxRadiusRatio)
            ratio = kMaxRadiusRatio;
    }
    radius_um = round_to_um(static_cast<double>(d_um) / 1000.0 * ratio);
    if (radius_um < d_um)
        radius_um = d_um;
    return true;
}

// A point of the annulus of radii [r, 2r] around (px, py), in millimetres, rounded to the micrometre.
// The area is uniform: the radius is r * sqrt(1 + 3u). The direction is a point of the square [-1, 1]^2
// drawn until it lies in the unit disc (two draws per try), normalised with sqrt: no trigonometric
// function is needed (ADR 0031).
PointUm annulus_point(double px, double py, double r_mm, Prng &prng) {
    double a = 0.0;
    double b = 0.0;
    double s2 = 0.0;
    do {
        a = 2.0 * prng.next_uniform() - 1.0;
        b = 2.0 * prng.next_uniform() - 1.0;
        s2 = a * a + b * b;
    } while (s2 > 1.0 || s2 == 0.0);
    const double u = prng.next_uniform();
    const double radius = r_mm * std::sqrt(1.0 + 3.0 * u);
    const double s = std::sqrt(s2);
    PointUm q;
    q.x = round_to_um(px + radius * a / s);
    q.y = round_to_um(py + radius * b / s);
    return q;
}

} // namespace

DensityResult blue_noise(const DensityField &field, const FrameBox &frame, std::int64_t d_min_um,
                         std::uint32_t count, Prng &prng, const DensityHooks &hooks) {
    DensityResult result = {0, DensityEnd::kCount};
    if (count == 0)
        return result;
    const std::vector<double> cum = cumulative_of(field);
    if (!usable_input(field, frame, cum)) {
        result.end = DensityEnd::kNoRoom;
        return result;
    }
    const std::int64_t d = d_min_um < 1 ? 1 : d_min_um;
    const Lattice lattice(field, frame);
    // Cell side of the index: the spacing of count nails over the frame, and never below d_min.
    const double area_um2 = frame.width_mm * frame.height_mm * 1.0e6;
    const std::int64_t spacing = static_cast<std::int64_t>(std::sqrt(area_um2 / count));
    NailIndex index(std::max(d, spacing));

    std::uint32_t failures = 0;
    while (result.placed < count) {
        if (!hooks.attempt()) {
            result.end = DensityEnd::kCancelled;
            return result;
        }
        bool have = false;
        PointUm best = PointUm{0, 0};
        std::int64_t best_d2 = 0;
        for (int k = 0; k < kBlueCandidates; ++k) {
            const CellPoint c = draw_cell_point(field.width, cum, prng);
            const PointUm q = lattice.point_at(c.column, c.row);
            if (!hooks.accepts(q))
                continue;
            std::int64_t d2 = kNoDistance;
            if (!index.nearest_d2(q, d2))
                d2 = kNoDistance;
            if (!have || d2 > best_d2) {
                have = true;
                best = q;
                best_d2 = d2;
            }
        }
        if (have) {
            hooks.add(best);
            index.insert(best, 0);
            ++result.placed;
            failures = 0;
        } else if (++failures >= kMaxFailures) {
            result.end = DensityEnd::kNoRoom;
            return result;
        }
    }
    return result;
}

DensityResult poisson_disk(const DensityField &field, const FrameBox &frame, std::int64_t d_min_um,
                           std::uint32_t count, PoissonRadius radius, Prng &prng,
                           const DensityHooks &hooks) {
    DensityResult result = {0, DensityEnd::kCount};
    if (count == 0)
        return result;
    const std::vector<double> cum = cumulative_of(field);
    if (!usable_input(field, frame, cum)) {
        result.end = DensityEnd::kNoRoom;
        return result;
    }
    const std::int64_t d = d_min_um < 1 ? 1 : d_min_um;
    const bool variable = radius == PoissonRadius::kVariable;
    const Lattice lattice(field, frame);
    double rho_max = 0.0;
    for (std::size_t i = 0; i < field.rho.size(); ++i)
        rho_max = std::max(rho_max, density_for_radius(field.rho[i]));

    // The cell side is 2 d_min, and conflicts read every radius up to 4 d_min (plus rounding).
    NailIndex index(2 * d);
    const std::int64_t reach =
        static_cast<std::int64_t>(kMaxRadiusRatio * static_cast<double>(d)) + 1;

    // A candidate is kept when it is in the frame, its cell has rho > 0, the hooks accept it and no
    // nail of this run is closer than the larger of the two radii. On success it is recorded.
    struct Active {
        PointUm p;
        std::int64_t radius;
    };
    std::deque<Active> active;

    std::uint32_t failures = 0;
    while (result.placed < count) {
        if (!hooks.attempt()) {
            result.end = DensityEnd::kCancelled;
            return result;
        }
        bool ok = false;
        if (active.empty()) {
            // Seed: one candidate drawn from the density.
            const CellPoint c = draw_cell_point(field.width, cum, prng);
            const PointUm q = lattice.point_at(c.column, c.row);
            std::int64_t r = 0;
            if (lattice.inside_frame(q) &&
                poisson_radius(field, lattice, q, rho_max, d, variable, r) &&
                hooks.accepts(q) && !index.conflicts(q, r, reach)) {
                hooks.add(q);
                index.insert(q, r);
                ++result.placed;
                active.push_back(Active{q, r});
                ok = true;
            }
        } else {
            // One turn of the front active point: up to 30 candidates in its annulus.
            const Active front = active.front();
            active.pop_front();
            const double px = static_cast<double>(front.p.x) / 1000.0;
            const double py = static_cast<double>(front.p.y) / 1000.0;
            const double base_mm = static_cast<double>(front.radius) / 1000.0;
            bool born = false;
            Active child = Active{PointUm{0, 0}, 0};
            for (int k = 0; k < kPoissonCandidates && !born; ++k) {
                const PointUm q = annulus_point(px, py, base_mm, prng);
                std::int64_t r = 0;
                if (lattice.inside_frame(q) &&
                    poisson_radius(field, lattice, q, rho_max, d, variable, r) &&
                    hooks.accepts(q) && !index.conflicts(q, r, reach)) {
                    hooks.add(q);
                    index.insert(q, r);
                    ++result.placed;
                    child = Active{q, r};
                    born = true;
                }
            }
            if (born) {
                // The front point stays active, after the new point is queued.
                active.push_back(front);
                active.push_back(child);
                ok = true;
            }
        }
        if (ok) {
            failures = 0;
        } else if (++failures >= kMaxFailures) {
            result.end = DensityEnd::kNoRoom;
            return result;
        }
    }
    return result;
}

} // namespace placement
} // namespace loomora
