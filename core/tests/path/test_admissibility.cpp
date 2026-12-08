// Admissibility of the path module (spec 006, FR-002, SC-002) against a brute-force reference.
//
// The reference is written in this file from research D4 and D6 and requirements 6.2 and 6.3: double arithmetic
// with the 1 um margin of research D3, and no call into the module. The file fails to link until
// path/admissibility.cpp exists (T040).
//
// Windings: kClockwise when the nail lies on the right of the travel direction, kCounterClockwise when it lies
// on the left (requirements 6.3). Reading a segment from its other end swaps the two nails and reverses both
// windings, because the nails then lie on the other side of the travel direction. The symmetry is therefore
// checked as admissible(i, r_i, j, r_j) == admissible(j, !r_j, i, !r_i). Without the reversal the two external
// tangents would have to be equally admissible, which the geometry does not give.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include "path/admissibility.hpp"

namespace {

using loomora::path::AdmissibilityInput;
using loomora::path::AdmissibilityTable;
using loomora::path::NailGeometry;
using loomora::path::Point;
using loomora::path::Rotation;
using loomora::path::kClockwise;
using loomora::path::kCounterClockwise;
using loomora::path::widened_tangent;

const std::uint32_t kSeed = 20261125u;
const double kMarginUm = 1.0;    // research D6: safety margin of every predicate
const double kRoundingUm = 1.0;  // tolerance on the whole-micrometre vertices of the offset

// ---- random numbers: the mt19937 output is fixed by the standard, the distributions are not ----

std::int64_t draw(std::mt19937 &rng, std::int64_t lo, std::int64_t hi) {
    const std::uint64_t range = static_cast<std::uint64_t>(hi - lo + 1);
    return lo + static_cast<std::int64_t>(rng() % range);
}

double unit(std::mt19937 &rng) { return static_cast<double>(rng()) / 4294967296.0; }

// ---- plane geometry in double (reference only) ----

struct V2 {
    double x;
    double y;
};

V2 operator+(V2 a, V2 b) {
    V2 r = {a.x + b.x, a.y + b.y};
    return r;
}

V2 operator-(V2 a, V2 b) {
    V2 r = {a.x - b.x, a.y - b.y};
    return r;
}

V2 operator*(double k, V2 a) {
    V2 r = {k * a.x, k * a.y};
    return r;
}

V2 operator/(V2 a, double k) {
    V2 r = {a.x / k, a.y / k};
    return r;
}

double dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }

double cross(V2 a, V2 b) { return a.x * b.y - a.y * b.x; }

double norm(V2 a) { return std::sqrt(dot(a, a)); }

V2 to_v2(const Point &p) {
    V2 r = {static_cast<double>(p.x), static_cast<double>(p.y)};
    return r;
}

Point point(std::int64_t x, std::int64_t y) {
    Point p = {x, y};
    return p;
}

// Distance from p to the closed segment ab.
double distance_to_segment(V2 p, V2 a, V2 b) {
    const V2 ab = b - a;
    const double len2 = dot(ab, ab);
    double t = len2 > 0.0 ? dot(p - a, ab) / len2 : 0.0;
    t = std::min(1.0, std::max(0.0, t));
    return norm(p - (a + t * ab));
}

// The tangent of the traversal circle 1 -> circle 2 with winding w1 at circle 1 and w2 at circle 2 (requirements
// 6.2 and 6.3). The string leaves circle 1 at leave and reaches circle 2 at reach.
struct Tangent {
    V2 leave;
    V2 reach;
};

