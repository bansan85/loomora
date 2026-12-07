// The solid shapes of a picture (spec 010, research R-04): see picture_shapes.hpp.
#include "path/picture_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace loomora {
namespace path {

namespace {

const std::uint8_t kShapeLuma = 128; // an adjusted luma below this is a pixel of a solid shape

// Twice the signed area of a ring, counter-clockwise positive. In double, because only the sign matters.
double twice_area_of(const Polygon &ring) {
    double sum = 0.0;
    for (std::size_t k = 0; k < ring.size(); ++k) {
        const Point &a = ring[k];
        const Point &b = ring[(k + 1) % ring.size()];
        sum += static_cast<double>(a.x) * static_cast<double>(b.y) -
               static_cast<double>(b.x) * static_cast<double>(a.y);
    }
    return sum;
}

// Rounds num / den to the nearest integer, half up, for num >= 0 and den > 0.
std::int64_t round_div(std::int64_t num, std::int64_t den) { return (2 * num + den) / (2 * den); }

// The vertex that the edge from vertex v in direction dir (0 east, 1 north, 2 west, 3 south) ends on.
std::size_t next_vertex(std::size_t v, std::size_t stride, int dir) {
    switch (dir) {
    case 0:
        return v + 1;
    case 1:
        return v + stride;
    case 2:
        return v - 1;
    default:
        return v - stride;
    }
}

} // namespace

// Crossing test of the point (x, y) against a closed ring.
bool inside_ring(const Polygon &ring, double x, double y) {
    const std::size_t n = ring.size();
    if (n < 3)
        return false;
    bool inside = false;
    for (std::size_t i = 0, j = n - 1; i < n; j = i, ++i) {
        const double ax = static_cast<double>(ring[j].x), ay = static_cast<double>(ring[j].y);
        const double bx = static_cast<double>(ring[i].x), by = static_cast<double>(ring[i].y);
        if ((by > y) != (ay > y) && x < (ax - bx) * (y - by) / (ay - by) + bx)
            inside = !inside;
    }
    return inside;
}

// The solid shapes of the picture (research R-04): the dark pixels of the adjusted luma (luma below kShapeLuma,
// row 0 at the bottom, w by h pixels laid over the frame box), as outer rings and holes. The sides between a dark
// pixel and a light one are walked with the dark pixel on the left, so an outer ring is counter-clockwise and a hole
// is clockwise. At a vertex where two dark pixels touch by a corner, the walk turns left first, so such pixels are
// two shapes (4 connectivity). Collinear points are dropped. A hole belongs to the smallest outer ring that holds
// it. The order of the shapes is the order of the lowest, then leftmost, vertex of their rings, so the result is
// deterministic.
std::vector<VectorShape> trace_shapes(const std::vector<std::uint8_t> &luma, std::uint32_t w, std::uint32_t h,
                                      std::int64_t width_um, std::int64_t height_um, std::int64_t origin_x,
                                      std::int64_t origin_y) {
    std::vector<VectorShape> shapes;
    if (w == 0 || h == 0 || luma.size() != static_cast<std::size_t>(w) * h)
        return shapes;
    const std::size_t stride = static_cast<std::size_t>(w) + 1;
    // Bit d of a vertex: an edge leaves it in direction d.
    std::vector<std::uint8_t> sides(stride * (static_cast<std::size_t>(h) + 1), 0);
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            if (luma[y * w + x] >= kShapeLuma)
                continue;
            const bool below = y > 0 && luma[(y - 1) * w + x] < kShapeLuma;
            const bool right = x + 1 < w && luma[y * w + x + 1] < kShapeLuma;
            const bool above = y + 1 < h && luma[(y + 1) * w + x] < kShapeLuma;
            const bool left = x > 0 && luma[y * w + x - 1] < kShapeLuma;
            if (!below)
                sides[y * stride + x] |= 1u << 0;
            if (!right)
                sides[y * stride + x + 1] |= 1u << 1;
            if (!above)
                sides[(y + 1) * stride + x + 1] |= 1u << 2;
            if (!left)
                sides[(y + 1) * stride + x] |= 1u << 3;
        }
    }

    std::vector<std::uint8_t> used(sides.size(), 0);
    std::vector<Polygon> outers, holes;
    std::vector<double> outer_area;
    for (std::size_t v = 0; v < sides.size(); ++v) {
        for (int d = 0; d < 4; ++d) {
            if (((sides[v] >> d) & 1u) == 0 || ((used[v] >> d) & 1u) != 0)
                continue;
            std::vector<std::size_t> vertices;
            std::vector<int> dirs;
            std::size_t cur = v;
            int dir = d;
            for (;;) {
                used[cur] |= static_cast<std::uint8_t>(1u << dir);
                vertices.push_back(cur);
                dirs.push_back(dir);
                const std::size_t nxt = next_vertex(cur, stride, dir);
                const int order[3] = {(dir + 1) % 4, dir, (dir + 3) % 4}; // turn left, go straight, turn right
                int nd = -1;
                for (int k = 0; k < 3; ++k) {
                    if (((sides[nxt] >> order[k]) & 1u) != 0) {
                        nd = order[k];
                        break;
                    }
                }
                if (nd < 0)
                    break;
                cur = nxt;
                dir = nd;
                if ((cur == v && dir == d) || ((used[cur] >> dir) & 1u) != 0)
                    break;
            }
            Polygon ring;
            const std::size_t n = vertices.size();
            for (std::size_t k = 0; k < n; ++k) {
                if (dirs[k] == dirs[(k + n - 1) % n])
                    continue;
                const std::int64_t i = static_cast<std::int64_t>(vertices[k] % stride);
                const std::int64_t j = static_cast<std::int64_t>(vertices[k] / stride);
                Point p;
                p.x = origin_x + round_div(i * width_um, static_cast<std::int64_t>(w));
                p.y = origin_y + round_div(j * height_um, static_cast<std::int64_t>(h));
                ring.push_back(p);
            }
            if (ring.size() < 3)
                continue;
            const double area = twice_area_of(ring);
            if (area > 0.0) {
                outers.push_back(ring);
                outer_area.push_back(area);
            } else if (area < 0.0) {
                holes.push_back(ring);
            }
        }
    }

    shapes.resize(outers.size());
    for (std::size_t k = 0; k < outers.size(); ++k)
        shapes[k].outer = outers[k];
    for (std::size_t k = 0; k < holes.size(); ++k) {
        const Polygon &hole = holes[k];
        // A point of a side of the hole is on no other ring, so the test of the containing outer ring is exact.
        const double px = (static_cast<double>(hole[0].x) + static_cast<double>(hole[1].x)) / 2.0;
        const double py = (static_cast<double>(hole[0].y) + static_cast<double>(hole[1].y)) / 2.0;
        std::size_t best = outers.size();
        for (std::size_t o = 0; o < outers.size(); ++o) {
            if (inside_ring(outers[o], px, py) && (best == outers.size() || outer_area[o] < outer_area[best]))
                best = o;
        }
        if (best < outers.size())
            shapes[best].holes.push_back(hole);
    }
    return shapes;
}

