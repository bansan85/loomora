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
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "internal/decimal.hpp"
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

// Nearest integer through floor(value + 0.5), halves away from zero. Not exact for values just below .5
// (0.49999999999999994 gives 1), so it differs from round_half_away of geometry.hpp.
std::int64_t round_by_floor(double value) {
    const double whole = value < 0.0 ? -std::floor(-value + 0.5) : std::floor(value + 0.5);
    return static_cast<std::int64_t>(whole);
}

// Floor of n / d for d > 0, also for negative n.
std::int64_t floor_div(std::int64_t n, std::int64_t d) {
    return n >= 0 ? n / d : -((-n + d - 1) / d);
}

// The absolute value of a residual or of a residual difference. The colour model keeps |x| below 2^62 (colour_gain).
std::int64_t abs64(std::int64_t x) {
    return x < 0 ? -x : x;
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

// Calls visit(idx) for each masked pixel of the canvas whose centre lies within e / 2 of the segment of c, in row
// order (research D4). The band of each row is a superset of the covered columns, so covers_pixel stays the exact
// test. The canvas holds width * height entries in mask.
template <typename Visit>
void for_each_covered(const GreedyCanvas &canvas, std::int64_t e, const Candidate &c, Visit visit) {
    const std::int64_t width = canvas.width, height = canvas.height, pixel = canvas.pixel_um;
    const std::int64_t origin_x = canvas.origin_x, origin_y = canvas.origin_y;
    const std::int64_t lo_x = std::min(c.leave.x, c.arrive.x) - e;
    const std::int64_t hi_x = std::max(c.leave.x, c.arrive.x) + e;
    const std::int64_t lo_y = std::min(c.leave.y, c.arrive.y) - e;
    const std::int64_t hi_y = std::max(c.leave.y, c.arrive.y) + e;
    const std::int64_t x0 = std::max<std::int64_t>(0, floor_div(lo_x - origin_x, pixel) - 1);
    const std::int64_t x1 = std::min<std::int64_t>(width - 1, floor_div(hi_x - origin_x, pixel) + 1);
    const std::int64_t y0 = std::max<std::int64_t>(0, floor_div(lo_y - origin_y, pixel) - 1);
    const std::int64_t y1 = std::min<std::int64_t>(height - 1, floor_div(hi_y - origin_y, pixel) + 1);
    // The centres that covers_pixel accepts lie within e of the segment, so within e of its line: in each row, only the
    // columns of that band are tested (a superset, widened by two pixels against rounding).
    const std::int64_t dx = c.arrive.x - c.leave.x, dy = c.arrive.y - c.leave.y;
    const std::int64_t len2 = dx * dx + dy * dy;
    const double reach = static_cast<double>(e) * std::sqrt(static_cast<double>(len2));
    const double base = static_cast<double>(2 * (c.leave.x - origin_x)) / static_cast<double>(pixel);
    for (std::int64_t iy = y0; iy <= y1; ++iy) {
        const std::int64_t cy = 2 * origin_y + (2 * iy + 1) * pixel;
        std::int64_t xa = x0, xb = x1;
        if (len2 > 0) {
            const std::int64_t py = cy - 2 * c.leave.y;
            if (dy == 0) {
                if (py > e || py < -e)
                    continue;
            } else {
                const double u = static_cast<double>(py * dx), s = static_cast<double>(pixel);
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
            const std::size_t idx = static_cast<std::size_t>(iy * width + ix);
            if (!canvas.mask[idx])
                continue;
            const std::int64_t cx = 2 * origin_x + (2 * ix + 1) * pixel;
            if (!detail::covers_pixel(cx, cy, 2 * c.leave.x, 2 * c.leave.y, 2 * c.arrive.x, 2 * c.arrive.y, e))
                continue;
            visit(idx);
        }
    }
}

// One spool of the run: its budget, its string and the length drawn on it (micrometres). A spool that has not drawn
// yet has its string at the last nail of the run, with clockwise rotation and no arrival (research D5).
struct Lane {
    std::int64_t budget;
    std::int64_t length;
    bool used;             // the start record of the spool is written
    bool done;             // no further line can be drawn on the spool
    std::size_t nail;      // the nail of the string, when used
    Rotation rotation;     // the rotation of the string, when used
    bool arrived;          // a segment of the spool has been drawn
    double arrival_angle;  // the arrival normal angle of its last segment
};

// The lane of each spool of the run, in weaving order: the budgets of input.spool_max_length, or max_length alone.
std::vector<Lane> lanes_of(const GreedyInput &input) {
    const std::vector<std::int64_t> budgets =
        input.spool_max_length.empty() ? std::vector<std::int64_t>(1, input.max_length) : input.spool_max_length;
    std::vector<Lane> lanes;
    for (std::size_t k = 0; k < budgets.size(); ++k) {
        const Lane lane = {budgets[k], 0, false, false, 0, kClockwise, false, 0.0};
        lanes.push_back(lane);
    }
    return lanes;
}

// The candidate chosen for the next line, and the spool that draws it.
struct Pick {
    std::size_t lane;
    Candidate candidate;
};

// The colour model (colour separation): per channel, the residual (Q32 absorbance still to place), the target it starts
// from, and the sum over the mask of |T_target - T_reached| in Q32. Empty for the luma model.
struct ColourPlanes {
    std::vector<std::int64_t> residual[3];
    std::vector<std::int64_t> target[3];
    std::uint64_t diff_sum[3];
};

// Bytes per canvas pixel that the colour model adds to the job's charge. The job charges one residual and one
// target plane of int64 (16 bytes), the colour model holds three of each (48 bytes).
const std::uint64_t kColourExtraBytesPerPixel = 32;

// Largest canvas of the colour model. Each pixel holds at most 3 ln 255 2^32 of absorbance in the residuals, and the
// sums of the search stay below 2^63 up to 2^26 pixels (about 4.8e18). shortcut: the sums are int64, a larger canvas is
// refused; upgrade to wider sums to lift it.
const std::uint64_t kColourMaxPixels = static_cast<std::uint64_t>(1) << 26;

class Search {
public:
    Search(GreedyInput input, MemoryBudget *budget, Weaving weaving);
    StopReason run(std::size_t max_lines, GreedyCallback callback, void *user);
    const std::vector<GreedyStep> &steps() const { return steps_; }
    std::size_t lines() const { return lines_; }
    double length_um() const { return static_cast<double>(length_); }
    // Exact: the Q32 percent is an integer below 2^53, so the division by 2^32 is exact in double.
    double error_percent() const { return static_cast<double>(error_q32()) / 4294967296.0; }

private:
    bool colour_model() const { return !in_.inks.empty(); }
    void start_colour();
    void build(std::size_t slot, std::size_t state, std::size_t ink, MemoryBudget &budget);
    std::int64_t gain_of(const Candidate &c, std::size_t ink) const;
    std::int64_t colour_gain(const Candidate &c, const Ink &ink) const;
    void subtract_layer(const Candidate &c, std::size_t ink);
    void subtract_colour(const Candidate &c, const Ink &ink);
    std::uint64_t error_q32() const;
    StringState state_of(const Lane &lane) const;
    void start_lane(std::size_t k);
    bool select(std::size_t slot, std::size_t ink, const StringState &from, const Lane &lane, Candidate &best,
                bool &positive);
    bool try_lane(std::size_t k, Candidate &best, bool &positive);
    bool next_pick(Pick &pick, bool &positive);
    void draw(const Pick &pick);

    // The input: the canvas is moved into canvas_ (in_ keeps the rest).
    GreedyInput in_;
    // The budget of the run: the caller's, or unlimited_ when the caller gives none.
    MemoryBudget unlimited_;
    MemoryBudget &budget_;
    std::size_t nails_;
    std::int64_t e_;
    std::uint64_t coefficient_;         // c = -ln(1 - a) in Q32 (layer_coefficient_q32): T = exp(-c k / 256)
    std::int64_t max_layers_;           // the saturation of a layer count, Q8 (max_layers_q8)
    GreedyCanvas canvas_;               // the mask, and the luma residual updated by each line
    std::vector<std::int64_t> target_;  // the target layers of each pixel, Q8: the residual at the start (luma)
    ColourPlanes colour_;               // the colour model: residual, target and error of each channel (empty for luma)
    // The candidates of each state, a set of states per heap set. The luma gains depend on the string diameter and the
    // table only, so the spools share one set. The colour gains depend on the ink, so each spool has its own set.
    std::vector<std::vector<Candidate> > heaps_;
    std::vector<char> built_;
    std::uint64_t masked_;              // number of masked pixels: the error is their mean
    std::uint64_t diff_sum_;            // sum over the mask of |T_target - T_reached| in Q32, updated by
                                        // subtract_layer. At most masked_ 2^32, below 2^63 for masked_ <= 2^31
                                        // (a canvas of 2^31 pixels)
    std::uint64_t threshold_;           // error_threshold_percent in Q32 percent, converted once
    Weaving weaving_;
    std::vector<Lane> lanes_;
    std::size_t last_nail_;             // the nail of the last record of the run
    std::int64_t length_;               // the string drawn on all spools, micrometres
    bool budget_hit_;                   // a spool has used up its budget

    // The state of the run: the records, the lines drawn in all, the user cancel and the final stop (kStopNone while
    // the run can go on).
    std::vector<GreedyStep> steps_;
    std::size_t lines_;
    bool cancelled_;
    StopReason stop_;
};

Search::Search(GreedyInput input, MemoryBudget *budget, Weaving weaving)
    : in_(std::move(input)),
      unlimited_(std::numeric_limits<std::uint64_t>::max()),
      budget_(budget != nullptr ? *budget : unlimited_),
      nails_(in_.nails.size()),
      e_(in_.string_diameter),
      coefficient_(layer_coefficient_q32(layer_transparency_q32(in_.transparency))),
      max_layers_(max_layers_q8(in_.transparency)),
      canvas_(std::move(in_.canvas)),
      target_(canvas_.residual),
      colour_(),
      masked_(0),
      diff_sum_(0),
      threshold_(percent_to_q32(in_.error_threshold_percent)),
      weaving_(weaving),
      lanes_(lanes_of(in_)),
      last_nail_(in_.start_nail),
      length_(0),
      budget_hit_(false),
      steps_(),
      lines_(0),
      cancelled_(false),
      stop_(kStopNone) {
    if (colour_model()) {
        start_colour();
    } else {
        const detail::ErrorSum initial = detail::initial_error_sum(canvas_, in_.transparency);
        masked_ = initial.count;
        diff_sum_ = initial.sum;
    }
    // One set of heaps per spool under the colour model, one shared set under the luma model. One vector and one flag
    // for each of the two states of a nail, in each set.
    const std::size_t sets = colour_model() ? lanes_.size() : 1;
    heaps_.resize(sets * 2 * nails_);
    built_.assign(sets * 2 * nails_, static_cast<char>(0));
    if (!budget_.charge(sets * 2 * nails_ * (sizeof(std::vector<Candidate>) + sizeof(char))))
        throw MemoryBudgetExceeded("the search tables of " + loomora::internal::decimal(nails_) +
                                   " nails");
    // A single spool writes its start now, so a run that draws no line keeps the start record, as the GPU search does.
    if (lanes_.size() == 1)
        start_lane(0);
}

// The colour model at the start of the run (colour separation): checks the inks and the planes against the spools and
// the canvas, charges the planes, moves the targets into colour_ and starts each residual at its target. The error of
// the mask is summed with no layer placed.
void Search::start_colour() {
    const std::uint64_t pixels =
        static_cast<std::uint64_t>(canvas_.width) * static_cast<std::uint64_t>(canvas_.height);
    if (pixels > kColourMaxPixels)
        throw MemoryBudgetExceeded("the colour model takes at most 2^26 pixels");
    if (in_.inks.size() != lanes_.size())
        throw std::invalid_argument("colour model: one ink per spool is needed");
    if (canvas_.mask.size() != pixels)
        throw std::invalid_argument("colour model: the mask does not match the canvas");
    for (std::size_t c = 0; c < 3; ++c)
        if (canvas_.target_absorbance[c].size() != pixels)
            throw std::invalid_argument("colour model: the target planes do not match the canvas");
    if (!budget_.charge(pixels * kColourExtraBytesPerPixel))
        throw MemoryBudgetExceeded("the colour planes of the canvas");
    for (std::size_t c = 0; c < 3; ++c) {
        colour_.target[c].swap(canvas_.target_absorbance[c]);
        colour_.residual[c] = colour_.target[c];
    }
    for (std::size_t p = 0; p < colour_.target[0].size(); ++p) {
        if (!canvas_.mask[p])
            continue;
        ++masked_;
        for (std::size_t c = 0; c < 3; ++c)
            colour_.diff_sum[c] += detail::colour_gap_q32(colour_.target[c][p], colour_.residual[c][p]);
    }
}

// Builds the heap of a state from the admissible candidates with a positive gain on the current residual. A later
// residual can only lower these gains, so the keys stay upper bounds.
void Search::build(std::size_t slot, std::size_t state, std::size_t ink, MemoryBudget &budget) {
    built_[slot] = static_cast<char>(1);
    if (in_.admissibility == nullptr)
        return;
    const std::size_t i = state / 2;
    const Rotation ri = static_cast<Rotation>(state % 2);
    std::vector<Candidate> &heap = heaps_[slot];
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
            c.gain = gain_of(c, ink);
            if (c.gain > 0)
                heap.push_back(c);
        }
    }
    std::make_heap(heap.begin(), heap.end(), LowerPriority());
    // shortcut: the heap is charged once built, so one heap can pass the limit before its charge is refused. Charge
    // each growth of the vector instead, when a run must stay within the limit to the byte.
    if (!budget.charge(heap.capacity() * sizeof(Candidate))) {
        std::vector<Candidate>().swap(heap);
        throw MemoryBudgetExceeded("the candidate heap of nail " + loomora::internal::decimal(i) +
                                   ", " + (ri == kClockwise ? "clockwise" : "counter-clockwise") +
                                   ", at line " + loomora::internal::decimal(lines_));
    }
}

