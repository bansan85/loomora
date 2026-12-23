// Path computation, admissibility (spec 006): see admissibility.hpp.
//
// Inside the table every length is in half micrometres: the positions, the radii, the string diameter, the minimum
// step and the margin are doubled. The effective radius R + e/2 of research D5 is then the integer 2R + e, and the
// 1 um margin of research D6 is 2 (the tangent points are rounded to half micrometres, an error of 0.25 um at
// most, inside the margin). A query tests the tangent against the nails that can block it, found through a grid of
// square cells, and then against the allowed region (outline minus exclusions) with the Clipper2 difference
// (research D16, D17). The grid cell is at least the largest reach of a nail, so a blocking nail always lies in a
// cell that the walk of grid_blocks visits.
//
// The level of _WIN32_WINNT is raised before the first standard header (<memory> already reads the win32
// thread model): see LOOMORA_WIN32_THREADS_VISTA_HEADERS in internal/config.hpp. It is 0 everywhere but
// the MinGW-w64 win32 builds of the Windows 2000 and XP x64 floors.
#include "internal/config.hpp"

#if LOOMORA_WIN32_THREADS_VISTA_HEADERS
#undef _WIN32_WINNT
#undef WINVER
#define _WIN32_WINNT 0x0600
#define WINVER 0x0600
#endif

#include "path/admissibility.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "clipper2/clipper.h"

#include "path/geometry.hpp"

