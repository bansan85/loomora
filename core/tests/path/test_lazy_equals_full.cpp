// Lazy greedy selection (spec 006, FR-014) against a full-scan oracle, on 200 random small instances with a
// fixed seed.
//
// The oracle is written in this file from research D1, D4, D5 and D7 and the stop order of data-model.md. It
// does not call the module, except for the admissibility table, which test_admissibility.cpp checks on its own.
// Conventions that the rules leave open are fixed here: the first segment has no winding arc (the string starts
// at its departure point); the coverage of a segment uses its tangent points rounded to whole micrometres
// (research D3); the string budget is checked on the tangent length plus the arc of each candidate; the gain sums
// the masked pixels only. The file fails to link until path/greedy.cpp exists (T044).
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include "path/canvas.hpp"
#include "path/fixed_math.hpp"
#include "path/greedy.hpp"

namespace {

using loomora::path::exp_neg_q32;
using loomora::path::layer_coefficient_q32;
using loomora::path::layer_transparency;
using loomora::path::layer_transparency_q32;
using loomora::path::luma_layers_q8;
using loomora::path::max_layers_q8;
using loomora::path::AdmissibilityInput;
using loomora::path::AdmissibilityTable;
using loomora::path::GreedyInput;
using loomora::path::GreedyResult;
using loomora::path::GreedyStep;
using loomora::path::NailGeometry;
using loomora::path::Point;
using loomora::path::StepKind;
using loomora::path::StopReason;
using loomora::path::Rotation;
using loomora::path::kClockwise;
using loomora::path::kCounterClockwise;
using loomora::path::kStepSegment;
using loomora::path::kStepStart;
using loomora::path::kStopErrorThreshold;
using loomora::path::kStopLengthLimit;
using loomora::path::kStopLineLimit;
using loomora::path::kStopNoImprovement;
using loomora::path::run_greedy;

const std::uint32_t kSeed = 20261125u;
const std::size_t kInstances = 200;
const std::int64_t kPixelUm = 200;  // even: every pixel centre is a whole micrometre
const std::int64_t kOne = 65536;    // Q16 1.0
const std::int64_t kLayer = 256;    // one string layer, Q8 units
const std::int64_t kNoBudget = 1000000000;
const double kTwoPi = 6.283185307179586;

// ---- random numbers: the mt19937 output is fixed by the standard, the distributions are not ----

std::int64_t draw(std::mt19937 &rng, std::int64_t lo, std::int64_t hi) {
    const std::uint64_t range = static_cast<std::uint64_t>(hi - lo + 1);
    return lo + static_cast<std::int64_t>(rng() % range);
}

// ---- plane geometry in double (oracle only) ----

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

// The tangent of the traversal circle 1 -> circle 2 with winding w1 at circle 1 and w2 at circle 2 (requirements
// 6.2 and 6.3): the string leaves circle 1 at leave and reaches circle 2 at reach. A clockwise nail lies on the
// right of the travel direction.
struct Tangent {
    V2 leave;
    V2 reach;
};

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
                const double k = s2 * r2 - s1 * r1;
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

// Whole micrometres, half away from zero (research D3).
std::int64_t round_um(double v) {
    return static_cast<std::int64_t>(v < 0.0 ? -std::floor(-v + 0.5) : std::floor(v + 0.5));
}

// ---- exact integer geometry of the canvas (oracle only) ----

// Even-odd test of a whole-micrometre point against a closed polygon, in integers.
bool inside_exact(const Point &c, const std::vector<Point> &poly) {
    bool inside = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Point &a = poly[i];
        const Point &b = poly[j];
        if ((a.y > c.y) != (b.y > c.y)) {
            // c.x < a.x + (c.y - a.y) (b.x - a.x) / (b.y - a.y), multiplied by (b.y - a.y) with its sign.
            const std::int64_t den = b.y - a.y;
            const std::int64_t num = (c.y - a.y) * (b.x - a.x);
            const std::int64_t lhs = (c.x - a.x) * den;
            if (den > 0 ? lhs < num : lhs > num) inside = !inside;
        }
    }
    return inside;
}