// Common tangent lines are parametrised by a unit normal n with n . c1 - c = s1 r1 and n . c2 - c = s2 r2, where
// s1, s2 are +1 or -1 (the side of each circle). With the travel direction u = (reach - leave) / |reach - leave|,
// circle 1 lies on the right of u when s1 * sign(cross(u, n)) is negative, and likewise for circle 2.
bool find_tangent(V2 c1, double r1, Rotation w1, V2 c2, double r2, Rotation w2, Tangent &out) {
    const V2 d = c2 - c1;
    const double dist = norm(d);
    if (!(dist > 0.0)) return false;
    const V2 dh = d / dist;
    const V2 dp = {-dh.y, dh.x};
    const double signs[2] = {1.0, -1.0};
    for (int a = 0; a < 2; ++a) {
        for (int b = 0; b < 2; ++b) {
            for (int c = 0; c < 2; ++c) {
                const double s1 = signs[a];
                const double s2 = signs[b];
                const double beta = signs[c];
                const double k = s2 * r2 - s1 * r1;  // n . (c2 - c1)
                if (!(std::fabs(k) < dist)) continue;
                const double alpha = k / dist;
                const V2 n = alpha * dh + (beta * std::sqrt(1.0 - alpha * alpha)) * dp;
                const V2 leave = c1 - (s1 * r1) * n;
                const V2 reach = c2 - (s2 * r2) * n;
                const V2 seg = reach - leave;
                const double len = norm(seg);
                if (!(len > 0.0)) continue;
                const V2 u = seg / len;
                const double side = cross(u, n) < 0.0 ? -1.0 : 1.0;
                const bool right1 = s1 * side < 0.0;
                const bool right2 = s2 * side < 0.0;
                if ((w1 == kClockwise) == right1 && (w2 == kClockwise) == right2) {
                    out.leave = leave;
                    out.reach = reach;
                    return true;
                }
            }
        }
    }
    return false;
}

// The widened tangent of research D6: the rectangle of half-width w on both sides of the segment, with butt
// ends (an open path with butt ends).
struct Band {
    V2 origin;
    V2 along;
    V2 across;
    double length;
    double half_width;
};

Band make_band(V2 leave, V2 reach, double half_width) {
    Band b;
    const V2 seg = reach - leave;
    b.origin = leave;
    b.length = norm(seg);
    b.along = seg / b.length;
    const V2 across = {-b.along.y, b.along.x};
    b.across = across;
    b.half_width = half_width;
    return b;
}

// Corners in order: origin + w across, origin + L along + w across, origin + L along - w across, origin - w across.
V2 band_corner(const Band &b, int k) {
    const double s = (k == 0 || k == 1) ? b.half_width : -b.half_width;
    const double t = (k == 1 || k == 2) ? b.length : 0.0;
    return b.origin + t * b.along + s * b.across;
}

bool band_contains(const Band &b, V2 x) {
    const V2 r = x - b.origin;
    const double along = dot(r, b.along);
    const double across = dot(r, b.across);
    return along >= 0.0 && along <= b.length && std::fabs(across) <= b.half_width;
}

bool in_box(V2 a, V2 b, V2 p) {
    return std::min(a.x, b.x) <= p.x && p.x <= std::max(a.x, b.x) && std::min(a.y, b.y) <= p.y &&
           p.y <= std::max(a.y, b.y);
}

double orient(V2 a, V2 b, V2 c) { return cross(b - a, c - a); }

// The closed segments pq and rs meet (touching counts).
bool segments_meet(V2 p, V2 q, V2 r, V2 s) {
    const double d1 = orient(r, s, p);
    const double d2 = orient(r, s, q);
    const double d3 = orient(p, q, r);
    const double d4 = orient(p, q, s);
    if (((d1 > 0.0 && d2 < 0.0) || (d1 < 0.0 && d2 > 0.0)) &&
        ((d3 > 0.0 && d4 < 0.0) || (d3 < 0.0 && d4 > 0.0)))
        return true;
    return (d1 == 0.0 && in_box(r, s, p)) || (d2 == 0.0 && in_box(r, s, q)) ||
           (d3 == 0.0 && in_box(p, q, r)) || (d4 == 0.0 && in_box(p, q, s));
}

bool band_meets_segment(const Band &b, V2 p, V2 q) {
    if (band_contains(b, p) || band_contains(b, q)) return true;
    for (int k = 0; k < 4; ++k) {
        if (segments_meet(p, q, band_corner(b, k), band_corner(b, (k + 1) % 4))) return true;
    }
    return false;
}

// Even-odd rule on a closed polygon.
bool inside_polygon(V2 p, const std::vector<Point> &poly) {
    bool inside = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const V2 a = to_v2(poly[i]);
        const V2 b = to_v2(poly[j]);
        if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y)) inside = !inside;
    }
    return inside;
}

bool polygon_meets_band(const std::vector<Point> &poly, const Band &b) {
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const std::size_t j = (i + 1) % poly.size();
        if (band_meets_segment(b, to_v2(poly[i]), to_v2(poly[j]))) return true;
    }
    return false;
}

