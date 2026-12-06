// Path computation, greedy search (spec 006): see greedy.hpp.
//
// Exact lazy greedy (research D7) over the states (nail, rotation). Each visited state keeps a max-heap of its
// admissible candidates keyed by an upper bound of their gain. The gain of a segment never grows while the residual
// is updated (every covered residual only decreases, and the gain is increasing in the residual), so a stored key
// stays an upper bound. The top of a heap is re-evaluated on the current residual and accepted when it still beats
// the next key in the tie order (larger gain, then smaller nail index, then clockwise): that is the argmax of the
// full scan. Candidates that do not fit the string budget are set aside for the selection and put back afterwards.
//
// The string length follows research D5 and the generator tools/gen_path_vectors.py: the tangent is computed here in
// double with the effective radius R + e / 2 (the geometry module keeps the rounded length only), and each step adds
// the rounded sum of the arc around the current nail and of the unrounded tangent length.
#include "path/greedy.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "path/canvas.hpp"
#include "path/fixed_math.hpp"
#include "path/greedy_internal.hpp"

namespace loomora {
namespace path {

namespace {

using detail::Candidate;
using detail::StringState;

const double kTwoPi = 6.283185307179586;

// One string layer in Q8 units (greedy.hpp): a segment subtracts it from every masked pixel it crosses.
const std::int64_t kLayer = 256;

// Rounds half away from zero (research D3).
std::int64_t round_half_away(double value) {
    const double whole = value < 0.0 ? -std::floor(-value + 0.5) : std::floor(value + 0.5);
    return static_cast<std::int64_t>(whole);
}

// Floor of n / d for d > 0, also for negative n.
std::int64_t floor_div(std::int64_t n, std::int64_t d) {
    return n >= 0 ? n / d : -((-n + d - 1) / d);
}

// A layer count clamped to [0, most], the saturation of the layer model (max_layers_q8, canvas.hpp).
std::int64_t clamp_units(std::int64_t units, std::int64_t most) {
    return std::min(most, std::max<std::int64_t>(0, units));
}

// A threshold in percent as Q32 percent, rounded half up. A negative value reads as 0, and a huge one saturates.
std::uint64_t percent_to_q32(double percent) {
    if (!(percent > 0.0))
        return 0;
    if (percent >= 1e9)
        return static_cast<std::uint64_t>(1000000000) << 32;
    return static_cast<std::uint64_t>(percent * 4294967296.0 + 0.5);
}

// The product of two unsigned 64-bit integers as a high and a low word (C++11 has no 128-bit integer).
struct Wide {
    std::uint64_t hi;
    std::uint64_t lo;
};

Wide multiply(std::uint64_t a, std::uint64_t b) {
    const std::uint64_t low32 = 0xffffffffu;
    const std::uint64_t a0 = a & low32, a1 = a >> 32;
    const std::uint64_t b0 = b & low32, b1 = b >> 32;
    const std::uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    const std::uint64_t mid = (p00 >> 32) + (p01 & low32) + (p10 & low32);
    Wide w;
    w.lo = (mid << 32) | (p00 & low32);
    w.hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    return w;
}

bool at_most(const Wide &x, const Wide &y) { return x.hi < y.hi || (x.hi == y.hi && x.lo <= y.lo); }

// The tangent from one effective circle to the next (research D5), in double: the unit normal m at the departure
// nail and the unrounded tangent length. rho is -1 for clockwise and +1 for counter-clockwise. The arrival normal is
// m for an external tangent (equal rotations) and -m for an internal one.
struct TangentPair {
    double mx;
    double my;
    double length;
};

bool tangent_pair(const NailGeometry &from, Rotation rf, const NailGeometry &to, Rotation rt, double half_e,
                  TangentPair &out) {
    const double ri = static_cast<double>(from.radius) + half_e;
    const double rj = static_cast<double>(to.radius) + half_e;
    const double dx = static_cast<double>(to.centre.x - from.centre.x);
    const double dy = static_cast<double>(to.centre.y - from.centre.y);
    const double dist2 = dx * dx + dy * dy;
    const double dist = std::sqrt(dist2);
    const bool external = rf == rt;
    const double span = external ? ri - rj : ri + rj;
    const double len2 = dist2 - span * span;
    if (!(len2 > 0.0) || !(dist > 0.0))
        return false;
    const double rho = rf == kClockwise ? -1.0 : 1.0;
    const double ux = dx / dist, uy = dy / dist;
    const double a = span / dist;
    const double b = -rho * std::sqrt(std::max(0.0, 1.0 - a * a));
    out.mx = a * ux + b * (-uy);
    out.my = a * uy + b * ux;
    out.length = std::sqrt(len2);
    return true;
}

// a < b when a has the lower priority: the top of a heap is the best candidate (larger gain, then smaller nail index,
// then clockwise), research D7.
struct LowerPriority {
    bool operator()(const Candidate &a, const Candidate &b) const {
        if (a.gain != b.gain)
            return a.gain < b.gain;
        if (a.nail != b.nail)
            return a.nail > b.nail;
        return a.rotation > b.rotation;
    }
};

class Search {
public:
    explicit Search(GreedyInput input);
    StopReason run(std::size_t max_lines, GreedyCallback callback, void *user);
    const std::vector<GreedyStep> &steps() const { return steps_; }
    std::size_t lines() const { return lines_; }
    double length_um() const { return static_cast<double>(length_); }
    // Exact: the Q32 percent is an integer below 2^53, so the division by 2^32 is exact in double.
    double error_percent() const { return static_cast<double>(error_q32()) / 4294967296.0; }

private:
    void build(std::size_t state);
    void visit(const Candidate &c, bool apply, std::int64_t &count, std::int64_t &sum);
    std::int64_t gain_of(const Candidate &c);
    StringState string_state() const;
    bool select(std::size_t state, Candidate &best, bool &positive);
    std::uint64_t error_q32() const;