// The gain of candidate c of ink `ink` on the current residual, in the units of its model: the luma gain, or the colour
// gain of the ink (greedy.hpp). The luma model does not read the ink.
std::int64_t Search::gain_of(const Candidate &c, std::size_t ink) const {
    if (!colour_model())
        return detail::segment_gain(canvas_, e_, c);
    return colour_gain(c, in_.inks[ink]);
}

// The colour gain (colour separation, research D1, D4): the sum over the covered masked pixels and the three
// channels of |R| - |R - d|, R the residual and d the absorbance of the ink in the channel. Each term is at most d
// and non-decreasing in R, and a subtraction never raises R, so a stored gain stays an upper bound (the lazy bound
// of this file).
std::int64_t Search::colour_gain(const Candidate &c, const Ink &ink) const {
    std::int64_t gain = 0;
    for_each_covered(canvas_, e_, c, [this, &ink, &gain](std::size_t idx) {
        for (std::size_t ch = 0; ch < 3; ++ch) {
            const std::int64_t r = colour_.residual[ch][idx];
            const std::int64_t d = static_cast<std::int64_t>(ink.absorbance[ch]);
            gain += abs64(r) - abs64(r - d);
        }
    });
    return gain;
}

// Subtracts the layer of spool `ink`: one layer (kLayer) under the luma model, the absorbance of the ink under the
// colour model. Updates the transmittance error with each change (research D1, D4).
void Search::subtract_layer(const Candidate &c, std::size_t ink) {
    if (colour_model()) {
        subtract_colour(c, in_.inks[ink]);
        return;
    }
    for_each_covered(canvas_, e_, c, [this](std::size_t idx) {
        const std::int64_t before = canvas_.residual[idx];
        canvas_.residual[idx] = before - kLayer;
        // The new term is added before the old one is removed, so the sum stays exact and never wraps.
        diff_sum_ += detail::gap_q32(coefficient_, max_layers_, target_[idx], canvas_.residual[idx]);
        diff_sum_ -= detail::gap_q32(coefficient_, max_layers_, target_[idx], before);
    });
}