// Research D6: the widened tangent lies inside the outline and crosses no exclusion. The band is connected and
// does not meet any boundary, so one interior point decides; the midpoint of the tangent is one.
bool region_admits(const loomora::path::RegionGeometry &region, V2 leave, V2 reach, double half_width) {
    const Band band = make_band(leave, reach, half_width);
    const V2 mid = 0.5 * (leave + reach);
    if (!inside_polygon(mid, region.outline) || polygon_meets_band(region.outline, band)) return false;
    for (std::size_t k = 0; k < region.exclusions.size(); ++k) {
        const std::vector<Point> &ex = region.exclusions[k];
        if (inside_polygon(mid, ex) || polygon_meets_band(ex, band)) return false;
    }
    return true;
}

// Brute-force admissibility of the segment (i, ri) -> (j, rj), research D6 with the 1 um margin.
bool reference_admissible(const AdmissibilityInput &in, std::size_t i, Rotation ri, std::size_t j, Rotation rj) {
    const NailGeometry &a = in.nails[i];
    const NailGeometry &b = in.nails[j];
    const double e = static_cast<double>(in.string_diameter);
    const V2 ca = to_v2(a.centre);
    const V2 cb = to_v2(b.centre);
    if (norm(cb - ca) < static_cast<double>(in.min_step)) return false;
    Tangent t;
    if (!find_tangent(ca, static_cast<double>(a.radius) + e / 2.0, ri, cb, static_cast<double>(b.radius) + e / 2.0,
                      rj, t))
        return false;
    if (!region_admits(in.region, t.leave, t.reach, e / 2.0 + kMarginUm)) return false;
    for (std::size_t k = 0; k < in.nails.size(); ++k) {
        if (k == i || k == j) continue;
        const NailGeometry &c = in.nails[k];
        const double limit = static_cast<double>(c.radius) + e / 2.0 + kMarginUm;
        if (distance_to_segment(to_v2(c.centre), t.leave, t.reach) < limit) return false;
    }
    return true;
}

// ---- layouts ----

std::vector<Point> rectangle(std::int64_t x0, std::int64_t y0, std::int64_t x1, std::int64_t y1) {
    std::vector<Point> r;
    r.push_back(point(x0, y0));
    r.push_back(point(x1, y0));
    r.push_back(point(x1, y1));
    r.push_back(point(x0, y1));
    return r;
}

// A convex octagon with whole-micrometre vertices.
std::vector<Point> octagon(std::int64_t w, std::int64_t h) {
    const std::int64_t x1 = w / 3;
    const std::int64_t x2 = 2 * w / 3;
    const std::int64_t y1 = h / 3;
    const std::int64_t y2 = 2 * h / 3;
    std::vector<Point> r;
    r.push_back(point(x1, 0));
    r.push_back(point(x2, 0));
    r.push_back(point(w, y1));
    r.push_back(point(w, y2));
    r.push_back(point(x2, h));
    r.push_back(point(x1, h));
    r.push_back(point(0, y2));
    r.push_back(point(0, y1));
    return r;
}

NailGeometry nail(std::int64_t x, std::int64_t y, std::int64_t radius) {
    NailGeometry n = NailGeometry();
    n.centre = point(x, y);
    n.radius = radius;
    return n;
}

bool too_close(const std::vector<NailGeometry> &nails, const NailGeometry &candidate) {
    for (std::size_t k = 0; k < nails.size(); ++k) {
        const std::int64_t dx = nails[k].centre.x - candidate.centre.x;
        const std::int64_t dy = nails[k].centre.y - candidate.centre.y;
        if (dx * dx + dy * dy < 500 * 500) return true;
    }
    return false;
}

// A random small layout: a rectangle or an octagon, up to two rectangular exclusions, three to seven nails with
// centres at least 500 um apart, string diameter and minimum step. All lengths in micrometres.
AdmissibilityInput random_layout(std::mt19937 &rng) {
    AdmissibilityInput in;
    const std::int64_t w = draw(rng, 24000, 40000);
    const std::int64_t h = draw(rng, 24000, 40000);
    if (draw(rng, 0, 1) == 0) {
        in.region.outline = rectangle(0, 0, w, h);
    } else {
        in.region.outline = octagon(w, h);
    }
    const std::int64_t exclusions = draw(rng, 0, 2);
    for (std::int64_t k = 0; k < exclusions; ++k) {
        const std::int64_t x = draw(rng, w / 5, 3 * w / 5);
        const std::int64_t y = draw(rng, h / 5, 3 * h / 5);
        const std::int64_t dx = draw(rng, 1500, 5000);
        const std::int64_t dy = draw(rng, 1500, 5000);
        in.region.exclusions.push_back(rectangle(x, y, x + dx, y + dy));
    }
    const std::int64_t count = draw(rng, 3, 7);
    while (static_cast<std::int64_t>(in.nails.size()) < count) {
        const std::int64_t x = draw(rng, w / 6, 5 * w / 6);
        const std::int64_t y = draw(rng, h / 6, 5 * h / 6);
        const std::int64_t radius = draw(rng, 600, 1000);
        const NailGeometry candidate = nail(x, y, radius);
        if (!too_close(in.nails, candidate)) in.nails.push_back(candidate);
    }
    in.string_diameter = draw(rng, 300, 900);
    in.min_step = draw(rng, 800, 3000);
    return in;
}