    // The input: the canvas residual and mask are moved to residual_ and mask_ (in_ keeps the rest).
    GreedyInput in_;
    std::size_t nails_;
    std::int64_t width_;
    std::int64_t height_;
    std::int64_t pixel_;
    std::int64_t origin_x_;
    std::int64_t origin_y_;
    std::int64_t e_;
    std::uint64_t coefficient_;         // c = -ln(1 - a) in Q32 (layer_coefficient_q32): T = exp(-c k / 256)
    std::int64_t max_layers_;           // the saturation of a layer count, Q8 (max_layers_q8)
    std::vector<std::int64_t> residual_;
    std::vector<std::uint8_t> mask_;
    std::vector<std::int64_t> target_;  // the target layers of each pixel, Q8: the residual at the start
    std::vector<std::vector<Candidate> > heaps_;
    std::vector<char> built_;
    std::uint64_t masked_;              // number of masked pixels: the error is their mean
    std::uint64_t diff_sum_;            // sum over the mask of |T_target - T_reached| in Q32, updated by visit. At most
                                        // masked_ 2^32, below 2^63 for masked_ <= 2^31 (a canvas of 2^31 pixels)
    std::uint64_t threshold_;           // error_threshold_percent in Q32 percent, converted once

    // The state of the string: the current nail and rotation, the arrival normal angle of the last segment, the
    // length drawn so far (micrometres, whole).
    std::size_t cur_;
    Rotation cur_rot_;
    bool arrived_;
    double arrival_angle_;
    std::int64_t length_;

