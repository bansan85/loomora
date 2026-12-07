#include "path/vector_pattern.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
#include <utility>
#include <vector>

// triangle.h takes REAL and VOID from its includer (triangle.c defines them the same way: REAL is double) and
// ANSI_DECLARATORS selects its typed prototypes. Its C linkage is kept by extern "C". The same calling pattern
// as core/src/placement/delaunay_refine.cpp.
#define REAL double
#define VOID void
#define ANSI_DECLARATORS
extern "C" {
#include "triangle.h"
}

namespace loomora {
namespace path {
namespace {

typedef std::pair<std::size_t, std::size_t> IndexPair;

// ---- lengths ----

// Distance between two points, rounded to whole micrometres.
std::int64_t rounded_length_um(std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by) {
    const double dx = static_cast<double>(bx - ax);
    const double dy = static_cast<double>(by - ay);
    return static_cast<std::int64_t>(std::floor(std::sqrt(dx * dx + dy * dy) + 0.5));
}

std::int64_t nail_distance_um(const placement::Nail &a, const placement::Nail &b) {
    return rounded_length_um(a.x_um, a.y_um, b.x_um, b.y_um);
}

// ---- string check (FR-002, V2) ----

// True when some winding pair of the table admits the string from nail i to nail j.
bool chord_admissible(const AdmissibilityTable &table, std::size_t i, std::size_t j) {
    const Rotation windings[2] = {kClockwise, kCounterClockwise};
    for (std::size_t a = 0; a < 2; ++a) {
        for (std::size_t b = 0; b < 2; ++b) {
            if (table.admissible(i, windings[a], j, windings[b])) {
                return true;
            }
        }
    }
    return false;
}

// The check of one candidate string between two nails: at least the minimum distance and admitted by the table.
bool string_accepted(const placement::Nail &a, const placement::Nail &b, const StringRules &rules) {
    if (nail_distance_um(a, b) < rules.min_distance_um) {
        return false;
    }
    return chord_admissible(rules.table, a.index, b.index);
}

// The strings of the edges of a graph whose nodes are the nails of the layout.
PatternStrings graph_strings(const placement::Graph &graph, const StringRules &rules) {
    PatternStrings result;
    for (std::size_t k = 0; k < graph.edges.size(); ++k) {
        const placement::GraphEdge &edge = graph.edges[k];
        if (edge.from >= graph.nodes.size() || edge.to >= graph.nodes.size()) {
            ++result.left_out;
            continue;
        }
        const placement::Nail &a = graph.nodes[edge.from];
        const placement::Nail &b = graph.nodes[edge.to];
        if (!string_accepted(a, b, rules)) {
            ++result.refused;
            continue;
        }
        const PatternString string = {a.index, b.index, nail_distance_um(a, b)};
        result.strings.push_back(string);
    }
    return result;
}

// ---- reference geometry in double ----

double distance_to_segment(double px, double py, double ax, double ay, double bx, double by, double &t_out) {
    const double dx = bx - ax;
    const double dy = by - ay;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0.0;
    t = std::max(0.0, std::min(1.0, t));
    t_out = t;
    const double cx = ax + t * dx - px;
    const double cy = ay + t * dy - py;
    return std::sqrt(cx * cx + cy * cy);
}

// Distance from a point to the closest side of a closed polygon (infinity for an empty polygon).
double distance_to_boundary(const std::vector<Point> &polygon, double x, double y) {
    double best = INFINITY;
    const std::size_t n = polygon.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % n];
        double t;
        best = std::min(best, distance_to_segment(x, y, static_cast<double>(a.x), static_cast<double>(a.y),
                                                  static_cast<double>(b.x), static_cast<double>(b.y), t));
    }
    return best;
}

// Even-odd test of a point against a closed polygon.
bool inside_polygon(const std::vector<Point> &polygon, double x, double y) {
    const std::size_t n = polygon.size();
    if (n < 3) {
        return false;
    }
    bool inside = false;
    for (std::size_t i = 0, j = n - 1; i < n; j = i, ++i) {
        const double ax = static_cast<double>(polygon[j].x);
        const double ay = static_cast<double>(polygon[j].y);
        const double bx = static_cast<double>(polygon[i].x);
        const double by = static_cast<double>(polygon[i].y);
        if ((by > y) != (ay > y) && x < (ax - bx) * (y - by) / (ay - by) + bx) {
            inside = !inside;
        }
    }
    return inside;
}

// True when the point lies in the shape: inside the outline or within the tolerance of it, and not inside an
// exclusion beyond the tolerance of its contour.
bool point_in_shape(const RegionGeometry &region, double x, double y) {
    const bool in_outline = inside_polygon(region.outline, x, y) ||
                            distance_to_boundary(region.outline, x, y) <= kOutlineToleranceUm;
    if (!in_outline) {
        return false;
    }
    for (std::size_t e = 0; e < region.exclusions.size(); ++e) {
        const std::vector<Point> &hole = region.exclusions[e];
        if (inside_polygon(hole, x, y) && distance_to_boundary(hole, x, y) > kOutlineToleranceUm) {
            return false;
        }
    }
    return true;
}

// Adds to ts the parameters in (0, 1) where the segment a-b meets the polygon: the crossings with each side and
// the projection of each vertex. The pieces between two consecutive parameters do not change side.
void add_breakpoints(const std::vector<Point> &polygon, double ax, double ay, double bx, double by,
                     std::vector<double> &ts) {
    const double rx = bx - ax;
    const double ry = by - ay;
    const double r2 = rx * rx + ry * ry;
    const std::size_t n = polygon.size();
    for (std::size_t i = 0; i < n; ++i) {
        const double cx = static_cast<double>(polygon[i].x);
        const double cy = static_cast<double>(polygon[i].y);
        const double dx = static_cast<double>(polygon[(i + 1) % n].x);
        const double dy = static_cast<double>(polygon[(i + 1) % n].y);
        const double sx = dx - cx;
        const double sy = dy - cy;
        const double denom = rx * sy - ry * sx;
        if (denom != 0.0) {
            const double t = ((cx - ax) * sy - (cy - ay) * sx) / denom;
            const double u = ((cx - ax) * ry - (cy - ay) * rx) / denom;
            if (t > 0.0 && t < 1.0 && u >= 0.0 && u <= 1.0) {
                ts.push_back(t);
            }
        }
        if (r2 > 0.0) {
            const double t = ((cx - ax) * rx + (cy - ay) * ry) / r2;
            if (t > 0.0 && t < 1.0) {
                ts.push_back(t);
            }
        }
    }
}

// True when the segment from a to b lies in the shape, or on its outline within the tolerance (K-2). The ends and
// three points of each piece between two breakpoints are tested.
bool segment_in_shape(const RegionGeometry &region, const placement::Nail &a, const placement::Nail &b) {
    const double ax = static_cast<double>(a.x_um);
    const double ay = static_cast<double>(a.y_um);
    const double bx = static_cast<double>(b.x_um);
    const double by = static_cast<double>(b.y_um);
    std::vector<double> ts;
    ts.push_back(0.0);
    ts.push_back(1.0);
    add_breakpoints(region.outline, ax, ay, bx, by, ts);
    for (std::size_t e = 0; e < region.exclusions.size(); ++e) {
        add_breakpoints(region.exclusions[e], ax, ay, bx, by, ts);
    }
    std::sort(ts.begin(), ts.end());
    for (std::size_t k = 0; k < ts.size(); ++k) {
        if (!point_in_shape(region, ax + ts[k] * (bx - ax), ay + ts[k] * (by - ay))) {
            return false;
        }
        if (k + 1 < ts.size()) {
            const double quarters[3] = {0.25, 0.5, 0.75};
            for (std::size_t q = 0; q < 3; ++q) {
                const double t = ts[k] + quarters[q] * (ts[k + 1] - ts[k]);
                if (!point_in_shape(region, ax + t * (bx - ax), ay + t * (by - ay))) {
                    return false;
                }
            }
        }
    }
    return true;
}

// ---- outline cycles ----

struct OnCycle {
    std::size_t edge;   // side of the polygon the nail is closest to (the lowest one on a tie)
    double along;       // distance from the start of that side
    std::size_t nail;   // position in the nail list
};

bool on_cycle_less(const OnCycle &a, const OnCycle &b) {
    if (a.edge != b.edge) {
        return a.edge < b.edge;
    }
    if (a.along != b.along) {
        return a.along < b.along;
    }
    return a.nail < b.nail;
}

// Locates a nail on a closed polygon. Returns false when it is farther than the tolerance from every side.
bool locate_on_polygon(const std::vector<Point> &polygon, const placement::Nail &nail, std::size_t &edge,
                       double &along) {
    const std::size_t n = polygon.size();
    double best = INFINITY;
    for (std::size_t i = 0; i < n; ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % n];
        double t;
        const double d = distance_to_segment(static_cast<double>(nail.x_um), static_cast<double>(nail.y_um),
                                             static_cast<double>(a.x), static_cast<double>(a.y),
                                             static_cast<double>(b.x), static_cast<double>(b.y), t);
        if (d < best) {
            best = d;
            edge = i;
            const double dx = static_cast<double>(b.x - a.x);
            const double dy = static_cast<double>(b.y - a.y);
            along = t * std::sqrt(dx * dx + dy * dy);
        }
    }
    return best <= kOutlineToleranceUm;
}