// Two nails of radius 1000 um on the x axis, at 0 and at distance, in a large square outline.
AdmissibilityInput pair_layout(std::int64_t distance, std::int64_t min_step, std::int64_t e) {
    AdmissibilityInput in;
    in.region.outline = rectangle(-30000, -30000, 50000, 50000);
    in.nails.push_back(nail(0, 0, 1000));
    in.nails.push_back(nail(distance, 0, 1000));
    in.string_diameter = e;
    in.min_step = min_step;
    return in;
}

void build_all(AdmissibilityTable &table, std::size_t chunk) {
    std::size_t rounds = 0;
    while (!table.build_step(chunk)) {
        REQUIRE(++rounds < 1000000);
    }
    REQUIRE(table.complete());
}

bool any_admitted(const AdmissibilityTable &table, std::size_t i, std::size_t j) {
    for (int ri = 0; ri < 2; ++ri) {
        for (int rj = 0; rj < 2; ++rj) {
            if (table.admissible(i, static_cast<Rotation>(ri), j, static_cast<Rotation>(rj))) return true;
        }
    }
    return false;
}

Rotation flip(Rotation w) { return w == kClockwise ? kCounterClockwise : kClockwise; }

// ---- GPU export: bit ((i * 2 + ri) * N + j) * 2 + rj, least significant bit first in each 32-bit word ----

std::size_t gpu_bit(std::size_t n, std::size_t i, std::size_t ri, std::size_t j, std::size_t rj) {
    return ((i * 2 + ri) * n + j) * 2 + rj;
}

bool word_bit(const std::vector<std::uint32_t> &words, std::size_t bit) {
    return ((words[bit / 32] >> (bit % 32)) & 1u) != 0u;
}

// The number of words for the 4 N^2 bits, rounded up.
std::size_t gpu_word_count(std::size_t n) { return (4 * n * n + 31) / 32; }

// n nails of radius 1000 um on the x axis, 5000 um apart, in a large square outline. n may be 0 or 1.
AdmissibilityInput row_layout(std::size_t n) {
    AdmissibilityInput in;
    in.region.outline = rectangle(-20000, -20000, 60000, 60000);
    for (std::size_t k = 0; k < n; ++k) in.nails.push_back(nail(5000 * static_cast<std::int64_t>(k), 0, 1000));
    in.string_diameter = 400;
    in.min_step = 2000;
    return in;
}

} // namespace

TEST_CASE("admissibility: random small layouts match the brute-force reference", "[path][admissibility]") {
    std::mt19937 rng(kSeed);
    std::size_t admitted = 0;
    std::size_t refused = 0;
    for (int layout = 0; layout < 60; ++layout) {
        const AdmissibilityInput in = random_layout(rng);
        AdmissibilityTable table(in);
        build_all(table, 16);
        const std::size_t n = in.nails.size();
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                if (i == j) continue;
                for (int ri = 0; ri < 2; ++ri) {
                    for (int rj = 0; rj < 2; ++rj) {
                        const Rotation wi = static_cast<Rotation>(ri);
                        const Rotation wj = static_cast<Rotation>(rj);
                        const bool expected = reference_admissible(in, i, wi, j, wj);
                        INFO("layout " << layout << ", segment (" << i << ", " << ri << ") -> (" << j << ", " << rj
                                       << ")");
                        REQUIRE(table.admissible(i, wi, j, wj) == expected);
                        if (expected) {
                            ++admitted;
                        } else {
                            ++refused;
                        }
                    }
                }
            }
        }
    }
    // The layouts exercise both outcomes, so the comparison is not vacuous.
    REQUIRE(admitted > 0);
    REQUIRE(refused > 0);
}