// Takes the absorbance of the ink from each channel of each masked pixel the segment of c covers, and updates the error
// sum of each channel with each change (colour separation).
void Search::subtract_colour(const Candidate &c, const Ink &ink) {
    for_each_covered(canvas_, e_, c, [this, &ink](std::size_t idx) {
        for (std::size_t ch = 0; ch < 3; ++ch) {
            const std::int64_t before = colour_.residual[ch][idx];
            const std::int64_t after = before - static_cast<std::int64_t>(ink.absorbance[ch]);
            colour_.residual[ch][idx] = after;
            // The new term is added before the old one is removed, so the sum stays exact and never wraps.
            colour_.diff_sum[ch] += detail::colour_gap_q32(colour_.target[ch][idx], after);
            colour_.diff_sum[ch] -= detail::colour_gap_q32(colour_.target[ch][idx], before);
        }
    });
}

// The transmittance error in Q32 percent: 100 times the mean of the gaps over the mask, zero with no masked pixel.
// Under the colour model it is the mean over the three channels of each channel's 100 times mean (colour separation).
std::uint64_t Search::error_q32() const {
    if (masked_ == 0)
        return 0;
    if (!colour_model())
        return detail::percent_q32(diff_sum_, masked_);
    std::uint64_t sum = 0;
    for (std::size_t ch = 0; ch < 3; ++ch)
        sum += detail::percent_q32(colour_.diff_sum[ch], masked_);
    // The mean of the three, rounded to the nearest unit: a third never falls on a half.
    return (sum + 1) / 3;
}

