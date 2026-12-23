// Admissibility computed on demand (spec 014, Q13 step a) against the dense table it replaces.
//
// The reference below is the bit table that path/admissibility.cpp built before the on-demand query. For each
// unordered pair of nails, one tangent test gives the four rotation pairs, in half micrometres (research D6). It is
// a test-only copy, and the production code never builds it. Its nail blocking test scans every nail, where the old
// code queried a tree that skipped only the nails which cannot block, so both give the same bits.
//
// The table under test is compared with the reference twice: before any build_step, because the query needs no
// build, and after a full build, which fills the spatial grid.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include "clipper2/clipper.h"

#include "path/admissibility.hpp"
#include "path/geometry.hpp"

namespace {

using loomora::path::AdmissibilityInput;
using loomora::path::AdmissibilityTable;
using loomora::path::Circle;
using loomora::path::NailGeometry;
using loomora::path::Point;
using loomora::path::Rotation;
using loomora::path::Tangent;
using loomora::path::kClockwise;
using loomora::path::kCounterClockwise;
using loomora::path::kMarginUm;
using loomora::path::point_segment_distance;
using loomora::path::tangent;

const std::uint32_t kSeed = 20261223u;

// One layout family: the nail count, the radius, the string diameter e, the minimum step and the origin of the
// outline. A negative origin puts the nails in negative grid cells.
struct Shape {
    std::size_t nails;
    std::int64_t radius;
    std::int64_t string_diameter;
    std::int64_t min_step;
    std::int64_t origin;
};

// ---- layouts from a fixed seed ----

std::int64_t draw(std::mt19937 &rng, std::int64_t lo, std::int64_t hi) {
    const std::uint64_t range = static_cast<std::uint64_t>(hi - lo + 1);
    return lo + static_cast<std::int64_t>(rng() % range);
}

std::vector<Point> rectangle(std::int64_t x0, std::int64_t y0, std::int64_t x1, std::int64_t y1) {
    const Point corners[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    return std::vector<Point>(corners, corners + 4);
}

// True when the candidate centre lies closer than gap to a nail already placed.
bool too_close(const std::vector<NailGeometry> &nails, const NailGeometry &candidate, std::int64_t gap) {
    for (std::size_t k = 0; k < nails.size(); ++k) {
        const std::int64_t dx = candidate.centre.x - nails[k].centre.x;
        const std::int64_t dy = candidate.centre.y - nails[k].centre.y;
        if (dx * dx + dy * dy < gap * gap) return true;
    }
    return false;
}

// A square outline of side growing with the nail count, 0 to 2 rectangular exclusions and shape.nails nails whose
// centres keep at least two radii apart.
AdmissibilityInput random_layout(std::mt19937 &rng, const Shape &shape) {
    AdmissibilityInput in;
    const std::int64_t side = 9000 * (1 + static_cast<std::int64_t>(std::sqrt(static_cast<double>(shape.nails))));
    const std::int64_t x0 = shape.origin;
    const std::int64_t y0 = shape.origin;
    in.region.outline = rectangle(x0, y0, x0 + side, y0 + side);
    const std::int64_t exclusions = draw(rng, 0, 2);
    for (std::int64_t k = 0; k < exclusions; ++k) {
        const std::int64_t x = draw(rng, x0 + side / 5, x0 + 3 * side / 5);
        const std::int64_t y = draw(rng, y0 + side / 5, y0 + 3 * side / 5);
        in.region.exclusions.push_back(rectangle(x, y, x + draw(rng, 3000, 6000), y + draw(rng, 3000, 6000)));
    }
    for (std::size_t attempts = 0; in.nails.size() < shape.nails && attempts < 100000; ++attempts) {
        NailGeometry nail;
        nail.centre.x = draw(rng, x0 + side / 10, x0 + side - side / 10);
        nail.centre.y = draw(rng, y0 + side / 10, y0 + side - side / 10);
        nail.radius = shape.radius;
        nail.corner = false;
        if (!too_close(in.nails, nail, 2 * shape.radius)) in.nails.push_back(nail);
    }
    in.string_diameter = shape.string_diameter;
    in.min_step = shape.min_step;
    return in;
}

// ---- the dense reference: the previous table, in half micrometres (every length doubled, research D6) ----

Point doubled(const Point &p) {
    const Point q = {2 * p.x, 2 * p.y};
    return q;
}

// A polygon of the library as a Clipper2 path.
Clipper2Lib::Path64 to_clipper(const std::vector<Point> &poly) {
    Clipper2Lib::Path64 path;
    for (std::size_t k = 0; k < poly.size(); ++k) path.push_back(Clipper2Lib::Point64(poly[k].x, poly[k].y));
    return path;
}

// The widened tangent of research D6: the Clipper2 offset of the open path a-b, both sides, butt ends.
std::vector<Point> offset_segment(const Point &a, const Point &b, double offset) {
    Clipper2Lib::Path64 open;
    open.push_back(Clipper2Lib::Point64(a.x, a.y));
    open.push_back(Clipper2Lib::Point64(b.x, b.y));
    Clipper2Lib::ClipperOffset engine;
    engine.AddPath(open, Clipper2Lib::JoinType::Square, Clipper2Lib::EndType::Butt);
    Clipper2Lib::Paths64 solution;
    engine.Execute(offset, solution);
    std::vector<Point> polygon;
    if (!solution.empty()) {
        for (std::size_t k = 0; k < solution[0].size(); ++k) {
            const Point p = {solution[0][k].x, solution[0][k].y};
            polygon.push_back(p);
        }
    }
    return polygon;
}

// The outline minus the exclusions. Each exclusion is turned to a positive area, so the nonzero rule unites them.
Clipper2Lib::Paths64 allowed_region(const std::vector<Point> &outline, const std::vector<std::vector<Point> > &holes) {
    Clipper2Lib::Paths64 subject(1, to_clipper(outline));
    Clipper2Lib::Paths64 exclusions;
    for (std::size_t k = 0; k < holes.size(); ++k) {
        Clipper2Lib::Path64 hole = to_clipper(holes[k]);
        if (hole.size() < 3) continue;
        if (Clipper2Lib::Area(hole) < 0.0) std::reverse(hole.begin(), hole.end());
        exclusions.push_back(hole);
    }
    return Clipper2Lib::Difference(subject, exclusions, Clipper2Lib::FillRule::NonZero);
}

class DenseReference {
public:
    explicit DenseReference(const AdmissibilityInput &in)
        : n_(in.nails.size()), string_diameter_(2 * in.string_diameter), min_step_(2 * in.min_step), nails_(),
          allowed_(), bits_(4 * n_ * n_, false) {
        for (std::size_t k = 0; k < n_; ++k) {
            NailGeometry d;
            d.centre = doubled(in.nails[k].centre);
            d.radius = 2 * in.nails[k].radius;
            d.corner = in.nails[k].corner;
            nails_.push_back(d);
        }
        std::vector<Point> outline;
        for (std::size_t k = 0; k < in.region.outline.size(); ++k) outline.push_back(doubled(in.region.outline[k]));
        std::vector<std::vector<Point> > holes;
        for (std::size_t h = 0; h < in.region.exclusions.size(); ++h) {
            std::vector<Point> hole;
            for (std::size_t k = 0; k < in.region.exclusions[h].size(); ++k)
                hole.push_back(doubled(in.region.exclusions[h][k]));
            holes.push_back(hole);
        }
        allowed_ = allowed_region(outline, holes);
        for (std::size_t i = 0; i < n_; ++i) {
            for (std::size_t j = i + 1; j < n_; ++j) compute_pair(i, j);
        }
    }

    bool admissible(std::size_t i, Rotation ri, std::size_t j, Rotation rj) const {
        return bits_[index(i, static_cast<std::size_t>(ri), j, static_cast<std::size_t>(rj))];
    }

private:
    std::size_t index(std::size_t i, std::size_t ri, std::size_t j, std::size_t rj) const {
        return ((i * n_ + j) * 2 + ri) * 2 + rj;
    }

    // The four rotation pairs of the unordered pair i < j. The mirrored entries come from the same tangent.
    void compute_pair(std::size_t i, std::size_t j) {
        const Point &ci = nails_[i].centre;
        const Point &cj = nails_[j].centre;
        const double dx = static_cast<double>(cj.x - ci.x);
        const double dy = static_cast<double>(cj.y - ci.y);
        const double step = static_cast<double>(min_step_);
        if (dx * dx + dy * dy < step * step) return;
        const Circle from = {ci, nails_[i].radius + string_diameter_ / 2};
        const Circle to = {cj, nails_[j].radius + string_diameter_ / 2};
        for (std::size_t ri = 0; ri < 2; ++ri) {
            for (std::size_t rj = 0; rj < 2; ++rj) {
                Tangent t;
                const bool ok = tangent(from, static_cast<Rotation>(ri), to, static_cast<Rotation>(rj), t) &&
                                admitted(i, j, t);
                bits_[index(i, ri, j, rj)] = ok;
                bits_[index(j, 1 - rj, i, 1 - ri)] = ok;
            }
        }
    }

    // The tangent is admitted when no other nail lies within its radius plus e/2 plus 1 um, and the widened tangent
    // stays in the allowed region. A distance equal to the limit blocks.
    bool admitted(std::size_t i, std::size_t j, const Tangent &t) const {
        const double e_half = static_cast<double>(string_diameter_) / 2.0;
        const double margin = 2.0 * static_cast<double>(kMarginUm);
        for (std::size_t k = 0; k < n_; ++k) {
            if (k == i || k == j) continue;
            const double limit = static_cast<double>(nails_[k].radius) + e_half + margin;
            if (point_segment_distance(nails_[k].centre, t.leave, t.arrive) <= limit) return false;
        }
        const std::vector<Point> band = offset_segment(t.leave, t.arrive, e_half + margin);
        if (band.size() < 3) return false;
        const Clipper2Lib::Paths64 subject(1, to_clipper(band));
        const Clipper2Lib::Paths64 outside = Clipper2Lib::Difference(subject, allowed_, Clipper2Lib::FillRule::NonZero);
        return outside.empty();
    }

    std::size_t n_;
    std::int64_t string_diameter_;  // 2 e
    std::int64_t min_step_;         // 2 * min_step
    std::vector<NailGeometry> nails_;
    Clipper2Lib::Paths64 allowed_;
    std::vector<bool> bits_;
};

// ---- comparison helpers ----

struct Counts {
    std::size_t admitted;
    std::size_t refused;
    Counts() : admitted(0), refused(0) {}
};

void build_all(AdmissibilityTable &table, std::size_t chunk) {
    std::size_t rounds = 0;
    while (!table.build_step(chunk)) {
        REQUIRE(++rounds < 1000000);
    }
    REQUIRE(table.complete());
}

// Compares every ordered pair and every rotation pair, the diagonal included, with the reference.
void check_against_reference(const DenseReference &ref, const AdmissibilityTable &table, std::size_t n,
                             Counts &counts) {
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            for (std::size_t ri = 0; ri < 2; ++ri) {
                for (std::size_t rj = 0; rj < 2; ++rj) {
                    const Rotation wi = static_cast<Rotation>(ri);
                    const Rotation wj = static_cast<Rotation>(rj);
                    const bool expected = ref.admissible(i, wi, j, wj);
                    if (table.admissible(i, wi, j, wj) != expected) {
                        FAIL("segment (" << i << ", " << ri << ") -> (" << j << ", " << rj << ") should be "
                                         << (expected ? "admitted" : "refused"));
                    }
                    if (expected) {
                        ++counts.admitted;
                    } else {
                        ++counts.refused;
                    }
                }
            }
        }
    }
}

} // namespace