TEST_CASE("admissibility: a chunked build gives the table of a single step", "[path][admissibility]") {
    std::mt19937 rng(kSeed + 1);
    for (int layout = 0; layout < 10; ++layout) {
        const AdmissibilityInput in = random_layout(rng);
        AdmissibilityTable whole(in);
        REQUIRE(whole.build_step(1000000));
        AdmissibilityTable chunked(in);
        build_all(chunked, 1);
        const std::size_t n = in.nails.size();
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                if (i == j) continue;
                for (int ri = 0; ri < 2; ++ri) {
                    for (int rj = 0; rj < 2; ++rj) {
                        const Rotation wi = static_cast<Rotation>(ri);
                        const Rotation wj = static_cast<Rotation>(rj);
                        INFO("layout " << layout << ", segment (" << i << ", " << ri << ") -> (" << j << ", " << rj
                                       << ")");
                        REQUIRE(whole.admissible(i, wi, j, wj) == chunked.admissible(i, wi, j, wj));
                    }
                }
            }
        }
    }
}

TEST_CASE("admissibility: the widened tangent is the Clipper2 offset by e/2 + 1 um", "[path][admissibility]") {
    std::mt19937 rng(kSeed + 2);
    std::size_t checked = 0;
    for (int trial = 0; trial < 200; ++trial) {
        const std::int64_t ax = draw(rng, -20000, 20000);
        const std::int64_t ay = draw(rng, -20000, 20000);
        const std::int64_t bx = draw(rng, -20000, 20000);
        const std::int64_t by = draw(rng, -20000, 20000);
        const Point a = point(ax, ay);
        const Point b = point(bx, by);
        if (norm(to_v2(b) - to_v2(a)) < 500.0) continue;
        const double e = static_cast<double>(draw(rng, 300, 900));
        const double w = e / 2.0 + kMarginUm;
        INFO("trial " << trial << ", offset " << w);

        const std::vector<Point> poly = widened_tangent(a, b, w);
        REQUIRE(poly.size() >= 4);
        const Band band = make_band(to_v2(a), to_v2(b), w);

        // Every corner of the band is a vertex of the offset, and every vertex is a corner, within 1 um.
        for (int k = 0; k < 4; ++k) {
            bool matched = false;
            for (std::size_t v = 0; v < poly.size(); ++v) {
                if (norm(to_v2(poly[v]) - band_corner(band, k)) <= kRoundingUm) matched = true;
            }
            REQUIRE(matched);
        }
        for (std::size_t v = 0; v < poly.size(); ++v) {
            bool near_corner = false;
            for (int k = 0; k < 4; ++k) {
                if (norm(to_v2(poly[v]) - band_corner(band, k)) <= kRoundingUm) near_corner = true;
            }
            REQUIRE(near_corner);
        }

        // Sample points around the band, in its own coordinates. Points within 2 um of the boundary are skipped
        // (the offset is rounded to whole micrometres).
        for (int s = 0; s < 300; ++s) {
            const double along = -5.0 + (band.length + 10.0) * unit(rng);
            const double across = -(w + 5.0) + (2.0 * w + 10.0) * unit(rng);
            const V2 x = band.origin + along * band.along + across * band.across;
            const bool clear_inside = along >= 2.0 && along <= band.length - 2.0 && std::fabs(across) <= w - 2.0;
            const bool clear_outside =
                along <= -2.0 || along >= band.length + 2.0 || std::fabs(across) >= w + 2.0;
            if (!clear_inside && !clear_outside) continue;
            ++checked;
            REQUIRE(inside_polygon(x, poly) == clear_inside);
        }
    }
    REQUIRE(checked > 1000);
}

TEST_CASE("admissibility: reading a segment from its other end gives the same admissibility",
          "[path][admissibility]") {
    std::mt19937 rng(kSeed + 3);
    for (int layout = 0; layout < 30; ++layout) {
        const AdmissibilityInput in = random_layout(rng);
        AdmissibilityTable table(in);
        build_all(table, 8);
        const std::size_t n = in.nails.size();
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                if (i == j) continue;
                for (int ri = 0; ri < 2; ++ri) {
                    for (int rj = 0; rj < 2; ++rj) {
                        const Rotation wi = static_cast<Rotation>(ri);
                        const Rotation wj = static_cast<Rotation>(rj);
                        INFO("layout " << layout << ", segment (" << i << ", " << ri << ") -> (" << j << ", " << rj
                                       << ")");
                        REQUIRE(table.admissible(i, wi, j, wj) == table.admissible(j, flip(wj), i, flip(wi)));
                    }
                }
            }
        }
    }
}