// The string state of a spool, from which its step lengths are measured (detail::step_length_um).
StringState Search::state_of(const Lane &lane) const {
    if (!lane.used) {
        const StringState fresh = {last_nail_, kClockwise, false, 0.0};
        return fresh;
    }
    const StringState state = {lane.nail, lane.rotation, lane.arrived, lane.arrival_angle};
    return state;
}

// Finds the best candidate of the state `state` that fits the budget of `lane`, from the string state `from`. `positive`
// tells whether the state has a candidate with a gain above zero, fitting or not. The chosen candidate stays in the
// heap, so a spool that is not drawn leaves the heap as it was.
bool Search::select(std::size_t slot, std::size_t ink, const StringState &from, const Lane &lane, Candidate &best,
                    bool &positive) {
    std::vector<Candidate> &heap = heaps_[slot];
    std::vector<Candidate> aside;
    bool found = false;
    while (!heap.empty()) {
        std::pop_heap(heap.begin(), heap.end(), LowerPriority());
        Candidate top = heap.back();
        heap.pop_back();
        top.gain = gain_of(top, ink);
        if (top.gain <= 0)
            continue;
        if (!heap.empty() && LowerPriority()(top, heap.front())) {
            heap.push_back(top);
            std::push_heap(heap.begin(), heap.end(), LowerPriority());
            continue;
        }
        if (lane.length + detail::step_length_um(in_, from, top) <= lane.budget) {
            best = top;
            found = true;
            break;
        }
        aside.push_back(top);
    }
    if (found) {
        heap.push_back(best);
        std::push_heap(heap.begin(), heap.end(), LowerPriority());
    }
    positive = found || !aside.empty();
    for (std::size_t k = 0; k < aside.size(); ++k) {
        heap.push_back(aside[k]);
        std::push_heap(heap.begin(), heap.end(), LowerPriority());
    }
    return found;
}