// Adds to cycles the positions of the unclaimed nails that lie on the polygon, in order along it.
void add_cycle(const std::vector<placement::Nail> &nails, const std::vector<Point> &polygon,
               std::vector<bool> &claimed, std::vector<std::vector<std::size_t> > &cycles) {
    std::vector<OnCycle> found;
    if (polygon.size() >= 2) {
        for (std::size_t k = 0; k < nails.size(); ++k) {
            OnCycle item;
            item.edge = 0;
            item.along = 0.0;
            item.nail = k;
            if (!claimed[k] && locate_on_polygon(polygon, nails[k], item.edge, item.along)) {
                found.push_back(item);
            }
        }
    }
    std::sort(found.begin(), found.end(), on_cycle_less);
    std::vector<std::size_t> cycle;
    for (std::size_t k = 0; k < found.size(); ++k) {
        claimed[found[k].nail] = true;
        cycle.push_back(found[k].nail);
    }
    cycles.push_back(cycle);
}

// The cycles of the layout: the outer outline first, then each exclusion, as positions in the nail list ordered
// along the contour. A nail belongs to the first cycle it lies on.
std::vector<std::vector<std::size_t> > outline_cycles(const std::vector<placement::Nail> &nails,
                                                      const RegionGeometry &region) {
    std::vector<bool> claimed(nails.size(), false);
    std::vector<std::vector<std::size_t> > cycles;
    add_cycle(nails, region.outline, claimed, cycles);
    for (std::size_t e = 0; e < region.exclusions.size(); ++e) {
        add_cycle(nails, region.exclusions[e], claimed, cycles);
    }
    return cycles;
}