TEST_CASE("admissibility: a nail within its radius plus e/2 of the segment blocks it", "[path][admissibility]") {
    // External tangents at y = +1200 and y = -1200 um (radius 1000 + e/2 with e = 400 um).
    const AdmissibilityInput open = pair_layout(20000, 2000, 400);
    {
        AdmissibilityTable table(open);
        build_all(table, 16);
        REQUIRE(table.admissible(0, kClockwise, 1, kClockwise));
        REQUIRE(table.admissible(0, kCounterClockwise, 1, kCounterClockwise));
    }
    // A nail on the axis is 1200 um from both external tangents and sits on the internal ones: all blocked.
    {
        AdmissibilityInput on_axis = open;
        on_axis.nails.push_back(nail(10000, 0, 1000));
        AdmissibilityTable table(on_axis);
        build_all(table, 16);
        REQUIRE(!any_admitted(table, 0, 1));
        REQUIRE(!any_admitted(table, 1, 0));
    }
    // A nail 1000 um from the upper tangent (blocked, 1000 < 1201) and 3400 um from the lower one: exactly one
    // of the two external segments survives.
    {
        AdmissibilityInput beside = open;
        beside.nails.push_back(nail(10000, 2200, 1000));
        AdmissibilityTable table(beside);
        build_all(table, 16);
        const bool clockwise = table.admissible(0, kClockwise, 1, kClockwise);
        const bool counter = table.admissible(0, kCounterClockwise, 1, kCounterClockwise);
        REQUIRE(clockwise != counter);
    }
    // A nail 1300 um from the upper tangent is outside the widening (1200 + 1 um): both survive again.
    {
        AdmissibilityInput clear = open;
        clear.nails.push_back(nail(10000, 2500, 1000));
        AdmissibilityTable table(clear);
        build_all(table, 16);
        REQUIRE(table.admissible(0, kClockwise, 1, kClockwise));
        REQUIRE(table.admissible(0, kCounterClockwise, 1, kCounterClockwise));
    }
}

TEST_CASE("admissibility: an exclusion crossed by the widened tangent blocks it", "[path][admissibility]") {
    AdmissibilityInput in = pair_layout(20000, 2000, 400);
    // The exclusion covers y in [900, 1500] over the middle of the segment: it crosses the upper external
    // tangent (band y in [999, 1401]) and not the lower one.
    in.region.exclusions.push_back(rectangle(9000, 900, 11000, 1500));
    {
        AdmissibilityTable table(in);
        build_all(table, 16);
        const bool clockwise = table.admissible(0, kClockwise, 1, kClockwise);
        const bool counter = table.admissible(0, kCounterClockwise, 1, kCounterClockwise);
        REQUIRE(clockwise != counter);
    }
    // An exclusion far from both tangents blocks nothing.
    in.region.exclusions.back() = rectangle(9000, 3000, 11000, 4000);
    {
        AdmissibilityTable table(in);
        build_all(table, 16);
        REQUIRE(table.admissible(0, kClockwise, 1, kClockwise));
        REQUIRE(table.admissible(0, kCounterClockwise, 1, kCounterClockwise));
    }
}

TEST_CASE("admissibility: a segment shorter than the minimum step is refused", "[path][admissibility]") {
    // Centres 1500 um apart with a minimum step of 2000 um: refused in both directions, whatever the windings.
    const AdmissibilityInput short_pair = pair_layout(1500, 2000, 400);
    AdmissibilityTable table(short_pair);
    build_all(table, 16);
    REQUIRE(!any_admitted(table, 0, 1));
    REQUIRE(!any_admitted(table, 1, 0));
    // Exactly the minimum step is allowed ("at least"): the external segments are admissible.
    const AdmissibilityInput at_step = pair_layout(2000, 2000, 400);
    AdmissibilityTable exact(at_step);
    build_all(exact, 16);
    REQUIRE(exact.admissible(0, kClockwise, 1, kClockwise));
    REQUIRE(exact.admissible(0, kCounterClockwise, 1, kCounterClockwise));
}