namespace {

const double kNearUm = 1.0; // a point within this distance of a ring is on it (research R-13, K-2)

// Distance from the point (x, y) to the nearest side of a closed ring.
double ring_distance(const Polygon &ring, double x, double y) {
    double best = 1e300;
    const std::size_t n = ring.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Point &a = ring[i];
        const Point &b = ring[(i + 1) % n];
        const double ax = static_cast<double>(a.x), ay = static_cast<double>(a.y);
        const double dx = static_cast<double>(b.x) - ax, dy = static_cast<double>(b.y) - ay;
        const double len2 = dx * dx + dy * dy;
        double t = len2 > 0.0 ? ((x - ax) * dx + (y - ay) * dy) / len2 : 0.0;
        t = std::max(0.0, std::min(1.0, t));
        best = std::min(best, std::hypot(x - (ax + t * dx), y - (ay + t * dy)));
    }
    return best;
}

std::vector<placement::Point> millimetres_of(const Polygon &ring) {
    std::vector<placement::Point> out;
    for (std::size_t k = 0; k < ring.size(); ++k) {
        const placement::Point p = {static_cast<double>(ring[k].x) / 1000.0, static_cast<double>(ring[k].y) / 1000.0};
        out.push_back(p);
    }
    return out;
}

} // namespace

std::size_t shape_holding(const std::vector<VectorShape> &shapes, double x, double y) {
    for (std::size_t k = 0; k < shapes.size(); ++k) {
        const VectorShape &shape = shapes[k];
        if (!inside_ring(shape.outer, x, y) && ring_distance(shape.outer, x, y) > kNearUm)
            continue;
        bool in_hole = false;
        for (std::size_t h = 0; h < shape.holes.size() && !in_hole; ++h)
            in_hole = inside_ring(shape.holes[h], x, y) && ring_distance(shape.holes[h], x, y) > kNearUm;
        if (!in_hole)
            return k;
    }
    return shapes.size();
}

placement::SolidShape solid_picture_of(const std::vector<VectorShape> &shapes) {
    placement::SolidShape solid;
    for (std::size_t s = 0; s < shapes.size(); ++s) {
        solid.outers.push_back(millimetres_of(shapes[s].outer));
        for (std::size_t h = 0; h < shapes[s].holes.size(); ++h)
            solid.holes.push_back(millimetres_of(shapes[s].holes[h]));
    }
    return solid;
}

} // namespace path
} // namespace loomora