// The pixel centre c lies within e/2 (inclusive) of the segment ab. Integer arithmetic only; the coordinates
// stay within a few millimetres of the frame, so every product fits in 64 bits.
bool covered_exact(const Point &c, const Point &a, const Point &b, std::int64_t e) {
    const std::int64_t dx = b.x - a.x;
    const std::int64_t dy = b.y - a.y;
    const std::int64_t len2 = dx * dx + dy * dy;
    const std::int64_t px = c.x - a.x;
    const std::int64_t py = c.y - a.y;
    const std::int64_t t = px * dx + py * dy;
    const std::int64_t e2 = e * e;
    if (t <= 0) return 4 * (px * px + py * py) <= e2;
    if (t >= len2) {
        const std::int64_t qx = c.x - b.x;
        const std::int64_t qy = c.y - b.y;
        return 4 * (qx * qx + qy * qy) <= e2;
    }
    const std::int64_t cr = px * dy - py * dx;
    return 4 * cr * cr <= e2 * len2;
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

// A random small instance: a canvas of 30 to 50 pixels a side (200 um pixels), a rectangle or an octagon outline,
// at most one exclusion, three to six nails, a random target (layer counts of random lumas), transparency, start nail,
// line limit, string budget (sometimes none) and error threshold.
struct Instance {
    AdmissibilityInput layout;
    std::int64_t width;
    std::int64_t height;
    std::vector<std::int64_t> target;  // string layers of each pixel, Q8 (1 layer = 256), row by row
    double transparency;               // a of one layer, at most 0.999 (layer_transparency)
    std::size_t start;
    std::size_t max_lines;
    std::int64_t max_length;             // micrometres
    double threshold;                    // percent
};

Instance random_instance(std::mt19937 &rng) {
    Instance s;
    s.width = draw(rng, 30, 50);
    s.height = draw(rng, 30, 50);
    const std::int64_t w = s.width * kPixelUm;
    const std::int64_t h = s.height * kPixelUm;
    if (draw(rng, 0, 1) == 0) {
        s.layout.region.outline = rectangle(0, 0, w, h);
    } else {
        s.layout.region.outline = octagon(w, h);
    }
    if (draw(rng, 0, 1) == 0) {
        const std::int64_t x = draw(rng, w / 5, 3 * w / 5);
        const std::int64_t y = draw(rng, h / 5, 3 * h / 5);
        const std::int64_t dx = draw(rng, 1000, 3000);
        const std::int64_t dy = draw(rng, 1000, 3000);
        s.layout.region.exclusions.push_back(rectangle(x, y, x + dx, y + dy));
    }
    const std::int64_t count = draw(rng, 3, 6);
    while (static_cast<std::int64_t>(s.layout.nails.size()) < count) {
        const std::int64_t x = draw(rng, w / 6, 5 * w / 6);
        const std::int64_t y = draw(rng, h / 6, 5 * h / 6);
        const std::int64_t radius = draw(rng, 500, 900);
        const NailGeometry candidate = nail(x, y, radius);
        if (!too_close(s.layout.nails, candidate)) s.layout.nails.push_back(candidate);
    }
    s.layout.string_diameter = draw(rng, 300, 600);
    s.layout.min_step = draw(rng, 400, 1500);
    s.transparency = layer_transparency(static_cast<double>(draw(rng, 8192, kOne)) / static_cast<double>(kOne));
    // The target of a pixel is the layer count of a random luma (luma_layers_q8), so it can reach the saturation.
    const std::vector<std::int64_t> layers = luma_layers_q8(s.transparency, false);
    s.target.resize(static_cast<std::size_t>(s.width * s.height));
    for (std::size_t p = 0; p < s.target.size(); ++p) {
        s.target[p] = layers[static_cast<std::size_t>(draw(rng, 0, 255))];
    }
    s.start = static_cast<std::size_t>(draw(rng, 0, count - 1));
    s.max_lines = static_cast<std::size_t>(draw(rng, 1, 60));
    s.max_length = draw(rng, 0, 1) == 0 ? kNoBudget : draw(rng, 2000, 30000);
    s.threshold = static_cast<double>(draw(rng, 20, 90));
    return s;
}

// ---- the oracle ----

// One ordered segment (i, r_i) -> (j, r_j), precomputed once per instance.
struct Transition {
    Transition() : admissible(false), tangent(false), leave(), reach(), pixels() {}
    bool admissible;
    bool tangent;
    V2 leave;                          // departure point on nail i
    V2 reach;                          // arrival point on nail j
    std::vector<std::size_t> pixels;   // masked pixels covered by the rounded segment
};

struct Setup {
    std::size_t nails;
    std::vector<char> mask;
    std::vector<std::int64_t> residual;  // initial residual: the target layers, Q8
    std::vector<double> radius;          // R + e/2, micrometres
    std::vector<V2> centre;
    std::vector<Transition> transitions;
    std::int64_t e;
    std::uint64_t coefficient;  // c = -ln(1 - a) in Q32 (layer_coefficient_q32)
    std::int64_t most;          // saturation of a layer count, Q8 (max_layers_q8)
    std::uint64_t threshold;    // the error threshold in Q32 percent
};

std::size_t tindex(std::size_t n, std::size_t i, int ri, std::size_t j, int rj) {
    return ((i * n + j) * 2 + static_cast<std::size_t>(ri)) * 2 + static_cast<std::size_t>(rj);
}

Transition build_transition(const Setup &st, const Instance &s, const AdmissibilityTable &table, std::size_t i,
                            int ri, std::size_t j, int rj) {
    Transition t;
    const Rotation wi = static_cast<Rotation>(ri);
    const Rotation wj = static_cast<Rotation>(rj);
    t.admissible = table.admissible(i, wi, j, wj);
    if (!t.admissible) return t;
    Tangent tg;
    t.tangent = find_tangent(st.centre[i], st.radius[i], wi, st.centre[j], st.radius[j], wj, tg);
    if (!t.tangent) return t;
    t.leave = tg.leave;
    t.reach = tg.reach;
    const Point a = point(round_um(tg.leave.x), round_um(tg.leave.y));
    const Point b = point(round_um(tg.reach.x), round_um(tg.reach.y));
    const std::int64_t e = st.e;
    // Only pixels in the box of the segment widened by e can be covered.
    const std::int64_t lo_x = std::min(a.x, b.x) - e;
    const std::int64_t hi_x = std::max(a.x, b.x) + e;
    const std::int64_t lo_y = std::min(a.y, b.y) - e;
    const std::int64_t hi_y = std::max(a.y, b.y) + e;
    std::int64_t x0 = lo_x > 0 ? lo_x / kPixelUm - 1 : 0;
    std::int64_t x1 = hi_x > 0 ? hi_x / kPixelUm + 1 : 0;
    std::int64_t y0 = lo_y > 0 ? lo_y / kPixelUm - 1 : 0;
    std::int64_t y1 = hi_y > 0 ? hi_y / kPixelUm + 1 : 0;
    x0 = std::max<std::int64_t>(x0, 0);
    y0 = std::max<std::int64_t>(y0, 0);
    x1 = std::min<std::int64_t>(x1, s.width - 1);
    y1 = std::min<std::int64_t>(y1, s.height - 1);
    for (std::int64_t iy = y0; iy <= y1; ++iy) {
        for (std::int64_t ix = x0; ix <= x1; ++ix) {
            const std::size_t idx = static_cast<std::size_t>(iy * s.width + ix);
            if (!st.mask[idx]) continue;
            const Point c = point(ix * kPixelUm + kPixelUm / 2, iy * kPixelUm + kPixelUm / 2);
            if (covered_exact(c, a, b, e)) t.pixels.push_back(idx);
        }
    }
    return t;
}

Setup prepare(const Instance &s, const AdmissibilityTable &table) {
    Setup st;
    st.nails = s.layout.nails.size();
    st.e = s.layout.string_diameter;
    st.coefficient = layer_coefficient_q32(layer_transparency_q32(s.transparency));
    st.most = max_layers_q8(s.transparency);
    // Rounded half up, as percent_to_q32 of greedy.cpp does (the thresholds here are positive and small).
    st.threshold = static_cast<std::uint64_t>(s.threshold * 4294967296.0 + 0.5);
    st.mask.assign(static_cast<std::size_t>(s.width * s.height), 0);
    for (std::int64_t iy = 0; iy < s.height; ++iy) {
        for (std::int64_t ix = 0; ix < s.width; ++ix) {
            const Point c = point(ix * kPixelUm + kPixelUm / 2, iy * kPixelUm + kPixelUm / 2);
            bool inside = inside_exact(c, s.layout.region.outline);
            for (std::size_t k = 0; k < s.layout.region.exclusions.size(); ++k) {
                if (inside_exact(c, s.layout.region.exclusions[k])) inside = false;
            }
            st.mask[static_cast<std::size_t>(iy * s.width + ix)] = inside ? 1 : 0;
        }
    }
    st.residual = s.target;
    const double half_e = static_cast<double>(st.e) / 2.0;
    for (std::size_t i = 0; i < st.nails; ++i) {
        st.centre.push_back(to_v2(s.layout.nails[i].centre));
        st.radius.push_back(static_cast<double>(s.layout.nails[i].radius) + half_e);
    }
    const std::size_t n = st.nails;
    st.transitions.resize(n * n * 4);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            if (i == j) continue;
            for (int ri = 0; ri < 2; ++ri) {
                for (int rj = 0; rj < 2; ++rj) {
                    st.transitions[tindex(n, i, ri, j, rj)] = build_transition(st, s, table, i, ri, j, rj);
                }
            }
        }
    }
    return st;
}