TEST_CASE("admissibility: no internal tangent when the centres are too close", "[path][admissibility]") {
    // Radius 1000 um and e = 400 um: the effective radii are 1200 um, so an internal tangent needs a centre
    // distance above 2400 um.
    const AdmissibilityInput crowded = pair_layout(2000, 1000, 400);
    AdmissibilityTable tight(crowded);
    build_all(tight, 16);
    REQUIRE(!tight.admissible(0, kClockwise, 1, kCounterClockwise));
    REQUIRE(!tight.admissible(0, kCounterClockwise, 1, kClockwise));
    REQUIRE(!tight.admissible(1, kClockwise, 0, kCounterClockwise));
    REQUIRE(!tight.admissible(1, kCounterClockwise, 0, kClockwise));
    REQUIRE(tight.admissible(0, kClockwise, 1, kClockwise));
    REQUIRE(tight.admissible(0, kCounterClockwise, 1, kCounterClockwise));
    // At 3000 um the internal tangents exist and are admissible.
    const AdmissibilityInput distant = pair_layout(3000, 1000, 400);
    AdmissibilityTable apart(distant);
    build_all(apart, 16);
    REQUIRE(apart.admissible(0, kClockwise, 1, kCounterClockwise));
    REQUIRE(apart.admissible(0, kCounterClockwise, 1, kClockwise));
}

TEST_CASE("admissibility export: each bit is admissible at its GPU index", "[path][admissibility][export]") {
    std::mt19937 rng(kSeed + 4);
    std::size_t admitted = 0;
    for (int layout = 0; layout < 20; ++layout) {
        const AdmissibilityInput in = random_layout(rng);
        AdmissibilityTable table(in);
        build_all(table, 16);
        const std::size_t n = in.nails.size();
        const std::vector<std::uint32_t> words = table.export_bits();
        REQUIRE(words.size() == gpu_word_count(n));
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t ri = 0; ri < 2; ++ri) {
                for (std::size_t j = 0; j < n; ++j) {
                    for (std::size_t rj = 0; rj < 2; ++rj) {
                        const Rotation wi = static_cast<Rotation>(ri);
                        const Rotation wj = static_cast<Rotation>(rj);
                        const bool expected = table.admissible(i, wi, j, wj);
                        INFO("layout " << layout << ", segment (" << i << ", " << ri << ") -> (" << j << ", " << rj
                                       << ")");
                        REQUIRE(word_bit(words, gpu_bit(n, i, ri, j, rj)) == expected);
                        if (expected) ++admitted;
                    }
                }
            }
        }
    }
    // Some bits are set, so the comparison is not vacuous.
    REQUIRE(admitted > 0);
}

TEST_CASE("admissibility export: the word count rounds 4 N^2 bits up", "[path][admissibility][export]") {
    // N = 2 gives 16 bits and N = 3 gives 36 bits, neither a multiple of 32. N = 4 gives exactly 64 bits.
    struct Case {
        std::size_t nails;
        std::size_t words;
    };
    const Case cases[] = {{0, 0}, {1, 1}, {2, 1}, {3, 2}, {4, 2}, {5, 4}};
    for (std::size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c) {
        INFO("nails " << cases[c].nails);
        AdmissibilityTable table(row_layout(cases[c].nails));
        build_all(table, 16);
        const std::vector<std::uint32_t> words = table.export_bits();
        REQUIRE(words.size() == cases[c].words);
        // The bits past 4 N^2 are not used and stay clear.
        for (std::size_t bit = 4 * cases[c].nails * cases[c].nails; bit < 32 * words.size(); ++bit)
            REQUIRE(!word_bit(words, bit));
    }
}

TEST_CASE("admissibility export: export leaves the table and its build unchanged", "[path][admissibility][export]") {
    std::mt19937 rng(kSeed + 5);
    for (int layout = 0; layout < 10; ++layout) {
        // Three to seven nails, so the build takes several steps of one pair each.
        const AdmissibilityInput in = random_layout(rng);
        AdmissibilityTable plain(in);
        build_all(plain, 1);

        AdmissibilityTable exported(in);
        // The word count does not depend on the progress of the build.
        REQUIRE(exported.export_bits().size() == plain.export_bits().size());
        REQUIRE(!exported.build_step(1));
        REQUIRE(!exported.complete());
        // A second export in the middle of the build gives the same words.
        const std::vector<std::uint32_t> middle = exported.export_bits();
        REQUIRE(exported.export_bits() == middle);
        // The build goes on from where it stopped and ends with the table of the plain build.
        build_all(exported, 1);
        REQUIRE(exported.export_bits() == plain.export_bits());
    }
}