// The sides between consecutive positions of a cycle, the last joined to the first. A cycle of two gives one side.
std::vector<IndexPair> cycle_sides(const std::vector<std::size_t> &cycle) {
    std::vector<IndexPair> sides;
    if (cycle.size() == 2) {
        sides.push_back(IndexPair(cycle[0], cycle[1]));
    } else if (cycle.size() > 2) {
        for (std::size_t k = 0; k < cycle.size(); ++k) {
            sides.push_back(IndexPair(cycle[k], cycle[(k + 1) % cycle.size()]));
        }
    }
    return sides;
}

// ---- triangulation ----

// Releases the arrays that Triangle allocated (trifree is Triangle's free).
struct TriangleOutput {
    TriangleOutput() { std::memset(&io, 0, sizeof io); }
    ~TriangleOutput() {
        trifree(io.pointlist);
        trifree(io.pointattributelist);
        trifree(io.pointmarkerlist);
        trifree(io.trianglelist);
        trifree(io.triangleattributelist);
        trifree(io.neighborlist);
        trifree(io.segmentlist);
        trifree(io.segmentmarkerlist);
        trifree(io.edgelist);
        trifree(io.edgemarkerlist);
        trifree(io.normlist);
    }
    triangulateio io;

private:
    TriangleOutput(const TriangleOutput &);
    TriangleOutput &operator=(const TriangleOutput &);
};