// ---- the transmittance error in Q32 (greedy.hpp), in the integers of the layer model (no pow, no double) ----

// T = exp(-c k / 256) in Q32 for k units (Q8). The argument is rounded half up, as Search::transmittance does in
// greedy.cpp.
std::uint64_t transmittance_q32(std::uint64_t c, std::int64_t units) {
    return exp_neg_q32((c * static_cast<std::uint64_t>(units) + 128) / 256);
}

// |T_target - T_reached| of one pixel in Q32. The target and the placed count (the target minus the residual) are
// clamped to [0, most], as Search::gap does in greedy.cpp.
std::uint64_t gap_q32(const Setup &st, std::int64_t target, std::int64_t residual) {
    const std::int64_t goal = std::min(st.most, std::max<std::int64_t>(0, target));
    const std::int64_t placed = std::min(st.most, std::max<std::int64_t>(0, goal - residual));
    const std::uint64_t t_goal = transmittance_q32(st.coefficient, goal);
    const std::uint64_t t_placed = transmittance_q32(st.coefficient, placed);
    return t_goal > t_placed ? t_goal - t_placed : t_placed - t_goal;
}

// 100 times the mean over the mask of the gaps, in Q32 percent, rounded half up to the nearest unit: the value of
// percent_q32 in greedy.cpp (in an anonymous namespace, so the same rounding is written here). Zero with no masked
// pixel.
std::uint64_t error_q32(const Setup &st, const Instance &s, const std::vector<std::int64_t> &residual) {
    std::uint64_t sum = 0;
    std::uint64_t count = 0;
    for (std::size_t p = 0; p < residual.size(); ++p) {
        if (!st.mask[p]) continue;
        sum += gap_q32(st, s.target[p], residual[p]);
        ++count;
    }
    if (count == 0) return 0;
    return (200 * sum + count) / (2 * count);  // floor(100 sum / count + 1/2)
}