namespace loomora {
namespace path {

namespace {

// A point in half micrometres: the double of the point in micrometres.
Point doubled(const Point &p) {
    Point q;
    q.x = 2 * p.x;
    q.y = 2 * p.y;
    return q;
}

// The input in half micrometres (see the comment at the top of the file).
RegionGeometry doubled_region(const RegionGeometry &region) {
    RegionGeometry out;
    for (std::size_t k = 0; k < region.outline.size(); ++k)
        out.outline.push_back(doubled(region.outline[k]));
    for (std::size_t h = 0; h < region.exclusions.size(); ++h) {
        std::vector<Point> hole;
        for (std::size_t k = 0; k < region.exclusions[h].size(); ++k)
            hole.push_back(doubled(region.exclusions[h][k]));
        out.exclusions.push_back(hole);
    }
    return out;
}

std::vector<NailGeometry> doubled_nails(const std::vector<NailGeometry> &nails) {
    std::vector<NailGeometry> out;
    for (std::size_t k = 0; k < nails.size(); ++k) {
        NailGeometry n;
        n.centre = doubled(nails[k].centre);
        n.radius = 2 * nails[k].radius;
        n.corner = nails[k].corner;
        out.push_back(n);
    }
    return out;
}

// The cell of the grid that holds a point: the integer coordinates of the cell, in half micrometres.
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

// Floor of a / b for b > 0, so that negative coordinates fall in the cell below zero.
std::int64_t floor_div(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if (a % b != 0 && a < 0)
        --q;
    return q;
}

// A polygon of the library: integer coordinates, not closed (the library closes it).
Clipper2Lib::Path64 to_clipper(const std::vector<Point> &poly) {
    Clipper2Lib::Path64 path;
    path.reserve(poly.size());
    for (std::size_t k = 0; k < poly.size(); ++k)
        path.push_back(Clipper2Lib::Point64(poly[k].x, poly[k].y));
    return path;
}

// The Clipper2 offset of the open path a-b by `offset` on both sides, with butt ends (research D6).
std::vector<Point> offset_segment(const Point &a, const Point &b, double offset) {
    Clipper2Lib::Path64 open;
    open.push_back(Clipper2Lib::Point64(a.x, a.y));
    open.push_back(Clipper2Lib::Point64(b.x, b.y));

    Clipper2Lib::ClipperOffset engine;
    engine.AddPath(open, Clipper2Lib::JoinType::Square, Clipper2Lib::EndType::Butt);
    Clipper2Lib::Paths64 solution;
    engine.Execute(offset, solution);

    // A single segment gives a single rectangle; an empty result (a == b) gives no vertices.
    std::vector<Point> polygon;
    if (!solution.empty()) {
        polygon.reserve(solution[0].size());
        for (std::size_t k = 0; k < solution[0].size(); ++k) {
            Point p;
            p.x = solution[0][k].x;
            p.y = solution[0][k].y;
            polygon.push_back(p);
        }
    }
    return polygon;
}

// The allowed region: the outline minus the exclusions (research D16). The nonzero rule of the library applies to
// the exclusions alone, so their union is right only when they all have the same orientation: each one is turned
// to a positive area first.
Clipper2Lib::Paths64 allowed_region(const RegionGeometry &region) {
    Clipper2Lib::Paths64 outline(1, to_clipper(region.outline));
    Clipper2Lib::Paths64 exclusions;
    for (std::size_t k = 0; k < region.exclusions.size(); ++k) {
        Clipper2Lib::Path64 hole = to_clipper(region.exclusions[k]);
        if (hole.size() < 3)
            continue;
        if (Clipper2Lib::Area(hole) < 0.0)
            std::reverse(hole.begin(), hole.end());
        exclusions.push_back(hole);
    }
    return Clipper2Lib::Difference(outline, exclusions, Clipper2Lib::FillRule::NonZero);
}

// The winding of the same segment read from its other end (research D6).
Rotation opposite(Rotation r) { return r == kClockwise ? kCounterClockwise : kClockwise; }

// The y range, in half micrometres, of the part of the segment from a to b whose x lies in [wa, wb]. False when no
// part of the segment lies in that range.
bool segment_y_range(const Point &a, const Point &b, double wa, double wb, double &ylo, double &yhi) {
    const double ax = static_cast<double>(a.x);
    const double ay = static_cast<double>(a.y);
    const double by = static_cast<double>(b.y);
    const double dx = static_cast<double>(b.x - a.x);
    if (dx == 0.0) {
        if (ax < wa || ax > wb)
            return false;
        ylo = std::min(ay, by);
        yhi = std::max(ay, by);
        return true;
    }
    // The parameters of the segment where x reaches the window, clipped to the segment (x is monotone along it).
    double ta = (wa - ax) / dx;
    double tb = (wb - ax) / dx;
    if (ta > tb)
        std::swap(ta, tb);
    ta = std::max(ta, 0.0);
    tb = std::min(tb, 1.0);
    if (ta > tb)
        return false;
    const double ya = ay + ta * (by - ay);
    const double yb = ay + tb * (by - ay);
    ylo = std::min(ya, yb);
    yhi = std::max(ya, yb);
    return true;
}

// Sets bit `bit` of the GPU words, least significant bit first in each 32-bit word.
void set_bit(std::vector<std::uint32_t> &words, std::size_t bit) {
    words[bit / 32] |= static_cast<std::uint32_t>(1) << (bit % 32);
}

} // namespace

std::vector<Point> widened_tangent(const Point &a, const Point &b, double offset) {
    return offset_segment(a, b, offset);
}

struct AdmissibilityTable::Impl {
    std::vector<NailGeometry> nails;  // half micrometres
    std::int64_t string_diameter;     // 2 e
    std::int64_t min_step;            // 2 * min_step
    double e_half;                    // e / 2 in half micrometres, which is e (research D5)
    double margin;                    // the 1 um margin in half micrometres
    std::int64_t cell;                // side of a grid cell: the minimum step or a nail reach, whichever is larger
    Clipper2Lib::Paths64 allowed;     // the allowed region, half micrometres
    std::unordered_map<CellKey, std::vector<std::size_t>, CellKeyHash> cells;  // the loaded nails by cell
    std::size_t loaded;               // nails 0 to loaded - 1 are in the grid

