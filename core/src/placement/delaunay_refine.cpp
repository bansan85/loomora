// Delaunay refinement of the mesh placement (spec 005, research R8 and R15; decisions D4 to D6 of tasks.md).
// See delaunay_refine.hpp. The input is checked first (C1 to C3, C5 and C6), so that Triangle's exit() is not reached.
#include "placement/delaunay_refine.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <stdexcept>
#include <utility>

#include "placement/limits.hpp"

// triangle.h takes REAL and VOID from its includer (triangle.c defines them the same way: REAL is double,
// research R4) and ANSI_DECLARATORS selects its typed prototypes. Its C linkage is kept by extern "C".
#define REAL double
#define VOID void
#define ANSI_DECLARATORS
extern "C" {
#include "triangle.h"
}

namespace loomora {
namespace placement {
namespace {

// Largest number of cells the refinement may have: the initial points and the triangles, about area / s^2
// (research R10: four times the count limit). Above it the spacing is refused (decision D4).
const double kMaxDelaunayCells = 4.0 * static_cast<double>(kMaxCount);
// Smallest spacing, in micrometres (0.002 mm): a smaller one is not a distance the placement can keep.
const std::int64_t kMinSpacingUm = 2;
// The features of the input are at least this far apart, in micrometres (check C3, 0.001 mm).
const double kMinFeatureDistanceUm = 1.0;
// Cells of the edge grid along the longer side of the bounding box.
const std::int64_t kGridSide = 64;

// The size criterion of Triangle (EXTERNAL_TEST): set by delaunay_refine for the time of one triangulate().
// Triangle runs on one thread and the placement starts none (ADR 0034, rule 5).
const std::function<double(double, double)> *g_target = NULL;

// A closed edge of one ring (the outline is ring 0, the exclusion zones rings 1 and up).
struct Edge {
    PointUm a;
    PointUm b;
    std::size_t ring;
    std::size_t index; // the edge runs from vertex index to vertex index + 1 of its ring
    std::size_t size;  // vertices of the ring
};

// True when two edges of one ring share a vertex (they are consecutive).
bool adjacent(const Edge &e, const Edge &f) {
    if (e.ring != f.ring)
        return false;
    const std::size_t d = e.index > f.index ? e.index - f.index : f.index - e.index;
    return d == 1 || d == e.size - 1;
}

bool refuse(std::string *field, std::string *reason, const char *member, const std::string &why) {
    if (field != NULL)
        *field = member;
    if (reason != NULL)
        *reason = why;
    return false;
}

// The millimetre polygon as integer micrometres, with the repeated vertices merged (C1). False when a
// coordinate is not finite or beyond the frame limit, or when fewer than three vertices remain.
bool to_ring(const std::vector<Point> &poly, const char *member, std::vector<PointUm> &ring, std::string *field,
             std::string *reason) {
    ring.clear();
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const Point &p = poly[i];
        // The comparisons are false for NaN, so a NaN coordinate is refused too.
        if (!(p.x >= -kMaxFrameCoordinateMm && p.x <= kMaxFrameCoordinateMm && p.y >= -kMaxFrameCoordinateMm &&
              p.y <= kMaxFrameCoordinateMm))
            return refuse(field, reason, member, "a coordinate is not finite or is beyond 1,000,000 mm");
        const PointUm q = PointUm{round_to_um(p.x), round_to_um(p.y)};
        if (ring.empty() || ring.back().x != q.x || ring.back().y != q.y)
            ring.push_back(q);
    }
    while (ring.size() > 1 && ring.front().x == ring.back().x && ring.front().y == ring.back().y)
        ring.pop_back();
    if (ring.size() < 3)
        return refuse(field, reason, member, "fewer than three distinct vertices");
    return true;
}

std::vector<Point> to_points(const std::vector<PointUm> &ring) {
    std::vector<Point> out;
    out.reserve(ring.size());
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const Point p = {static_cast<double>(ring[i].x), static_cast<double>(ring[i].y)};
        out.push_back(p);
    }
    return out;
}

// Area of a ring in square micrometres (shoelace formula, absolute value).
double ring_area_um2(const std::vector<PointUm> &ring) {
    double twice = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const PointUm &a = ring[i];
        const PointUm &b = ring[(i + 1) % ring.size()];
        twice += static_cast<double>(a.x) * static_cast<double>(b.y) - static_cast<double>(b.x) * static_cast<double>(a.y);
    }
    return (twice < 0.0 ? -twice : twice) / 2.0;
}