// True when every nail lies on one line (exact, in integers).
bool all_collinear(const std::vector<placement::Nail> &nails) {
    for (std::size_t k = 2; k < nails.size(); ++k) {
        const std::int64_t cross = (nails[1].x_um - nails[0].x_um) * (nails[k].y_um - nails[0].y_um) -
                                   (nails[1].y_um - nails[0].y_um) * (nails[k].x_um - nails[0].x_um);
        if (cross != 0) {
            return false;
        }
    }
    return true;
}

bool nail_position_less(const std::vector<placement::Nail> &nails, std::size_t a, std::size_t b) {
    if (nails[a].x_um != nails[b].x_um) {
        return nails[a].x_um < nails[b].x_um;
    }
    if (nails[a].y_um != nails[b].y_um) {
        return nails[a].y_um < nails[b].y_um;
    }
    return a < b;
}

struct NailLess {
    explicit NailLess(const std::vector<placement::Nail> &n) : nails(n) {}
    bool operator()(std::size_t a, std::size_t b) const { return nail_position_less(nails, a, b); }
    const std::vector<placement::Nail> &nails;
};

// A point strictly inside a closed polygon, found on a horizontal line between the lowest vertex and the next
// distinct height. Returns false for a polygon with no such point.
bool interior_point(const std::vector<Point> &polygon, double &x_out, double &y_out) {
    const std::size_t n = polygon.size();
    if (n < 3) {
        return false;
    }
    std::int64_t low = polygon[0].y;
    for (std::size_t i = 1; i < n; ++i) {
        low = std::min(low, polygon[i].y);
    }
    bool has_next = false;
    std::int64_t next = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (polygon[i].y > low && (!has_next || polygon[i].y < next)) {
            next = polygon[i].y;
            has_next = true;
        }
    }
    if (!has_next) {
        return false;
    }
    const double y = 0.5 * (static_cast<double>(low) + static_cast<double>(next));
    std::vector<double> xs;
    for (std::size_t i = 0, j = n - 1; i < n; j = i, ++i) {
        const double ay = static_cast<double>(polygon[j].y);
        const double by = static_cast<double>(polygon[i].y);
        if ((by > y) != (ay > y)) {
            const double ax = static_cast<double>(polygon[j].x);
            const double bx = static_cast<double>(polygon[i].x);
            xs.push_back(ax + (y - ay) * (bx - ax) / (by - ay));
        }
    }
    if (xs.size() < 2) {
        return false;
    }
    std::sort(xs.begin(), xs.end());
    x_out = 0.5 * (xs[0] + xs[1]);
    y_out = y;
    return true;
}

} // namespace

PatternStrings hatching_strings(const placement::Graph &parts, const StringRules &rules) {
    return graph_strings(parts, rules);
}

PatternStrings triangulation_strings(const placement::Graph &mesh, const StringRules &rules) {
    return graph_strings(mesh, rules);
}