    explicit Impl(const AdmissibilityInput &input)
        : nails(doubled_nails(input.nails)), string_diameter(2 * input.string_diameter),
          min_step(2 * input.min_step), e_half(static_cast<double>(input.string_diameter)),
          margin(2.0 * static_cast<double>(kMarginUm)), cell(1), allowed(allowed_region(doubled_region(input.region))),
          cells(), loaded(0) {
        // The reach of a nail is its radius plus e/2 plus the margin. A cell at least as large as every reach keeps
        // the blocking nails of a point within one cell of it.
        std::int64_t reach = 0;
        for (std::size_t k = 0; k < nails.size(); ++k)
            reach = std::max(reach, nails[k].radius + string_diameter / 2 + 2 * kMarginUm);
        cell = std::max(std::max(min_step, reach), static_cast<std::int64_t>(1));
    }

    bool complete() const { return loaded == nails.size(); }

    CellKey cell_of(const Point &p) const { return CellKey{floor_div(p.x, cell), floor_div(p.y, cell)}; }

    // True when nail k blocks the tangent t: its centre lies within its reach of the segment (research D6). A
    // distance equal to the limit blocks.
    bool blocks(std::size_t k, const Tangent &t) const;

    // True when a nail other than i and j blocks the tangent t. The grid is walked once complete, else every nail
    // is tested.
    bool blocked(std::size_t i, std::size_t j, const Tangent &t) const;

    // The grid walk of blocked(). A nail that blocks at a point p of the tangent lies within one cell of p, so its
    // column is one of the columns walked here, and its row lies in the rows of the clipped tangent widened by one
    // cell on each side.
    bool grid_blocks(std::size_t i, std::size_t j, const Tangent &t) const;

    // The tangent t of the segment i -> j, admitted when no nail blocks it and the widened tangent stays allowed.
    bool tangent_admitted(std::size_t i, std::size_t j, const Tangent &t) const;

    // The segment from nail i to nail j with the windings ri and rj, for i < j (research D6).
    bool canonical(std::size_t i, Rotation ri, std::size_t j, Rotation rj) const;