// The gain of a segment, one layer on every masked pixel it covers: sum of kLayer (2 r - kLayer), that is the decrease
// of the sum of squared residuals (research D1).
std::int64_t gain_of(const Transition &t, const std::vector<std::int64_t> &residual) {
    std::int64_t sum = 0;
    for (std::size_t k = 0; k < t.pixels.size(); ++k) sum += 2 * residual[t.pixels[k]] - kLayer;
    return kLayer * sum;
}

// Arc around the nail from the arrival point to the departure point, in the winding direction, on the effective
// circle (research D5). The first segment has no arrival, so no arc.
double arc_cost(const Setup &st, std::size_t nail, int winding, bool arrived, V2 arrival, V2 departure) {
    if (!arrived) return 0.0;
    const V2 c = st.centre[nail];
    const double from = std::atan2(arrival.y - c.y, arrival.x - c.x);
    const double to = std::atan2(departure.y - c.y, departure.x - c.x);
    double sweep = winding == 0 ? from - to : to - from;  // clockwise: the angle decreases
    sweep = std::fmod(sweep, kTwoPi);
    if (sweep < 0.0) sweep += kTwoPi;
    if (sweep > kTwoPi - 1e-9) sweep = 0.0;  // a zero arc, as Search::step_length does in greedy.cpp
    return st.radius[nail] * sweep;
}

GreedyStep make_step(StepKind kind, std::size_t nail, int winding) {
    GreedyStep step;
    step.kind = kind;
    step.nail = nail;
    step.winding = static_cast<Rotation>(winding);
    return step;
}

struct Reference {
    std::vector<GreedyStep> steps;
    StopReason stop;
    std::size_t lines;
};