PatternStrings lattice_strings(const placement::Graph &lattice, const std::vector<placement::Nail> &nails,
                               const StringRules &rules) {
    // The nails by (x, y, index), so that the nail of a lattice node is found by binary search.
    std::vector<std::size_t> sorted;
    for (std::size_t k = 0; k < nails.size(); ++k) {
        sorted.push_back(k);
    }
    std::sort(sorted.begin(), sorted.end(), NailLess(nails));

    PatternStrings result;
    std::set<IndexPair> seen;
    for (std::size_t k = 0; k < lattice.edges.size(); ++k) {
        const placement::GraphEdge &edge = lattice.edges[k];
        std::size_t position[2] = {0, 0};
        const std::size_t ends[2] = {edge.from, edge.to};
        bool missing = false;
        for (std::size_t e = 0; e < 2; ++e) {
            if (ends[e] >= lattice.nodes.size()) {
                missing = true;
                break;
            }
            const placement::Nail &node = lattice.nodes[ends[e]];
            std::size_t lo = 0;
            std::size_t hi = sorted.size();
            while (lo < hi) {
                const std::size_t mid = lo + (hi - lo) / 2;
                const placement::Nail &probe = nails[sorted[mid]];
                if (probe.x_um < node.x_um || (probe.x_um == node.x_um && probe.y_um < node.y_um)) {
                    lo = mid + 1;
                } else {
                    hi = mid;
                }
            }
            if (lo == sorted.size() || nails[sorted[lo]].x_um != node.x_um || nails[sorted[lo]].y_um != node.y_um) {
                missing = true;
                break;
            }
            position[e] = sorted[lo];
        }
        if (missing) {
            ++result.left_out;
            continue;
        }
        const placement::Nail &a = nails[position[0]];
        const placement::Nail &b = nails[position[1]];
        if (!segment_in_shape(rules.region, a, b)) {
            continue;
        }
        const IndexPair key(std::min(a.index, b.index), std::max(a.index, b.index));
        if (!seen.insert(key).second) {
            continue;
        }
        if (!string_accepted(a, b, rules)) {
            ++result.refused;
            continue;
        }
        const PatternString string = {a.index, b.index, nail_distance_um(a, b)};
        result.strings.push_back(string);
    }
    return result;
}

placement::Graph triangulation_graph(const std::vector<placement::Nail> &nails, const RegionGeometry &region) {
    placement::Graph graph;
    for (std::size_t k = 0; k < nails.size(); ++k) {
        placement::Nail node = nails[k];
        node.index = k;
        graph.nodes.push_back(node);
    }
    const std::size_t n = nails.size();
    std::set<IndexPair> pairs;

    if (n < 3 || all_collinear(nails)) {
        // No triangle: the nails are joined in order along the line.
        std::vector<std::size_t> order;
        for (std::size_t k = 0; k < n; ++k) {
            order.push_back(k);
        }
        std::sort(order.begin(), order.end(), NailLess(nails));
        for (std::size_t k = 0; k + 1 < order.size(); ++k) {
            pairs.insert(IndexPair(std::min(order[k], order[k + 1]), std::max(order[k], order[k + 1])));
        }
    } else {
        // The constrained sides: the closed outer cycle carves the concavities, a closed exclusion cycle gets one
        // hole point inside it. Without a closed outer cycle Triangle runs on the points alone.
        const std::vector<std::vector<std::size_t> > cycles = outline_cycles(nails, region);
        const bool closed_outer = !cycles.empty() && cycles[0].size() >= 3;
        std::vector<int> segments;
        std::vector<double> holes;
        if (closed_outer) {
            for (std::size_t c = 0; c < cycles.size(); ++c) {
                const std::vector<IndexPair> sides = cycle_sides(cycles[c]);
                for (std::size_t s = 0; s < sides.size(); ++s) {
                    segments.push_back(static_cast<int>(sides[s].first));
                    segments.push_back(static_cast<int>(sides[s].second));
                }
                if (c > 0 && cycles[c].size() >= 3) {
                    double hx;
                    double hy;
                    if (interior_point(region.exclusions[c - 1], hx, hy)) {
                        holes.push_back(hx);
                        holes.push_back(hy);
                    }
                }
            }
        }
        std::vector<double> points;
        for (std::size_t k = 0; k < n; ++k) {
            points.push_back(static_cast<double>(nails[k].x_um));
            points.push_back(static_cast<double>(nails[k].y_um));
        }
        triangulateio input;
        std::memset(&input, 0, sizeof input);
        input.pointlist = &points[0];
        input.numberofpoints = static_cast<int>(n);
        input.segmentlist = segments.empty() ? NULL : &segments[0];
        input.numberofsegments = static_cast<int>(segments.size() / 2);
        input.holelist = holes.empty() ? NULL : &holes[0];
        input.numberofholes = static_cast<int>(holes.size() / 2);

        TriangleOutput output;
        TriangleOutput voronoi;
        // p: constrained segments, z: zero-based indices, Q: quiet. No q and no a: no refinement, no added point.
        char with_segments[] = "pzQ";
        char points_only[] = "zQ";
        triangulate(closed_outer ? with_segments : points_only, &input, &output.io, &voronoi.io);

        const int triangles = output.io.numberoftriangles;
        for (int t = 0; t < triangles; ++t) {
            const int *corner = output.io.trianglelist + 3 * t;
            for (int c = 0; c < 3; ++c) {
                const int u = corner[c];
                const int v = corner[(c + 1) % 3];
                if (u < 0 || v < 0 || static_cast<std::size_t>(u) >= n || static_cast<std::size_t>(v) >= n || u == v) {
                    continue;
                }
                const std::size_t lo = static_cast<std::size_t>(std::min(u, v));
                const std::size_t hi = static_cast<std::size_t>(std::max(u, v));
                pairs.insert(IndexPair(lo, hi));
            }
        }
    }

    for (std::set<IndexPair>::const_iterator it = pairs.begin(); it != pairs.end(); ++it) {
        const placement::GraphEdge edge = {it->first, it->second, nail_distance_um(nails[it->first], nails[it->second])};
        graph.edges.push_back(edge);
    }
    return graph;
}