TEST_CASE("admissibility on demand: the query matches the dense reference before and after a build",
          "[path][admissibility]") {
    const Shape shapes[] = {
        {2, 800, 400, 2000, 0},        {3, 600, 300, 1000, -40000},   {5, 1500, 900, 6000, 0},
        {8, 400, 200, 0, -90000},      {13, 800, 400, 2000, 0},       {30, 1500, 900, 6000, -50000},
        {80, 600, 300, 1000, 0},       {200, 800, 400, 2000, -70000}, {300, 800, 400, 2000, 0},
    };
    std::mt19937 rng(kSeed);
    Counts counts;
    for (std::size_t s = 0; s < sizeof(shapes) / sizeof(shapes[0]); ++s) {
        const AdmissibilityInput in = random_layout(rng, shapes[s]);
        const std::size_t n = in.nails.size();
        INFO("shape " << s << ": " << n << " nails, radius " << shapes[s].radius << " um, e " << in.string_diameter
                      << " um, min step " << in.min_step << " um, origin " << shapes[s].origin << " um");
        const DenseReference ref(in);

        // No build_step: the query is on demand.
        const AdmissibilityTable unbuilt(in);
        check_against_reference(ref, unbuilt, n, counts);

        // After a full build, with the spatial grid complete.
        AdmissibilityTable built(in);
        build_all(built, 16);
        check_against_reference(ref, built, n, counts);
    }
    // The layouts exercise both outcomes, so the comparison is not vacuous.
    REQUIRE(counts.admitted > 0);
    REQUIRE(counts.refused > 0);
}

TEST_CASE("admissibility on demand: the same input gives the same bits", "[path][admissibility]") {
    std::mt19937 rng(kSeed + 1);
    const Shape shape = {40, 800, 400, 2000, -60000};
    for (int trial = 0; trial < 4; ++trial) {
        INFO("trial " << trial);
        const AdmissibilityInput in = random_layout(rng, shape);
        const AdmissibilityTable first(in);
        const AdmissibilityTable second(in);
        REQUIRE(first.export_bits() == second.export_bits());

        // The build chunking does not change the answer, and the answer does not change with repeated queries.
        AdmissibilityTable chunked(in);
        AdmissibilityTable whole(in);
        build_all(chunked, 1);
        build_all(whole, 7);
        const std::vector<std::uint32_t> bits = chunked.export_bits();
        REQUIRE(bits == whole.export_bits());
        REQUIRE(bits == first.export_bits());
        REQUIRE(bits == chunked.export_bits());
    }
}