    // The segment from nail i to nail j with the windings ri and rj, for i != j. The segment read from j uses the
    // same tangent with both windings reversed.
    bool segment(std::size_t i, Rotation ri, std::size_t j, Rotation rj) const;
};

bool AdmissibilityTable::Impl::blocks(std::size_t k, const Tangent &t) const {
    const double limit = static_cast<double>(nails[k].radius) + e_half + margin;
    return point_segment_distance(nails[k].centre, t.leave, t.arrive) <= limit;
}

bool AdmissibilityTable::Impl::blocked(std::size_t i, std::size_t j, const Tangent &t) const {
    if (complete())
        return grid_blocks(i, j, t);
    // The grid is partial: every nail is tested, so the answer does not depend on the build.
    for (std::size_t k = 0; k < nails.size(); ++k) {
        if (k != i && k != j && blocks(k, t))
            return true;
    }
    return false;
}

bool AdmissibilityTable::Impl::grid_blocks(std::size_t i, std::size_t j, const Tangent &t) const {
    const double side = static_cast<double>(cell);
    const std::int64_t x_lo = std::min(t.leave.x, t.arrive.x);
    const std::int64_t x_hi = std::max(t.leave.x, t.arrive.x);
    // A nail within one cell of the tangent has its column within two columns of the tangent ends.
    for (std::int64_t cx = floor_div(x_lo, cell) - 2; cx <= floor_div(x_hi, cell) + 2; ++cx) {
        // The window of column cx is the column and one cell on each side. The window is widened by one half
        // micrometre, against the rounding of the clip.
        const double wa = static_cast<double>(cx * cell - cell) - 1.0;
        const double wb = static_cast<double>(cx * cell + 2 * cell) + 1.0;
        double ylo = 0.0;
        double yhi = 0.0;
        if (!segment_y_range(t.leave, t.arrive, wa, wb, ylo, yhi))
            continue;
        const std::int64_t row_lo = static_cast<std::int64_t>(std::floor((ylo - side) / side)) - 1;
        const std::int64_t row_hi = static_cast<std::int64_t>(std::floor((yhi + side) / side)) + 1;
        for (std::int64_t cy = row_lo; cy <= row_hi; ++cy) {
            const auto found = cells.find(CellKey{cx, cy});
            if (found == cells.end())
                continue;
            const std::vector<std::size_t> &in_cell = found->second;
            for (std::size_t m = 0; m < in_cell.size(); ++m) {
                const std::size_t k = in_cell[m];
                if (k != i && k != j && blocks(k, t))
                    return true;
            }
        }
    }
    return false;
}

bool AdmissibilityTable::Impl::tangent_admitted(std::size_t i, std::size_t j, const Tangent &t) const {
    if (blocked(i, j, t))
        return false;

    // Region: the widened tangent (e/2 + 1 um on both sides) must not leave the allowed region. The difference is
    // empty when it lies inside.
    const std::vector<Point> band = offset_segment(t.leave, t.arrive, e_half + margin);
    if (band.size() < 3)
        return false;
    const Clipper2Lib::Paths64 subject(1, to_clipper(band));
    const Clipper2Lib::Paths64 outside = Clipper2Lib::Difference(subject, allowed, Clipper2Lib::FillRule::NonZero);
    return outside.empty();
}

bool AdmissibilityTable::Impl::canonical(std::size_t i, Rotation ri, std::size_t j, Rotation rj) const {
    const Point &ci = nails[i].centre;
    const Point &cj = nails[j].centre;
    const double dx = static_cast<double>(cj.x - ci.x);
    const double dy = static_cast<double>(cj.y - ci.y);
    const double step = static_cast<double>(min_step);
    if (dx * dx + dy * dy < step * step)
        return false;  // too close: no rotation pair of the two nails is admitted

    // Effective radii R + e/2 in half micrometres: 2R + e, an integer (research D5).
    const Circle from = {ci, nails[i].radius + string_diameter / 2};
    const Circle to = {cj, nails[j].radius + string_diameter / 2};
    Tangent t;
    return tangent(from, ri, to, rj, t) && tangent_admitted(i, j, t);
}

bool AdmissibilityTable::Impl::segment(std::size_t i, Rotation ri, std::size_t j, Rotation rj) const {
    if (i < j)
        return canonical(i, ri, j, rj);
    return canonical(j, opposite(rj), i, opposite(ri));
}

AdmissibilityTable::AdmissibilityTable(const AdmissibilityInput &input) : impl_(new Impl(input)) {}

AdmissibilityTable::~AdmissibilityTable() {}

bool AdmissibilityTable::build_step(std::size_t max_nails) {
    Impl &s = *impl_;
    for (std::size_t added = 0; s.loaded < s.nails.size() && added < max_nails; ++added) {
        s.cells[s.cell_of(s.nails[s.loaded].centre)].push_back(s.loaded);
        ++s.loaded;
    }
    return s.complete();
}

bool AdmissibilityTable::complete() const { return impl_->complete(); }

bool AdmissibilityTable::admissible(std::size_t i, Rotation ri, std::size_t j, Rotation rj) const {
    if (i == j)
        return false;
    return impl_->segment(i, ri, j, rj);
}

std::vector<std::uint32_t> AdmissibilityTable::export_bits() const {
    // Each unordered pair is tested once, and its two directions are set from that test (the layout of research D15).
    const std::size_t n = impl_->nails.size();
    std::vector<std::uint32_t> words((4 * n * n + 31) / 32, 0u);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
            for (std::size_t ri = 0; ri < 2; ++ri) {
                for (std::size_t rj = 0; rj < 2; ++rj) {
                    if (!impl_->canonical(i, static_cast<Rotation>(ri), j, static_cast<Rotation>(rj)))
                        continue;
                    set_bit(words, ((i * 2 + ri) * n + j) * 2 + rj);
                    set_bit(words, ((j * 2 + (1 - rj)) * n + i) * 2 + (1 - ri));
                }
            }
        }
    }
    return words;
}

} // namespace path
} // namespace loomora