    // The state of the run: the records, the lines drawn in all, the user cancel and the final stop (kStopNone while
    // the run can go on).
    std::vector<GreedyStep> steps_;
    std::size_t lines_;
    bool cancelled_;
    StopReason stop_;
};

Search::Search(GreedyInput input)
    : in_(std::move(input)),
      nails_(in_.nails.size()),
      width_(in_.canvas.width),
      height_(in_.canvas.height),
      pixel_(in_.canvas.pixel_um),
      origin_x_(in_.canvas.origin_x),
      origin_y_(in_.canvas.origin_y),
      e_(in_.string_diameter),
      coefficient_(layer_coefficient_q32(layer_transparency_q32(in_.transparency))),
      max_layers_(max_layers_q8(in_.transparency)),
      residual_(std::move(in_.canvas.residual)),
      mask_(std::move(in_.canvas.mask)),
      target_(residual_),
      heaps_(2 * in_.nails.size()),
      built_(2 * in_.nails.size(), static_cast<char>(0)),
      masked_(0),
      diff_sum_(0),
      threshold_(percent_to_q32(in_.error_threshold_percent)),
      cur_(in_.start_nail),
      cur_rot_(kClockwise),
      arrived_(false),
      arrival_angle_(0.0),
      length_(0),
      steps_(),
      lines_(0),
      cancelled_(false),
      stop_(kStopNone) {
    // The transmittance error starts with no layer placed: each masked pixel contributes |T_target - 1|.
    for (std::size_t p = 0; p < residual_.size(); ++p) {
        if (!mask_[p])
            continue;
        ++masked_;
        diff_sum_ += detail::gap_q32(coefficient_, max_layers_, target_[p], target_[p]);
    }
    GreedyStep start;
    start.kind = kStepStart;
    start.nail = cur_;
    start.winding = kClockwise;
    steps_.push_back(start);
}

// Builds the heap of a state from the admissible candidates with a positive gain on the current residual. A later
// residual can only lower these gains, so the keys stay upper bounds.
void Search::build(std::size_t state) {
    built_[state] = static_cast<char>(1);
    if (in_.admissibility == nullptr)
        return;
    const std::size_t i = state / 2;
    const Rotation ri = static_cast<Rotation>(state % 2);
    std::vector<Candidate> &heap = heaps_[state];
    for (std::size_t j = 0; j < nails_; ++j) {
        if (j == i)
            continue;
        for (int r = 0; r < 2; ++r) {
            const Rotation rj = static_cast<Rotation>(r);
            if (!in_.admissibility->admissible(i, ri, j, rj))
                continue;
            Candidate c = Candidate();
            if (!detail::candidate_geometry(in_, i, ri, j, rj, c))
                continue;
            c.gain = gain_of(c);
            if (c.gain > 0)
                heap.push_back(c);
        }
    }
    std::make_heap(heap.begin(), heap.end(), LowerPriority());
}

// Visits the masked pixels whose centre lies within e / 2 of the segment of c (research D4). With apply false the
// count and the sum of their residuals are returned; with apply true one layer (kLayer) is subtracted from each, and
// the transmittance error is updated with them.
void Search::visit(const Candidate &c, bool apply, std::int64_t &count, std::int64_t &sum) {
    const std::int64_t lo_x = std::min(c.leave.x, c.arrive.x) - e_;
    const std::int64_t hi_x = std::max(c.leave.x, c.arrive.x) + e_;
    const std::int64_t lo_y = std::min(c.leave.y, c.arrive.y) - e_;
    const std::int64_t hi_y = std::max(c.leave.y, c.arrive.y) + e_;
    const std::int64_t x0 = std::max<std::int64_t>(0, floor_div(lo_x - origin_x_, pixel_) - 1);
    const std::int64_t x1 = std::min<std::int64_t>(width_ - 1, floor_div(hi_x - origin_x_, pixel_) + 1);
    const std::int64_t y0 = std::max<std::int64_t>(0, floor_div(lo_y - origin_y_, pixel_) - 1);
    const std::int64_t y1 = std::min<std::int64_t>(height_ - 1, floor_div(hi_y - origin_y_, pixel_) + 1);
    count = 0;
    sum = 0;
    // The centres that covers accepts lie within e of the segment, so within e of its line: in each row, only the
    // columns of that band are tested (a superset, widened by two pixels against rounding; covers stays the test).
    const std::int64_t dx = c.arrive.x - c.leave.x, dy = c.arrive.y - c.leave.y;
    const std::int64_t len2 = dx * dx + dy * dy;
    const double reach = static_cast<double>(e_) * std::sqrt(static_cast<double>(len2));
    const double base = static_cast<double>(2 * (c.leave.x - origin_x_)) / static_cast<double>(pixel_);
    for (std::int64_t iy = y0; iy <= y1; ++iy) {
        const std::int64_t cy = 2 * origin_y_ + (2 * iy + 1) * pixel_;
        std::int64_t xa = x0, xb = x1;
        if (len2 > 0) {
            const std::int64_t py = cy - 2 * c.leave.y;
            if (dy == 0) {
                if (py > e_ || py < -e_)
                    continue;
            } else {
                const double u = static_cast<double>(py * dx), s = static_cast<double>(pixel_);
                const double q1 = (u - reach) / static_cast<double>(dy), q2 = (u + reach) / static_cast<double>(dy);
                const double lo = std::floor((base + std::min(q1, q2) / s - 1.0) / 2.0) - 2.0;
                const double hi = std::ceil((base + std::max(q1, q2) / s - 1.0) / 2.0) + 2.0;
                xa = static_cast<std::int64_t>(std::max(static_cast<double>(x0), lo));
                xb = static_cast<std::int64_t>(std::min(static_cast<double>(x1), hi));
                if (xa > xb)
                    continue;
            }
        }
        for (std::int64_t ix = xa; ix <= xb; ++ix) {
            const std::size_t idx = static_cast<std::size_t>(iy * width_ + ix);
            if (!mask_[idx])
                continue;
            const std::int64_t cx = 2 * origin_x_ + (2 * ix + 1) * pixel_;
            if (!detail::covers_pixel(cx, cy, 2 * c.leave.x, 2 * c.leave.y, 2 * c.arrive.x, 2 * c.arrive.y, e_))
                continue;
            if (apply) {
                const std::int64_t before = residual_[idx];
                residual_[idx] = before - kLayer;
                // The new term is added before the old one is removed, so the sum stays exact and never wraps.
                diff_sum_ += detail::gap_q32(coefficient_, max_layers_, target_[idx], residual_[idx]);
                diff_sum_ -= detail::gap_q32(coefficient_, max_layers_, target_[idx], before);
            } else {
                ++count;
                sum += residual_[idx];
            }
        }
    }
}

// Gain of the candidate on the current residual: the decrease of the sum of squared residuals when one layer is taken
// from each covered masked pixel, sum of kLayer (2 r - kLayer) (research D1, D4), in units of (1/256 layer)^2. It is
// linear in the residual, so the sums stay in int64: |gain| <= 2 kLayer n max_layers_ (about 7e14 for n = 1e6 pixels
// at a = 0.001). The sum of the squared residuals, n max_layers_^2 (about 2.0e18 at a = 0.001 on 1e6 pixels), is
// below 2^63 (test_greedy_layers.cpp states both bounds). Only lines with a
// positive gain are drawn, so the sum of squared residuals never grows: every residual stays within sqrt(E0) of 0.
std::int64_t Search::gain_of(const Candidate &c) {
    std::int64_t count = 0, sum = 0;
    visit(c, false, count, sum);
    return kLayer * (2 * sum - count * kLayer);
}

// The transmittance error in Q32 percent: 100 times the mean of the gaps over the mask, zero with no masked pixel.
std::uint64_t Search::error_q32() const {
    return masked_ == 0 ? 0 : detail::percent_q32(diff_sum_, masked_);
}

// The string state that the step lengths of this search are measured from (detail::step_length_um).
StringState Search::string_state() const {
    StringState state = {cur_, cur_rot_, arrived_, arrival_angle_};
    return state;
}

// Finds the best candidate of the state that fits the string budget. `positive` tells whether the state has a
// candidate with a gain above zero, fitting or not. The chosen candidate is removed from the heap; the caller puts it
// back.
bool Search::select(std::size_t state, Candidate &best, bool &positive) {
    std::vector<Candidate> &heap = heaps_[state];
    std::vector<Candidate> aside;
    bool found = false;
    while (!heap.empty()) {
        std::pop_heap(heap.begin(), heap.end(), LowerPriority());
        Candidate top = heap.back();
        heap.pop_back();
        top.gain = gain_of(top);
        if (top.gain <= 0)
            continue;
        if (!heap.empty() && LowerPriority()(top, heap.front())) {
            heap.push_back(top);
            std::push_heap(heap.begin(), heap.end(), LowerPriority());
            continue;
        }
        if (length_ + detail::step_length_um(in_, string_state(), top) <= in_.max_length) {
            best = top;
            found = true;
            break;
        }
        aside.push_back(top);
    }
    positive = found || !aside.empty();
    for (std::size_t k = 0; k < aside.size(); ++k) {
        heap.push_back(aside[k]);
        std::push_heap(heap.begin(), heap.end(), LowerPriority());
    }
    return found;
}

// The lines of the run, resumed from the state left by the previous call. Stop conditions in the order of
// data-model.md: line limit (the call returns, the run can go on), error threshold (checked before the length cap,
// owner decision 2026-11-25), length limit; then no candidate with a positive gain (no_improvement), no candidate
// fitting the budget (length_limit), then the user cancel, checked before a line is drawn. The other stops are final:
// every later call returns them. The callback is called after each drawn line.
StopReason Search::run(std::size_t max_lines, GreedyCallback callback, void *user) {
    if (stop_ != kStopNone)
        return stop_;
    for (;;) {
        if (lines_ >= max_lines)
            return kStopLineLimit;
        if (masked_ > 0 && error_q32() < threshold_) {
            stop_ = kStopErrorThreshold;
            return stop_;
        }
        if (length_ >= in_.max_length) {
            stop_ = kStopLengthLimit;
            return stop_;
        }

        const std::size_t state = 2 * cur_ + static_cast<std::size_t>(cur_rot_);
        if (!built_[state])
            build(state);
        Candidate best = Candidate();
        bool positive = false;
        if (!select(state, best, positive)) {
            stop_ = positive ? kStopLengthLimit : kStopNoImprovement;
            return stop_;
        }
        if (cancelled_) {
            stop_ = kStopUser;
            return stop_;
        }

        // Draw the line: the length, the residual and the transmittance error (visit), the new state. The candidate
        // stays in the heap of its state, with its gain before the update as an upper bound.
        const std::int64_t step = detail::step_length_um(in_, string_state(), best);
        std::int64_t count = 0, sum = 0;
        visit(best, true, count, sum);
        length_ += step;
        ++lines_;
        heaps_[state].push_back(best);
        std::push_heap(heaps_[state].begin(), heaps_[state].end(), LowerPriority());
        cur_ = best.nail;
        cur_rot_ = best.rotation;
        arrived_ = true;
        arrival_angle_ = best.arrive_angle;

        GreedyStep record;
        record.kind = kStepSegment;
        record.nail = best.nail;
        record.winding = best.rotation;
        steps_.push_back(record);

        if (callback != nullptr && callback(user, lines_, max_lines) != 0)
            cancelled_ = true;
    }
}

} // namespace

namespace detail {

// True when the centre lies within e / 2 of the segment (research D4). The end regions test the distance to an end
// point; the middle tests the cross product against e times the segment length, squared in 128-bit products (Wide).
bool covers_pixel(std::int64_t cx, std::int64_t cy, std::int64_t ax, std::int64_t ay, std::int64_t bx,
                  std::int64_t by, std::int64_t e) {
    const std::int64_t dx = bx - ax, dy = by - ay;
    const std::int64_t px = cx - ax, py = cy - ay;
    const std::int64_t dot = px * dx + py * dy;
    const std::int64_t len2 = dx * dx + dy * dy;
    const std::int64_t e2 = e * e;
    if (dot <= 0)
        return px * px + py * py <= e2;
    if (dot >= len2) {
        const std::int64_t qx = cx - bx, qy = cy - by;
        return qx * qx + qy * qy <= e2;
    }
    const std::int64_t cross = px * dy - py * dx;
    const std::uint64_t mag = static_cast<std::uint64_t>(cross < 0 ? -cross : cross);
    return at_most(multiply(mag, mag), multiply(static_cast<std::uint64_t>(e2), static_cast<std::uint64_t>(len2)));
}

// Geometry of the segment from nail i to nail j (research D5). The tangent is computed in double with the effective
// radius R + e / 2. The points are rounded half away from zero, and the length is kept unrounded.
bool candidate_geometry(const GreedyInput &input, std::size_t i, Rotation ri, std::size_t j, Rotation rj,
                        Candidate &out) {
    const double he = static_cast<double>(input.string_diameter) / 2.0;
    TangentPair tp;
    if (!tangent_pair(input.nails[i], ri, input.nails[j], rj, he, tp))
        return false;
    const double sign = ri == rj ? 1.0 : -1.0;
    const double r_i = static_cast<double>(input.nails[i].radius) + he;
    const double r_j = static_cast<double>(input.nails[j].radius) + he;
    const double cix = static_cast<double>(input.nails[i].centre.x);
    const double ciy = static_cast<double>(input.nails[i].centre.y);
    const double cjx = static_cast<double>(input.nails[j].centre.x);
    const double cjy = static_cast<double>(input.nails[j].centre.y);
    out.nail = j;
    out.rotation = rj;
    out.leave.x = round_half_away(cix + r_i * tp.mx);
    out.leave.y = round_half_away(ciy + r_i * tp.my);
    out.arrive.x = round_half_away(cjx + r_j * (sign * tp.mx));
    out.arrive.y = round_half_away(cjy + r_j * (sign * tp.my));
    out.length = tp.length;
    out.leave_angle = std::atan2(tp.my, tp.mx);
    out.arrive_angle = std::atan2(sign * tp.my, sign * tp.mx);
    return true;
}

// Length of the step to the candidate from the string state (research D5): the arc around the current nail from the
// arrival point to the departure point, in the current rotation, then the tangent. Rounded to whole micrometres.
std::int64_t step_length_um(const GreedyInput &input, const StringState &state, const Candidate &c) {
    double arc = 0.0;
    if (state.arrived) {
        const double direction = state.rotation == kClockwise ? -1.0 : 1.0;
        double sweep = std::fmod(direction * (c.leave_angle - state.arrival_angle), kTwoPi);
        if (sweep < 0.0)
            sweep += kTwoPi;
        if (sweep > kTwoPi - 1e-9)
            sweep = 0.0;
        const double he = static_cast<double>(input.string_diameter) / 2.0;
        arc = (static_cast<double>(input.nails[state.nail].radius) + he) * sweep;
    }
    return round_half_away(arc + c.length);
}

// 100 times sum / count in Q32 percent, rounded to the nearest unit, for count >= 1. The quotient is taken first, so
// that 100 times it cannot overflow: sum <= count 2^32 with count <= 2^31 (Search::diff_sum_), and the remainder is
// below count, so 100 times it is below 2^38.
std::uint64_t percent_q32(std::uint64_t sum, std::uint64_t count) {
    const std::uint64_t q = sum / count;
    const std::uint64_t r = sum % count;
    return 100 * q + (100 * r + count / 2) / count;
}

// Transmittance of the paper under `units` string layers (Q8), in Q32: T = exp(-c k / 256) (ADR 0039), the argument
// rounded half up. The count is at most max_layers_q8, so c k <= 256 ln 255 + c: the argument is below 6, far from
// the 32 that exp_neg_q32 accepts.
std::uint64_t transmittance_q32(std::uint64_t coefficient, std::int64_t units) {
    const std::uint64_t k = static_cast<std::uint64_t>(units);
    return exp_neg_q32((coefficient * k + 128) / 256);
}

// |T_target - T_reached| of a pixel in Q32 (greedy.hpp, GreedyResult::error_percent). The layers placed are the
// target minus the residual. The target and the placed count are clamped to [0, max_layers].
std::uint64_t gap_q32(std::uint64_t coefficient, std::int64_t max_layers, std::int64_t target, std::int64_t residual) {
    const std::int64_t clamped = clamp_units(target, max_layers);
    const std::int64_t placed = clamp_units(clamped - residual, max_layers);
    const std::uint64_t t_target = transmittance_q32(coefficient, clamped);
    const std::uint64_t t_placed = transmittance_q32(coefficient, placed);
    return t_target > t_placed ? t_target - t_placed : t_placed - t_target;
}

} // namespace detail

// The pimpl of GreedySearch: the search of the anonymous namespace, owned by the public class.
struct GreedySearch::Impl {
    Search search;
    explicit Impl(GreedyInput input) : search(std::move(input)) {}
};

GreedySearch::GreedySearch(GreedyInput input) : impl_(new Impl(std::move(input))) {}

GreedySearch::~GreedySearch() {}

StopReason GreedySearch::run(std::size_t max_lines, GreedyCallback callback, void *user) {
    return impl_->search.run(max_lines, callback, user);
}

const std::vector<GreedyStep> &GreedySearch::steps() const { return impl_->search.steps(); }

std::size_t GreedySearch::lines() const { return impl_->search.lines(); }

double GreedySearch::length_um() const { return impl_->search.length_um(); }

double GreedySearch::error_percent() const { return impl_->search.error_percent(); }

GreedyResult run_greedy(const GreedyInput &input, std::size_t max_lines, GreedyCallback callback, void *user) {
    GreedySearch search(input);
    GreedyResult result;
    result.stop = search.run(max_lines, callback, user);
    result.steps = search.steps();
    result.lines = search.lines();
    result.length_um = search.length_um();
    result.error_percent = search.error_percent();
    return result;
}

} // namespace path
} // namespace loomora