std::vector<PatternString> outline_strings(const std::vector<placement::Nail> &nails, const RegionGeometry &region) {
    std::vector<PatternString> strings;
    const std::vector<std::vector<std::size_t> > cycles = outline_cycles(nails, region);
    for (std::size_t c = 0; c < cycles.size(); ++c) {
        const std::vector<IndexPair> sides = cycle_sides(cycles[c]);
        for (std::size_t s = 0; s < sides.size(); ++s) {
            const placement::Nail &a = nails[sides[s].first];
            const placement::Nail &b = nails[sides[s].second];
            const PatternString string = {a.index, b.index, nail_distance_um(a, b)};
            strings.push_back(string);
        }
    }
    return strings;
}

// ---- the count of refused strings (FR-020) ----

// The declarations of the two counts below. They are to be repeated in vector_pattern.hpp, which this task did not
// edit. A declaration here keeps the definitions below from being undeclared external functions.
std::size_t refused_strings(const placement::Graph &candidates, const StringRules &rules);
std::size_t refused_strings(const placement::Graph &lattice, const std::vector<placement::Nail> &nails,
                            const StringRules &rules);

// The number of candidate strings of hatching parts or of a triangulation mesh that the check of the strings refuses
// for the nails of `candidates` (FR-002, V2, FR-020). It is the `refused` of hatching_strings and of
// triangulation_strings, taken from the same check (string_accepted), so no second rule exists. A candidate with an
// end beyond the node list is left out, not refused.
std::size_t refused_strings(const placement::Graph &candidates, const StringRules &rules) {
    return graph_strings(candidates, rules).refused;
}

// The same count for the edges of a lattice (polygonal_patterns): the edges that lie inside the shape, whose two end
// nails exist, and that the check of the strings refuses. It is the `refused` of lattice_strings. An edge outside the
// shape is not a string of the pattern and is not counted.
std::size_t refused_strings(const placement::Graph &lattice, const std::vector<placement::Nail> &nails,
                            const StringRules &rules) {
    return lattice_strings(lattice, nails, rules).refused;
}

} // namespace path
} // namespace loomora