// The best candidate of spool `k` that fits its budget (see select). Builds the heap of the state when needed.
bool Search::try_lane(std::size_t k, Candidate &best, bool &positive) {
    const StringState from = state_of(lanes_[k]);
    const std::size_t state = 2 * from.nail + static_cast<std::size_t>(from.rotation);
    // The heap set of the spool: its own under the colour model, the shared set 0 under the luma model.
    const std::size_t slot = (colour_model() ? k : 0) * 2 * nails_ + state;
    if (!built_[slot])
        build(slot, state, k, budget_);
    return select(slot, k, from, lanes_[k], best, positive);
}

// Chooses the spool and the candidate of the next line. Sequential: the first spool that has a candidate, in the order
// of the spools. Interleaved: the candidate of largest gain over the spools, a tie going to the earlier spool. A spool
// whose candidates do not fit its budget, or that has none, is done for the rest of the run. An unused spool of an
// interleaved run stays open, since the last nail of the run moves. `positive` tells whether some spool has a candidate
// with a gain above zero that does not fit its budget. Returns false when no spool can draw.
bool Search::next_pick(Pick &pick, bool &positive) {
    positive = false;
    for (std::size_t k = 0; k < lanes_.size(); ++k) {
        Lane &lane = lanes_[k];
        if (!lane.done && lane.length >= lane.budget) {
            lane.done = true;
            budget_hit_ = true;
        }
    }
    bool found = false;
    for (std::size_t k = 0; k < lanes_.size(); ++k) {
        Lane &lane = lanes_[k];
        if (lane.done)
            continue;
        Candidate best = Candidate();
        bool any = false;
        const bool fits = try_lane(k, best, any);
        positive = positive || any;
        if (fits) {
            if (!found || best.gain > pick.candidate.gain) {
                pick.lane = k;
                pick.candidate = best;
                found = true;
            }
            if (weaving_ == kWeaveSequential)
                return true;
        } else if (lane.used || weaving_ == kWeaveSequential) {
            lane.done = true;
            budget_hit_ = budget_hit_ || any;
        }
    }
    return found;
}