// The full scan: at every line, every admissible segment from the current state is scored on the current residual.
// The best one that fits the string budget is drawn; ties go to the larger gain, then the smaller nail index, then
// clockwise. Stop conditions in the order of data-model.md, checked after each drawn line.
Reference full_scan(const Setup &st, const Instance &s) {
    Reference ref;
    std::vector<std::int64_t> residual = st.residual;
    const bool masked = std::find(st.mask.begin(), st.mask.end(), static_cast<char>(1)) != st.mask.end();
    std::size_t cur = s.start;
    int cw = 0;
    bool arrived = false;
    V2 arrival = {0.0, 0.0};
    ref.steps.push_back(make_step(kStepStart, cur, cw));
    std::int64_t length = 0;  // micrometres, whole: the sum of the rounded steps (Search::run)
    ref.lines = 0;
    for (;;) {
        // The checks before each line, in the order of the run: line limit, error threshold, length.
        if (ref.lines >= s.max_lines) {
            ref.stop = kStopLineLimit;
            return ref;
        }
        if (masked && error_q32(st, s, residual) < st.threshold) {
            ref.stop = kStopErrorThreshold;
            return ref;
        }
        if (length >= s.max_length) {
            ref.stop = kStopLengthLimit;
            return ref;
        }
        bool found = false;
        bool any_gain = false;
        std::size_t best_j = 0;
        int best_r = 0;
        std::int64_t best_gain = 0;
        std::int64_t best_step = 0;
        const Transition *best = nullptr;
        for (std::size_t j = 0; j < st.nails; ++j) {
            if (j == cur) continue;
            for (int r = 0; r < 2; ++r) {
                const Transition &t = st.transitions[tindex(st.nails, cur, cw, j, r)];
                if (!t.admissible) continue;
                REQUIRE(t.tangent);
                const std::int64_t gain = gain_of(t, residual);
                if (gain <= 0) continue;
                any_gain = true;
                // The step is the arc plus the tangent, rounded to whole micrometres (Search::step_length).
                const double tangent_um = norm(t.reach - t.leave);
                const std::int64_t step = round_um(arc_cost(st, cur, cw, arrived, arrival, t.leave) + tangent_um);
                if (length + step > s.max_length) continue;
                if (!found || gain > best_gain) {
                    found = true;
                    best_gain = gain;
                    best_j = j;
                    best_r = r;
                    best_step = step;
                    best = &t;
                }
            }
        }
        if (!found) {
            ref.stop = any_gain ? kStopLengthLimit : kStopNoImprovement;
            return ref;
        }
        for (std::size_t k = 0; k < best->pixels.size(); ++k) residual[best->pixels[k]] -= kLayer;
        length += best_step;
        ++ref.lines;
        ref.steps.push_back(make_step(kStepSegment, best_j, best_r));
        cur = best_j;
        cw = best_r;
        arrived = true;
        arrival = best->reach;
    }
}

} // namespace

TEST_CASE("greedy: the lazy selection gives the steps and the stop reason of the full scan", "[path][greedy]") {
    std::mt19937 rng(kSeed);
    std::size_t total_lines = 0;
    std::size_t by_reason[6] = {0, 0, 0, 0, 0, 0};
    for (std::size_t k = 0; k < kInstances; ++k) {
        const Instance s = random_instance(rng);
        AdmissibilityTable table(s.layout);
        REQUIRE(table.build_step(1000000));
        REQUIRE(table.complete());
        const Setup st = prepare(s, table);
        const Reference ref = full_scan(st, s);

        GreedyInput input;
        input.canvas.width = s.width;
        input.canvas.height = s.height;
        input.canvas.pixel_um = kPixelUm;
        input.canvas.origin_x = 0;
        input.canvas.origin_y = 0;
        input.canvas.residual = s.target;
        input.canvas.mask.resize(st.mask.size());
        for (std::size_t p = 0; p < st.mask.size(); ++p) input.canvas.mask[p] = st.mask[p] ? 1 : 0;
        input.admissibility = &table;
        input.nails = s.layout.nails;
        input.string_diameter = s.layout.string_diameter;
        input.transparency = s.transparency;
        input.start_nail = s.start;
        input.max_length = s.max_length;
        input.error_threshold_percent = s.threshold;
        const GreedyResult lazy = run_greedy(input, s.max_lines, nullptr, nullptr);

        INFO("instance " << k);
        REQUIRE(lazy.stop == ref.stop);
        REQUIRE(lazy.lines == ref.lines);
        REQUIRE(lazy.steps.size() == ref.steps.size());
        for (std::size_t q = 0; q < ref.steps.size(); ++q) {
            INFO("step " << q);
            REQUIRE(lazy.steps[q].kind == ref.steps[q].kind);
            REQUIRE(lazy.steps[q].nail == ref.steps[q].nail);
            REQUIRE(lazy.steps[q].winding == ref.steps[q].winding);
        }
        total_lines += ref.lines;
        ++by_reason[static_cast<std::size_t>(ref.stop)];
    }
    // The instances draw lines and end for more than one reason, so the comparison is not vacuous.
    REQUIRE(total_lines > 0);
    std::size_t reasons = 0;
    for (std::size_t r = 0; r < 6; ++r) {
        if (by_reason[r] > 0) ++reasons;
    }
    REQUIRE(reasons >= 2);
}