// Orientation of c with respect to the line ab: the sign of the cross product, exact in int64 (the
// coordinates are within 1e9 micrometres, so every product and difference fits).
std::int64_t orient(const PointUm &a, const PointUm &b, const PointUm &c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

int sign_of(std::int64_t v) {
    return v > 0 ? 1 : (v < 0 ? -1 : 0);
}

// True when p, known to be on the line ab, lies within the bounding box of ab.
bool within_box(const PointUm &p, const PointUm &a, const PointUm &b) {
    return std::min(a.x, b.x) <= p.x && p.x <= std::max(a.x, b.x) && std::min(a.y, b.y) <= p.y &&
           p.y <= std::max(a.y, b.y);
}

// True when the closed segments ab and cd have a common point (touching included).
bool closed_cross(const PointUm &a, const PointUm &b, const PointUm &c, const PointUm &d) {
    const int d1 = sign_of(orient(c, d, a));
    const int d2 = sign_of(orient(c, d, b));
    const int d3 = sign_of(orient(a, b, c));
    const int d4 = sign_of(orient(a, b, d));
    if (d1 * d2 < 0 && d3 * d4 < 0)
        return true;
    if (d1 == 0 && within_box(a, c, d))
        return true;
    if (d2 == 0 && within_box(b, c, d))
        return true;
    if (d3 == 0 && within_box(c, a, b))
        return true;
    if (d4 == 0 && within_box(d, a, b))
        return true;
    return false;
}

// Distance in micrometres from p to the closed segment of e.
double distance_to_edge(double px, double py, const Edge &e) {
    const double ax = static_cast<double>(e.a.x);
    const double ay = static_cast<double>(e.a.y);
    const double dx = static_cast<double>(e.b.x) - ax;
    const double dy = static_cast<double>(e.b.y) - ay;
    const double ex = px - ax;
    const double ey = py - ay;
    const double len2 = dx * dx + dy * dy;
    const double t = ex * dx + ey * dy;
    if (t <= 0.0)
        return std::sqrt(ex * ex + ey * ey);
    if (t >= len2) {
        const double fx = px - static_cast<double>(e.b.x);
        const double fy = py - static_cast<double>(e.b.y);
        return std::sqrt(fx * fx + fy * fy);
    }
    const double cross = ex * dy - ey * dx;
    return std::sqrt(cross * cross / len2);
}

// The edges of all rings, bucketed on a grid of at most kGridSide cells along the longer side of their
// bounding box. A query returns the edges of the cells around a point, which is enough for the tests of
// C2 and C3 (a feature within one micrometre of a point lies in a neighbouring cell) and for the
// initial points, which are checked against the boundary.
class EdgeGrid {
public:
    explicit EdgeGrid(const std::vector<Edge> &edges) : edges_(edges), minx_(0), miny_(0), cell_(1), nx_(1), ny_(1) {
        if (edges_.empty())
            return;
        std::int64_t maxx = edges_[0].a.x;
        std::int64_t maxy = edges_[0].a.y;
        minx_ = edges_[0].a.x;
        miny_ = edges_[0].a.y;
        for (std::size_t k = 0; k < edges_.size(); ++k) {
            const PointUm points[2] = {edges_[k].a, edges_[k].b};
            for (int j = 0; j < 2; ++j) {
                minx_ = std::min(minx_, points[j].x);
                miny_ = std::min(miny_, points[j].y);
                maxx = std::max(maxx, points[j].x);
                maxy = std::max(maxy, points[j].y);
            }
        }
        const std::int64_t side = std::max(maxx - minx_, maxy - miny_);
        cell_ = side / kGridSide + 1;
        nx_ = (maxx - minx_) / cell_ + 1;
        ny_ = (maxy - miny_) / cell_ + 1;
        cells_.assign(static_cast<std::size_t>(nx_ * ny_), std::vector<std::size_t>());
        for (std::size_t k = 0; k < edges_.size(); ++k) {
            const std::int64_t x0 = column(std::min(edges_[k].a.x, edges_[k].b.x));
            const std::int64_t x1 = column(std::max(edges_[k].a.x, edges_[k].b.x));
            const std::int64_t y0 = row(std::min(edges_[k].a.y, edges_[k].b.y));
            const std::int64_t y1 = row(std::max(edges_[k].a.y, edges_[k].b.y));
            for (std::int64_t y = y0; y <= y1; ++y)
                for (std::int64_t x = x0; x <= x1; ++x)
                    cells_[static_cast<std::size_t>(y * nx_ + x)].push_back(k);
        }
    }

    const std::vector<Edge> &edges() const { return edges_; }

    // The cells of the grid, each with the edges that touch it.
    const std::vector<std::vector<std::size_t> > &cells() const { return cells_; }

    // The edges of the 3 by 3 cells around p, sorted and without repetition.
    void near(const PointUm &p, std::vector<std::size_t> &out) const {
        out.clear();
        if (edges_.empty())
            return;
        const std::int64_t cx = column(p.x);
        const std::int64_t cy = row(p.y);
        for (std::int64_t y = std::max<std::int64_t>(cy - 1, 0); y <= std::min<std::int64_t>(cy + 1, ny_ - 1); ++y)
            for (std::int64_t x = std::max<std::int64_t>(cx - 1, 0); x <= std::min<std::int64_t>(cx + 1, nx_ - 1); ++x) {
                const std::vector<std::size_t> &cell = cells_[static_cast<std::size_t>(y * nx_ + x)];
                out.insert(out.end(), cell.begin(), cell.end());
            }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }

private:
    std::int64_t column(std::int64_t x) const { return clamp_index((x - minx_) / cell_, nx_); }
    std::int64_t row(std::int64_t y) const { return clamp_index((y - miny_) / cell_, ny_); }
    static std::int64_t clamp_index(std::int64_t v, std::int64_t count) {
        return v < 0 ? 0 : (v >= count ? count - 1 : v);
    }

    const std::vector<Edge> &edges_;
    std::int64_t minx_;
    std::int64_t miny_;
    std::int64_t cell_;
    std::int64_t nx_;
    std::int64_t ny_;
    std::vector<std::vector<std::size_t> > cells_;
};

// True when the point lies inside the ring (even-odd rule on the micrometre coordinates).
bool inside_ring(const PointUm &p, const std::vector<Point> &ring) {
    return point_in_polygon(static_cast<double>(p.x), static_cast<double>(p.y), ring);
}

// True when the point lies inside one of the exclusion zones (rings 1 and up).
bool inside_zones(const PointUm &p, const std::vector<std::vector<Point> > &rings_um) {
    for (std::size_t r = 1; r < rings_um.size(); ++r)
        if (inside_ring(p, rings_um[r]))
            return true;
    return false;
}

// The member name of a ring: outline for ring 0, exclusions for the others.
const char *member_of(std::size_t ring) {
    return ring == 0 ? "outline" : "exclusions";
}

// The checks of the input on the rings in micrometres (C2, C3 and C5). rings[0] is the outline.
bool check_rings(const std::vector<std::vector<PointUm> > &rings, const std::vector<std::vector<Point> > &rings_um,
                 const EdgeGrid &grid, std::int64_t spacing_um, std::string *field, std::string *reason) {
    const std::vector<Edge> &edges = grid.edges();
    // C2: no two edges cross or touch, except the consecutive edges of one ring.
    for (std::size_t c = 0; c < grid.cells().size(); ++c) {
        const std::vector<std::size_t> &cell = grid.cells()[c];
        for (std::size_t i = 0; i < cell.size(); ++i)
            for (std::size_t j = i + 1; j < cell.size(); ++j) {
                const Edge &e = edges[cell[i]];
                const Edge &f = edges[cell[j]];
                if (adjacent(e, f))
                    continue;
                if (closed_cross(e.a, e.b, f.a, f.b))
                    return refuse(field, reason, e.ring == 0 && f.ring == 0 ? "outline" : "exclusions",
                                  "the outline or an exclusion zone crosses or touches itself or another one");
            }
    }
    // C2: every exclusion zone lies inside the outline and outside the other zones (one vertex decides,
    // since the zones do not cross the boundaries).
    for (std::size_t r = 1; r < rings.size(); ++r) {
        const Point first = {static_cast<double>(rings[r][0].x), static_cast<double>(rings[r][0].y)};
        if (!point_in_polygon(first.x, first.y, rings_um[0]))
            return refuse(field, reason, "exclusions", "an exclusion zone lies outside the outline");
        for (std::size_t s = 1; s < rings.size(); ++s)
            if (s != r && point_in_polygon(first.x, first.y, rings_um[s]))
                return refuse(field, reason, "exclusions", "exclusion zones overlap");
    }
    // C3: every vertex is at least one micrometre from every edge it does not belong to.
    std::vector<std::size_t> near;
    for (std::size_t r = 0; r < rings.size(); ++r)
        for (std::size_t i = 0; i < rings[r].size(); ++i) {
            const PointUm &p = rings[r][i];
            grid.near(p, near);
            for (std::size_t k = 0; k < near.size(); ++k) {
                const Edge &e = edges[near[k]];
                const bool incident = e.ring == r && (e.index == i || e.index + 1 == i ||
                                                      (i == 0 && e.index == e.size - 1));
                if (incident)
                    continue;
                if (distance_to_edge(static_cast<double>(p.x), static_cast<double>(p.y), e) < kMinFeatureDistanceUm)
                    return refuse(field, reason, member_of(r),
                                  "a vertex is closer than 0.001 mm to another edge (precision of the refinement)");
            }
        }
    // No angle rule (decision D5, 2026-11-26): a corner is refused only where Triangle would fail. Triangle 1.6
    // terminated without error for every apex angle tested, from 90 degrees down to 0.01 degree, and the
    // degenerate corners (a vertex on an edge, or on the line of its neighbour) are refused by C2 and C3.
    // C5: the spacing is at least 0.002 mm, and the refinement stays under its cell cap.
    if (spacing_um < kMinSpacingUm)
        return refuse(field, reason, "grid_spacing_mm", "the spacing is below 0.002 mm");
    const double s = static_cast<double>(spacing_um);
    if (ring_area_um2(rings[0]) > kMaxDelaunayCells * s * s)
        return refuse(field, reason, "grid_spacing_mm",
                      "the mesh would have more than 400,000 cells at this spacing; increase the spacing");
    return true;
}

// A point strictly inside the zone, at least one micrometre from every edge and outside the other zones
// (the hole of Triangle, research R15). The horizontal line through the middle of two consecutive vertex
// heights crosses the zone; the middle of its widest interval is taken. False when no such point is found.
bool hole_point(const std::vector<PointUm> &zone, const std::vector<std::vector<Point> > &rings_um,
                const std::size_t own, const EdgeGrid &grid, PointUm *out) {
    const std::vector<Point> zone_points = to_points(zone);
    std::vector<std::int64_t> ys;
    for (std::size_t i = 0; i < zone.size(); ++i)
        ys.push_back(zone[i].y);
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    if (ys.size() < 2)
        return false;
    const std::size_t steps = std::min<std::size_t>(ys.size() - 1, 64);
    bool found = false;
    std::int64_t best_width = 0;
    std::vector<std::size_t> near;
    for (std::size_t s = 0; s < steps; ++s) {
        const std::size_t k = s * (ys.size() - 1) / steps;
        const std::int64_t low = ys[k];
        const std::int64_t high = ys[k + 1];
        if (high - low < 2)
            continue;
        const std::int64_t y = low + (high - low) / 2;
        std::vector<std::int64_t> xs;
        for (std::size_t i = 0; i < zone.size(); ++i) {
            const PointUm &a = zone[i];
            const PointUm &b = zone[(i + 1) % zone.size()];
            if ((a.y > y) != (b.y > y)) {
                const double x = static_cast<double>(a.x) + static_cast<double>(y - a.y) *
                                                                static_cast<double>(b.x - a.x) /
                                                                static_cast<double>(b.y - a.y);
                xs.push_back(static_cast<std::int64_t>(x < 0.0 ? x - 0.5 : x + 0.5));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (std::size_t i = 0; i + 1 < xs.size(); i += 2) {
            const std::int64_t width = xs[i + 1] - xs[i];
            if (width < 4 || (found && width <= best_width))
                continue;
            const PointUm p = PointUm{xs[i] + width / 2, y};
            // The midpoint of an interval of at least 4 micrometres, rounded, stays inside it.
            if (!inside_ring(p, zone_points))
                continue;
            grid.near(p, near);
            bool clear = true;
            for (std::size_t j = 0; j < near.size() && clear; ++j) {
                const Edge &e = grid.edges()[near[j]];
                clear = distance_to_edge(static_cast<double>(p.x), static_cast<double>(p.y), e) >=
                        kMinFeatureDistanceUm;
            }
            if (!clear)
                continue;
            bool outside_others = true;
            for (std::size_t r = 1; r < rings_um.size() && outside_others; ++r)
                if (r != own && inside_ring(p, rings_um[r]))
                    outside_others = false;
            if (!outside_others)
                continue;
            found = true;
            best_width = width;
            *out = p;
        }
    }
    return found;
}

// The rings of an input that delaunay_check accepted: the outline in integer micrometres first, then the
// exclusion zones; the float copy of each ring for the point tests; and the edges of all rings. The checks
// and the run build them the same way, so they see the same integers.
struct Rings {
    std::vector<std::vector<PointUm> > rings;
    std::vector<std::vector<Point> > rings_um;
    std::vector<Edge> edges;
};

// Builds the rings of an input that delaunay_check accepted (the rounding cannot refuse it again).
void build_rings(const DelaunayInput &in, Rings &out) {
    out.rings.assign(1 + in.exclusions.size(), std::vector<PointUm>());
    to_ring(in.outline, "outline", out.rings[0], NULL, NULL);
    for (std::size_t r = 0; r < in.exclusions.size(); ++r)
        to_ring(in.exclusions[r], "exclusions", out.rings[1 + r], NULL, NULL);
    out.rings_um.assign(out.rings.size(), std::vector<Point>());
    for (std::size_t r = 0; r < out.rings.size(); ++r)
        out.rings_um[r] = to_points(out.rings[r]);
    out.edges.clear();
    for (std::size_t r = 0; r < out.rings.size(); ++r) {
        const std::size_t n = out.rings[r].size();
        for (std::size_t i = 0; i < n; ++i)
            out.edges.push_back(Edge{out.rings[r][i], out.rings[r][(i + 1) % n], r, i, n});
    }
}

// One interior point of each exclusion zone (rings 1 and up), in the order of the zones. False when a zone
// has none.
bool find_holes(const Rings &built, const EdgeGrid &grid, std::vector<PointUm> &holes) {
    holes.clear();
    for (std::size_t r = 1; r < built.rings.size(); ++r) {
        PointUm h;
        if (!hole_point(built.rings[r], built.rings_um, r, grid, &h))
            return false;
        holes.push_back(h);
    }
    return true;
}

// The value of a Triangle coordinate rounded to the nearest micrometre, ties away from zero (research R4).
std::int64_t round_um(double v) {
    return v < 0.0 ? -static_cast<std::int64_t>(-v + 0.5) : static_cast<std::int64_t>(v + 0.5);
}

std::int64_t floor_div(std::int64_t x, std::int64_t d) {
    std::int64_t q = x / d;
    if (x % d != 0 && x < 0)
        --q;
    return q;
}

// Contour mode (ADR 0036): the sides of the solid shape's loops that the triangulation constrains. A side is kept when both
// its ends lie in the layout and it keeps its distance (keeps_distance) from every layout side and from every side kept
// before, except the sides next to it on the same loop. A side of a loop has ring = the number of layout rings + the loop
// number, so the consecutive sides of one loop are adjacent as the sides of a ring are. A side that fails is no constraint:
// the triangulation may cross it, and its nails are still kept in the shape (shape_inside).
const std::int64_t kContourCellUm = 1000; // side of the cells that index the kept sides

typedef std::pair<std::int64_t, std::int64_t> CellKey;

// True when a point lies in the layout: inside the outline and outside the exclusion zones.
bool in_layout(const PointUm &p, const Rings &built) {
    return inside_ring(p, built.rings_um[0]) && !inside_zones(p, built.rings_um);
}

// True when two sides keep their distance: no crossing or touching, and each end at least kMinFeatureDistanceUm from the
// other side (the checks C2 and C3 for the constraint sides).
bool keeps_distance(const Edge &e, const Edge &f) {
    if (closed_cross(e.a, e.b, f.a, f.b))
        return false;
    return distance_to_edge(static_cast<double>(e.a.x), static_cast<double>(e.a.y), f) >= kMinFeatureDistanceUm &&
           distance_to_edge(static_cast<double>(e.b.x), static_cast<double>(e.b.y), f) >= kMinFeatureDistanceUm &&
           distance_to_edge(static_cast<double>(f.a.x), static_cast<double>(f.a.y), e) >= kMinFeatureDistanceUm &&
           distance_to_edge(static_cast<double>(f.b.x), static_cast<double>(f.b.y), e) >= kMinFeatureDistanceUm;
}

// The cells of the box of a side, enlarged by 1 micrometre: the cells where a side that keeps its distance from it can lie.
std::vector<CellKey> cell_keys(const Edge &e) {
    std::vector<CellKey> keys;
    const std::int64_t x0 = floor_div(std::min(e.a.x, e.b.x) - 1, kContourCellUm);
    const std::int64_t x1 = floor_div(std::max(e.a.x, e.b.x) + 1, kContourCellUm);
    const std::int64_t y0 = floor_div(std::min(e.a.y, e.b.y) - 1, kContourCellUm);
    const std::int64_t y1 = floor_div(std::max(e.a.y, e.b.y) + 1, kContourCellUm);
    for (std::int64_t x = x0; x <= x1; ++x)
        for (std::int64_t y = y0; y <= y1; ++y)
            keys.push_back(CellKey(x, y));
    return keys;
}

// The constraint sides of the solid shape, in the order of the loops and of their sides (see
// above). An open chain has no side from its last point back to its first one.
std::vector<Edge> contour_sides(const DelaunayInput &in, const Rings &built, std::uint64_t &dropped) {
    std::vector<Edge> kept;
    std::map<CellKey, std::vector<std::size_t> > cells;
    for (std::size_t j = 0; j < in.shape_loops.size(); ++j) {
        const std::vector<PointUm> &loop = in.shape_loops[j].points;
        const std::size_t n = loop.size();
        if (n < 2)
            continue;
        const std::size_t ring = built.rings.size() + j;
        const std::size_t sides = in.shape_loops[j].closed ? n : n - 1;
        for (std::size_t i = 0; i < sides; ++i) {
            const Edge side = Edge{loop[i], loop[(i + 1) % n], ring, i, n};
            if (side.a.x == side.b.x && side.a.y == side.b.y)
                continue;
            if (!in_layout(side.a, built) || !in_layout(side.b, built))
                continue; // a side that leaves the layout is clipped by it: it is not counted as dropped
            bool clear = true;
            for (std::size_t g = 0; g < built.edges.size() && clear; ++g)
                clear = keeps_distance(side, built.edges[g]);
            const std::vector<CellKey> keys = cell_keys(side);
            for (std::size_t k = 0; k < keys.size() && clear; ++k) {
                const std::map<CellKey, std::vector<std::size_t> >::const_iterator it = cells.find(keys[k]);
                if (it == cells.end())
                    continue;
                for (std::size_t m = 0; m < it->second.size() && clear; ++m) {
                    const Edge &f = kept[it->second[m]];
                    clear = adjacent(side, f) || keeps_distance(side, f);
                }
            }
            if (!clear) {
                ++dropped;
                continue;
            }
            const std::size_t index = kept.size();
            kept.push_back(side);
            for (std::size_t k = 0; k < keys.size(); ++k)
                cells[keys[k]].push_back(index);
        }
    }
    return kept;
}

// True when a point of the triangulation lies on a constraint side of the solid shape, at the distance of one micrometre
// (the contour nodes of the shape). The sides of the shape have a ring number from first_shape on.
bool on_shape_side(const PointUm &p, const EdgeGrid &grid, const std::vector<Edge> &edges, std::size_t first_shape,
                   std::vector<std::size_t> &near) {
    grid.near(p, near);
    for (std::size_t k = 0; k < near.size(); ++k) {
        const Edge &e = edges[near[k]];
        if (e.ring < first_shape)
            continue;
        if (distance_to_edge(static_cast<double>(p.x), static_cast<double>(p.y), e) < kMinFeatureDistanceUm)
            return true;
    }
    return false;
}

// True when a point of the triangulation lies on the outer ring (ring 0) at the distance of one
// micrometre.
bool on_outer_ring(const PointUm &p, const EdgeGrid &grid, const std::vector<Edge> &edges,
                   std::vector<std::size_t> &near) {
    grid.near(p, near);
    for (std::size_t k = 0; k < near.size(); ++k) {
        const Edge &e = edges[near[k]];
        if (e.ring != 0)
            continue;
        if (distance_to_edge(static_cast<double>(p.x), static_cast<double>(p.y), e) <
            kMinFeatureDistanceUm)
            return true;
    }
    return false;
}

// Releases the arrays that Triangle allocated in out (trifree is Triangle's free).
void free_output(triangulateio *out) {
    trifree(out->pointlist);
    trifree(out->pointattributelist);
    trifree(out->pointmarkerlist);
    trifree(out->trianglelist);
    trifree(out->triangleattributelist);
    trifree(out->neighborlist);
    trifree(out->segmentlist);
    trifree(out->segmentmarkerlist);
    trifree(out->edgelist);
    trifree(out->edgemarkerlist);
    trifree(out->normlist);
}

} // namespace

// The size criterion of Triangle, with the C linkage of the EXTERNAL_TEST prototype of triangle.c. A triangle
// is unsuitable (returns 1) when its longest edge is longer than the target size at its centroid (research R8).
extern "C" int triunsuitable(double *triorg, double *tridest, double *triapex, double area) {
    (void)area;
    const double cx = (triorg[0] + tridest[0] + triapex[0]) / 3.0;
    const double cy = (triorg[1] + tridest[1] + triapex[1]) / 3.0;
    const double dxod = triorg[0] - tridest[0];
    const double dyod = triorg[1] - tridest[1];
    const double dxda = tridest[0] - triapex[0];
    const double dyda = tridest[1] - triapex[1];
    const double dxoa = triapex[0] - triorg[0];
    const double dyoa = triapex[1] - triorg[1];
    double maxlen = dxod * dxod + dyod * dyod;
    const double dalen = dxda * dxda + dyda * dyda;
    const double oalen = dxoa * dxoa + dyoa * dyoa;
    maxlen = (dalen > maxlen) ? dalen : maxlen;
    maxlen = (oalen > maxlen) ? oalen : maxlen;
    return maxlen > (*g_target)(cx, cy) ? 1 : 0;
}

bool delaunay_check(const DelaunayInput &in, std::string *field, std::string *reason) {
    if (!(in.frame.width_mm > 0.0 && in.frame.width_mm <= 2.0 * kMaxFrameCoordinateMm &&
          in.frame.height_mm > 0.0 && in.frame.height_mm <= 2.0 * kMaxFrameCoordinateMm))
        return refuse(field, reason, "outline", "the frame is not finite and positive");
    if (in.outline.size() < kMinPolygonVertices)
        return refuse(field, reason, "outline", "fewer than three vertices");
    std::vector<std::vector<PointUm> > rings(1 + in.exclusions.size());
    if (!to_ring(in.outline, "outline", rings[0], field, reason))
        return false;
    for (std::size_t r = 0; r < in.exclusions.size(); ++r)
        if (!to_ring(in.exclusions[r], "exclusions", rings[1 + r], field, reason))
            return false;
    std::vector<std::vector<Point> > rings_um(rings.size());
    for (std::size_t r = 0; r < rings.size(); ++r)
        rings_um[r] = to_points(rings[r]);
    std::vector<Edge> edges;
    for (std::size_t r = 0; r < rings.size(); ++r)
        for (std::size_t i = 0; i < rings[r].size(); ++i)
            edges.push_back(Edge{rings[r][i], rings[r][(i + 1) % rings[r].size()], r, i, rings[r].size()});
    const EdgeGrid grid(edges);
    return check_rings(rings, rings_um, grid, in.spacing_um, field, reason);
}

bool delaunay_validate(const DelaunayInput &in, std::string *field, std::string *reason) {
    if (!delaunay_check(in, field, reason))
        return false;
    Rings built;
    build_rings(in, built);
    const EdgeGrid grid(built.edges);
    std::vector<PointUm> holes;
    if (!find_holes(built, grid, holes))
        return refuse(field, reason, "exclusions",
                      "no interior point of an exclusion zone was found");
    return true;
}

std::vector<std::pair<PointUm, PointUm> > contour_constraint_sides(const DelaunayInput &in) {
    Rings built;
    build_rings(in, built);
    std::uint64_t dropped = 0;
    const std::vector<Edge> sides = contour_sides(in, built, dropped);
    std::vector<std::pair<PointUm, PointUm> > ends;
    for (std::size_t k = 0; k < sides.size(); ++k)
        ends.push_back(std::make_pair(sides[k].a, sides[k].b));
    return ends;
}

DelaunayResult delaunay_refine(const DelaunayInput &in, Prng &prng) {
    std::string field;
    std::string reason;
    if (!delaunay_check(in, &field, &reason))
        throw std::invalid_argument(field + ": " + reason);

    // The rings in micrometres, the outline first. They are rebuilt here, so that the checks and the run see
    // the same integers.
    Rings built;
    build_rings(in, built);
    // Contour mode (ADR 0036): the constraint sides of the solid shape follow the layout sides in the edges.
    if (in.contour_domain && !in.shape_inside)
        throw std::invalid_argument("shape_inside: the contour mode needs the membership of the shape");
    std::vector<Edge> shape_sides;
    std::uint64_t dropped_sides = 0;
    if (in.contour_domain) {
        shape_sides = contour_sides(in, built, dropped_sides);
        built.edges.insert(built.edges.end(), shape_sides.begin(), shape_sides.end());
    }
    const std::vector<std::vector<PointUm> > &rings = built.rings;
    const std::vector<std::vector<Point> > &rings_um = built.rings_um;
    const std::vector<Edge> &edges = built.edges;
    const EdgeGrid grid(edges);
    const std::int64_t s_um = in.spacing_um;
    const std::int64_t s2 = s_um * s_um;

    // The holes: one point inside each exclusion zone.
    std::vector<PointUm> holes;
    if (!find_holes(built, grid, holes))
        throw std::invalid_argument("exclusions: no interior point of an exclusion zone was found");

    // The initial points: a Poisson disk outside the zones and away from the edges, at the variable
    // radius of rule R7 (poisson_disk with the density field at 100 %). Without a field, the 1 by 1
    // field of rho 1 gives the constant radius s and the uniform sampling of the frame.
    std::vector<PointUm> initial;
    std::vector<std::size_t> near;
    DensityHooks hooks;
    hooks.accepts = [&](const PointUm &p) -> bool {
        if (!inside_ring(p, rings_um[0]) || inside_zones(p, rings_um))
            return false;
        if (in.contour_domain && !in.shape_inside(p))
            return false;
        grid.near(p, near);
        for (std::size_t k = 0; k < near.size(); ++k)
            if (distance_to_edge(static_cast<double>(p.x), static_cast<double>(p.y), edges[near[k]]) <
                kMinFeatureDistanceUm)
                return false;
        return true;
    };
    hooks.add = [&](const PointUm &p) { initial.push_back(p); };
    hooks.attempt = []() -> bool { return true; };
    const DensityField unit = {1, 1, std::vector<double>(1, 1.0), false};
    const DensityField &density_grid = in.density != NULL ? *in.density : unit;
    poisson_disk(density_grid, in.frame, s_um, static_cast<std::uint32_t>(kMaxDelaunayCells),
                 PoissonRadius::kVariable, prng, hooks);

    // The size of the mesh on the initial points is at least the spacing (C5).
    for (std::size_t i = 0; i < initial.size(); ++i) {
        const double h2 = in.target_squared_um2(static_cast<double>(initial[i].x), static_cast<double>(initial[i].y));
        if (!(h2 >= static_cast<double>(s2)))
            throw std::invalid_argument("grid_spacing_mm: the size of the mesh is below the spacing");
    }

    // The input of Triangle: the rings (marker 1), then the initial points (marker 0); the segments of each
    // ring; one hole per zone. The switches are constant: p (the planar straight-line graph), q20 (the minimum
    // angle of 20 degrees), u (the size criterion of this file), z (the vertex numbers start at 0, as above; by
    // default Triangle numbers them from 1, and the segments would be invalid), Q (no terminal output).
    std::vector<double> points;
    std::vector<int> markers;
    std::vector<int> segments;
    std::vector<int> segment_markers;
    std::size_t base = 0;
    for (std::size_t r = 0; r < rings.size(); ++r) {
        for (std::size_t i = 0; i < rings[r].size(); ++i) {
            points.push_back(static_cast<double>(rings[r][i].x));
            points.push_back(static_cast<double>(rings[r][i].y));
            markers.push_back(1);
        }
        const std::size_t n = rings[r].size();
        for (std::size_t i = 0; i < n; ++i) {
            segments.push_back(static_cast<int>(base + i));
            segments.push_back(static_cast<int>(base + (i + 1) % n));
            segment_markers.push_back(1);
        }
        base += n;
    }
    // The constraint sides of the solid shape (contour mode): each end is an input point (marker 1), shared by the
    // consecutive sides of a loop, and each side is a segment.
    std::map<CellKey, int> shape_point;
    for (std::size_t k = 0; k < shape_sides.size(); ++k) {
        const PointUm ends_um[2] = {shape_sides[k].a, shape_sides[k].b};
        int ends[2];
        for (int e = 0; e < 2; ++e) {
            const CellKey key(ends_um[e].x, ends_um[e].y);
            const std::map<CellKey, int>::const_iterator it = shape_point.find(key);
            if (it != shape_point.end()) {
                ends[e] = it->second;
                continue;
            }
            ends[e] = static_cast<int>(markers.size());
            shape_point[key] = ends[e];
            points.push_back(static_cast<double>(ends_um[e].x));
            points.push_back(static_cast<double>(ends_um[e].y));
            markers.push_back(1);
        }
        segments.push_back(ends[0]);
        segments.push_back(ends[1]);
        segment_markers.push_back(1);
    }
    for (std::size_t i = 0; i < initial.size(); ++i) {
        points.push_back(static_cast<double>(initial[i].x));
        points.push_back(static_cast<double>(initial[i].y));
        markers.push_back(0);
    }
    std::vector<double> hole_coordinates;
    for (std::size_t h = 0; h < holes.size(); ++h) {
        hole_coordinates.push_back(static_cast<double>(holes[h].x));
        hole_coordinates.push_back(static_cast<double>(holes[h].y));
    }

    triangulateio input;
    std::memset(&input, 0, sizeof input);
    input.pointlist = points.empty() ? NULL : &points[0];
    input.pointmarkerlist = markers.empty() ? NULL : &markers[0];
    input.numberofpoints = static_cast<int>(markers.size());
    input.segmentlist = segments.empty() ? NULL : &segments[0];
    input.segmentmarkerlist = segment_markers.empty() ? NULL : &segment_markers[0];
    input.numberofsegments = static_cast<int>(segment_markers.size());
    input.holelist = hole_coordinates.empty() ? NULL : &hole_coordinates[0];
    input.numberofholes = static_cast<int>(holes.size());

    triangulateio output;
    triangulateio vorout;
    std::memset(&output, 0, sizeof output);
    std::memset(&vorout, 0, sizeof vorout);
    char switches[] = "pq20uzQ";
    g_target = &in.target_squared_um2;
    triangulate(switches, &input, &output, &vorout);
    g_target = NULL;

    // The nails: the vertices of the refined triangulation, rounded to the micrometre, in
    // Triangle's order. An interior vertex (marker 0) is kept when it lies inside the outline and
    // outside the zones. A contour vertex (marker 1, on the outline or an exclusion contour) is
    // kept as it is (research R7): the rounding moves it by less than 1 um, and the input checks
    // keep the contours 1 um apart, so it stays on its own contour. Without the outline member
    // (DelaunayInput::outline_nails), the vertices of the outer ring are not kept.
    std::vector<PointUm> candidates;
    std::vector<std::size_t> near_sides;
    std::uint32_t refused = 0; // vertices refused by node_accepts
    for (int i = 0; i < output.numberofpoints; ++i) {
        const PointUm p = PointUm{round_um(output.pointlist[2 * i]), round_um(output.pointlist[2 * i + 1])};
        const bool contour = output.pointmarkerlist != NULL && output.pointmarkerlist[i] != 0;
        bool keep;
        if (!in.contour_domain) {
            if (contour) // without the outline member, the vertices of the outer ring are no nails
                keep = in.outline_nails || !on_outer_ring(p, grid, edges, near_sides);
            else
                keep = inside_ring(p, rings_um[0]) && !inside_zones(p, rings_um);
        } else if (contour) // a contour point is kept on the contour of the shape, or in the shape
                            // (ADR 0036)
            keep = in.shape_inside(p) || on_shape_side(p, grid, edges, rings.size(), near_sides);
        else
            keep = inside_ring(p, rings_um[0]) && !inside_zones(p, rings_um) && in.shape_inside(p);
        if (keep && in.node_accepts && !in.node_accepts(p)) {
            keep = false;
            ++refused;
        }
        if (keep)
            candidates.push_back(p);
    }
    free_output(&output);

    // A vertex closer than s to a nail already kept is dropped (research R8, reason min_distance). The
    // spatial hash has cells of side s: a neighbour of a point lies in the 3 by 3 cells around it.
    DelaunayResult result;
    result.dropped_min_distance = refused;
    result.dropped_constraint_sides = dropped_sides;
    std::map<std::pair<std::int64_t, std::int64_t>, std::vector<std::size_t> > hash;
    for (std::size_t c = 0; c < candidates.size(); ++c) {
        const PointUm &p = candidates[c];
        const std::int64_t cx = floor_div(p.x, s_um);
        const std::int64_t cy = floor_div(p.y, s_um);
        bool keep = true;
        for (std::int64_t dy = -1; dy <= 1 && keep; ++dy)
            for (std::int64_t dx = -1; dx <= 1 && keep; ++dx) {
                const std::map<std::pair<std::int64_t, std::int64_t>, std::vector<std::size_t> >::const_iterator it =
                    hash.find(std::make_pair(cx + dx, cy + dy));
                if (it == hash.end())
                    continue;
                for (std::size_t k = 0; k < it->second.size() && keep; ++k) {
                    const PointUm &q = result.nails[it->second[k]];
                    const std::int64_t ex = p.x - q.x;
                    const std::int64_t ey = p.y - q.y;
                    if (ex * ex + ey * ey < s2)
                        keep = false;
                }
            }
        if (keep) {
            hash[std::make_pair(cx, cy)].push_back(result.nails.size());
            result.nails.push_back(p);
        } else {
            ++result.dropped_min_distance;
        }
    }
    return result;
}

} // namespace placement
} // namespace loomora