// Writes the start record of spool `k`: its string starts at the last nail of the run, with clockwise rotation.
void Search::start_lane(std::size_t k) {
    Lane &lane = lanes_[k];
    lane.used = true;
    lane.nail = last_nail_;
    lane.rotation = kClockwise;
    lane.arrived = false;
    lane.arrival_angle = 0.0;
    GreedyStep start = GreedyStep();
    start.kind = kStepStart;
    start.nail = lane.nail;
    start.winding = kClockwise;
    start.spool = k;
    steps_.push_back(start);
}

// Draws the line of `pick`. The spool gets its start record first when it has not drawn yet.
void Search::draw(const Pick &pick) {
    Lane &lane = lanes_[pick.lane];
    if (!lane.used)
        start_lane(pick.lane);
    const Candidate &c = pick.candidate;
    const std::int64_t step = detail::step_length_um(in_, state_of(lane), c);
    subtract_layer(c, pick.lane);
    lane.length += step;
    length_ += step;
    ++lines_;
    lane.nail = c.nail;
    lane.rotation = c.rotation;
    lane.arrived = true;
    lane.arrival_angle = c.arrive_angle;
    last_nail_ = c.nail;

    GreedyStep record = GreedyStep();
    record.kind = kStepSegment;
    record.nail = c.nail;
    record.winding = c.rotation;
    record.spool = pick.lane;
    record.length_um = step;
    steps_.push_back(record);
}

// The lines of the run, resumed from the state left by the previous call. Stop conditions in the order of
// data-model.md: line limit (the call returns, the run can go on), error threshold (checked before the length cap,
// owner decision 2026-11-25), length limit; then no spool that can draw: length_limit when a budget was used up or
// a candidate does not fit it, else no_improvement, then the user cancel, checked before a line is drawn. The other
// stops are final: every later call returns them. The callback is called after each drawn line.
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

        Pick pick = Pick();
        bool positive = false;
        if (!next_pick(pick, positive)) {
            stop_ = (budget_hit_ || positive) ? kStopLengthLimit : kStopNoImprovement;
            return stop_;
        }
        if (cancelled_) {
            stop_ = kStopUser;
            return stop_;
        }

        draw(pick);
        if (callback != nullptr && callback(user, lines_, max_lines) != 0)
            cancelled_ = true;
    }
}

} // namespace

namespace detail {

// True when the centre lies within e / 2 of the segment (research D4). The end regions test the distance to an end
// point. The middle tests the cross product against e times the segment length, squared in 128-bit products (Wide).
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
    out.leave.x = round_by_floor(cix + r_i * tp.mx);
    out.leave.y = round_by_floor(ciy + r_i * tp.my);
    out.arrive.x = round_by_floor(cjx + r_j * (sign * tp.mx));
    out.arrive.y = round_by_floor(cjy + r_j * (sign * tp.my));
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
    return round_by_floor(arc + c.length);
}

// Gain of the candidate on the current residual: the decrease of the sum of squared residuals when one layer is taken
// from each covered masked pixel, sum of kLayer (2 r - kLayer) (research D1, D4), in units of (1/256 layer)^2. It is
// linear in the residual, so the sums stay in int64: |gain| <= 2 kLayer n max_layers (about 7e14 for n = 1e6 pixels
// at a = 0.001). The sum of the squared residuals, n max_layers^2 (about 2.0e18 at a = 0.001 on 1e6 pixels), is below
// 2^63 (test_greedy_layers.cpp states both bounds). Only lines with a positive gain are drawn, so the sum of squared
// residuals never grows: every residual stays within sqrt(E0) of 0.
std::int64_t segment_gain(const GreedyCanvas &canvas, std::int64_t string_diameter, const Candidate &c) {
    std::int64_t count = 0, sum = 0;
    for_each_covered(canvas, string_diameter, c, [&](std::size_t idx) {
        ++count;
        sum += canvas.residual[idx];
    });
    return kLayer * (2 * sum - count * kLayer);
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

// |T_target - T_reached| of one channel in Q32, with T = exp(-absorbance) (colour separation, greedy_internal.hpp). The
// placed absorbance is the target minus the residual. Both are clamped to [0, 32], the range of exp_neg_q32.
std::uint64_t colour_gap_q32(std::int64_t target, std::int64_t residual) {
    const std::int64_t most = static_cast<std::int64_t>(32) << 32;
    const std::int64_t clamped_target = std::min(most, std::max<std::int64_t>(0, target));
    const std::int64_t placed = std::min(most, std::max<std::int64_t>(0, target - residual));
    const std::uint64_t t_target = exp_neg_q32(static_cast<std::uint64_t>(clamped_target));
    const std::uint64_t t_placed = exp_neg_q32(static_cast<std::uint64_t>(placed));
    return t_target > t_placed ? t_target - t_placed : t_placed - t_target;
}

// The transmittance table of build_transmittance_table: one entry per layer count from 0 to max_layers.
std::vector<std::uint64_t> build_transmittance_table(double transparency) {
    const std::uint64_t coefficient = layer_coefficient_q32(layer_transparency_q32(transparency));
    const std::int64_t max_layers = max_layers_q8(transparency);
    std::vector<std::uint64_t> table(static_cast<std::size_t>(max_layers) + 1);
    for (std::size_t k = 0; k < table.size(); ++k)
        table[k] = transmittance_q32(coefficient, static_cast<std::int64_t>(k));
    return table;
}

// The error sum with no layer placed: each masked pixel contributes |T_target - 1|, since its placed count is 0.
ErrorSum initial_error_sum(const GreedyCanvas &canvas, double transparency) {
    const std::uint64_t coefficient = layer_coefficient_q32(layer_transparency_q32(transparency));
    const std::int64_t max_layers = max_layers_q8(transparency);
    ErrorSum start = {0, 0};
    for (std::size_t p = 0; p < canvas.residual.size(); ++p) {
        if (!canvas.mask[p])
            continue;
        ++start.count;
        start.sum += gap_q32(coefficient, max_layers, canvas.residual[p], canvas.residual[p]);
    }
    return start;
}

} // namespace detail

// The pimpl of GreedySearch: the search of the anonymous namespace, owned by the public class.
struct GreedySearch::Impl {
    Search search;
    Impl(GreedyInput input, MemoryBudget *budget, Weaving weaving)
        : search(std::move(input), budget, weaving) {}
};

GreedySearch::GreedySearch(GreedyInput input, MemoryBudget *budget, Weaving weaving)
    : impl_(new Impl(std::move(input), budget, weaving)) {}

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
